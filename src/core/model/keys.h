// SPDX-License-Identifier: MIT
// Names for key bindings, in the game's own codes: DirectInput scan codes for the keyboard,
// button numbers for the mouse, XInput button masks for the gamepad.
#pragma once

#include <cstdint>
#include <string>

#include "core/model/settings.h"

namespace tvk {

inline constexpr std::uint32_t kKeyEscape = 0x01;
inline constexpr std::uint32_t kKeyBackspace = 0x0E;
inline constexpr std::uint32_t kKeyDelete = 0xD3;

inline constexpr std::uint32_t kMouseLeft = 0;
inline constexpr std::uint32_t kMouseRight = 1;
inline constexpr std::uint32_t kMouseWheelUp = 8;
inline constexpr std::uint32_t kMouseWheelDown = 9;

// "N", "Left Shift", "Mouse 4", "Gamepad A"; "Unbound" for an empty binding.
[[nodiscard]] std::string KeyName(const Binding& b);

// Whether a key can be bound to push-to-talk or mute. The left and right mouse buttons drive the
// menu and attacks, and the wheel can't be held.
[[nodiscard]] bool Bindable(const Binding& b);

}  // namespace tvk
