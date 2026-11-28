// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace tvk::plugin::Hud {

// The result line and listening indicator through SKSE Menu Framework's HUD element.
// Without the framework (or on VR) the line goes to the game's own corner notification.
void Register();
void Show(const std::string& text, bool ok);
[[nodiscard]] bool UsingOverlay();

}  // namespace tvk::plugin::Hud
