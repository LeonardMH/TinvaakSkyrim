// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <vector>

#include "core/model/recital.h"

namespace tvk {

// Captures the player's casts, consumed items and outfit changes between
// "begin recital" and "seal recital". Repeats in a row collapse into one step.
class RecitalRecorder {
public:
    static constexpr double kTimeoutSec = 180.0;

    void Begin(double now);
    void Cancel();
    [[nodiscard]] bool Active() const noexcept { return active_; }
    [[nodiscard]] std::size_t Count() const noexcept { return steps_.size(); }
    [[nodiscard]] const std::vector<RecitalStep>& Steps() const noexcept { return steps_; }

    // Returns true when the step was added (false: not recording, or a repeat).
    bool Record(const RecitalStep& step, double now);
    [[nodiscard]] bool TimedOut(double now) const noexcept { return active_ && now - started_ > kTimeoutSec; }

    // Ends recording and returns the recital. The caller supplies id and name.
    [[nodiscard]] Recital Seal(std::string id, std::string name);

private:
    bool active_ = false;
    double started_ = 0.0;
    std::vector<RecitalStep> steps_;
};

// "New recital N" with the first N not already used.
[[nodiscard]] std::string NextRecitalName(const std::vector<Recital>& existing);
// Six lowercase hex digits not used by any existing id.
[[nodiscard]] std::string NewId(const std::vector<std::string>& existingIds);

}  // namespace tvk
