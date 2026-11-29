// SPDX-License-Identifier: MIT
#include "core/vocab/vocabulary.h"

#include <algorithm>
#include <unordered_map>

#include "core/grammar/patterns.h"
#include "core/text/normalize.h"

namespace tvk {

std::string_view ToString(EntryKind kind) noexcept
{
    switch (kind) {
    case EntryKind::Spell: return "spell";
    case EntryKind::Power: return "power";
    case EntryKind::Shout: return "shout";
    case EntryKind::Dovahzul: return "dovahzul";
    case EntryKind::Weapon: return "weapon";
    case EntryKind::Shield: return "shield";
    case EntryKind::Ammo: return "ammo";
    case EntryKind::Torch: return "torch";
    case EntryKind::Armor: return "armor";
    case EntryKind::Scroll: return "scroll";
    case EntryKind::Potion: return "potion";
    case EntryKind::Poison: return "poison";
    case EntryKind::Food: return "food";
    case EntryKind::Effect: return "effect";
    case EntryKind::Outfit: return "outfit";
    case EntryKind::Recital: return "recital";
    case EntryKind::Follower: return "follower";
    case EntryKind::Count: break;
    }
    return "unknown";
}

std::optional<EntryKind> EntryKindFromString(std::string_view s) noexcept
{
    for (std::size_t i = 0; i < static_cast<std::size_t>(EntryKind::Count); ++i) {
        if (ToString(static_cast<EntryKind>(i)) == s) {
            return static_cast<EntryKind>(i);
        }
    }
    return std::nullopt;
}

bool SlotAccepts(SlotKind slot, EntryKind kind) noexcept
{
    switch (slot) {
    case SlotKind::Spell: return kind == EntryKind::Spell;
    case SlotKind::Power: return kind == EntryKind::Power;
    case SlotKind::ShoutName: return kind == EntryKind::Shout;
    case SlotKind::Dovahzul: return kind == EntryKind::Dovahzul;
    case SlotKind::HandItem: return kind == EntryKind::Weapon || kind == EntryKind::Shield || kind == EntryKind::Ammo;
    case SlotKind::AnyItem:
        return kind == EntryKind::Weapon || kind == EntryKind::Shield || kind == EntryKind::Ammo ||
               kind == EntryKind::Torch || kind == EntryKind::Armor;
    case SlotKind::Scroll: return kind == EntryKind::Scroll;
    // Drink and eat both take potions and food: mods and vanilla flag drinks (ale, mead, a
    // survival mod's waterskin) as food.
    case SlotKind::Potion: return kind == EntryKind::Potion || kind == EntryKind::Food;
    case SlotKind::Effect: return kind == EntryKind::Effect;
    case SlotKind::Food: return kind == EntryKind::Food || kind == EntryKind::Potion;
    case SlotKind::Poison: return kind == EntryKind::Poison;
    case SlotKind::Outfit: return kind == EntryKind::Outfit;
    case SlotKind::Recital: return kind == EntryKind::Recital;
    case SlotKind::Follower: return kind == EntryKind::Follower;
    case SlotKind::ActiveSource: return kind == EntryKind::Spell || kind == EntryKind::Power;
    case SlotKind::Count: break;
    }
    return false;
}

void Vocabulary::Add(VocabEntry entry) { entries_.push_back(std::move(entry)); }

std::vector<std::string> Vocabulary::ShortForms(std::string_view display)
{
    std::vector<std::string> out;
    // "Pack: Spell Name" -> "spell name"
    if (auto colon = display.rfind(':'); colon != std::string_view::npos && colon + 1 < display.size()) {
        auto rest = text::Normalize(display.substr(colon + 1));
        if (!rest.empty()) {
            out.push_back(rest);
        }
    }
    // "[Pack] Spell Name" or "(Pack) Spell Name" -> "spell name"
    if (!display.empty() && (display.front() == '[' || display.front() == '(')) {
        const char close = display.front() == '[' ? ']' : ')';
        if (auto end = display.find(close); end != std::string_view::npos && end + 1 < display.size()) {
            auto rest = text::Normalize(display.substr(end + 1));
            if (!rest.empty()) {
                out.push_back(rest);
            }
        }
    }
    // "Waterskin (Full)" or "Spell Name [Pack]" -> "waterskin", "spell name"
    if (!display.empty() && (display.back() == ')' || display.back() == ']')) {
        const char open = display.back() == ')' ? '(' : '[';
        if (auto start = display.rfind(open); start != std::string_view::npos && start > 0) {
            auto rest = text::Normalize(display.substr(0, start));
            if (!rest.empty() && std::ranges::find(out, rest) == out.end()) {
                out.push_back(rest);
            }
        }
    }
    return out;
}

NameQualifier Vocabulary::QualifierOf(std::string_view w)
{
    if (w == "on self" || w == "self" || w == "on yourself") return NameQualifier::Self;
    if (w == "on target" || w == "target" || w == "on other" || w == "other" || w == "on others" || w == "others") {
        return NameQualifier::Target;
    }
    return NameQualifier::None;
}

namespace {

// The command words that can come before an entry's name (none, for a bare name), from the
// grammar. Two entries with the same spoken form only clash if they share one: a spell said bare
// and a potion effect said after "drink" never compete.
std::set<std::vector<Word>> Leads(EntryKind kind)
{
    std::set<std::vector<Word>> leads;
    for (const auto& p : Patterns()) {
        std::vector<Word> lead;
        for (const auto& el : p.elements) {
            if (el.type == Element::Type::Word) {
                lead.push_back(el.word);
                continue;
            }
            if (el.type == Element::Type::Slot && SlotAccepts(el.slot, kind)) leads.insert(lead);
            break;
        }
    }
    return leads;
}

bool CanCompete(EntryKind a, EntryKind b)
{
    static const auto table = [] {
        std::array<std::set<std::vector<Word>>, static_cast<std::size_t>(EntryKind::Count)> t;
        for (std::size_t k = 0; k < t.size(); ++k) t[k] = Leads(static_cast<EntryKind>(k));
        return t;
    }();
    const auto& la = table[static_cast<std::size_t>(a)];
    const auto& lb = table[static_cast<std::size_t>(b)];
    return std::ranges::any_of(la, [&](const auto& lead) { return lb.contains(lead); });
}

}  // namespace

std::string Vocabulary::DovahzulSoundAlike(std::string_view normalizedWords)
{
    std::string out;
    for (const auto& w : text::SplitWords(normalizedWords)) {
        std::string v;
        for (std::size_t i = 0; i < w.size(); ++i) {
            const char c = w[i];
            const char next = i + 1 < w.size() ? w[i + 1] : ' ';
            if (c == 'i' && next == 'i') { v += "ee"; ++i; continue; }
            if (c == 'a' && next == 'a') { v += 'a'; ++i; continue; }
            if (c == 'u' && next == 'u') { v += "oo"; ++i; continue; }
            if (c == 'h' && i + 1 == w.size() && i > 0 && std::string_view("aeiou").find(w[i - 1]) != std::string_view::npos) continue;
            v += c;
        }
        if (!out.empty()) out += ' ';
        out += v;
    }
    return out == normalizedWords ? std::string{} : out;
}

std::string Vocabulary::DecodeDragonScript(std::string_view name)
{
    // Digit to compound vowel, read from the vanilla and DLC word of power names and their
    // translations (1: K1n = Kaan, 2: F2m = Feim, 3: V3k = Viik, 4: D4 = Dah, 6: D6 = Dur,
    // 7: N7 = Nir, 8: T8r = Toor, 9: M9 = Mey). 5 is the alphabet's remaining compound, uu;
    // no vanilla word uses it.
    static constexpr std::string_view kVowels[10] = { "", "aa", "ei", "ii", "ah", "uu", "ur", "ir", "oo", "ey" };
    std::string out;
    out.reserve(name.size() + 4);
    bool wordStart = true;
    for (const char c : name) {
        if (c >= '1' && c <= '9') {
            std::string v(kVowels[c - '0']);
            if (wordStart) v[0] = static_cast<char>(v[0] - 'a' + 'A');
            out += v;
            wordStart = false;
            continue;
        }
        out += c;
        wordStart = c == ' ' || c == '-';
    }
    return out;
}

void Vocabulary::Finalize(const AliasTable& aliases, const std::set<std::string>& excludedKeys)
{
    // Drop exclusions and merge duplicates (same kind and same normalized display name).
    std::vector<VocabEntry> kept;
    kept.reserve(entries_.size());
    std::unordered_map<std::string, std::size_t> seen;
    for (auto& e : entries_) {
        if (excludedKeys.contains(e.key)) {
            continue;
        }
        const auto name = text::Normalize(e.display);
        if (name.empty() && e.extraForms.empty()) {
            continue;
        }
        const auto dedupeKey = std::string(ToString(e.kind)) + "|" + (e.kind == EntryKind::Dovahzul ? e.key : name);
        if (auto it = seen.find(dedupeKey); it != seen.end()) {
            auto& prior = kept[it->second];
            for (auto& f : e.extraForms) {
                prior.extraForms.push_back(std::move(f));
            }
            for (auto& f : e.weakForms) {
                prior.weakForms.push_back(std::move(f));
            }
            continue;
        }
        seen.emplace(dedupeKey, kept.size());
        kept.push_back(std::move(e));
    }
    entries_ = std::move(kept);

    // Full names and extra forms first, so a short form never shadows another entry's full name.
    std::map<std::string, std::vector<std::size_t>> fullForms;  // spoken -> entries
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto& e = entries_[i];
        e.spoken.clear();
        auto add = [&](std::string s) {
            if (!s.empty() && std::ranges::find(e.spoken, s) == e.spoken.end()) {
                e.spoken.push_back(std::move(s));
            }
        };
        if (e.kind != EntryKind::Dovahzul) {
            add(text::Normalize(e.display));
        }
        for (const auto& f : e.extraForms) {
            add(text::Normalize(f));
            if (e.kind == EntryKind::Dovahzul) {
                add(DovahzulSoundAlike(text::Normalize(f)));
            }
        }
        e.aliasForms.clear();
        if (auto it = aliases.find(e.key); it != aliases.end()) {
            for (const auto& a : it->second) {
                auto form = text::Normalize(a);
                if (!form.empty() && std::ranges::find(e.spoken, form) == e.spoken.end()) e.aliasForms.push_back(form);
                add(std::move(form));
            }
        }
        for (const auto& s : e.spoken) {
            fullForms[s].push_back(i);
        }
    }

