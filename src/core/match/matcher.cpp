// SPDX-License-Identifier: MIT
#include "core/match/matcher.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <unordered_map>

#include "core/grammar/patterns.h"
#include "core/text/normalize.h"

namespace tvk {

namespace {

constexpr std::size_t kMaxTokens = 12;
constexpr std::size_t kMaxWordSpan = 3;
constexpr double kWordMin = 0.62;  // a command word must at least sound like itself
constexpr double kSlotMin = 0.45;
constexpr std::size_t kSlotTopK = 3;
constexpr std::size_t kMaxParses = 400;
constexpr double kFillerPenalty = 0.03;

// Words the recognizer adds at the edges of an utterance (from breath or noise), or that
// people add. Never words that change a command ("an" can be a misheard "un-").
bool IsLeadingFiller(std::string_view w)
{
    return w == "the" || w == "a" || w == "and" || w == "to" || w == "with" || w == "uh" || w == "um" ||
           w == "so" || w == "oh" || w == "then" || w == "okay";
}
bool IsTrailingFiller(std::string_view w) { return w == "please" || w == "now"; }

// A name's leading words alone score this much of a full match, so the whole name wins a tie
// and a partial never counts as an exact transcript.
constexpr double kPartialFactor = 0.9;

struct SlotHit {
    std::size_t entry;
    double score;
    std::size_t form;      // index into spoken, or into partials when partial
    bool partial = false;
};

struct WordHit {
    double score;
};

// Per-hypothesis caches of span scores.
class SpanScorer {
public:
    SpanScorer(const std::vector<std::string>& tokens, const Vocabulary& vocab, const CommandWords& words) :
        tokens_(tokens), vocab_(vocab), words_(words)
    {
        maxSlotWords_ = 1;
        for (const auto& e : vocab_.Entries()) {
            for (const auto& p : e.phrases) {
                maxSlotWords_ = std::max(maxSlotWords_, p.words.size());
            }
        }
    }

    [[nodiscard]] std::size_t MaxSlotSpan() const { return maxSlotWords_ + 1; }

    // Best score of a command word on tokens [b, e).
    double WordScore(Word w, std::size_t b, std::size_t e)
    {
        const auto key = (static_cast<std::size_t>(w) << 16) | (b << 8) | e;
        if (auto it = words_cache_.find(key); it != words_cache_.end()) {
            return it->second;
        }
        const auto heard = match::MakePhrase(tokens_, b, e);
        double best = 0.0;
        for (const auto& form : words_.Forms(w)) {
            auto it = formPhrases_.find(form);
            if (it == formPhrases_.end()) {
                it = formPhrases_.emplace(form, match::MakePhrase(form)).first;
            }
            best = std::max(best, match::PhraseSimilarity(heard, it->second));
        }
        words_cache_.emplace(key, best);
        return best;
    }

    // Top entries for a slot on tokens [b, e). With partial, a name's leading words count too
    // (only after a command word: "cast ebonyflesh", never a bare "iron"). Of a pair of names
    // that differ only in "on self" / "on target", the leading words mean the self one, or the
    // target one when preferTarget (casting on a follower).
    const std::vector<SlotHit>& SlotHits(SlotKind slot, std::size_t b, std::size_t e, bool partial = false,
                                         bool preferTarget = false)
    {
        const auto key = (static_cast<std::size_t>(partial) << 25) | (static_cast<std::size_t>(preferTarget) << 24) |
                         (static_cast<std::size_t>(slot) << 16) | (b << 8) | e;
        if (auto it = slot_cache_.find(key); it != slot_cache_.end()) {
            return it->second;
        }
        const auto heard = match::MakePhrase(tokens_, b, e);
        auto comparable = [&](const match::Phrase& cand) {
            const auto a = heard.joined.size();
            const auto c = cand.joined.size();
            const auto longer = std::max(a, c);
            const auto diff = a > c ? a - c : c - a;
            return diff <= std::max<std::size_t>(3, longer / 2);  // else too different to be the same name
        };
        std::vector<SlotHit> hits;
        for (auto idx : vocab_.ForSlot(slot)) {
            const auto& entry = vocab_.Entries()[idx];
            SlotHit hit{ idx, 0.0, 0, false };
            for (std::size_t f = 0; f < entry.phrases.size(); ++f) {
                if (!comparable(entry.phrases[f])) continue;
                const double s = match::PhraseSimilarity(heard, entry.phrases[f]);
                if (s > hit.score) hit = { idx, s, f, false };
            }
            if (partial) {
                for (std::size_t f = 0; f < entry.partials.size(); ++f) {
                    const auto& cand = entry.partials[f].phrase;
                    if (!comparable(cand)) continue;
                    const double s = kPartialFactor * match::PhraseSimilarity(heard, cand);
                    if (s > hit.score) hit = { idx, s, f, true };
                }
            }
            if (hit.score >= kSlotMin) {
                hits.push_back(hit);
            }
        }
        if (partial) {
            DropPairedPartials(hits, preferTarget ? NameQualifier::Target : NameQualifier::Self);
        }
        std::ranges::sort(hits, [](const SlotHit& x, const SlotHit& y) { return x.score > y.score; });
        if (hits.size() > kSlotTopK) {
            hits.resize(kSlotTopK);
        }
        return slot_cache_.emplace(key, std::move(hits)).first->second;
    }

private:
    // "cast ebonyflesh" reaches both "Ebonyflesh on Self" and "Ebonyflesh on Target" through the
    // same leading words. Keep the preferred one of such a pair; other names that share the
    // leading words stay, and leave the matcher no margin (a real ambiguity).
    void DropPairedPartials(std::vector<SlotHit>& hits, NameQualifier preferred) const
    {
        const auto other = preferred == NameQualifier::Self ? NameQualifier::Target : NameQualifier::Self;
        auto partialOf = [&](const SlotHit& h) -> const PartialForm* {
            return h.partial ? &vocab_.Entries()[h.entry].partials[h.form] : nullptr;
        };
        std::erase_if(hits, [&](const SlotHit& h) {
            const auto* p = partialOf(h);
            if (!p || p->qualifier != other) return false;
            return std::ranges::any_of(hits, [&](const SlotHit& g) {
                const auto* q = partialOf(g);
                return q && q->qualifier == preferred && q->group == p->group;
            });
        });
    }

