// SPDX-License-Identifier: MIT
#include "core/maintain/maintainer.h"

#include <algorithm>
#include <cmath>
#include <format>

#include <nlohmann/json.hpp>

namespace tvk {

void to_json(nlohmann::json& j, const MaintainedSpell& m)
{
    j = nlohmann::json{ { "spell", m.spell }, { "name", m.name }, { "hand", ToString(m.hand) } };
}

void from_json(const nlohmann::json& j, MaintainedSpell& m)
{
    m = MaintainedSpell{};
    if (!j.is_object()) return;
    if (auto it = j.find("spell"); it != j.end() && it->is_object()) m.spell = it->get<FormRef>();
    m.name = j.value("name", std::string{});
    if (auto h = ParseHand(j.value("hand", std::string{ "both" }))) m.hand = *h;
}

std::optional<std::string> MaintainRefusal(const SpellInfo& info)
{
    if (info.category != SpellCategory::Spell) return info.name + " is not a spell";
    if (info.casting == CastingType::Concentration) return info.name + " is a concentration spell";
    if (info.casting == CastingType::ConstantEffect) return info.name + " is always on";
    if (info.delivery != Delivery::Self || info.hostile) return info.name + " isn't cast on yourself";
    if (info.duration <= 0.0f) return info.name + " has no duration to keep up";
    if (info.duration < 10.0f) return info.name + " is too short to keep up";
    return std::nullopt;
}

Maintainer::Maintainer(IGameAdapter& game, const Settings& settings, std::vector<MaintainedSpell>& list) :
    game_(game), settings_(settings), list_(list)
{
}

void Maintainer::CheckSoon(const FormRef& spell)
{
    state_[spell.Key()].nextCheck = 0.0;
    nextTick_ = 0.0;
}

std::string Maintainer::Status(const FormRef& spell) const
{
    auto it = state_.find(spell.Key());
    return it == state_.end() ? std::string{} : it->second.status;
}

void Maintainer::Reset()
{
    state_.clear();
    nextTick_ = 0.0;
}

void Maintainer::SetAll(const std::string& status)
{
    for (const auto& m : list_) state_[m.spell.Key()].status = status;
}

std::optional<float> Maintainer::Remaining(const FormRef& spell)
{
    std::optional<float> best;
    for (const auto& e : game_.GetEffectsFrom(spell)) {
        const float left = e.Remaining();
        if (!best || left > *best) best = left;
    }
    return best;
}

float Maintainer::RefreshAt(const SpellInfo& info) const
{
    return std::min(settings_.maintain.refreshSec, info.duration * 0.25f);
}

void Maintainer::Tick(const std::string& holdOff)
{
    const auto& ms = settings_.maintain;
    if (list_.empty()) return;
    const double now = game_.Now();
    if (now < nextTick_) return;
    nextTick_ = now + kCheckEverySec;
    if (!ms.enabled) {
        SetAll("off");
        return;
    }
    const auto st = game_.GetStatus();
    if (st.dead || st.inBlockingMenu) return;
    const bool native = ms.castMode == CastMode::Native;

    // What stops a recast right now. Spells that are still on are checked anyway, for the menu.
    std::string block = holdOff;
    if (block.empty() && st.inCombat && !ms.inCombat) block = "in combat";
    if (block.empty() && st.sneaking && !ms.whileSneaking) block = "sneaking";
    if (block.empty() && (game_.IsBusy() || game_.IsConcentrating() || st.staggered)) block = "busy";
    if (block.empty() && native && !st.handsFree) block = "hands busy";

    bool cast = false;  // one recast per tick: the next waits for this one to land
    for (const auto& m : list_) {
        auto& s = state_[m.spell.Key()];
        if (now < s.nextCheck) continue;
        auto info = game_.GetSpell(m.spell);
        if (!info || !game_.PlayerKnows(m.spell)) {
            s.status = "not known";
            s.nextCheck = now + kNotKnownSec;
            continue;
        }
        const auto left = Remaining(m.spell);
        const float refreshAt = RefreshAt(*info);
        if (left && *left > refreshAt) {
            s.misses = 0;
            s.judging = false;
            s.status = *left > 1e8f ? "on" : std::format("{:.0f} s left", *left);
            s.nextCheck = now + std::clamp(static_cast<double>(*left - refreshAt), kCheckEverySec, 5.0);
            continue;
        }
        if (s.judging) {
            // The last recast should have landed by now: it didn't take (or was interrupted).
            s.judging = false;
            if (++s.misses >= 2) {
                s.misses = 0;
                s.status = "didn't take effect";
                s.nextCheck = now + kBackoffSec;
                if (onNote) onNote(std::format("{} didn't take effect; trying again in a minute", info->name));
                continue;
            }
        }
        if (!block.empty()) {
            s.status = "waiting: " + block;
            continue;
        }
        if (cast) continue;

        // Both hands: a dual cast when a perk allows it and there's magicka for one, else one hand.
        Hand hand = m.hand;
        float cost = info->magickaCost;
        const float mult = settings_.balance.recitalCostMult;
        if (info->twoHanded) {
            hand = Hand::Right;  // the equip fills both hands
        } else if (hand == Hand::Both) {
            if (native && info->canDualCast && st.magicka + 0.01f >= info->dualCastCost * mult) {
                cost = info->dualCastCost;
            } else {
                hand = Hand::Right;
            }
        }
        if (st.magicka + 0.01f < cost * mult) {
            s.status = "waiting for magicka";
            s.nextCheck = now + 2.0;
            continue;
        }
        ActionResult r;
        if (native) {
            r = game_.CastNative(m.spell, hand);
            if (r.ok && std::abs(mult - 1.0f) > 0.001f) game_.AdjustMagicka(cost * (mult - 1.0f));
        } else {
            r = game_.CastQuick(m.spell, hand == Hand::Left ? Hand::Left : Hand::Right, 0, mult, settings_.balance.quickCastXp);
        }
        if (!r.ok) {
            s.status = r.message;
            s.nextCheck = now + 5.0;
            continue;
        }
        cast = true;
        s.castAt = now;
        s.judging = true;
        s.nextCheck = now + kLandSec;
        s.status = "recast";
        if (onNote) onNote(std::format("Recast {}{}", info->name, hand == Hand::Both ? ", dual cast" : ""));
    }
}

}  // namespace tvk