    // Automatic short forms, only when unique among all spoken forms. A copy's custom name gets
    // them too ("Mask of the Flame Monk (2.5)" is also "mask of the flame monk").
    std::map<std::string, std::vector<std::size_t>> shortCandidates;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        std::vector<std::string> names{ entries_[i].display };
        if (entries_[i].kind != EntryKind::Dovahzul) {
            names.insert(names.end(), entries_[i].extraForms.begin(), entries_[i].extraForms.end());
        }
        for (const auto& name : names) {
            for (auto& s : ShortForms(name)) {
                auto& owners = shortCandidates[s];
                if (std::ranges::find(owners, i) == owners.end()) owners.push_back(i);
            }
        }
    }
    for (auto& [form, owners] : shortCandidates) {
        if (owners.size() == 1 && !fullForms.contains(form)) {
            entries_[owners.front()].spoken.push_back(form);
            fullForms[form].push_back(owners.front());
        }
    }

    // Weak forms last, and only where nothing else says the same words.
    std::map<std::string, std::vector<std::size_t>> weakOwners;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        for (const auto& f : entries_[i].weakForms) {
            auto form = text::Normalize(f);
            if (form.empty()) continue;
            auto& owners = weakOwners[form];
            if (std::ranges::find(owners, i) == owners.end()) owners.push_back(i);
        }
    }
    for (auto& [form, owners] : weakOwners) {
        if (owners.size() != 1 || fullForms.contains(form)) continue;
        auto& e = entries_[owners.front()];
        if (std::ranges::find(e.spoken, form) != e.spoken.end()) continue;
        e.spoken.push_back(form);
        fullForms[form].push_back(owners.front());
    }

    // Clashes: the same spoken form on more than one entry that one phrase could reach.
    clashes_.clear();
    for (auto& [form, owners] : fullForms) {
        bool compete = false;
        for (std::size_t i = 0; i < owners.size() && !compete; ++i) {
            for (std::size_t j = i + 1; j < owners.size() && !compete; ++j) {
                compete = CanCompete(entries_[owners[i]].kind, entries_[owners[j]].kind);
            }
        }
        if (compete) {
            clashes_.push_back({ form, owners });
        }
    }

    // Prepared phrases and slot indexes.
    for (auto& list : bySlot_) {
        list.clear();
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        auto& e = entries_[i];
        e.phrases.clear();
        for (const auto& s : e.spoken) {
            e.phrases.push_back(match::MakePhrase(s));
        }
        // Leading words of the display name ("ebonyflesh", "ebonyflesh on" for "Ebonyflesh on
        // Self"), each ending on a word that carries meaning.
        e.partials.clear();
        if (e.kind != EntryKind::Dovahzul && !e.spoken.empty()) {
            const auto words = text::SplitWords(e.spoken.front());
            for (std::size_t k = 1; k < words.size(); ++k) {
                const auto& last = words[k - 1];
                if (last == "of" || last == "the" || last == "a" || last == "an" || last == "and") continue;
                PartialForm p;
                p.phrase = match::MakePhrase(words, 0, k);
                if (p.phrase.joined.size() < 3) continue;
                p.group = p.phrase.text;
                p.qualifier = QualifierOf(text::JoinWords(words, k, words.size()));
                e.partials.push_back(std::move(p));
            }
        }
        for (std::size_t s = 0; s < bySlot_.size(); ++s) {
            if (SlotAccepts(static_cast<SlotKind>(s), e.kind)) {
                bySlot_[s].push_back(i);
            }
        }
    }
}

const VocabEntry* Vocabulary::Find(std::string_view key) const
{
    for (const auto& e : entries_) {
        if (e.key == key) {
            return &e;
        }
    }
    return nullptr;
}

std::vector<std::string> Vocabulary::BiasPhrases() const
{
    // Taught and learned aliases are how the recognizer misheard a name ("gaul tour" for Yol
    // Toor). They help matching, but as hints they steer the recognizer toward those mishearings
    // and pull other phrases off course, so they stay out.
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& e : entries_) {
        for (const auto& s : e.spoken) {
            if (std::ranges::find(e.aliasForms, s) != e.aliasForms.end()) continue;
            if (seen.insert(s).second) {
                out.push_back(s);
            }
        }
    }
    return out;
}

}  // namespace tvk
