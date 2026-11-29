// SPDX-License-Identifier: MIT
#include "core/grammar/command.h"

namespace tvk {

std::string_view ToString(CommandKind kind) noexcept
{
    switch (kind) {
    case CommandKind::EquipSpell: return "equipSpell";
    case CommandKind::CastSpell: return "castSpell";
    case CommandKind::CastOnFollower: return "castOnFollower";
    case CommandKind::HoldSpell: return "holdSpell";
    case CommandKind::MaintainSpell: return "maintainSpell";
    case CommandKind::Release: return "release";
    case CommandKind::Shout: return "shout";
    case CommandKind::EquipShout: return "equipShout";
    case CommandKind::EquipPower: return "equipPower";
    case CommandKind::UsePower: return "usePower";
    case CommandKind::EquipItem: return "equipItem";
    case CommandKind::UnequipItem: return "unequipItem";
    case CommandKind::Torch: return "torch";
    case CommandKind::EquipScroll: return "equipScroll";
    case CommandKind::CastScroll: return "castScroll";
    case CommandKind::DrinkPotion: return "drinkPotion";
    case CommandKind::DrinkEffect: return "drinkEffect";
    case CommandKind::Eat: return "eat";
    case CommandKind::ApplyPoison: return "applyPoison";
    case CommandKind::WearOutfit: return "wearOutfit";
    case CommandKind::PreviousOutfit: return "previousOutfit";
    case CommandKind::SaveOutfit: return "saveOutfit";
    case CommandKind::ClearHands: return "clearHands";
    case CommandKind::RunRecital: return "runRecital";
    case CommandKind::Halt: return "halt";
    case CommandKind::EndRecital: return "endRecital";
    case CommandKind::EndSpell: return "endSpell";
    case CommandKind::BeginRecital: return "beginRecital";
    case CommandKind::SealRecital: return "sealRecital";
    case CommandKind::Pause: return "pause";
    case CommandKind::Resume: return "resume";
    case CommandKind::Count: break;
    }
    return "unknown";
}

std::string_view ToString(Hand hand) noexcept
{
    switch (hand) {
    case Hand::Left: return "left";
    case Hand::Right: return "right";
    case Hand::Both: return "both";
    }
    return "right";
}

std::optional<Hand> ParseHand(std::string_view text) noexcept
{
    if (text == "left") return Hand::Left;
    if (text == "right") return Hand::Right;
    if (text == "both") return Hand::Both;
    return std::nullopt;
}

bool IsStrictCommand(CommandKind kind) noexcept
{
    return kind == CommandKind::EndRecital || kind == CommandKind::EndSpell || kind == CommandKind::CastOnFollower;
}

}  // namespace tvk
