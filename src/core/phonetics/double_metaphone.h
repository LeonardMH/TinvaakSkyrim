// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace tvk::phonetics {

struct MetaphoneCodes {
    std::string primary;
    std::string alternate;  // equal to primary when the word has no alternate encoding
};

// Encode one word. Case-insensitive; characters other than ASCII letters are skipped.
// Codes are uppercase, using the conventional alphabet (A for a leading vowel, 0 for "th", X for "sh", etc.).
// Each code is truncated to maxLength characters.
MetaphoneCodes DoubleMetaphone(std::string_view word, std::size_t maxLength = 8);

}  // namespace tvk::phonetics
