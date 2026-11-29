// SPDX-License-Identifier: MIT
// Presses the game's own controls by feeding ButtonEvents to the PlayerControls handlers.
// No OS keypresses: rebinding, gamepads and VR controllers don't matter.
#pragma once

#include <mutex>
#include <vector>

namespace tvk::plugin {

enum class Control { Shout, RightAttack, LeftAttack };

class InputFeed {
public:
    ~InputFeed();

    // Press and hold for holdSec seconds; holdSec < 0 holds until Release().
    void Press(Control c, float holdSec);
    void Release(Control c);
    void ReleaseAll();
    // Sends this frame's events. Called from the player update hook (or, without it, the
    // plugin's tick); Press and Release come from SKSE tasks, so the presses are locked.
    void Tick(float dt);
    [[nodiscard]] bool Active() const;
    [[nodiscard]] bool Holding(Control c) const;

private:
    struct PressState {
        Control control;
        float hold = 0.0f;
        float held = 0.0f;
        bool down = false;
        bool releaseNow = false;
        bool loggedRefusal = false;
        bool loggedAccepted = false;
        RE::ButtonEvent* event = nullptr;
    };
    static bool Send(PressState& p, float value, float heldSecs);

    mutable std::mutex mutex_;
    std::vector<PressState> presses_;
};

}  // namespace tvk::plugin
