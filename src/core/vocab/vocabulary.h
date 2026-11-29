// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/grammar/command.h"
#include "core/match/similarity.h"
#include "core/model/form_ref.h"

namespace tvk {

enum class EntryKind : std::uint8_t {
    Spell,
    Power,
    Shout,     // shout by name: equips it
    Dovahzul,  // the first N words of a shout: fires it
    Weapon,
    Shield,
    Ammo,
    Torch,
    Armor,
    Scroll,
    Potion,
    Poison,
    Food,
    Effect,    // a potion effect the player carries a potion for
    Outfit,
    Recital,
    Follower,
    Count
};

[[nodiscard]] std::string_view ToString(EntryKind kind) noexcept;
[[nodiscard]] std::optional<EntryKind> EntryKindFromString(std::string_view s) noexcept;

// What a name's trailing words say about its target, for names that come in pairs
// ("Ebonyflesh on Self" / "Ebonyflesh on Target").
enum class NameQualifier : std::uint8_t { None, Self, Target };

// A name's leading words, which work after a command word: "cast ebonyflesh" for
// "Ebonyflesh on Self", "drink waterskin" for "Waterskin Full".
struct PartialForm {
    match::Phrase phrase;
    std::string group;                            // the leading words, normalized
    NameQualifier qualifier = NameQualifier::None;  // from the words left off
};

struct VocabEntry {
    EntryKind kind = EntryKind::Spell;
    std::string key;      // stable identity: form key, "outfit:<id>", "recital:<id>", "effect:<id>", "follower:<form key>"
    std::string display;  // what the HUD and the menu show
    FormRef form;         // spells, shouts, items, follower base form
    std::uint32_t handle = 0;  // runtime handle (followers); never persisted
    int words = 0;             // Dovahzul: number of words this entry fires
    bool twoHanded = false;
    std::optional<bool> concentration;    // spells: a concentration spell ("hold" takes only these); unknown: either
    std::vector<std::string> extraForms;  // extra spoken forms supplied by the builder (Dovahzul, nicknames)
    // Spoken forms that give way: each is left out when any other entry already has it, and when
    // two entries have the same one. The English meanings of shout words ("force balance").
    std::vector<std::string> weakForms;

    // Filled in by Vocabulary::Finalize.
    std::vector<std::string> spoken;              // all normalized spoken forms
    std::vector<match::Phrase> phrases;           // prepared forms, parallel to spoken
    std::vector<PartialForm> partials;            // leading words of the display name
    std::vector<std::string> aliasForms;          // the spoken forms that came from aliases (not recognizer hints)
};

// A spoken form shared by entries of different kinds (resolved by clash order) or of the same kind.
struct Clash {
    std::string spoken;
    std::vector<std::size_t> entries;
};

// Spoken aliases and taught pronunciations, keyed by entry key. Global, not per character.
using AliasTable = std::map<std::string, std::vector<std::string>>;

class Vocabulary {
public:
    void Add(VocabEntry entry);

    // Builds spoken forms (display name, automatic short forms, aliases), drops excluded
    // entries, merges duplicates of the same kind and name, and prepares phrases.
    void Finalize(const AliasTable& aliases, const std::set<std::string>& excludedKeys);

    [[nodiscard]] const std::vector<VocabEntry>& Entries() const noexcept { return entries_; }
    [[nodiscard]] const std::vector<std::size_t>& ForSlot(SlotKind slot) const { return bySlot_[static_cast<std::size_t>(slot)]; }
    [[nodiscard]] const std::vector<Clash>& Clashes() const noexcept { return clashes_; }
    [[nodiscard]] const VocabEntry* Find(std::string_view key) const;

    // Every spoken form, for recognizer biasing.
    [[nodiscard]] std::vector<std::string> BiasPhrases() const;

    // Generation number; the plugin bumps it on each rebuild so stale results can be dropped.
    std::uint32_t generation = 0;

    // Short form rule, exposed for tests: the text after a colon, or without a bracketed pack prefix.
    [[nodiscard]] static std::vector<std::string> ShortForms(std::string_view display);
    // "on self" / "self" -> Self; "on target", "target", "on other(s)" -> Target.
    [[nodiscard]] static NameQualifier QualifierOf(std::string_view normalizedWords);
    // English spellings of Dovahzul words as people (and recognizers) write them: "viik" -> "veek",
    // "dah" -> "da", "haal" -> "hal". Empty when nothing changes.
    [[nodiscard]] static std::string DovahzulSoundAlike(std::string_view normalizedWords);
    // Words of power store their names for the game's dragon-script font, with a digit for each
    // compound vowel: "D4" is "Dah", "K1n" is "Kaan", "3z" is "Iiz". Returns the Latin spelling,
    // keeping the first letter's case. Text without digits is returned unchanged.
    [[nodiscard]] static std::string DecodeDragonScript(std::string_view name);

private:
    std::vector<VocabEntry> entries_;
    std::array<std::vector<std::size_t>, static_cast<std::size_t>(SlotKind::Count)> bySlot_{};
    std::vector<Clash> clashes_;
};

// Which entry kinds a slot accepts.
[[nodiscard]] bool SlotAccepts(SlotKind slot, EntryKind kind) noexcept;

}  // namespace tvk
