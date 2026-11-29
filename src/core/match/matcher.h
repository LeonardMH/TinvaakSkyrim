// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/grammar/command.h"
#include "core/grammar/command_words.h"
#include "core/vocab/vocabulary.h"

namespace tvk {

struct Hypothesis {
    std::string text;
    float confidence = 1.0f;  // 0..1 from the recognizer; 1 for injected text
};

struct MatchSettings {
    double acceptThreshold = 0.74;   // open mic
    double margin = 0.06;            // best must beat a different command by this much
    double strictBonus = 0.08;       // added to the threshold for end and follower commands
    double pushToTalkRelief = 0.08;  // subtracted from the threshold while push-to-talk is held
    bool pushToTalk = false;
    bool onlyResume = false;         // listening paused: only the resume phrase counts
};

struct Command {
    CommandKind kind = CommandKind::Count;
    std::optional<VocabEntry> target;    // the main slot value
    std::optional<VocabEntry> follower;  // cast on follower
    std::optional<Hand> hand;
    std::string freeText;                // "seal recital as <name>", "save outfit as <name>"

    [[nodiscard]] std::string Describe() const;
    [[nodiscard]] std::string Identity() const;  // equal for commands that do the same thing
};

struct Candidate {
    Command command;
    double score = 0.0;
    bool exact = false;  // the words heard are exactly a spoken form
    int priority = 0;
    std::size_t hypothesis = 0;
    std::string matchedForm;  // spoken form of the main slot value, or the command words
    bool partialName = false; // the main slot value matched only its name's leading words
    bool commandWord = false; // the parse starts with a command word ("dispel" + a name)
};

struct MatchResult {
    bool accepted = false;
    std::optional<Command> command;
    double score = 0.0;
    double margin = 0.0;
    double threshold = 0.0;
    std::string reason;            // why it was rejected
    std::vector<Candidate> top;    // best two distinct commands
};

[[nodiscard]] MatchResult Match(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab,
                                const CommandWords& words, const MatchSettings& settings);

// All parses of one utterance, best first (exposed for tests and the recognition harness).
[[nodiscard]] std::vector<Candidate> ParseAll(const std::vector<Hypothesis>& hypotheses, const Vocabulary& vocab,
                                              const CommandWords& words, bool onlyResume = false);

}  // namespace tvk
