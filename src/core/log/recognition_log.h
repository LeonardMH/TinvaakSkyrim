// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "core/match/matcher.h"

namespace tvk {

struct LogEntry {
    std::int64_t unixMs = 0;
    std::vector<Hypothesis> heard;
    bool accepted = false;
    std::string command;       // accepted command, or the best candidate of a near miss
    std::string runnerUp;      // second candidate
    std::string reason;        // reject reason
    double score = 0.0;
    double margin = 0.0;
    double latencyMs = 0.0;    // end of speech to result
    std::string result;        // what happened in game
    std::string source;        // "mic", "ptt", "test"
};

// The last 200 utterances, newest first. Thread safe.
class RecognitionLog {
public:
    static constexpr std::size_t kCapacity = 200;

    void Add(LogEntry entry);
    void SetResult(std::int64_t unixMs, const std::string& result);  // fill in what happened later
    [[nodiscard]] std::vector<LogEntry> Snapshot() const;
    void Clear();

    [[nodiscard]] static std::string Format(const LogEntry& e);   // one line
    [[nodiscard]] std::string Export() const;                     // all entries, one per line

private:
    mutable std::mutex mutex_;
    std::deque<LogEntry> entries_;
};

[[nodiscard]] LogEntry MakeLogEntry(std::int64_t unixMs, const std::vector<Hypothesis>& heard, const MatchResult& m,
                                    double latencyMs, std::string source);

}  // namespace tvk
