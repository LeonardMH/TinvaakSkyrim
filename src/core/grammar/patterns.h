// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <vector>

#include "core/grammar/command.h"
#include "core/grammar/command_words.h"

namespace tvk {

// One element of a command pattern.
struct Element {
    enum class Type : std::uint8_t { Word, Slot, Hand, FreeText };

    Type type = Type::Word;
    Word word = Word::Count;          // Type::Word
    SlotKind slot = SlotKind::Count;  // Type::Slot
    bool optional = false;
};

// A command pattern: what to say, and what it does. The table is data shared by every command kind.
struct Pattern {
    CommandKind kind;
    std::vector<Element> elements;
    // Clash order when two patterns match the same words equally well: lower wins.
    // Recital, outfit, spell or shout, power, item.
    int priority;
};

[[nodiscard]] const std::vector<Pattern>& Patterns();

}  // namespace tvk
