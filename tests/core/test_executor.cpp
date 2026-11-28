// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "core/exec/executor.h"
#include "core/exec/potion_choice.h"
#include "fake_game.h"
#include "sample_vocab.h"

using namespace tvk;
using namespace tvk::test;

namespace {

struct Rig {
    FakeGame game;
    Settings settings;
    CharacterData data;
    Executor exec{ game, settings, data };
    Vocabulary vocab = SampleVocabulary();

    Rig()
    {
        game.AddSpell(0x012FCD, "Flames", 14, 0, SpellCategory::Spell, Delivery::Aimed, CastingType::Concentration);
        game.AddSpell(0x01C789, "Fireball", 40, 0, SpellCategory::Spell, Delivery::Aimed).hostile = true;
        game.AddSpell(0x012FCC, "Healing", 20, 0, SpellCategory::Spell, Delivery::Self, CastingType::Concentration);
        game.AddSpell(0x0B62EF, "Close Wounds", 60, 0, SpellCategory::Spell, Delivery::TargetActor);
        game.AddSpell(0x05AD5C, "Oakflesh", 30, 60);
        game.AddSpell(0x0A3F64, "Dragonskin", 0, 30, SpellCategory::Power);
        game.shoutWords[F(0x013E07).Key()] = 2;
        game.inventory[F(0x013989).Key()] = 1;   // steel sword
        game.inventory[F(0x01397E).Key()] = 2;   // iron daggers
        game.inventory[F(0x013955).Key()] = 1;   // steel shield
    }

    Command Cmd(const std::string& said)
    {
        auto r = Match({ { said, 1.0f } }, vocab, settings.words, MatchSettings{});
        REQUIRE_MESSAGE(r.accepted, said);
        return *r.command;
    }
    ExecResult Say(const std::string& said) { return exec.Execute(Cmd(said)); }
};

}  // namespace

TEST_CASE("executor: vanilla hand placement for bare spell names")
{
    Rig r;
    auto res = r.Say("fireball");
    CHECK(res.ok);
    CHECK(res.hud == "Fireball, right hand");
    CHECK(r.game.hands.right == F(0x01C789));
    res = r.Say("fireball");  // again while in the right hand: the left
    CHECK(res.hud == "Fireball, left hand");
    CHECK(r.game.hands.left == F(0x01C789));
    res = r.Say("oakflesh both");
    CHECK(res.hud == "Oakflesh, both hands");

    r.settings.equipStyle = EquipStyle::AlwaysLeft;
    res = r.Say("close wounds");
    CHECK(res.hud == "Close Wounds, left hand");
}

TEST_CASE("executor: cast modes, magicka, cooldown and multiplier")
{
    Rig r;
    r.settings.singleCastMode = CastMode::Quick;
    auto res = r.Say("cast oakflesh");
    CHECK(res.ok);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 1);
    CHECK(r.game.status.magicka == doctest::Approx(170));
    CHECK(r.game.xp[F(0x05AD5C).Key()] == doctest::Approx(1.0f));

    r.settings.balance.quickCastXp = false;
    r.settings.balance.voiceCostMult = 2.0f;
    r.Say("cast oakflesh");
    CHECK(r.game.status.magicka == doctest::Approx(110));
    CHECK(r.game.xp[F(0x05AD5C).Key()] == doctest::Approx(1.0f));

    r.settings.balance.cooldownSec = 10.0f;
    r.game.Advance(11);
    res = r.Say("cast oakflesh");
    CHECK(res.ok);
    res = r.Say("cast oakflesh");
    CHECK_FALSE(res.ok);
    CHECK(res.hud.starts_with("Voice cast ready in"));
    r.game.Advance(11);
    r.game.status.magicka = 5;
    res = r.Say("cast oakflesh");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Not enough magicka");

    r.settings.balance.cooldownSec = 0;
    r.settings.balance.voiceCostMult = 1.5f;
    r.settings.singleCastMode = CastMode::Native;
    r.game.status.magicka = 200;
    res = r.Say("cast oakflesh");
    CHECK(res.ok);
    CHECK(r.game.Called("CastNative skyrim.esm|0x05AD5C"));
    CHECK(r.game.Called("AdjustMagicka 15.0"));
}

TEST_CASE("executor: concentration hold and release; cast of a concentration spell holds it")
{
    Rig r;
    auto res = r.Say("hold flames left");
    CHECK(res.ok);
    CHECK(r.game.Called("StartConcentration skyrim.esm|0x012FCD left"));
    CHECK(r.Say("release").ok);
    CHECK_FALSE(r.game.concentrating);
    CHECK_FALSE(r.Say("release").ok);
    CHECK_FALSE(r.Say("hold oakflesh").ok);
    CHECK(r.Say("cast flames").ok);
    CHECK(r.game.concentrating);
}

TEST_CASE("executor: shouts check words and cooldown; powers")
{
    Rig r;
    auto res = r.Say("fus ro");
    CHECK(res.ok);
    CHECK(r.game.Called("FireShout skyrim.esm|0x013E07 2"));
    res = r.Say("fus");
    CHECK_FALSE(res.ok);
    CHECK(res.hud.starts_with("Your voice is recovering"));
    r.game.status.shoutCooldown = 0;
    res = r.Say("fus ro dah");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "You know 2 words of Unrelenting Force");
    CHECK(r.Say("unrelenting force").ok);
    CHECK(r.game.hands.voice == F(0x013E07));
    CHECK(r.Say("cast dragonskin").ok);
    CHECK(r.game.Called("UsePower"));
}

