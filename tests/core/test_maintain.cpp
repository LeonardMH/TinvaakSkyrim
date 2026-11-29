// SPDX-License-Identifier: MIT
// Maintain mode: spells kept up by recasting them, out of combat unless allowed.
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "core/exec/executor.h"
#include "core/match/matcher.h"
#include "core/persist/persist.h"
#include "fake_game.h"
#include "sample_vocab.h"

using namespace tvk;
using namespace tvk::test;

namespace {

const FormRef kOakflesh = F(0x05AD5C);
const FormRef kFeatherfall = F(0x000812, "Apocalypse - Magic of Skyrim.esp");

struct Rig {
    FakeGame game;
    Settings settings;
    CharacterData data;
    Executor exec{ game, settings, data };
    Vocabulary vocab = SampleVocabulary();
    std::vector<std::string> notes;

    Rig()
    {
        game.AddSpell(0x012FCD, "Flames", 14, 0, SpellCategory::Spell, Delivery::Aimed, CastingType::Concentration);
        game.AddSpell(0x0B62EF, "Close Wounds", 60, 0, SpellCategory::Spell, Delivery::TargetActor);
        game.AddSpell(0x043324, "Candlelight", 20, 5);
        auto& oak = game.AddSpell(0x05AD5C, "Oakflesh", 30, 60);
        oak.dualCastCost = 84;
        auto& feather = game.AddSpell(0x000812, "Featherfall", 40, 120, SpellCategory::Spell, Delivery::Self,
                                      CastingType::FireAndForget, "Apocalypse - Magic of Skyrim.esp");
        feather.dualCastCost = 112;
        exec.onNote = [this](const std::string& n) { notes.push_back(n); };
    }

    Command Cmd(const std::string& said)
    {
        auto r = Match({ { said, 1.0f } }, vocab, settings.words, MatchSettings{});
        REQUIRE_MESSAGE(r.accepted, said);
        return *r.command;
    }
    ExecResult Say(const std::string& said) { return exec.Execute(Cmd(said)); }

    // Runs the executor's tick for `sec` seconds of game time, letting native casts finish.
    void Run(double sec)
    {
        for (double t = 0; t < sec; t += 0.1) {
            game.Advance(0.1);
            exec.Tick();
        }
    }
    [[nodiscard]] int Casts(const FormRef& f) const
    {
        return static_cast<int>(std::ranges::count_if(game.calls, [&](const std::string& c) {
            return (c.starts_with("CastNative ") || c.starts_with("CastQuick ")) && c.find(f.Key()) != std::string::npos;
        }));
    }
};

}  // namespace

TEST_CASE("maintain: only self buffs with a duration")
{
    Rig r;
    CHECK(MaintainRefusal(*r.game.GetSpell(F(0x012FCD))).value_or("").find("concentration") != std::string::npos);
    CHECK(MaintainRefusal(*r.game.GetSpell(F(0x0B62EF))).value_or("").find("yourself") != std::string::npos);
    CHECK(MaintainRefusal(*r.game.GetSpell(F(0x043324))).value_or("").find("too short") != std::string::npos);
    CHECK_FALSE(MaintainRefusal(*r.game.GetSpell(kOakflesh)));

    auto res = r.Say("maintain flames");
    CHECK_FALSE(res.ok);
    CHECK(r.data.maintained.empty());
    res = r.Say("maintain oakflesh");
    CHECK(res.ok);
    CHECK(res.hud == "Maintaining Oakflesh, dual cast when it can, out of combat");
    REQUIRE(r.data.maintained.size() == 1);
    CHECK(r.data.maintained[0].hand == Hand::Both);
    res = r.Say("keep up oakflesh right");
    CHECK(res.hud.starts_with("Still maintaining Oakflesh, right hand"));
    CHECK(r.data.maintained.size() == 1);
    CHECK(r.data.maintained[0].hand == Hand::Right);
}

