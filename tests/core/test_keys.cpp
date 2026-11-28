// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "core/model/keys.h"

using namespace tvk;

TEST_CASE("key names: keyboard scan codes, mouse buttons, gamepad masks")
{
    CHECK(KeyName({ InputDevice::Keyboard, 0x31 }) == "N");
    CHECK(KeyName({ InputDevice::Keyboard, 0x11 }) == "W");  // what the old capture bound by mistake
    CHECK(KeyName({ InputDevice::Keyboard, 0x2A }) == "Left Shift");
    CHECK(KeyName({ InputDevice::Keyboard, 0x3B }) == "F1");
    CHECK(KeyName({ InputDevice::Keyboard, 0x40 }) == "F6");
    CHECK(KeyName({ InputDevice::Keyboard, 0xCB }) == "Left");
    CHECK(KeyName({ InputDevice::Keyboard, 0xFE }) == "Key 0xFE");
    CHECK(KeyName({ InputDevice::Mouse, 3 }) == "Mouse 4");
    CHECK(KeyName({ InputDevice::Mouse, 2 }) == "Middle Mouse");
    CHECK(KeyName({ InputDevice::Gamepad, 0x1000 }) == "Gamepad A");
    CHECK(KeyName({ InputDevice::Gamepad, 0x0200 }) == "Gamepad RB");
    CHECK(KeyName({ InputDevice::Gamepad, 0x000A }) == "Gamepad RT");
    CHECK(KeyName({ InputDevice::VrRight, 33 }) == "Right controller button 33");
    CHECK(KeyName({}) == "Unbound");
}

TEST_CASE("key binding: menu clicks and the wheel are not bindable")
{
    CHECK_FALSE(Bindable({ InputDevice::Mouse, kMouseLeft }));
    CHECK_FALSE(Bindable({ InputDevice::Mouse, kMouseRight }));
    CHECK_FALSE(Bindable({ InputDevice::Mouse, kMouseWheelUp }));
    CHECK(Bindable({ InputDevice::Mouse, 3 }));
    CHECK(Bindable({ InputDevice::Keyboard, 0x31 }));
    CHECK(Bindable({ InputDevice::Gamepad, 0x0100 }));
    CHECK_FALSE(Bindable({}));
}