TEST_CASE("executor: follower casts refuse self-only and hostile spells")
{
    Rig r;
    r.game.followers.push_back({ 0x1234, F(0x0A2C94), "Lydia", 500 });
    auto res = r.Say("cast close wounds on lydia");
    CHECK(res.ok);
    CHECK(res.hud == "Close Wounds on Lydia");
    CHECK(r.game.Called("CastQuick skyrim.esm|0x0B62EF right 4660"));
    CHECK(r.game.ActiveCount(F(0x0B62EF), 0x1234) == 0);  // instant spell, no lasting effect

    res = r.Say("cast oakflesh on lydia");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Oakflesh can only be cast on yourself");
    res = r.Say("cast fireball on lydia");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Fireball would harm Lydia");
    r.settings.followers.allowHostile = true;
    CHECK(r.Say("cast fireball on lydia").ok);

    r.game.followers[0].distance = 9000;
    res = r.Say("cast close wounds on lydia");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Lydia is not nearby");
}

TEST_CASE("executor: items follow hand rules")
{
    Rig r;
    CHECK(r.Say("iron dagger").hud == "Iron Dagger, right hand");
    CHECK(r.Say("iron dagger").hud == "Iron Dagger, left hand");  // second copy goes left
    CHECK(r.Say("steel sword").hud == "Steel Sword, right hand");
    CHECK(r.Say("steel sword").hud == "Steel Sword, right hand");  // only one copy: stays right
    CHECK(r.Say("steel shield").ok);
    CHECK(r.game.hands.left == F(0x013955));
    CHECK(r.Say("unequip steel shield").ok);
    CHECK(r.Say("torch").ok);
    CHECK(r.game.Called("EquipTorch"));
    CHECK(r.Say("clear hands").ok);
    CHECK_FALSE(r.game.hands.right.Valid());
}

TEST_CASE("potion choice policies")
{
    std::vector<PotionInfo> p = {
        { F(1), "Potion of Minor Healing", 2, 17, { { "rh", "Restore Health", "Health", 25, 0 } } },
        { F(2), "Potion of Healing", 1, 36, { { "rh", "Restore Health", "Health", 50, 0 } } },
        { F(3), "Potion of Ultimate Healing", 1, 250, { { "rh", "Restore Health", "Health", 200, 0 } } },
        { F(4), "Potion of Fortify Smithing", 1, 50, { { "fs", "Fortify Smithing", "", 20, 30 } } },
    };
    CHECK(ChoosePotion(p, "rh", PotionPolicy::Strongest, 0) == 2u);
    CHECK(ChoosePotion(p, "rh", PotionPolicy::Weakest, 0) == 0u);
    CHECK(ChoosePotion(p, "rh", PotionPolicy::SmallestThatCovers, 40) == 1u);
    CHECK(ChoosePotion(p, "rh", PotionPolicy::SmallestThatCovers, 300) == 2u);  // nothing covers: strongest
    CHECK(ChoosePotion(p, "fs", PotionPolicy::SmallestThatCovers, 0) == 3u);
    CHECK_FALSE(ChoosePotion(p, "xx", PotionPolicy::Strongest, 0));
    p[1].count = 0;
    CHECK(ChoosePotion(p, "rh", PotionPolicy::SmallestThatCovers, 40) == 2u);
}

TEST_CASE("executor: drink by effect, drink by name, eat")
{
    Rig r;
    r.game.potions = {
        { F(0x039BE4), "Potion of Minor Healing", 1, 17, { { "skyrim.esm|0x03EB15", "Restore Health", "Health", 25, 0 } } },
        { F(0x039BE5), "Potion of Healing", 1, 36, { { "skyrim.esm|0x03EB15", "Restore Health", "Health", 50, 0 } } },
    };
    r.game.inventory[F(0x039BE4).Key()] = 1;
    r.game.inventory[F(0x039BE5).Key()] = 1;
    r.game.missingAv["Health"] = 30;
    auto res = r.Say("drink restore health");
    CHECK(res.ok);
    CHECK(res.hud == "Drank Potion of Healing");
    CHECK(r.Say("drink potion of minor healing").ok);
    CHECK_FALSE(r.Say("drink restore health").ok);
    r.game.inventory[F(0x0F4314).Key()] = 1;
    CHECK(r.Say("eat vegetable soup").hud == "Ate Vegetable Soup");
}

TEST_CASE("executor: end spell, pause and resume, lore unlock")
{
    Rig r;
    r.settings.singleCastMode = CastMode::Quick;
    r.Say("cast oakflesh");
    CHECK(r.Say("end oakflesh").ok);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 0);
    CHECK_FALSE(r.Say("end oakflesh").ok);

    r.Say("tinvaak rest");
    CHECK(r.exec.ListeningPaused());
    r.Say("tinvaak listen");
    CHECK_FALSE(r.exec.ListeningPaused());

    r.settings.lore.enabled = true;
    auto res = r.Say("fireball");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Your voice is not yet awake: learn a Word of Power");
    r.game.wordOfPower = true;
    CHECK(r.Say("fireball").ok);
    r.settings.lore.wordOfPower = false;
    r.settings.lore.books = { F(0x0ED5D3) };
    CHECK_FALSE(r.Say("fireball").ok);
    r.game.booksRead.push_back(F(0x0ED5D3));
    CHECK(r.Say("fireball").ok);
}
