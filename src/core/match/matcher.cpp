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
constexpr double kLeadWordMin = 0.5;  // the first word, before a name (see PatternSearch::Step)
constexpr double kLeadWordSlack = 0.15;  // ...and within this of the closest command word
constexpr double kSplitWordMin = 0.7;  // "casinferno": the part that sounds like the command word
constexpr double kSlotMin = 0.45;
constexpr std::size_t kSlotTopK = 3;
constexpr std::size_t kMaxParses = 400;
constexpr double kFillerPenalty = 0.03;
constexpr double kRepairPenalty = 0.03;  // a doubled word collapsed, or a run-together word split

// Words the recognizer adds at the edges of an utterance (from breath or noise), or that
// people add. Never words that change a command ("an" can be a misheard "un-").
bool IsLeadingFiller(std::string_view w)
{
    return w == "the" || w == "a" || w == "and" || w == "to" || w == "with" || w == "uh" || w == "um" ||
           w == "so" || w == "oh" || w == "then" || w == "okay";
}
bool IsTrailingFiller(std::string_view w) { return w == "please" || w == "now"; }

// What the recognizer writes for a breath or a headset's noise gate after a command: "and",
// most often, about a second after the command ends. An utterance that is only such words is
// noise, whatever the other hypothesis of it says. Words a short shout can be heard as ("so"
// for "Su", "oh" for "Fo") are not here.
bool OnlyNoiseWords(const std::string& text)
{
    const auto words = text::SplitWords(text::Normalize(text));
    if (words.empty()) return false;
    return std::ranges::all_of(words, [](const std::string& w) {
        return w == "and" || w == "but" || w == "here" || w == "the" || w == "a" || w == "uh" || w == "um" ||
               w == "hm" || w == "hmm" || w == "mm" || w == "huh";
    });
}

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
        for (const auto& form : words_.MatchForms(w)) {
            auto it = formPhrases_.find(form);
            if (it == formPhrases_.end()) {
                it = formPhrases_.emplace(form, match::MakePhrase(form)).first;
            }
            best = std::max(best, match::PhraseSimilarity(heard, it->second));
        }
        words_cache_.emplace(key, best);
        return best;
    }

    // The best score any command word that can start a command gets on tokens [b, e). A weak
    // first word only counts for the command word it is closest to: "a quick" for equip, but
    // "unequiped" not for equip, nor "equip" for unequip.
    double BestLeadScore(std::size_t b, std::size_t e)
    {
        const auto key = (b << 8) | e;
        if (auto it = lead_cache_.find(key); it != lead_cache_.end()) {
            return it->second;
        }
        double best = 0.0;
        for (const auto& p : Patterns()) {
            if (!p.elements.empty() && p.elements.front().type == Element::Type::Word) {
                best = std::max(best, WordScore(p.elements.front().word, b, e));
            }
        }
        lead_cache_.emplace(key, best);
        return best;
    }

    // Top entries for a slot on tokens [b, e). With partial, a name's leading words count too
    // (only after a command word: "cast ebonyflesh", never a bare "iron"). A bare name may still
    // leave off a trailing "on self" or "on target" ("silent steps"). Of a pair of names that
    // differ only in "on self" / "on target", the leading words mean the self one, or the target
    // one when preferTarget (casting on a follower).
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
            {
                for (std::size_t f = 0; f < entry.partials.size(); ++f) {
                    if (!partial && entry.partials[f].qualifier == NameQualifier::None) continue;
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
        DropPairedPartials(hits, preferTarget ? NameQualifier::Target : NameQualifier::Self);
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
    std::unordered_map<std::size_t, double> lead_cache_;
    std::unordered_map<std::size_t, std::vector<SlotHit>> slot_cache_;
    std::unordered_map<std::string, match::Phrase> formPhrases_;
};

struct Partial {
    double weighted = 0.0;  // sum of score * tokens
    double weight = 0.0;    // sum of tokens
    Command command;
    std::string matchedForm;
    bool partialName = false;
    bool commandWord = false;
};

class PatternSearch {
public:
    PatternSearch(const Pattern& pattern, const std::vector<std::string>& tokens, SpanScorer& scorer,
                  const Vocabulary& vocab, std::vector<Candidate>& out, std::size_t hypothesis, float confidence) :
        pattern_(pattern), tokens_(tokens), scorer_(scorer), vocab_(vocab), out_(out), hypothesis_(hypothesis),
        confidence_(confidence)
    {
        hasSlot_ = std::ranges::any_of(pattern_.elements, [](const Element& e) { return e.type == Element::Type::Slot; });
    }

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
                c.commandWord = acc.commandWord;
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
        case Element::Type::Word: {
            // The recognizer mangles the first word of an utterance most ("equip" as "a quick" or
            // "to quit"). Before a name, a weaker first command word is enough: the name must
            // still match, and its kind still decides which command words apply.
            // The first word also has to be about as close to this command word as to any other:
            // a clear "equip" is never read as "unequip", nor "unequiped" as "equip". Commands that
            // undo things ("end") never take a weak first word.
            const bool lead = elem == 0 && pos == 0 && hasSlot_;
            const bool weakAllowed = lead && !IsStrictCommand(pattern_.kind);
            for (std::size_t len = 1; len <= kMaxWordSpan && pos + len <= n; ++len) {
                const double s = scorer_.WordScore(el.word, pos, pos + len);
                const bool closest = !lead || s >= scorer_.BestLeadScore(pos, pos + len) - kLeadWordSlack;
                if (closest && (s >= kWordMin || (weakAllowed && s >= kLeadWordMin))) {
                    Partial next = acc;
                    next.weighted += s * static_cast<double>(len);
                    next.weight += static_cast<double>(len);
                    if (next.matchedForm.empty()) {
                        next.matchedForm = std::string(WordKey(el.word));
                    }
                    if (pos == 0) next.commandWord = true;
                    Step(elem + 1, pos + len, next);
                }
            }
            break;
        }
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
                    // "hold" starts a concentration cast; any other spell would only fail.
                    if (pattern_.kind == CommandKind::HoldSpell && entry.concentration == false) continue;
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
    bool hasSlot_ = false;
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
    case CommandKind::MaintainSpell: return "Maintain " + what;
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

// Recognizer slips at the start of an utterance: a doubled word ("drink drink resist magic"), or
// the command word run into the next ("casinferno"). Returns the tokens as heard plus repaired
// versions, each with its penalty.
std::vector<std::pair<std::vector<std::string>, double>> TokenVariants(const std::vector<std::string>& tokens,
                                                                       const CommandWords& words)
{
    std::vector<std::pair<std::vector<std::string>, double>> out{ { tokens, 0.0 } };
    std::vector<std::string> collapsed;
    for (const auto& t : tokens) {
        if (collapsed.empty() || collapsed.back() != t) collapsed.push_back(t);
    }
    const double collapsePenalty = collapsed.size() != tokens.size() ? kRepairPenalty : 0.0;
    if (collapsePenalty > 0.0) out.push_back({ collapsed, collapsePenalty });

    const auto& first = collapsed.front();
    if (first.size() >= 6) {
        double best = 0.0;
        std::size_t at = 0;
        for (std::size_t k = 3; k + 3 <= first.size(); ++k) {
            const auto left = match::MakePhrase(first.substr(0, k));
            for (const auto& form : words.AllForms()) {
                if (form.find(' ') != std::string::npos) continue;
                const double s = match::PhraseSimilarity(left, match::MakePhrase(form));
                if (s > best) {
                    best = s;
                    at = k;
                }
            }
        }
        if (best >= kSplitWordMin) {
            std::vector<std::string> split{ first.substr(0, at), first.substr(at) };
            split.insert(split.end(), collapsed.begin() + 1, collapsed.end());
            out.push_back({ std::move(split), collapsePenalty + kRepairPenalty });
        }
    }
    return out;
}

std::vector<Candidate> ParseAll(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab,
                                const CommandWords& words, bool onlyResume)
{
    // How clearly the audio was heard. The biased decode's own confidence is unreliable (it was
    // 0.09 for an exact transcript), so every hypothesis gets the best of them.
    float confidence = 0.0f;
    for (const auto& h : hypotheses) confidence = std::max(confidence, h.confidence);

    std::vector<Candidate> all;
    for (std::size_t h = 0; h < hypotheses.size(); ++h) {
        auto heard = text::SplitWords(text::Normalize(hypotheses[h].text));
        if (heard.empty()) {
            continue;
        }
        if (heard.size() > kMaxTokens) {
            heard.resize(kMaxTokens);
        }
        for (const auto& [tokens, repair] : TokenVariants(heard, words)) {
            // Variants with up to two leading and one trailing filler word removed.
            std::size_t lead = 0;
            while (lead < 2 && lead + 1 < tokens.size() && IsLeadingFiller(tokens[lead])) ++lead;
            const bool trail = tokens.size() > lead + 1 && IsTrailingFiller(tokens.back());
            for (std::size_t skip = 0; skip <= lead; ++skip) {
                for (int dropTail = 0; dropTail <= (trail ? 1 : 0); ++dropTail) {
                    std::vector<std::string> variant(tokens.begin() + static_cast<std::ptrdiff_t>(skip),
                                                     tokens.end() - dropTail);
                    const double penalty =
                        repair + kFillerPenalty * static_cast<double>(skip + static_cast<std::size_t>(dropTail));
                    SpanScorer scorer(variant, vocab, words);
                    for (const auto& pattern : Patterns()) {
                        if (onlyResume && pattern.kind != CommandKind::Resume) {
                            continue;
                        }
                        std::vector<Candidate> found;
                        PatternSearch(pattern, variant, scorer, vocab, found, h, confidence).Run();
                        for (auto& c : found) {
                            c.score -= penalty;
                            if (penalty > 0.0) c.exact = false;
                            all.push_back(std::move(c));
                        }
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
    // Keep the best parse of each distinct command; it counts as exact if any hypothesis heard
    // it exactly.
    std::vector<Candidate> distinct;
    std::map<std::string, std::size_t> seen;
    for (auto& c : all) {
        auto [it, inserted] = seen.emplace(c.command.Identity(), distinct.size());
        if (inserted) {
            distinct.push_back(std::move(c));
        } else if (c.exact) {
            distinct[it->second].exact = true;
        }
    }
    return distinct;
}

MatchResult Match(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab, const CommandWords& words,
                  const MatchSettings& settings)
{
    MatchResult result;
    if (!hypotheses.empty() && OnlyNoiseWords(hypotheses.front().text)) {
        result.reason = "noise";
        return result;
    }
    auto candidates = ParseAll(hypotheses, vocab, words, settings.onlyResume);
    if (candidates.empty()) {
        result.reason = settings.onlyResume ? "paused" : "no match";
        return result;
    }
    // A strict reading (end, cast on a follower) that can't reach its own stricter bar is never
    // accepted, so it must not stand in the way of a plain reading either ("wand of fire room"
    // heard as "end fury").
    const double baseThreshold = settings.acceptThreshold - (settings.pushToTalk ? settings.pushToTalkRelief : 0.0);
    if (std::ranges::any_of(candidates, [](const Candidate& c) { return !IsStrictCommand(c.command.kind); })) {
        std::erase_if(candidates, [&](const Candidate& c) {
            return IsStrictCommand(c.command.kind) && c.score < baseThreshold + settings.strictBonus;
        });
    }
    // "Dispel Waterwalking" is "dispel" + Waterwalking, and also the name of the power Requiem
    // gives while Waterwalking is on. When a command word and a name read the same words exactly,
    // the command word wins (an explicit verb wins clashes), whatever the kinds' clash order.
    auto verbBeatsName = [](const Candidate& verb, const Candidate& name) {
        return verb.exact && name.exact && verb.commandWord && !name.commandWord && std::abs(verb.score - name.score) < 1e-9;
    };
    for (std::size_t i = 1; i < candidates.size() && std::abs(candidates[i].score - candidates[0].score) < 1e-9; ++i) {
        if (verbBeatsName(candidates[i], candidates[0])) {
            std::rotate(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(i), candidates.begin() + static_cast<std::ptrdiff_t>(i) + 1);
            break;
        }
    }
    const auto& best = candidates.front();
    // Runner-up: the best different command, ignoring exact ties on the same spoken form
    // (a name clash, already settled by clash order). Two names reached through the same leading
    // words are no clash but a real ambiguity ("cast ebony" with Ebonyflesh and Ebony Blade).
    const Candidate* runnerUp = nullptr;
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        const auto& c = candidates[i];
        const bool clashTie = (std::abs(c.score - best.score) < 1e-9 && c.matchedForm == best.matchedForm &&
                               !(best.partialName && c.partialName)) ||
                              verbBeatsName(best, c);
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