    const std::vector<std::string>& tokens_;
    const Vocabulary& vocab_;
    const CommandWords& words_;
    std::size_t maxSlotWords_;
    std::unordered_map<std::size_t, double> words_cache_;
    std::unordered_map<std::size_t, std::vector<SlotHit>> slot_cache_;
    std::unordered_map<std::string, match::Phrase> formPhrases_;
};

struct Partial {
    double weighted = 0.0;  // sum of score * tokens
    double weight = 0.0;    // sum of tokens
    Command command;
    std::string matchedForm;
    bool partialName = false;
};

class PatternSearch {
public:
    PatternSearch(const Pattern& pattern, const std::vector<std::string>& tokens, SpanScorer& scorer,
                  const Vocabulary& vocab, std::vector<Candidate>& out, std::size_t hypothesis, float confidence) :
        pattern_(pattern), tokens_(tokens), scorer_(scorer), vocab_(vocab), out_(out), hypothesis_(hypothesis),
        confidence_(confidence)
    {}

    void Run()
    {
        Partial start;
        start.command.kind = pattern_.kind;
        Step(0, 0, start);
    }

private:
    void Step(std::size_t elem, std::size_t pos, const Partial& acc)
    {
        if (out_.size() >= kMaxParses) {
            return;
        }
        const auto n = tokens_.size();
        if (elem == pattern_.elements.size()) {
            if (pos == n && acc.weight > 0.0) {
                Candidate c;
                c.command = acc.command;
                const double parse = acc.weighted / acc.weight;
                c.score = parse * (0.9 + 0.1 * static_cast<double>(std::clamp(confidence_, 0.0f, 1.0f)));
                c.exact = parse >= 0.9999;
                c.priority = pattern_.priority;
                c.hypothesis = hypothesis_;
                c.matchedForm = acc.matchedForm;
                c.partialName = acc.partialName;
                out_.push_back(std::move(c));
            }
            return;
        }
        const auto& el = pattern_.elements[elem];
        if (el.optional) {
            Step(elem + 1, pos, acc);
        }
        if (pos >= n) {
            return;
        }
        switch (el.type) {
        case Element::Type::Word:
            for (std::size_t len = 1; len <= kMaxWordSpan && pos + len <= n; ++len) {
                const double s = scorer_.WordScore(el.word, pos, pos + len);
                if (s >= kWordMin) {
                    Partial next = acc;
                    next.weighted += s * static_cast<double>(len);
                    next.weight += static_cast<double>(len);
                    if (next.matchedForm.empty()) {
                        next.matchedForm = std::string(WordKey(el.word));
                    }
                    Step(elem + 1, pos + len, next);
                }
            }
            break;
        case Element::Type::Hand:
            for (std::size_t len = 1; len <= 2 && pos + len <= n; ++len) {
                for (Word w : { Word::Left, Word::Right, Word::Both }) {
                    const double s = scorer_.WordScore(w, pos, pos + len);
                    if (s >= kWordMin) {
                        Partial next = acc;
                        next.weighted += s * static_cast<double>(len);
                        next.weight += static_cast<double>(len);
                        next.command.hand = w == Word::Left ? Hand::Left : (w == Word::Right ? Hand::Right : Hand::Both);
                        Step(elem + 1, pos + len, next);
                    }
                }
            }
            break;
        case Element::Type::FreeText: {
            Partial next = acc;
            next.command.freeText = text::JoinWords(tokens_, pos, n);
            next.weighted += 1.0 * 0.5 * static_cast<double>(n - pos);
            next.weight += 0.5 * static_cast<double>(n - pos);
            Step(elem + 1, n, next);
            break;
        }
        case Element::Type::Slot: {
            const auto maxEnd = std::min(n, pos + scorer_.MaxSlotSpan());
            // Leading words of a name only after something else was said ("cast ebonyflesh").
            const bool partial = acc.weight > 0.0;
            const bool preferTarget = pattern_.kind == CommandKind::CastOnFollower && el.slot == SlotKind::Spell;
            for (std::size_t end = pos + 1; end <= maxEnd; ++end) {
                for (const auto& hit : scorer_.SlotHits(el.slot, pos, end, partial, preferTarget)) {
                    const auto& entry = vocab_.Entries()[hit.entry];
                    Partial next = acc;
                    const auto len = static_cast<double>(end - pos);
                    next.weighted += hit.score * len;
                    next.weight += len;
                    if (el.slot == SlotKind::Follower) {
                        next.command.follower = entry;
                    } else {
                        next.command.target = entry;
                        next.matchedForm = hit.partial ? entry.partials[hit.form].group : entry.spoken[hit.form];
                        next.partialName = hit.partial;
                    }
                    Step(elem + 1, end, next);
                }
            }
            break;
        }
        }
    }

