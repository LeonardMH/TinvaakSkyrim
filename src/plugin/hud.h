// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace tvk::plugin::Hud {

// The result line and listening indicator through SKSE Menu Framework's HUD element.
// Without the framework (or on VR) the line goes to the game's own corner notification.
void Register();
void Show(const std::string& text, bool ok);
[[nodiscard]] bool UsingOverlay();
// Keeps both elements on screen (the result line with a sample) for the next half second, so
// the settings page can show where they sit. The page calls it every frame it is open.
void Preview();

}  // namespace tvk::plugin::Hud
