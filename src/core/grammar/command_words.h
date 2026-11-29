// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace tvk {

// Fixed words of the command grammar. Each can have several spoken forms, all renameable.
enum class Word : std::uint8_t {
    Left,
    Right,
    Both,
    Cast,
    Hold,
    Release,
    Equip,
    Unequip,
    Drink,
    Eat,
    Apply,
    Wear,
    End,
    Halt,
    ClearHands,
    BeginRecital,
    SealRecital,
    SaveOutfit,
    PreviousOutfit,
    Pause,
    Resume,
    On,
    As,
    Torch,
    Maintain,
    Count
};

inline constexpr std::size_t kWordCount = static_cast<std::size_t>(Word::Count);

[[nodiscard]] std::string_view WordKey(Word w) noexcept;  // JSON key, e.g. "clearHands"
[[nodiscard]] std::optional<Word> WordFromKey(std::string_view key) noexcept;

class CommandWords {
public:
    CommandWords();  // defaults

    [[nodiscard]] const std::vector<std::string>& Forms(Word w) const { return forms_[static_cast<std::size_t>(w)]; }
    // Forms plus how the recognizer often writes them ("do" for "dual"); for matching, not hints.
    [[nodiscard]] const std::vector<std::string>& MatchForms(Word w) const { return matchForms_[static_cast<std::size_t>(w)]; }
    // Replaces the spoken forms (each normalized; empties dropped). An empty list restores the default.
    void SetForms(Word w, const std::vector<std::string>& forms);
    void ResetToDefaults();

    [[nodiscard]] static const std::vector<std::string>& Defaults(Word w);

    // Every spoken form of every word, for recognizer biasing.
    [[nodiscard]] std::vector<std::string> AllForms() const;

    friend void to_json(nlohmann::json& j, const CommandWords& w);
    friend void from_json(const nlohmann::json& j, CommandWords& w);

private:
    void UpdateMatchForms(std::size_t i);

    std::array<std::vector<std::string>, kWordCount> forms_;
    std::array<std::vector<std::string>, kWordCount> matchForms_;
};

}  // namespace tvk
