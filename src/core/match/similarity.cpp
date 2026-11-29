// SPDX-License-Identifier: MIT
#include "core/match/similarity.h"

#include <algorithm>
#include <cstdlib>

#include "core/text/normalize.h"

namespace tvk::match {

namespace {

// Short function words cost less to drop or insert ("scroll of fireball" vs "scroll fireball").
bool IsFiller(std::string_view w)
{
    return w == "of" || w == "the" || w == "a" || w == "an" || w == "to" || w == "and";
}

double CodeSimilarity(const phonetics::MetaphoneCodes& a, const phonetics::MetaphoneCodes& b)
{
    if (a.primary.empty() || b.primary.empty()) {
        return 0.0;
    }
    // Alternate codes are the less likely readings ("w" as "f", "th" as "t"). Two words that
    // agree only through both alternates rarely sound alike: "waterwalking" and "featherwalking"
    // are both FTRLKNK that way. A match through one alternate counts a little less, through
    // two a lot less.
    double best = 0.0;
    const std::string* xs[] = { &a.primary, &a.alternate };
    const std::string* ys[] = { &b.primary, &b.alternate };
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            if (xs[i]->empty() || ys[j]->empty()) {
                continue;
            }
            const double weight = i + j == 0 ? 1.0 : (i + j == 1 ? 0.95 : 0.8);
            best = std::max(best, weight * (*xs[i] == *ys[j] ? 1.0 : EditSimilarity(*xs[i], *ys[j])));
        }
    }
    return best;
}

}  // namespace

Phrase MakePhrase(std::string_view normalized)
{
    const auto words = text::SplitWords(normalized);
    return MakePhrase(words, 0, words.size());
}

Phrase MakePhrase(const std::vector<std::string>& words, std::size_t first, std::size_t last)
{
    Phrase p;
    last = std::min(last, words.size());
    for (std::size_t i = first; i < last; ++i) {
        p.words.push_back(words[i]);
        p.codes.push_back(phonetics::DoubleMetaphone(words[i]));
        if (!p.text.empty()) {
            p.text += ' ';
        }
        p.text += words[i];
        p.joined += words[i];
        p.joinedCode += p.codes.back().primary;
    }
    return p;
}

std::size_t Levenshtein(std::string_view a, std::string_view b)
{
    if (a.size() < b.size()) {
        std::swap(a, b);
    }
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i) {
        std::size_t diag = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            const std::size_t up = row[j];
            const std::size_t cost = a[i - 1] == b[j - 1] ? 0 : 1;
            row[j] = std::min({ row[j] + 1, row[j - 1] + 1, diag + cost });
            diag = up;
        }
    }
    return row[b.size()];
}

double EditSimilarity(std::string_view a, std::string_view b)
{
    const auto longest = std::max(a.size(), b.size());
    if (longest == 0) {
        return 1.0;
    }
    return 1.0 - static_cast<double>(Levenshtein(a, b)) / static_cast<double>(longest);
}

double WordSimilarity(std::string_view a, const phonetics::MetaphoneCodes& ca, std::string_view b,
                      const phonetics::MetaphoneCodes& cb)
{
    if (a == b) {
        return 1.0;
    }
    const double spelling = EditSimilarity(a, b);
    const double sound = CodeSimilarity(ca, cb);
    double score = 0.55 * sound + 0.45 * spelling;
    if (sound >= 1.0) {
        // Same sound: spelling differences are usually transcription noise ("dah" / "da").
        score = std::max(score, 0.85 + 0.15 * spelling);
    }
    return score;
}

double PhraseSimilarity(const Phrase& heard, const Phrase& candidate)
{
    if (heard.words.empty() || candidate.words.empty()) {
        return 0.0;
    }
    if (heard.text == candidate.text) {
        return 1.0;
    }

    // Word alignment: substitution costs 1 - similarity; insertions and deletions cost 1
    // (0.4 for filler words).
    const auto n = heard.words.size();
    const auto m = candidate.words.size();
    std::vector<double> prev(m + 1), cur(m + 1);
    auto gap = [](std::string_view w) { return IsFiller(w) ? 0.4 : 1.0; };
    prev[0] = 0.0;
    for (std::size_t j = 1; j <= m; ++j) {
        prev[j] = prev[j - 1] + gap(candidate.words[j - 1]);
    }
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = prev[0] + gap(heard.words[i - 1]);
        for (std::size_t j = 1; j <= m; ++j) {
            const double sub = 1.0 - WordSimilarity(heard.words[i - 1], heard.codes[i - 1], candidate.words[j - 1],
                                                    candidate.codes[j - 1]);
            cur[j] = std::min({ prev[j - 1] + sub, prev[j] + gap(heard.words[i - 1]),
                                cur[j - 1] + gap(candidate.words[j - 1]) });
        }
        std::swap(prev, cur);
    }
    const double aligned = 1.0 - prev[m] / static_cast<double>(std::max(n, m));

    // Whole-phrase comparison catches split and merged words.
    const double joinedSpelling = EditSimilarity(heard.joined, candidate.joined);
    const double joinedSound =
        heard.joinedCode.empty() || candidate.joinedCode.empty() ? 0.0
                                                                  : EditSimilarity(heard.joinedCode, candidate.joinedCode);
    double joined = 0.5 * joinedSpelling + 0.5 * joinedSound;
    if (n != m) {
        joined *= 0.97;
    }
    return std::clamp(std::max(aligned, joined), 0.0, 1.0);
}

}  // namespace tvk::match
