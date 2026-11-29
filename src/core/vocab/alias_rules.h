// SPDX-License-Identifier: MIT
// Which heard phrases are safe to keep as another way to say a name (Teach, "Meant…" on the
// Log page). The same rules are in tools/learn_aliases.py.
#pragma once

#include <string>
#include <string_view>

#include "core/grammar/command_words.h"
#include "core/vocab/vocabulary.h"

namespace tvk {

// A short, everyday English word ("brown", "these"). One of these alone as a name would fire
// whenever someone says just that word.
[[nodiscard]] bool IsCommonWord(std::string_view word);

// Why `heard` (any text) shouldn't become an alias of the entry `key`, or empty if it may:
// it is empty, a single common or very short word, starts with a command word, or is already
// a way to say another name.
[[nodiscard]] std::string AliasProblem(std::string_view heard, std::string_view key, const Vocabulary& vocab,
                                       const CommandWords& words);

// The name part of what was heard for a name said on its own: normalized, without a trailing
// hand word ("left", "both", ...).
[[nodiscard]] std::string AliasText(std::string_view heard, const CommandWords& words);

}  // namespace tvk
