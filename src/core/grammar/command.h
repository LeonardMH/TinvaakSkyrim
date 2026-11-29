// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tvk {

enum class Hand : std::uint8_t { Left, Right, Both };

enum class CommandKind : std::uint8_t {
    EquipSpell,      // <spell> [<hand>], equip <spell> [<hand>]
    CastSpell,       // cast <spell> [<hand>]
    CastOnFollower,  // cast <spell> on <follower>, <spell> <follower>
    HoldSpell,       // hold <spell> [<hand>]
    MaintainSpell,   // maintain <spell> [<hand>]: recast it before it runs out
    Release,         // release
    Shout,           // <dovahzul words>
    EquipShout,      // <shout name>
    EquipPower,      // <power>
    UsePower,        // cast <power>
    EquipItem,       // <weapon> [<hand>], equip <item> [<hand>]
    UnequipItem,     // unequip <item>
    Torch,           // torch
    EquipScroll,     // <scroll> [<hand>]
    CastScroll,      // cast <scroll>
    DrinkPotion,     // drink <potion>
    DrinkEffect,     // drink <effect>
    Eat,             // eat <food>
    ApplyPoison,     // apply <poison> [<hand>]
    WearOutfit,      // <outfit>, wear <outfit>
    PreviousOutfit,  // previous outfit
    SaveOutfit,      // save outfit [as <name>]
    ClearHands,      // clear hands
    RunRecital,      // <recital>
    Halt,            // halt
    EndRecital,      // end <recital>
    EndSpell,        // end <spell>
    BeginRecital,    // begin recital
    SealRecital,     // seal recital [as <name>]
    Pause,           // tinvaak rest
    Resume,          // tinvaak listen
    Count
};

// What a slot in a pattern accepts.
enum class SlotKind : std::uint8_t {
    Spell,
    Power,
    ShoutName,
    Dovahzul,
    HandItem,   // weapons, shields, ammo said bare
    AnyItem,    // anything equippable, after equip / unequip
    Scroll,
    Potion,
    Effect,     // potion effect, "restore health"
    Food,
    Poison,
    Outfit,
    Recital,
    Follower,
    ActiveSource,  // what "end" can remove: spells and powers
    Count
};

[[nodiscard]] std::string_view ToString(CommandKind kind) noexcept;
[[nodiscard]] std::string_view ToString(Hand hand) noexcept;
[[nodiscard]] std::optional<Hand> ParseHand(std::string_view text) noexcept;

// Commands that remove effects or target followers need a stricter match.
[[nodiscard]] bool IsStrictCommand(CommandKind kind) noexcept;

}  // namespace tvk