TEST_CASE("maintain: casts when the effect is gone and again when it runs low")
{
    Rig r;
    r.settings.maintain.castMode = CastMode::Quick;
    r.Say("maintain oakflesh");
    r.Run(4.0);  // cast at once, then found on at the next check
    CHECK(r.Casts(kOakflesh) == 1);
    CHECK(r.game.ActiveCount(kOakflesh) == 1);
    CHECK(r.exec.Maintain().Status(kOakflesh).ends_with("s left"));
    // Not again while plenty is left.
    r.Run(40.0);
    CHECK(r.Casts(kOakflesh) == 1);
    // Within the last 10 seconds it is cast again.
    r.Run(12.0);
    CHECK(r.Casts(kOakflesh) == 2);
    CHECK(r.notes.back() == "Recast Oakflesh");
    // Dispelled: back within a check (at most 5 s apart while it's on).
    r.Run(4.0);
    r.game.effects.clear();
    r.Run(6.0);
    CHECK(r.Casts(kOakflesh) == 3);
}

TEST_CASE("maintain: out of combat unless allowed, and not while sneaking or busy")
{
    Rig r;
    r.settings.maintain.castMode = CastMode::Quick;
    r.Say("maintain oakflesh");
    r.game.status.inCombat = true;
    r.Run(3.0);
    CHECK(r.Casts(kOakflesh) == 0);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "waiting: in combat");
    r.settings.maintain.inCombat = true;
    r.Run(4.0);
    CHECK(r.Casts(kOakflesh) == 1);

    r.game.effects.clear();
    r.game.status.inCombat = false;
    r.game.status.sneaking = true;
    r.Run(6.0);
    CHECK(r.Casts(kOakflesh) == 1);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "waiting: sneaking");
    r.game.status.sneaking = false;
    r.game.concentrating = true;
    r.Run(2.0);
    CHECK(r.Casts(kOakflesh) == 1);
    r.game.concentrating = false;
    r.settings.maintain.enabled = false;
    r.Run(2.0);
    CHECK(r.Casts(kOakflesh) == 1);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "off");
    r.settings.maintain.enabled = true;
    r.Run(1.0);
    CHECK(r.Casts(kOakflesh) == 2);
}

TEST_CASE("maintain: native casts need free hands; both hands dual casts when it can")
{
    Rig r;
    r.Say("maintain oakflesh");
    r.game.status.handsFree = false;
    r.Run(2.0);
    CHECK(r.Casts(kOakflesh) == 0);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "waiting: hands busy");
    r.game.status.handsFree = true;
    // No dual casting perk: one hand.
    r.Run(4.0);
    CHECK(r.game.Called("CastNative skyrim.esm|0x05AD5C right"));
    // With the perk and the magicka for it: a dual cast. (Each wait covers the next check, at
    // most 5 s away, and the check 3 s after the cast that finds it on.)
    r.game.spells[kOakflesh.Key()].canDualCast = true;
    r.game.status.magicka = 200;
    r.game.effects.clear();
    r.Run(9.0);
    CHECK(r.game.Called("CastNative skyrim.esm|0x05AD5C both"));
    CHECK(r.notes.back() == "Recast Oakflesh, dual cast");
    // Not enough magicka for a dual cast, enough for one hand: one hand.
    r.game.calls.clear();
    r.game.status.magicka = 50;
    r.game.effects.clear();
    r.Run(9.0);
    CHECK(r.game.Called("CastNative skyrim.esm|0x05AD5C right"));
    // Not even that: wait.
    r.game.calls.clear();
    r.game.status.magicka = 10;
    r.game.effects.clear();
    r.Run(6.0);
    CHECK(r.Casts(kOakflesh) == 0);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "waiting for magicka");
}

TEST_CASE("maintain: one recast at a time; a spell that doesn't take backs off")
{
    Rig r;
    r.settings.maintain.castMode = CastMode::Quick;
    r.game.status.magicka = r.game.status.magickaMax = 1000;
    r.Say("maintain oakflesh");
    r.Say("maintain featherfall");
    r.exec.Tick();
    r.game.Advance(0.01);
    r.exec.Tick();
    CHECK(r.Casts(kOakflesh) + r.Casts(kFeatherfall) == 1);
    r.Run(5.0);  // both found on at their checks 3 s after the cast
    CHECK(r.Casts(kOakflesh) == 1);
    CHECK(r.Casts(kFeatherfall) == 1);

    // Featherfall stops taking effect (a condition fails): two tries, then a minute's wait.
    r.game.spells[kFeatherfall.Key()].duration = 0;  // the fake applies nothing
    r.game.effects.clear();
    r.Run(12.0);
    CHECK(r.Casts(kFeatherfall) == 3);
    CHECK(r.notes.back() == "Featherfall didn't take effect; trying again in a minute");
    r.Run(50.0);
    CHECK(r.Casts(kFeatherfall) == 3);
    r.Run(15.0);
    CHECK(r.Casts(kFeatherfall) >= 4);  // after the minute, it tries again
}

