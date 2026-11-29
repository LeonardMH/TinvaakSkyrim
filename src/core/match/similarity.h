// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/phonetics/double_metaphone.h"

namespace tvk::match {

// A normalized phrase with its words and phonetic codes precomputed.
struct Phrase {
    std::string text;                                   // normalized, single spaces
    std::vector<std::string> words;
    std::vector<phonetics::MetaphoneCodes> codes;       // one per word
    std::string joined;                                 // words without spaces
    std::string joinedCode;                             // primary codes concatenated
};

[[nodiscard]] Phrase MakePhrase(std::string_view normalized);
[[nodiscard]] Phrase MakePhrase(const std::vector<std::string>& words, std::size_t first, std::size_t last);

[[nodiscard]] std::size_t Levenshtein(std::string_view a, std::string_view b);
// 1 - distance / longer length; 1 for two empty strings.
[[nodiscard]] double EditSimilarity(std::string_view a, std::string_view b);

// 0..1 similarity of two single words, mixing phonetic codes and spelling.
[[nodiscard]] double WordSimilarity(std::string_view a, const phonetics::MetaphoneCodes& ca, std::string_view b,
                                    const phonetics::MetaphoneCodes& cb);

// 0..1 similarity of what was heard against a candidate phrase. Handles split or merged
// words ("fire ball" vs "fireball") and small mishearings ("fus row da" vs "fus ro dah").
[[nodiscard]] double PhraseSimilarity(const Phrase& heard, const Phrase& candidate);

}  // namespace tvk::match
