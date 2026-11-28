// SPDX-License-Identifier: MIT
#include "core/log/recognition_log.h"

#include <chrono>
#include <format>

namespace tvk {

void RecognitionLog::Add(LogEntry entry)
{
    std::lock_guard lock(mutex_);
    entries_.push_front(std::move(entry));
    while (entries_.size() > kCapacity) {
        entries_.pop_back();
    }
}

void RecognitionLog::SetResult(std::int64_t unixMs, const std::string& result)
{
    std::lock_guard lock(mutex_);
    for (auto& e : entries_) {
        if (e.unixMs == unixMs) {
            e.result = result;
            return;
        }
    }
}

std::vector<LogEntry> RecognitionLog::Snapshot() const
{
    std::lock_guard lock(mutex_);
    return { entries_.begin(), entries_.end() };
}

void RecognitionLog::Clear()
{
    std::lock_guard lock(mutex_);
    entries_.clear();
}

std::string RecognitionLog::Format(const LogEntry& e)
{
    std::string heard;
    for (const auto& h : e.heard) {
        if (!heard.empty()) heard += " | ";
        heard += std::format("\"{}\" ({:.2f})", h.text, h.confidence);
    }
    const auto secs = std::chrono::sys_seconds{ std::chrono::seconds{ e.unixMs / 1000 } };
    std::string line = std::format("{:%Y-%m-%d %H:%M:%S} [{}] {} -> ", secs, e.source, heard);
    if (e.accepted) {
        line += std::format("{} (score {:.2f}, margin {:.2f})", e.command, e.score, e.margin);
    } else {
        line += std::format("rejected: {} (best \"{}\" {:.2f}", e.reason, e.command, e.score);
        if (!e.runnerUp.empty()) line += std::format(", next \"{}\"", e.runnerUp);
        line += ")";
    }
    line += std::format(", {:.0f} ms", e.latencyMs);
    if (!e.result.empty()) line += " => " + e.result;
    return line;
}

std::string RecognitionLog::Export() const
{
    std::string out;
    for (const auto& e : Snapshot()) {
        out += Format(e);
        out += '\n';
    }
    return out;
}

LogEntry MakeLogEntry(std::int64_t unixMs, const std::vector<Hypothesis>& heard, const MatchResult& m, double latencyMs,
                      std::string source)
{
    LogEntry e;
    e.unixMs = unixMs;
    e.heard = heard;
    e.accepted = m.accepted;
    e.score = m.score;
    e.margin = m.margin;
    e.reason = m.reason;
    e.latencyMs = latencyMs;
    e.source = std::move(source);
    if (!m.top.empty()) e.command = m.top[0].command.Describe();
    if (m.top.size() > 1) e.runnerUp = m.top[1].command.Describe();
    return e;
}

}  // namespace tvk
