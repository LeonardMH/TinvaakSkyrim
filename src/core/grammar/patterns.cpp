// SPDX-License-Identifier: MIT
#include "core/grammar/patterns.h"

namespace tvk {

namespace {

Element W(Word w) { return { Element::Type::Word, w, SlotKind::Count, false }; }
Element S(SlotKind s) { return { Element::Type::Slot, Word::Count, s, false }; }
Element OptHand() { return { Element::Type::Hand, Word::Count, SlotKind::Count, true }; }
Element Free() { return { Element::Type::FreeText, Word::Count, SlotKind::Count, false }; }

constexpr int kRecital = 0;
constexpr int kOutfit = 1;
constexpr int kSpell = 2;
constexpr int kPower = 3;
constexpr int kItem = 4;
constexpr int kFixed = 2;

}  // namespace

const std::vector<Pattern>& Patterns()
{
    static const std::vector<Pattern> table = {
        // Spells
        { CommandKind::EquipSpell, { S(SlotKind::Spell), OptHand() }, kSpell },
        { CommandKind::EquipSpell, { W(Word::Equip), S(SlotKind::Spell), OptHand() }, kSpell },
        { CommandKind::CastSpell, { W(Word::Cast), S(SlotKind::Spell), OptHand() }, kSpell },
        { CommandKind::CastOnFollower, { W(Word::Cast), S(SlotKind::Spell), W(Word::On), S(SlotKind::Follower) }, kSpell },
        { CommandKind::CastOnFollower, { W(Word::Cast), S(SlotKind::Spell), S(SlotKind::Follower) }, kSpell },
        { CommandKind::CastOnFollower, { S(SlotKind::Spell), S(SlotKind::Follower) }, kSpell },
        { CommandKind::HoldSpell, { W(Word::Hold), S(SlotKind::Spell), OptHand() }, kSpell },
        { CommandKind::MaintainSpell, { W(Word::Maintain), S(SlotKind::Spell), OptHand() }, kSpell },
        { CommandKind::Release, { W(Word::Release) }, kFixed },

        // Shouts and powers
        { CommandKind::Shout, { S(SlotKind::Dovahzul) }, kSpell },
        { CommandKind::EquipShout, { S(SlotKind::ShoutName) }, kSpell },
        { CommandKind::EquipShout, { W(Word::Equip), S(SlotKind::ShoutName) }, kSpell },
        { CommandKind::EquipPower, { S(SlotKind::Power) }, kPower },
        { CommandKind::EquipPower, { W(Word::Equip), S(SlotKind::Power) }, kPower },
        { CommandKind::UsePower, { W(Word::Cast), S(SlotKind::Power) }, kPower },

        // Items
        { CommandKind::EquipItem, { S(SlotKind::HandItem), OptHand() }, kItem },
        { CommandKind::EquipItem, { W(Word::Equip), S(SlotKind::AnyItem), OptHand() }, kItem },
        { CommandKind::UnequipItem, { W(Word::Unequip), S(SlotKind::AnyItem) }, kItem },
        { CommandKind::Torch, { W(Word::Torch) }, kFixed },
        { CommandKind::EquipScroll, { S(SlotKind::Scroll), OptHand() }, kItem },
        { CommandKind::EquipScroll, { W(Word::Equip), S(SlotKind::Scroll), OptHand() }, kItem },
        { CommandKind::CastScroll, { W(Word::Cast), S(SlotKind::Scroll) }, kItem },
        { CommandKind::DrinkPotion, { W(Word::Drink), S(SlotKind::Potion) }, kItem },
        { CommandKind::DrinkEffect, { W(Word::Drink), S(SlotKind::Effect) }, kItem },
        { CommandKind::Eat, { W(Word::Eat), S(SlotKind::Food) }, kItem },
        { CommandKind::ApplyPoison, { W(Word::Apply), S(SlotKind::Poison), OptHand() }, kItem },

        // Outfits
        { CommandKind::WearOutfit, { S(SlotKind::Outfit) }, kOutfit },
        { CommandKind::WearOutfit, { W(Word::Wear), S(SlotKind::Outfit) }, kOutfit },
        { CommandKind::PreviousOutfit, { W(Word::PreviousOutfit) }, kFixed },
        { CommandKind::SaveOutfit, { W(Word::SaveOutfit) }, kFixed },
        { CommandKind::SaveOutfit, { W(Word::SaveOutfit), W(Word::As), Free() }, kFixed },
        { CommandKind::ClearHands, { W(Word::ClearHands) }, kFixed },

        // Recitals
        { CommandKind::RunRecital, { S(SlotKind::Recital) }, kRecital },
        { CommandKind::Halt, { W(Word::Halt) }, kFixed },
        { CommandKind::EndRecital, { W(Word::End), S(SlotKind::Recital) }, kRecital },
        { CommandKind::EndSpell, { W(Word::End), S(SlotKind::ActiveSource) }, kSpell },
        { CommandKind::BeginRecital, { W(Word::BeginRecital) }, kFixed },
        { CommandKind::SealRecital, { W(Word::SealRecital) }, kFixed },
        { CommandKind::SealRecital, { W(Word::SealRecital), W(Word::As), Free() }, kFixed },

        // Listening
        { CommandKind::Pause, { W(Word::Pause) }, kFixed },
        { CommandKind::Resume, { W(Word::Resume) }, kFixed },
    };
    return table;
}

}  // namespace tvk
