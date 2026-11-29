// SPDX-License-Identifier: MIT
#include "core/text/normalize.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace tvk::text {

namespace {

constexpr std::array<std::string_view, 20> kOnes = {
    "zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
    "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"
};
constexpr std::array<std::string_view, 10> kTens = {
    "", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"
};

// Fold a Latin-1 supplement code point (U+00C0..U+00FF) to ASCII. Returns empty if not a letter.
std::string_view FoldLatin1(std::uint32_t cp)
{
    switch (cp) {
    case 0xC0: case 0xC1: case 0xC2: case 0xC3: case 0xC4: case 0xC5:
    case 0xE0: case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE5:
        return "a";
    case 0xC6: case 0xE6:
        return "ae";
    case 0xC7: case 0xE7:
        return "c";
    case 0xC8: case 0xC9: case 0xCA: case 0xCB:
    case 0xE8: case 0xE9: case 0xEA: case 0xEB:
        return "e";
    case 0xCC: case 0xCD: case 0xCE: case 0xCF:
    case 0xEC: case 0xED: case 0xEE: case 0xEF:
        return "i";
    case 0xD0: case 0xF0:
        return "d";
    case 0xD1: case 0xF1:
        return "n";
    case 0xD2: case 0xD3: case 0xD4: case 0xD5: case 0xD6: case 0xD8:
    case 0xF2: case 0xF3: case 0xF4: case 0xF5: case 0xF6: case 0xF8:
        return "o";
    case 0xD9: case 0xDA: case 0xDB: case 0xDC:
    case 0xF9: case 0xFA: case 0xFB: case 0xFC:
        return "u";
    case 0xDD: case 0xFD: case 0xFF:
        return "y";
    case 0xDE: case 0xFE:
        return "th";
    case 0xDF:
        return "ss";
    default:
        return {};
    }
}

// Decode one UTF-8 sequence starting at i; returns code point and advances i. Invalid bytes yield 0xFFFD.
std::uint32_t DecodeUtf8(std::string_view s, std::size_t& i)
{
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        ++i;
        return b0;
    }
    int len = 0;
    std::uint32_t cp = 0;
    if ((b0 & 0xE0) == 0xC0) {
        len = 2;
        cp = b0 & 0x1F;
    } else if ((b0 & 0xF0) == 0xE0) {
        len = 3;
        cp = b0 & 0x0F;
    } else if ((b0 & 0xF8) == 0xF0) {
        len = 4;
        cp = b0 & 0x07;
    } else {
        ++i;
        return 0xFFFD;
    }
    if (i + static_cast<std::size_t>(len) > s.size()) {
        i = s.size();
        return 0xFFFD;
    }
    for (int k = 1; k < len; ++k) {
        const auto b = static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]);
        if ((b & 0xC0) != 0x80) {
            i += static_cast<std::size_t>(k);
            return 0xFFFD;
        }
        cp = (cp << 6) | (b & 0x3F);
    }
    i += static_cast<std::size_t>(len);
    return cp;
}

bool IsApostrophe(std::uint32_t cp) { return cp == '\'' || cp == 0x2019 || cp == 0x2018 || cp == 0x60 || cp == 0xB4; }

std::string_view RomanToWord(std::string_view w)
{
    if (w == "ii") return "two";
    if (w == "iii") return "three";
    if (w == "iv") return "four";
    if (w == "vi") return "six";
    if (w == "vii") return "seven";
    if (w == "viii") return "eight";
    if (w == "ix") return "nine";
    return {};
}

}  // namespace

std::string NumberToWords(unsigned value)
{
    if (value < 20) {
        return std::string(kOnes[value]);
    }
    if (value < 100) {
        std::string out(kTens[value / 10]);
        if (value % 10 != 0) {
            out += ' ';
            out += kOnes[value % 10];
        }
        return out;
    }
    if (value < 1000) {
        std::string out = std::string(kOnes[value / 100]) + " hundred";
        if (value % 100 != 0) {
            out += ' ';
            out += NumberToWords(value % 100);
        }
        return out;
    }
    if (value < 10000) {
        std::string out = NumberToWords(value / 1000) + " thousand";
        if (value % 1000 != 0) {
            out += ' ';
            out += NumberToWords(value % 1000);
        }
        return out;
    }
    return std::to_string(value);
}

std::string Normalize(std::string_view input)
{
    // Pass 1: fold characters into lowercase ASCII words separated by single spaces.
    std::string folded;
    folded.reserve(input.size());
    auto pushSpace = [&] {
        if (!folded.empty() && folded.back() != ' ') {
            folded.push_back(' ');
        }
    };
    std::size_t i = 0;
    char prevClass = ' ';  // 'a' letter, 'd' digit, ' ' other
    while (i < input.size()) {
        const auto cp = DecodeUtf8(input, i);
        if (cp >= 'A' && cp <= 'Z') {
            if (prevClass == 'd') pushSpace();
            folded.push_back(static_cast<char>(cp - 'A' + 'a'));
            prevClass = 'a';
        } else if (cp >= 'a' && cp <= 'z') {
            if (prevClass == 'd') pushSpace();
            folded.push_back(static_cast<char>(cp));
            prevClass = 'a';
        } else if (cp >= '0' && cp <= '9') {
            if (prevClass == 'a') pushSpace();
            folded.push_back(static_cast<char>(cp));
            prevClass = 'd';
        } else if (IsApostrophe(cp)) {
            // dropped: keeps "dragon's" as one word
        } else if (auto f = FoldLatin1(cp); !f.empty()) {
            if (prevClass == 'd') pushSpace();
            folded += f;
            prevClass = 'a';
        } else {
            pushSpace();
            prevClass = ' ';
        }
    }
    while (!folded.empty() && folded.back() == ' ') {
        folded.pop_back();
    }

    // Pass 2: spell out numbers and roman numerals word by word.
    const auto words = SplitWords(folded);
    std::vector<std::string> out;
    out.reserve(words.size());
    for (std::size_t w = 0; w < words.size(); ++w) {
        const auto& word = words[w];
        if (!word.empty() && word[0] >= '0' && word[0] <= '9') {
            if (word.size() <= 4) {
                out.push_back(NumberToWords(static_cast<unsigned>(std::stoul(word))));
            } else {
                for (char c : word) {
                    out.emplace_back(kOnes[static_cast<std::size_t>(c - '0')]);
                }
            }
        } else if (w > 0 && !RomanToWord(word).empty()) {
            out.emplace_back(RomanToWord(word));
        } else {
            out.push_back(word);
        }
    }
    return JoinWords(out);
}

std::vector<std::string> SplitWords(std::string_view normalized)
{
    std::vector<std::string> words;
    std::size_t start = 0;
    while (start < normalized.size()) {
        while (start < normalized.size() && normalized[start] == ' ') {
            ++start;
        }
        auto end = normalized.find(' ', start);
        if (end == std::string_view::npos) {
            end = normalized.size();
        }
        if (end > start) {
            words.emplace_back(normalized.substr(start, end - start));
        }
        start = end + 1;
    }
    return words;
}

std::string JoinWords(const std::vector<std::string>& words, std::string_view sep)
{
    return JoinWords(words, 0, words.size(), sep);
}

std::string JoinWords(const std::vector<std::string>& words, std::size_t first, std::size_t last, std::string_view sep)
{
    std::string out;
    for (std::size_t i = first; i < last && i < words.size(); ++i) {
        if (i > first) {
            out += sep;
        }
        out += words[i];
    }
    return out;
}

}  // namespace tvk::text
