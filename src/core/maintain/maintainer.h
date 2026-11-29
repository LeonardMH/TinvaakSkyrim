// SPDX-License-Identifier: MIT
// Maintain mode: spells the player always wants on ("maintain featherfall") are recast shortly
// before their effect runs out, or when it is gone. Out of combat only, unless the setting allows
// combat too.
#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "core/exec/game_adapter.h"
#include "core/model/form_ref.h"
#include "core/model/settings.h"

namespace tvk {

struct MaintainedSpell {
    FormRef spell;
    std::string name;
    Hand hand = Hand::Both;  // Both: dual cast when a perk and the magicka allow it, else one hand
};
void to_json(nlohmann::json& j, const MaintainedSpell& m);
void from_json(const nlohmann::json& j, MaintainedSpell& m);

// Why this spell can't be maintained (not a self buff with a duration), or nothing.
[[nodiscard]] std::optional<std::string> MaintainRefusal(const SpellInfo& info);

class Maintainer {
public:
    Maintainer(IGameAdapter& game, const Settings& settings, std::vector<MaintainedSpell>& list);

    // ~30 Hz from the executor. `holdOff` names what has the hands now (a recital, recording one);
    // empty when nothing does.
    void Tick(const std::string& holdOff);

    // Check this spell on the next tick (it was just added).
    void CheckSoon(const FormRef& spell);
    // What the last check found for each spell, for the menu: "42 s left", "waiting: in combat".
    [[nodiscard]] std::string Status(const FormRef& spell) const;
    void Reset();  // a new game or a load: forget timers and misses

    // HUD notes: recasts, and spells that don't take effect.
    std::function<void(const std::string&)> onNote;

    static constexpr double kCheckEverySec = 0.5;
    static constexpr double kLandSec = 3.0;       // after a cast, wait this long before judging it
    static constexpr double kBackoffSec = 60.0;   // after two casts that didn't take
    static constexpr double kNotKnownSec = 10.0;

private:
    struct State {
        double nextCheck = 0.0;
        double castAt = -1e9;
        bool judging = false;  // a recast is out; the next check says whether it took
        int misses = 0;
        std::string status;
    };

    // Seconds left on the spell's longest effect; nullopt when none is active.
    [[nodiscard]] std::optional<float> Remaining(const FormRef& spell);
    [[nodiscard]] float RefreshAt(const SpellInfo& info) const;
    void SetAll(const std::string& status);

    IGameAdapter& game_;
    const Settings& settings_;
    std::vector<MaintainedSpell>& list_;
    std::map<std::string, State> state_;  // by form key
    double nextTick_ = 0.0;
};

}  // namespace tvk