TEST_CASE("maintain: a recital or recording holds it off; end stops it")
{
    Rig r;
    r.settings.maintain.castMode = CastMode::Quick;
    r.Say("begin recital");
    r.Say("maintain oakflesh");
    r.Run(2.0);
    CHECK(r.Casts(kOakflesh) == 0);
    CHECK(r.exec.Maintain().Status(kOakflesh) == "waiting: recording a recital");
    r.exec.Recorder().Cancel();
    r.Run(4.0);
    CHECK(r.Casts(kOakflesh) == 1);

    auto res = r.Say("end oakflesh");
    CHECK(res.ok);
    CHECK(res.hud == "Ended Oakflesh; no longer maintained");
    CHECK(r.data.maintained.empty());
    r.Run(5.0);
    CHECK(r.Casts(kOakflesh) == 1);
    r.Say("maintain oakflesh");
    r.game.effects.clear();
    r.settings.maintain.enabled = false;
    res = r.Say("end oakflesh");
    CHECK(res.ok);
    CHECK(res.hud == "No longer maintaining Oakflesh");
}

TEST_CASE("maintain: the list is saved with the character; settings round-trip")
{
    CharacterData data;
    data.maintained.push_back({ kFeatherfall, "Featherfall", Hand::Both });
    data.maintained.push_back({ kOakflesh, "Oakflesh", Hand::Left });
    CharacterData back;
    REQUIRE(persist::DecodeCharacter(persist::EncodeCharacter(data), persist::kCharacterVersion, back));
    REQUIRE(back.maintained.size() == 2);
    CHECK(back.maintained[0].spell == kFeatherfall);
    CHECK(back.maintained[1].hand == Hand::Left);
    // A save from before maintain mode has none.
    CharacterData old;
    REQUIRE(persist::DecodeCharacter(R"({"recitals":[],"outfits":[]})", 1, old));
    CHECK(old.maintained.empty());

    Settings s;
    s.maintain.inCombat = true;
    s.maintain.refreshSec = 20.0f;
    s.maintain.castMode = CastMode::Quick;
    s.shoutEnglishWords = false;
    const Settings t = nlohmann::json(s).get<Settings>();
    CHECK(t.maintain.inCombat);
    CHECK(t.maintain.refreshSec == doctest::Approx(20.0f));
    CHECK(t.maintain.castMode == CastMode::Quick);
    CHECK_FALSE(t.maintain.whileSneaking);
    CHECK_FALSE(t.shoutEnglishWords);
    CHECK(Settings{}.maintain.enabled);
    CHECK_FALSE(Settings{}.maintain.inCombat);
}

TEST_CASE("executor: cast both natively is a dual cast with the perk, else one from each hand")
{
    Rig r;
    r.settings.singleCastMode = CastMode::Native;
    r.game.status.magicka = 200;
    auto res = r.Say("cast oakflesh both");
    CHECK(res.ok);
    CHECK(r.game.Called("CastNative skyrim.esm|0x05AD5C both"));
    r.game.Advance(1.0);
    r.game.status.magicka = 50;  // two casts cost 60
    res = r.Say("cast oakflesh both");
    CHECK_FALSE(res.ok);
    CHECK(res.hud == "Not enough magicka");
    r.game.spells[kOakflesh.Key()].canDualCast = true;
    r.game.status.magicka = 80;  // a dual cast costs 84
    CHECK_FALSE(r.Say("cast oakflesh both").ok);
    r.game.status.magicka = 90;
    CHECK(r.Say("cast oakflesh both").ok);
    // Quick casts come from one hand.
    r.settings.singleCastMode = CastMode::Quick;
    r.game.calls.clear();
    CHECK(r.Say("cast featherfall both").ok);
    CHECK(r.game.Called("CastQuick apocalypse - magic of skyrim.esp|0x000812 right"));
}
