// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/exec/game_adapter.h"
#include "core/model/recital.h"
#include "core/recital/ledger.h"

namespace tvk {

// Runs recital steps through the same code paths as single commands (implemented by the executor).
class IStepRunner {
public:
    virtual ~IStepRunner() = default;
    virtual ActionResult RunCast(const FormRef& spell, CastMode mode, float costMult) = 0;
    virtual ActionResult RunConsume(const FormRef& item) = 0;
    virtual ActionResult RunOutfit(const std::string& outfitId) = 0;
    [[nodiscard]] virtual bool OutfitExists(const std::string& outfitId) = 0;
};

// The recital state machine. Tick() is called about 30 times a second on the game thread
// (by a fake clock in tests).
class RecitalRunner {
public:
    enum class State { Idle, Running, WaitingRegen, Paused };

    struct Report {
        std::string recitalName;
        int ran = 0;
        std::vector<std::string> skipped;  // "Oakflesh: already active"
        std::vector<std::string> failed;
        std::string ended;                 // "done", "halted", "cancelled: <why>"
    };

    static constexpr double kRegenTimeoutSec = 20.0;

    RecitalRunner(IGameAdapter& game, IStepRunner& steps, UndoLedger& ledger) : game_(game), steps_(steps), ledger_(ledger) {}

    // Resolves, filters and checks the steps, then starts. costMult = voice x recital multiplier.
    ActionResult Start(const Recital& recital, float costMult);
    void Tick();
    void Halt();  // stop after the current step
    [[nodiscard]] State GetState() const noexcept { return state_; }
    [[nodiscard]] bool Running() const noexcept { return state_ != State::Idle; }
    [[nodiscard]] const Report& LastReport() const noexcept { return report_; }

    // Called when a run ends (for the recognition log and HUD).
    std::function<void(const Report&)> onFinished;

private:
    struct PlannedStep {
        RecitalStep step;
        std::optional<SpellInfo> spell;
        float duration = 0.0f;
    };

    void Finish(const std::string& how, bool restore);
    void RunNext();
    void CaptureEffects();

    IGameAdapter& game_;
    IStepRunner& steps_;
    UndoLedger& ledger_;

    State state_ = State::Idle;
    State resumeState_ = State::Running;
    Recital recital_;
    std::vector<PlannedStep> plan_;
    std::size_t next_ = 0;
    double nextAt_ = 0.0;
    double waitingSince_ = 0.0;
    bool halted_ = false;
    float costMult_ = 1.0f;
    HandsSnapshot hands_;
    Report report_;

    // Effects present before the step that is now running, to find the ones it created.
    bool capturePending_ = false;
    double captureAt_ = 0.0;
    std::size_t captureStep_ = 0;
    std::vector<EffectInstance> before_;
    std::vector<OutfitPiece> wornBefore_;
};

}  // namespace tvk
