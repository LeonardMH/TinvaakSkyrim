// SPDX-License-Identifier: MIT
#include "core/vocab/alias_rules.h"

#include <algorithm>

#include "core/text/normalize.h"

namespace tvk {

namespace {

// Everyday English words. Kept in step with COMMON in tools/learn_aliases.py.
constexpr std::string_view kCommon[] = {
    "a",      "about",   "above",    "after",   "again",   "against", "all",     "almost",  "alone",   "along",
    "already", "also",   "always",   "am",      "among",   "an",      "and",     "another", "any",     "anyone",
    "anything", "are",   "around",   "as",      "ask",     "at",      "away",    "back",    "bad",     "be",
    "because", "been",   "before",   "behind",  "being",   "below",   "best",    "better",  "between", "big",
    "black",  "blue",    "both",     "brown",   "but",     "by",      "call",    "came",    "can",     "cannot",
    "car",    "change",  "clear",    "close",   "cold",    "come",    "could",   "cut",     "day",     "dead",
    "did",    "do",      "does",     "done",    "door",    "down",    "dragon",  "draw",    "each",    "early",
    "east",   "easy",    "eat",      "end",     "enough",  "even",    "ever",    "every",   "eye",     "face",
    "fall",   "far",     "fast",     "feel",    "few",     "fight",   "find",    "fine",    "fire",    "first",
    "five",   "fly",     "follow",   "food",    "for",     "four",    "free",    "friend",  "from",    "full",
    "gave",   "get",     "give",     "go",      "gold",    "good",    "got",     "great",   "green",   "grey",
    "had",    "half",    "hand",     "hard",    "has",     "have",    "he",      "head",    "hear",    "heard",
    "help",   "her",     "here",     "high",    "him",     "his",     "hold",    "home",    "horse",   "hot",
    "house",  "how",     "i",        "if",      "in",      "into",    "is",      "it",      "its",     "just",
    "keep",   "kill",    "kind",     "king",    "know",    "land",    "last",    "late",    "left",    "less",
    "let",    "life",    "light",    "like",    "line",    "little",  "long",    "look",    "lot",     "love",
    "low",    "made",    "make",     "man",     "many",    "may",     "me",      "mean",    "men",     "might",
    "more",   "most",    "move",     "much",    "must",    "my",      "name",    "near",    "need",    "never",
    "new",    "next",    "nice",     "night",   "no",      "none",    "north",   "not",     "nothing", "now",
    "of",     "off",     "old",      "on",      "once",    "one",     "only",    "open",    "or",      "other",
    "our",    "out",     "over",     "own",     "part",    "past",    "people",  "place",   "play",    "point",
    "pull",   "push",    "put",      "quick",   "ran",     "rather",  "read",    "ready",   "real",    "red",
    "rest",   "result",  "right",    "road",    "room",    "run",     "said",    "same",    "saw",     "say",
    "see",    "seem",    "self",     "set",     "she",     "short",   "should",  "show",    "side",    "since",
    "six",    "small",   "so",       "some",    "something", "soon",  "south",   "stand",   "start",   "still",
    "stop",   "such",    "sure",     "take",    "talk",    "tell",    "ten",     "than",    "that",    "the",
    "their",  "them",    "then",     "there",   "these",   "they",    "thing",   "think",   "this",    "those",
    "though", "three",   "through",  "time",    "to",      "today",   "together", "told",   "too",     "took",
    "tour",   "town",    "tree",     "troubled", "true",   "try",     "turn",    "two",     "under",   "until",
    "up",     "upon",    "us",       "use",     "very",    "wait",    "walk",    "wall",    "want",    "war",
    "was",    "watch",   "water",    "way",     "we",      "well",    "went",    "were",    "west",    "what",
    "when",   "where",   "which",    "while",   "white",   "who",     "whole",   "why",     "will",    "wind",
    "with",   "without", "word",     "work",    "world",   "would",   "yeah",    "year",    "yes",     "yet",
    "you",    "young",   "your",     "yours",   "yourself", "zero",    "zone",
};

}  // namespace

bool IsCommonWord(std::string_view word) { return std::ranges::find(kCommon, word) != std::end(kCommon); }

std::string AliasText(std::string_view heard, const CommandWords& words)
{
    auto tokens = text::SplitWords(text::Normalize(heard));
    // A trailing hand word ("Yol Toor left" is no part of a name).
    for (Word w : { Word::Left, Word::Right, Word::Both }) {
        for (const auto& form : words.Forms(w)) {
            const auto f = text::SplitWords(form);
            if (!f.empty() && tokens.size() > f.size() && std::equal(f.rbegin(), f.rend(), tokens.rbegin())) {
                tokens.resize(tokens.size() - f.size());
                return text::JoinWords(tokens);
            }
        }
    }
    return text::JoinWords(tokens);
}

std::string AliasProblem(std::string_view heard, std::string_view key, const Vocabulary& vocab, const CommandWords& words)
{
    const auto alias = AliasText(heard, words);
    if (alias.empty()) return "nothing was heard";
    const auto tokens = text::SplitWords(alias);
    if (tokens.size() == 1 && (tokens[0].size() <= 3 || IsCommonWord(tokens[0]))) {
        return "\"" + alias + "\" is an everyday word; said alone it would trigger this";
    }
    for (const auto& form : words.AllForms()) {
        const auto f = text::SplitWords(form);
        if (!f.empty() && tokens.size() >= f.size() && std::equal(f.begin(), f.end(), tokens.begin())) {
            return "\"" + alias + "\" starts with the command word \"" + form + "\"";
        }
    }
    for (const auto& e : vocab.Entries()) {
        if (e.key != key && std::ranges::find(e.spoken, alias) != e.spoken.end()) {
            return "\"" + alias + "\" already means " + e.display;
        }
    }
    return {};
}

}  // namespace tvk
