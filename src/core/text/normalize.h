// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace tvk::text {

// Normalize a transcript or a name for matching:
// - lowercase; common accented Latin letters folded to ASCII (UTF-8 input)
// - apostrophes removed ("dragon's" -> "dragons"), other punctuation becomes a space
// - digits spelled out ("2" -> "two", "10" -> "ten"); roman numerals II..IX after
//   the first word spelled out ("fireball ii" -> "fireball two")
// - whitespace collapsed, trimmed
[[nodiscard]] std::string Normalize(std::string_view input);

[[nodiscard]] std::vector<std::string> SplitWords(std::string_view normalized);
[[nodiscard]] std::string JoinWords(const std::vector<std::string>& words, std::string_view sep = " ");
[[nodiscard]] std::string JoinWords(const std::vector<std::string>& words, std::size_t first, std::size_t last,
                                    std::string_view sep = " ");

// 0..9999 in words ("twenty one", "one hundred five").
[[nodiscard]] std::string NumberToWords(unsigned value);

}  // namespace tvk::text
