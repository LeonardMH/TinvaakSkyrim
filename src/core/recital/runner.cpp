// SPDX-License-Identifier: MIT
#include "core/recital/runner.h"

#include <algorithm>
#include <format>

namespace tvk {

namespace {

constexpr double kCaptureDelaySec = 0.15;  // let the game apply a step's effects before looking

std::string StepName(const RecitalStep& s, const std::optional<SpellInfo>& spell)
{
    if (!s.name.empty()) return s.name;
    if (spell) return spell->name;
    if (s.kind == StepKind::Outfit) return s.outfit;
    return s.form.Key();
}

}  // namespace

ActionResult RecitalRunner::Start(const Recital& recital, float costMult)
{
    if (Running()) {
        return ActionResult::Fail(std::format("{} is still running", recital_.name));
    }
    report_ = Report{};
    report_.recitalName = recital.name;
    recital_ = recital;
    costMult_ = costMult;
    plan_.clear();

    // 1-2. Resolve every step and drop the ones already active.
    for (const auto& step : recital.steps) {
        PlannedStep p{ step, std::nullopt, 0.0f };
        const std::string name = StepName(step, std::nullopt);
        switch (step.kind) {
        case StepKind::Cast:
            p.spell = game_.GetSpell(step.form);
            if (!p.spell || !game_.PlayerKnows(step.form)) {
                report_.skipped.push_back(name + ": not known");
                continue;
            }
            if (p.spell->casting == CastingType::Concentration) {
                report_.skipped.push_back(p.spell->name + ": concentration spells can't be recited");
                continue;
            }
            p.duration = p.spell->duration;
            break;
        case StepKind::Consume:
            if (game_.ItemCount(step.form) <= 0) {
                report_.skipped.push_back(name + ": none carried");
                continue;
            }
            break;
        case StepKind::Outfit:
            if (!steps_.OutfitExists(step.outfit)) {
                report_.skipped.push_back(name + ": outfit missing");
                continue;
            }
            break;
        }
        if (step.kind != StepKind::Outfit && step.skipIfActiveSec > 0.0f) {
            const auto effects = game_.GetEffectsFrom(step.form);
            const bool active = std::ranges::any_of(effects, [&](const EffectInstance& e) { return e.Remaining() > step.skipIfActiveSec; });
            if (active) {
                report_.skipped.push_back(StepName(step, p.spell) + ": already active");
                continue;
            }
        }
        plan_.push_back(std::move(p));
    }
    if (plan_.empty()) {
        report_.ended = "nothing to do";
        if (onFinished) onFinished(report_);
        return ActionResult::Ok(std::format("{}: nothing to do", recital.name));
    }

    // 5. Order: shortest buffs last so they are freshest at the end. Outfits go first.
    if (recital.order == StepOrder::ShortestLast) {
        std::ranges::stable_sort(plan_, [](const PlannedStep& a, const PlannedStep& b) {
            const float ka = a.step.kind == StepKind::Outfit ? 1e9f : a.duration;
            const float kb = b.step.kind == StepKind::Outfit ? 1e9f : b.duration;
            return ka > kb;
        });
    }

    // 3. Magicka against the sum of the remaining costs.
    if (recital.magickaPolicy == MagickaPolicy::Cancel) {
        float total = 0.0f;
        for (const auto& p : plan_) {
            if (p.spell) total += p.spell->magickaCost * costMult;
        }
        const auto status = game_.GetStatus();
        if (status.magicka + 0.01f < total) {
            report_.ended = "cancelled: not enough magicka";
            if (onFinished) onFinished(report_);
            return ActionResult::Fail(std::format("Not enough magicka for {} ({:.0f} needed)", recital.name, total));
        }
    }

    // 4. Snapshot hands and voice.
    hands_ = game_.GetHands();
    ledger_.Begin(recital.id);
    next_ = 0;
    halted_ = false;
    capturePending_ = false;
    nextAt_ = game_.Now();
    state_ = State::Running;
    return ActionResult::Ok(recital.name);
}

void RecitalRunner::Halt()
{
    if (Running()) {
        halted_ = true;
    }
}

void RecitalRunner::Finish(const std::string& how, bool restore)
{
    if (restore) {
        if (recital_.afterRun.equip) {
            const auto& l = *recital_.afterRun.equip;
            if (l.right) game_.EquipSpell(*l.right, Hand::Right);
            if (l.left) game_.EquipSpell(*l.left, Hand::Left);
            if (l.voice) game_.EquipVoice(*l.voice);
        } else if (recital_.afterRun.restoreHands) {
            game_.RestoreHands(hands_);
        }
    }
    report_.ended = how;
    state_ = State::Idle;
    capturePending_ = false;
    if (onFinished) onFinished(report_);
}

void RecitalRunner::CaptureEffects()
{
    capturePending_ = false;
    const auto& p = plan_[captureStep_];
    LedgerEntry entry;
    entry.kind = p.step.kind;
    entry.source = p.step.form;
    entry.undo = p.step.undo;
    if (p.step.kind == StepKind::Outfit) {
        entry.previousWorn = wornBefore_;
    } else {
        for (const auto& e : game_.GetEffectsFrom(p.step.form)) {
            const bool existed = std::ranges::any_of(before_, [&](const EffectInstance& b) { return b.token == e.token; });
            if (!existed) {
                entry.instances.push_back(e);
            }
        }
    }
    ledger_.Add(recital_.id, std::move(entry));
}

void RecitalRunner::RunNext()
{
    auto& p = plan_[next_];
    const auto status = game_.GetStatus();

    if (p.spell) {
        const float cost = p.spell->magickaCost * costMult_;
        if (status.magicka + 0.01f < cost) {
            if (recital_.magickaPolicy == MagickaPolicy::WaitForRegen) {
                if (state_ != State::WaitingRegen) {
                    state_ = State::WaitingRegen;
                    waitingSince_ = game_.Now();
                } else if (game_.Now() - waitingSince_ > kRegenTimeoutSec) {
                    for (std::size_t i = next_; i < plan_.size(); ++i) {
                        report_.skipped.push_back(StepName(plan_[i].step, plan_[i].spell) + ": not enough magicka");
                    }
                    Finish("gave up waiting for magicka", true);
                }
                return;
            }
            // castWhatFits (and cancel, if magicka dropped mid-run): stop here.
            for (std::size_t i = next_; i < plan_.size(); ++i) {
                report_.skipped.push_back(StepName(plan_[i].step, plan_[i].spell) + ": not enough magicka");
            }
            Finish("stopped: not enough magicka", true);
            return;
        }
    }
    state_ = State::Running;

    before_.clear();
    wornBefore_.clear();
    if (p.step.kind == StepKind::Outfit) {
        wornBefore_ = game_.GetWorn();
    } else {
        before_ = game_.GetEffectsFrom(p.step.form);
    }

    ActionResult r;
    switch (p.step.kind) {
    case StepKind::Cast: r = steps_.RunCast(p.step.form, recital_.castMode, costMult_); break;
    case StepKind::Consume: r = steps_.RunConsume(p.step.form); break;
    case StepKind::Outfit: r = steps_.RunOutfit(p.step.outfit); break;
    }
    if (r.ok) {
        ++report_.ran;
        capturePending_ = true;
        captureStep_ = next_;
        captureAt_ = game_.Now() + kCaptureDelaySec;
    } else {
        report_.failed.push_back(StepName(p.step, p.spell) + ": " + r.message);
    }
    ++next_;
    nextAt_ = game_.Now() + static_cast<double>(recital_.stepGapMs) / 1000.0;
}

void RecitalRunner::Tick()
{
    if (state_ == State::Idle) {
        return;
    }
    const auto status = game_.GetStatus();
    if (status.dead) {
        Finish("cancelled: death", false);
        return;
    }
    if (status.staggered || status.inBlockingMenu) {
        if (recital_.onStagger == StaggerPolicy::Cancel) {
            Finish(status.staggered ? "cancelled: staggered" : "cancelled: menu", true);
            return;
        }
        if (state_ != State::Paused) {
            resumeState_ = state_;
            state_ = State::Paused;
        }
        return;
    }
    if (state_ == State::Paused) {
        state_ = resumeState_;
        nextAt_ = std::max(nextAt_, game_.Now() + static_cast<double>(recital_.stepGapMs) / 1000.0);
        if (state_ == State::WaitingRegen) {
            waitingSince_ = game_.Now();
        }
    }
    if (game_.IsBusy()) {
        return;
    }
    if (capturePending_) {
        if (game_.Now() < captureAt_) {
            return;
        }
        CaptureEffects();
    }
    if (halted_) {
        for (std::size_t i = next_; i < plan_.size(); ++i) {
            report_.skipped.push_back(StepName(plan_[i].step, plan_[i].spell) + ": halted");
        }
        Finish("halted", true);
        return;
    }
    if (next_ >= plan_.size()) {
        Finish("done", true);
        return;
    }
    if (state_ != State::WaitingRegen && game_.Now() < nextAt_) {
        return;
    }
    RunNext();
}

}  // namespace tvk
