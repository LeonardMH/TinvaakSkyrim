// SPDX-License-Identifier: MIT
#include "core/model/keys.h"

#include <format>
#include <string_view>
#include <utility>

namespace tvk {

namespace {

struct Named {
    std::uint32_t code;
    std::string_view name;
};

// DirectInput scan codes (dinput.h DIK_*), as the game reports them for the keyboard.
constexpr Named kKeyboard[] = {
    { 0x01, "Esc" },           { 0x02, "1" },              { 0x03, "2" },              { 0x04, "3" },
    { 0x05, "4" },             { 0x06, "5" },              { 0x07, "6" },              { 0x08, "7" },
    { 0x09, "8" },             { 0x0A, "9" },              { 0x0B, "0" },              { 0x0C, "-" },
    { 0x0D, "=" },             { 0x0E, "Backspace" },      { 0x0F, "Tab" },            { 0x10, "Q" },
    { 0x11, "W" },             { 0x12, "E" },              { 0x13, "R" },              { 0x14, "T" },
    { 0x15, "Y" },             { 0x16, "U" },              { 0x17, "I" },              { 0x18, "O" },
    { 0x19, "P" },             { 0x1A, "[" },              { 0x1B, "]" },              { 0x1C, "Enter" },
    { 0x1D, "Left Ctrl" },     { 0x1E, "A" },              { 0x1F, "S" },              { 0x20, "D" },
    { 0x21, "F" },             { 0x22, "G" },              { 0x23, "H" },              { 0x24, "J" },
    { 0x25, "K" },             { 0x26, "L" },              { 0x27, ";" },              { 0x28, "'" },
    { 0x29, "`" },             { 0x2A, "Left Shift" },     { 0x2B, "\\" },             { 0x2C, "Z" },
    { 0x2D, "X" },             { 0x2E, "C" },              { 0x2F, "V" },              { 0x30, "B" },
    { 0x31, "N" },             { 0x32, "M" },              { 0x33, "," },              { 0x34, "." },
    { 0x35, "/" },             { 0x36, "Right Shift" },    { 0x37, "Num *" },          { 0x38, "Left Alt" },
    { 0x39, "Space" },         { 0x3A, "Caps Lock" },      { 0x3B, "F1" },             { 0x3C, "F2" },
    { 0x3D, "F3" },            { 0x3E, "F4" },             { 0x3F, "F5" },             { 0x40, "F6" },
    { 0x41, "F7" },            { 0x42, "F8" },             { 0x43, "F9" },             { 0x44, "F10" },
    { 0x45, "Num Lock" },      { 0x46, "Scroll Lock" },    { 0x47, "Num 7" },          { 0x48, "Num 8" },
    { 0x49, "Num 9" },         { 0x4A, "Num -" },          { 0x4B, "Num 4" },          { 0x4C, "Num 5" },
    { 0x4D, "Num 6" },         { 0x4E, "Num +" },          { 0x4F, "Num 1" },          { 0x50, "Num 2" },
    { 0x51, "Num 3" },         { 0x52, "Num 0" },          { 0x53, "Num ." },          { 0x56, "\\ (ISO)" },
    { 0x57, "F11" },           { 0x58, "F12" },            { 0x64, "F13" },            { 0x65, "F14" },
    { 0x66, "F15" },           { 0x9C, "Num Enter" },      { 0x9D, "Right Ctrl" },     { 0xB5, "Num /" },
    { 0xB7, "Print Screen" },  { 0xB8, "Right Alt" },      { 0xC5, "Pause" },          { 0xC7, "Home" },
    { 0xC8, "Up" },            { 0xC9, "Page Up" },        { 0xCB, "Left" },           { 0xCD, "Right" },
    { 0xCF, "End" },           { 0xD0, "Down" },           { 0xD1, "Page Down" },      { 0xD2, "Insert" },
    { 0xD3, "Delete" },        { 0xDB, "Left Windows" },   { 0xDC, "Right Windows" },  { 0xDD, "Menu" },
};

// The game's mouse button numbers (BSWin32MouseDevice::Key).
constexpr Named kMouse[] = {
    { 0, "Left Mouse" }, { 1, "Right Mouse" }, { 2, "Middle Mouse" }, { 3, "Mouse 4" }, { 4, "Mouse 5" },
    { 5, "Mouse 6" },    { 6, "Mouse 7" },     { 7, "Mouse 8" },      { 8, "Wheel Up" }, { 9, "Wheel Down" },
};

// XInput button masks, plus the game's own ids for the triggers (BSWin32GamepadDevice::Key).
constexpr Named kGamepad[] = {
    { 0x0001, "D-pad Up" },    { 0x0002, "D-pad Down" },  { 0x0004, "D-pad Left" },   { 0x0008, "D-pad Right" },
    { 0x0009, "LT" },          { 0x000A, "RT" },          { 0x0010, "Start" },        { 0x0020, "Back" },
    { 0x0040, "Left Stick" },  { 0x0080, "Right Stick" }, { 0x0100, "LB" },           { 0x0200, "RB" },
    { 0x1000, "A" },           { 0x2000, "B" },           { 0x4000, "X" },            { 0x8000, "Y" },
};

template <std::size_t N>
std::string_view Find(const Named (&table)[N], std::uint32_t code)
{
    for (const auto& n : table) {
        if (n.code == code) return n.name;
    }
    return {};
}

}  // namespace

std::string KeyName(const Binding& b)
{
    switch (b.device) {
    case InputDevice::None:
        return "Unbound";
    case InputDevice::Keyboard:
        if (auto n = Find(kKeyboard, b.code); !n.empty()) return std::string(n);
        return std::format("Key 0x{:02X}", b.code);
    case InputDevice::Mouse:
        if (auto n = Find(kMouse, b.code); !n.empty()) return std::string(n);
        return std::format("Mouse button {}", b.code);
    case InputDevice::Gamepad:
        if (auto n = Find(kGamepad, b.code); !n.empty()) return "Gamepad " + std::string(n);
        return std::format("Gamepad 0x{:04X}", b.code);
    case InputDevice::VrLeft:
        return std::format("Left controller button {}", b.code);
    case InputDevice::VrRight:
        return std::format("Right controller button {}", b.code);
    }
    return "Unbound";
}

bool Bindable(const Binding& b)
{
    if (!b.Bound()) return false;
    if (b.device == InputDevice::Mouse) {
        return b.code != kMouseLeft && b.code != kMouseRight && b.code != kMouseWheelUp && b.code != kMouseWheelDown;
    }
    return true;
}

}  // namespace tvk