    const Pattern& pattern_;
    const std::vector<std::string>& tokens_;
    SpanScorer& scorer_;
    const Vocabulary& vocab_;
    std::vector<Candidate>& out_;
    std::size_t hypothesis_;
    float confidence_;
};

std::string TitleCase(std::string s)
{
    bool start = true;
    for (auto& c : s) {
        if (start && c >= 'a' && c <= 'z') {
            c = static_cast<char>(c - 'a' + 'A');
        }
        start = c == ' ';
    }
    return s;
}

}  // namespace

std::string Command::Describe() const
{
    std::string what = target ? target->display : "";
    std::string out;
    switch (kind) {
    case CommandKind::EquipSpell:
    case CommandKind::EquipItem:
    case CommandKind::EquipScroll:
        out = what;
        if (hand) {
            out += std::format(", {}", hand == Hand::Both ? "both hands" : std::string(ToString(*hand)) + " hand");
        }
        return out;
    case CommandKind::CastSpell: return "Cast " + what;
    case CommandKind::CastOnFollower: return std::format("Cast {} on {}", what, follower ? follower->display : "?");
    case CommandKind::HoldSpell: return "Hold " + what;
    case CommandKind::Release: return "Release";
    case CommandKind::Shout: return target ? std::format("{} ({} word{})", target->display, target->words, target->words == 1 ? "" : "s") : "Shout";
    case CommandKind::EquipShout: return what;
    case CommandKind::EquipPower: return what;
    case CommandKind::UsePower: return "Use " + what;
    case CommandKind::UnequipItem: return "Unequip " + what;
    case CommandKind::Torch: return "Torch";
    case CommandKind::CastScroll: return "Read " + what;
    case CommandKind::DrinkPotion: return "Drink " + what;
    case CommandKind::DrinkEffect: return "Drink " + what;
    case CommandKind::Eat: return "Eat " + what;
    case CommandKind::ApplyPoison: return "Apply " + what;
    case CommandKind::WearOutfit: return "Wear " + what;
    case CommandKind::PreviousOutfit: return "Previous outfit";
    case CommandKind::SaveOutfit: return freeText.empty() ? "Save outfit" : "Save outfit as " + TitleCase(freeText);
    case CommandKind::ClearHands: return "Clear hands";
    case CommandKind::RunRecital: return what;
    case CommandKind::Halt: return "Halt";
    case CommandKind::EndRecital: return "End " + what;
    case CommandKind::EndSpell: return "End " + what;
    case CommandKind::BeginRecital: return "Begin recital";
    case CommandKind::SealRecital: return freeText.empty() ? "Seal recital" : "Seal recital as " + TitleCase(freeText);
    case CommandKind::Pause: return "Listening paused";
    case CommandKind::Resume: return "Listening";
    case CommandKind::Count: break;
    }
    return what;
}

std::string Command::Identity() const
{
    return std::format("{}|{}|{}|{}|{}", ToString(kind), target ? target->key : "", follower ? follower->key : "",
                       hand ? ToString(*hand) : "", freeText);
}

std::vector<Candidate> ParseAll(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab,
                                const CommandWords& words, bool onlyResume)
{
    std::vector<Candidate> all;
    for (std::size_t h = 0; h < hypotheses.size(); ++h) {
        auto tokens = text::SplitWords(text::Normalize(hypotheses[h].text));
        if (tokens.empty()) {
            continue;
        }
        if (tokens.size() > kMaxTokens) {
            tokens.resize(kMaxTokens);
        }
        // Variants with up to two leading and one trailing filler word removed.
        std::size_t lead = 0;
        while (lead < 2 && lead + 1 < tokens.size() && IsLeadingFiller(tokens[lead])) ++lead;
        const bool trail = tokens.size() > lead + 1 && IsTrailingFiller(tokens.back());
        for (std::size_t skip = 0; skip <= lead; ++skip) {
            for (int dropTail = 0; dropTail <= (trail ? 1 : 0); ++dropTail) {
                std::vector<std::string> variant(tokens.begin() + static_cast<std::ptrdiff_t>(skip),
                                                 tokens.end() - dropTail);
                const double penalty = kFillerPenalty * static_cast<double>(skip + static_cast<std::size_t>(dropTail));
                SpanScorer scorer(variant, vocab, words);
                for (const auto& pattern : Patterns()) {
                    if (onlyResume && pattern.kind != CommandKind::Resume) {
                        continue;
                    }
                    std::vector<Candidate> found;
                    PatternSearch(pattern, variant, scorer, vocab, found, h, hypotheses[h].confidence).Run();
                    for (auto& c : found) {
                        c.score -= penalty;
                        if (penalty > 0.0) c.exact = false;
                        all.push_back(std::move(c));
                    }
                }
            }
        }
    }
    // Best first; equal scores resolve by clash order, then by earlier hypothesis.
    std::ranges::stable_sort(all, [](const Candidate& a, const Candidate& b) {
        if (std::abs(a.score - b.score) > 1e-9) {
            return a.score > b.score;
        }
        if (a.priority != b.priority) {
            return a.priority < b.priority;
        }
        return a.hypothesis < b.hypothesis;
    });
    // Keep the best parse of each distinct command.
    std::vector<Candidate> distinct;
    std::map<std::string, bool> seen;
    for (auto& c : all) {
        if (seen.emplace(c.command.Identity(), true).second) {
            distinct.push_back(std::move(c));
        }
    }
    return distinct;
}

MatchResult Match(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab, const CommandWords& words,
                  const MatchSettings& settings)
{
    MatchResult result;
    auto candidates = ParseAll(hypotheses, vocab, words, settings.onlyResume);
    if (candidates.empty()) {
        result.reason = settings.onlyResume ? "paused" : "no match";
        return result;
    }
    const auto& best = candidates.front();
    // Runner-up: the best different command, ignoring exact ties on the same spoken form
    // (a name clash, already settled by clash order). Two names reached through the same leading
    // words are no clash but a real ambiguity ("cast ebony" with Ebonyflesh and Ebony Blade).
    const Candidate* runnerUp = nullptr;
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        const bool clashTie = std::abs(c.score - best.score) < 1e-9 && c.matchedForm == best.matchedForm &&
                              !(best.partialName && c.partialName);
        if (!clashTie) {
            runnerUp = &c;
            break;
        }
    }
    result.top.push_back(best);
    if (runnerUp) {
        result.top.push_back(*runnerUp);
    }
    result.score = best.score;
    result.margin = runnerUp ? best.score - runnerUp->score : best.score;
    double threshold = settings.acceptThreshold;
    if (settings.pushToTalk) {
        threshold -= settings.pushToTalkRelief;
    }
    if (IsStrictCommand(best.command.kind)) {
        threshold += settings.strictBonus;
    }
    result.threshold = threshold;
    if (best.score < threshold) {
        result.reason = "below threshold";
        return result;
    }
    // An exact transcript of one name wins over a sound-alike that was not heard exactly.
    const bool exactWin = best.exact && runnerUp && !runnerUp->exact;
    if (runnerUp && result.margin < settings.margin && !exactWin) {
        result.reason = "ambiguous";
        return result;
    }
    result.accepted = true;
    result.command = best.command;
    return result;
}

}  // namespace tvk
