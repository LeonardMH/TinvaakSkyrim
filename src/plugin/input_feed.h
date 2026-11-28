// SPDX-License-Identifier: MIT
// Presses the game's own controls by feeding ButtonEvents to the PlayerControls handlers.
// No OS keypresses: rebinding, gamepads and VR controllers don't matter.
#pragma once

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
    // Sends this frame's events. Game thread.
    void Tick(float dt);
    [[nodiscard]] bool Active() const noexcept { return !presses_.empty(); }
    [[nodiscard]] bool Holding(Control c) const noexcept;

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

    std::vector<PressState> presses_;
};

}  // namespace tvk::plugin
