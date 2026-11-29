// SPDX-License-Identifier: MIT
#include "core/recital/recorder.h"

#include <algorithm>
#include <format>
#include <random>

#include "core/model/form_ref.h"

namespace tvk {

void RecitalRecorder::Begin(double now)
{
    active_ = true;
    started_ = now;
    steps_.clear();
}

void RecitalRecorder::Cancel()
{
    active_ = false;
    steps_.clear();
}

bool RecitalRecorder::Record(const RecitalStep& step, double now)
{
    if (!active_ || TimedOut(now)) {
        return false;
    }
    if (!steps_.empty()) {
        const auto& last = steps_.back();
        if (last.kind == step.kind && last.form == step.form && last.outfit == step.outfit) {
            return false;
        }
    }
    steps_.push_back(step);
    return true;
}

Recital RecitalRecorder::Seal(std::string id, std::string name)
{
    Recital r;
    r.id = std::move(id);
    r.name = std::move(name);
    r.steps = std::move(steps_);
    steps_.clear();
    active_ = false;
    return r;
}

std::string NextRecitalName(const std::vector<Recital>& existing)
{
    for (int n = 1;; ++n) {
        auto name = std::format("New recital {}", n);
        const bool used = std::ranges::any_of(existing, [&](const Recital& r) { return IEquals(r.name, name); });
        if (!used) {
            return name;
        }
    }
}

std::string NewId(const std::vector<std::string>& existingIds)
{
    static std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution<std::uint32_t> dist(0, 0xFFFFFF);
    for (;;) {
        auto id = std::format("{:06x}", dist(rng));
        if (std::ranges::find(existingIds, id) == existingIds.end()) {
            return id;
        }
    }
}

}  // namespace tvk
