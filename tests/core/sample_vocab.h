// SPDX-License-Identifier: MIT
// A vocabulary like a real character's: vanilla and pack spells, shouts, items, outfits, recitals, followers.
#pragma once

#include "core/vocab/vocabulary.h"

namespace tvk::test {

inline VocabEntry E(EntryKind kind, std::string display, std::uint32_t id, std::string plugin = "Skyrim.esm")
{
    VocabEntry e;
    e.kind = kind;
    e.display = std::move(display);
    e.form = FormRef{ std::move(plugin), id };
    e.key = e.form.Key();
    return e;
}

inline VocabEntry Dov(std::string shout, std::uint32_t id, int words, std::string spoken)
{
    VocabEntry e = E(EntryKind::Dovahzul, std::move(shout), id);
    e.key = e.form.Key() + "#" + std::to_string(words);
    e.words = words;
    e.extraForms = { std::move(spoken) };
    return e;
}

inline Vocabulary SampleVocabulary(const AliasTable& aliases = {}, const std::set<std::string>& excluded = {})
{
    Vocabulary v;
    // Spells
    v.Add(E(EntryKind::Spell, "Flames", 0x012FCD));
    v.Add(E(EntryKind::Spell, "Fireball", 0x01C789));
    v.Add(E(EntryKind::Spell, "Healing", 0x012FCC));
    v.Add(E(EntryKind::Spell, "Close Wounds", 0x0B62EF));
    v.Add(E(EntryKind::Spell, "Oakflesh", 0x05AD5C));
    v.Add(E(EntryKind::Spell, "Candlelight", 0x043324));
    v.Add(E(EntryKind::Spell, "Frostbite", 0x02B96B));
    v.Add(E(EntryKind::Spell, "Fast Healing", 0x04D3F2));
    v.Add(E(EntryKind::Spell, "Featherfall", 0x000812, "Apocalypse - Magic of Skyrim.esp"));
    v.Add(E(EntryKind::Spell, "Apocalypse: Ash Shell", 0x000AB1, "Apocalypse - Magic of Skyrim.esp"));
    v.Add(E(EntryKind::Spell, "Waterbreathing", 0x000F01, "Apocalypse - Magic of Skyrim.esp"));
    // Shouts by name and by words
    v.Add(E(EntryKind::Shout, "Unrelenting Force", 0x013E07));
    v.Add(Dov("Unrelenting Force", 0x013E07, 1, "fus"));
    v.Add(Dov("Unrelenting Force", 0x013E07, 2, "fus ro"));
    v.Add(Dov("Unrelenting Force", 0x013E07, 3, "fus ro dah"));
    v.Add(Dov("Whirlwind Sprint", 0x02F7BB, 1, "wuld"));
    v.Add(Dov("Whirlwind Sprint", 0x02F7BB, 2, "wuld nah"));
    v.Add(Dov("Whirlwind Sprint", 0x02F7BB, 3, "wuld nah kest"));
    // Powers
    v.Add(E(EntryKind::Power, "Dragonskin", 0x0A3F64));
    v.Add(E(EntryKind::Power, "Ancestor's Wrath", 0x0E40DF));
    // Items
    v.Add(E(EntryKind::Weapon, "Steel Sword", 0x013989));
    v.Add(E(EntryKind::Weapon, "Hunting Bow", 0x013985));
    v.Add(E(EntryKind::Weapon, "Iron Dagger", 0x01397E));
    v.Add(E(EntryKind::Shield, "Steel Shield", 0x013955));
    v.Add(E(EntryKind::Ammo, "Iron Arrow", 0x01397D));
    v.Add(E(EntryKind::Torch, "Torch", 0x01D4EC));
    v.Add(E(EntryKind::Armor, "Steel Helmet", 0x013954));
    v.Add(E(EntryKind::Scroll, "Scroll of Fireball", 0x09CD51));
    v.Add(E(EntryKind::Potion, "Potion of Minor Healing", 0x039BE4));
    v.Add(E(EntryKind::Poison, "Paralysis Poison", 0x073F31));
    v.Add(E(EntryKind::Food, "Vegetable Soup", 0x0F4314));
    VocabEntry eff;
    eff.kind = EntryKind::Effect;
    eff.display = "Restore Health";
    eff.key = "effect:skyrim.esm|0x03EB15";
    v.Add(eff);
    // Outfits and recitals
    VocabEntry town;
    town.kind = EntryKind::Outfit;
    town.display = "Town Clothes";
    town.key = "outfit:aa11bb";
    v.Add(town);
    VocabEntry fish;
    fish.kind = EntryKind::Recital;
    fish.display = "Fish Mode";
    fish.key = "recital:b1f3c2";
    v.Add(fish);
    // Followers
    VocabEntry lydia = E(EntryKind::Follower, "Lydia", 0x0A2C94);
    lydia.key = "follower:" + lydia.form.Key();
    lydia.handle = 0x1234;
    v.Add(lydia);
    v.Finalize(aliases, excluded);
    return v;
}

}  // namespace tvk::test
