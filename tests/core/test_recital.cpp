// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "core/exec/executor.h"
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

    Rig()
    {
        game.AddSpell(0x05AD5C, "Oakflesh", 30, 60);
        game.AddSpell(0x04D3F2, "Fast Healing", 50, 0);
        game.AddSpell(0x000F01, "Waterbreathing", 40, 120);
        game.AddSpell(0x000812, "Featherfall", 20, 30);
        game.AddSpell(0x012FCD, "Flames", 14, 0, SpellCategory::Spell, Delivery::Aimed, CastingType::Concentration);
        game.AddSpell(0x0E0001, "Night Eye", 0, 0, SpellCategory::Ability, Delivery::Self, CastingType::ConstantEffect);
        game.inventory[F(0x039BE4).Key()] = 3;
        game.potions = { { F(0x039BE4), "Potion of Waterbreathing", 3, 20, { { "wb", "Waterbreathing", "", 1, 60 } } } };
    }

    Recital Make(std::vector<RecitalStep> steps)
    {
        Recital r;
        r.id = "b1f3c2";
        r.name = "Fish Mode";
        r.steps = std::move(steps);
        r.stepGapMs = 350;
        return r;
    }

    // Tick at 30 Hz for this many seconds.
    void Run(double seconds)
    {
        for (double t = 0; t < seconds; t += 1.0 / 30.0) {
            game.Advance(1.0 / 30.0);
            exec.Tick();
        }
    }
};

RecitalStep Cast(std::uint32_t id, float skip = 0, UndoMethod undo = UndoMethod::Dispel)
{
    return { StepKind::Cast, F(id), {}, skip, undo, {} };
}

}  // namespace

TEST_CASE("recorder: collapses repeats, times out, names")
{
    RecitalRecorder rec;
    CHECK_FALSE(rec.Record(Cast(1), 0));
    rec.Begin(0);
    CHECK(rec.Record(Cast(1), 1));
    CHECK_FALSE(rec.Record(Cast(1), 2));
    CHECK(rec.Record(Cast(2), 3));
    CHECK(rec.Record(Cast(1), 4));
    CHECK(rec.Count() == 3);
    CHECK(rec.TimedOut(200));
    CHECK_FALSE(rec.Record(Cast(3), 200));
    auto r = rec.Seal("abc123", "Morning");
    CHECK(r.steps.size() == 3);
    CHECK_FALSE(rec.Active());

    std::vector<Recital> existing(2);
    existing[0].name = "New recital 1";
    existing[1].name = "New recital 3";
    CHECK(NextRecitalName(existing) == "New recital 2");
    auto id = NewId({ "aaaaaa" });
    CHECK(id.size() == 6);
}

TEST_CASE("recital: record by voice and by hand, seal, run, undo precisely")
{
    Rig r;
    r.settings.singleCastMode = CastMode::Quick;
    Vocabulary v = SampleVocabulary();
    auto say = [&](const char* text) {
        auto m = Match({ { text, 1.0f } }, v, r.settings.words, MatchSettings{});
        REQUIRE_MESSAGE(m.accepted, text);
        return r.exec.Execute(*m.command);
    };
    r.game.AddSpell(0x000F01, "Waterbreathing", 40, 120, SpellCategory::Spell, Delivery::Self, CastingType::FireAndForget,
                    "Apocalypse - Magic of Skyrim.esp");
    CHECK(say("begin recital").ok);
    CHECK(say("cast oakflesh").ok);
    r.exec.OnPlayerCast(F(0x05AD5C), "Oakflesh");  // the game's own event for the same cast: ignored
    r.game.Advance(3);
    r.exec.OnPlayerCast(F(0x000F01, "Apocalypse - Magic of Skyrim.esp"), "Waterbreathing");  // by hand
    r.exec.OnPlayerConsumed(F(0x039BE4), "Potion of Waterbreathing");
    CHECK(r.exec.Recorder().Count() == 3);
    auto sealed = say("seal recital as fish mode");
    CHECK(sealed.ok);
    CHECK(sealed.vocabularyChanged);
    REQUIRE(r.data.recitals.size() == 1);
    CHECK(r.data.recitals[0].name == "Fish Mode");
    CHECK(r.data.recitals[0].castMode == CastMode::Quick);
    r.data.recitals[0].id = "b1f3c2";  // the id the sample vocabulary uses for "Fish Mode"

    // Clear what recording applied, then run it.
    r.game.effects.clear();
    r.game.status.magicka = 200;
    CHECK(r.exec.RunRecital(r.data.recitals[0]).ok);
    r.Run(3);
    CHECK_FALSE(r.exec.Runner().Running());
    CHECK(r.exec.Runner().LastReport().ran == 3);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 1);

    // An Oakflesh cast outside the recital stays when the recital is ended.
    r.game.ApplyEffect(F(0x05AD5C), 60);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 2);
    auto ended = say("end fish mode");
    CHECK(ended.ok);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 1);
    CHECK(r.game.ActiveCount(F(0x039BE4)) == 0);
    CHECK_FALSE(r.data.ledger.Find("b1f3c2"));
}

TEST_CASE("recital runner: skips unknown, missing and active steps; concentration refused")
{
    Rig r;
    r.game.ApplyEffect(F(0x05AD5C), 60);
    r.game.Advance(10);  // 50 s left
    auto rec = r.Make({ Cast(0x05AD5C, 30), Cast(0x999999), Cast(0x012FCD), { StepKind::Consume, F(0x0BAD), {}, 0, UndoMethod::Dispel, "Mystery Potion" },
                        Cast(0x000812) });
    CHECK(r.exec.RunRecital(rec).ok);
    r.Run(2);
    const auto& rep = r.exec.Runner().LastReport();
    CHECK(rep.ran == 1);
    CHECK(rep.skipped.size() == 4);
    CHECK(r.game.ActiveCount(F(0x05AD5C)) == 1);  // not recast: more than 30 s left
}

TEST_CASE("recital runner: magicka policies")
{
    SUBCASE("cancel")
    {
        Rig r;
        r.game.status.magicka = 50;
        auto rec = r.Make({ Cast(0x05AD5C), Cast(0x04D3F2) });
        rec.magickaPolicy = MagickaPolicy::Cancel;
        auto res = r.exec.RunRecital(rec);
        CHECK_FALSE(res.ok);
        CHECK(res.hud.starts_with("Not enough magicka for Fish Mode"));
        CHECK_FALSE(r.exec.Runner().Running());
    }
    SUBCASE("cast what fits")
    {
        Rig r;
        r.game.status.magicka = 50;
        auto rec = r.Make({ Cast(0x05AD5C), Cast(0x04D3F2), Cast(0x000812) });
        CHECK(r.exec.RunRecital(rec).ok);
        r.Run(3);
        CHECK(r.exec.Runner().LastReport().ran == 1);
        CHECK(r.exec.Runner().LastReport().skipped.size() == 2);
    }
    SUBCASE("wait for regen, then give up after 20 s")
    {
        Rig r;
        r.game.status.magicka = 40;
        r.game.magickaRegenPerSec = 10;
        auto rec = r.Make({ Cast(0x05AD5C), Cast(0x04D3F2) });
        rec.magickaPolicy = MagickaPolicy::WaitForRegen;
        CHECK(r.exec.RunRecital(rec).ok);
        r.Run(1);
        CHECK(r.exec.Runner().GetState() == RecitalRunner::State::WaitingRegen);
        r.Run(6);
        CHECK(r.exec.Runner().LastReport().ran == 2);

        r.game.magickaRegenPerSec = 0;
        r.game.status.magicka = 0;
        CHECK(r.exec.RunRecital(rec).ok);
        r.Run(25);
        CHECK_FALSE(r.exec.Runner().Running());
        CHECK(r.exec.Runner().LastReport().ended == "gave up waiting for magicka");
    }
}

TEST_CASE("recital runner: shortest last, step gap, halt")
{
    Rig r;
    auto rec = r.Make({ Cast(0x000812), Cast(0x000F01), Cast(0x05AD5C) });  // 30, 120, 60 s
    rec.order = StepOrder::ShortestLast;
    CHECK(r.exec.RunRecital(rec).ok);
    r.Run(3);
    std::vector<std::string> casts;
    for (const auto& c : r.game.calls) {
        if (c.starts_with("CastQuick")) casts.push_back(c.substr(10, 19));
    }
    REQUIRE(casts.size() == 3);
    CHECK(casts[0] == "skyrim.esm|0x000F01");
    CHECK(casts[1] == "skyrim.esm|0x05AD5C");
    CHECK(casts[2] == "skyrim.esm|0x000812");

    Rig h;
    auto rec2 = h.Make({ Cast(0x000812), Cast(0x000F01), Cast(0x05AD5C) });
    CHECK(h.exec.RunRecital(rec2).ok);
    h.Run(0.1);
    h.exec.Runner().Halt();
    h.Run(2);
    CHECK(h.exec.Runner().LastReport().ran == 1);
    CHECK(h.exec.Runner().LastReport().ended == "halted");
}

TEST_CASE("recital runner: stagger pauses or cancels; death cancels without restoring")
{
    Rig r;
    auto rec = r.Make({ Cast(0x000812), Cast(0x000F01), Cast(0x05AD5C) });
    CHECK(r.exec.RunRecital(rec).ok);
    r.Run(0.1);
    r.game.status.staggered = true;
    r.Run(2);
    CHECK(r.exec.Runner().GetState() == RecitalRunner::State::Paused);
    CHECK(r.exec.Runner().LastReport().ran == 1);
    r.game.status.staggered = false;
    r.Run(2);
    CHECK(r.exec.Runner().LastReport().ran == 3);

    Rig c;
    auto rec2 = c.Make({ Cast(0x000812), Cast(0x000F01) });
    rec2.onStagger = StaggerPolicy::Cancel;
    c.exec.RunRecital(rec2);
    c.Run(0.1);
    c.game.status.inBlockingMenu = true;
    c.Run(0.5);
    CHECK_FALSE(c.exec.Runner().Running());
    CHECK(c.exec.Runner().LastReport().ended == "cancelled: menu");
    CHECK(c.game.Called("RestoreHands"));

    Rig d;
    d.exec.RunRecital(d.Make({ Cast(0x000812), Cast(0x000F01) }));
    d.Run(0.1);
    d.game.status.dead = true;
    d.Run(0.5);
    CHECK(d.exec.Runner().LastReport().ended == "cancelled: death");
    CHECK_FALSE(d.game.Called("RestoreHands"));
}

TEST_CASE("recital runner: afterRun restores hands or equips a loadout; native mode waits for the animation")
{
    Rig r;
    r.game.hands.right = F(0x01C789);
    auto rec = r.Make({ Cast(0x000812) });
    rec.castMode = CastMode::Native;
    r.exec.RunRecital(rec);
    r.Run(0.2);
    CHECK(r.exec.Runner().Running());  // still in the cast animation
    r.Run(1.5);
    CHECK_FALSE(r.exec.Runner().Running());
    CHECK(r.game.Called("CastNative"));
    CHECK(r.game.Called("RestoreHands"));

    Rig l;
    auto rec2 = l.Make({ Cast(0x000812) });
    rec2.afterRun.equip = Loadout{ std::nullopt, F(0x05AD5C), std::nullopt };
    l.exec.RunRecital(rec2);
    l.Run(1);
    CHECK(l.game.Called("EquipSpell skyrim.esm|0x05AD5C right"));
    CHECK_FALSE(l.game.Called("RestoreHands"));
}

TEST_CASE("recital undo: fallback, recast, remove spell, restore outfit")
{
    Rig r;
    Outfit swim;
    swim.id = "swim01";
    swim.name = "Swim Gear";
    swim.pieces = { { PieceKind::Armor, F(0x0AAA01), kBodySlotMask, "", "Swim Shirt" } };
    r.data.outfits.push_back(swim);
    r.game.inventory[F(0x0AAA01).Key()] = 1;
    r.game.worn = { { PieceKind::Armor, F(0x0BBB01), kBodySlotMask, "", "Steel Armor" } };
    r.game.inventory[F(0x0BBB01).Key()] = 1;

    auto rec = r.Make({ { StepKind::Outfit, {}, "swim01", 0, UndoMethod::RestoreOutfit, "Swim Gear" },
                        Cast(0x000812, 0, UndoMethod::Recast),
                        Cast(0x0E0001, 0, UndoMethod::RemoveSpell) });
    r.data.recitals.push_back(rec);
    r.exec.RunRecital(rec);
    r.Run(2);
    CHECK(r.game.worn.size() == 1);
    CHECK(r.game.worn[0].form == F(0x0AAA01));
    auto res = r.exec.EndRecital(rec);
    CHECK(res.ok);
    CHECK(r.game.worn[0].form == F(0x0BBB01));
    CHECK(std::ranges::count_if(r.game.calls, [](const std::string& c) { return c.starts_with("CastQuick skyrim.esm|0x000812"); }) == 2);
    CHECK(r.game.Called("RemoveSpell skyrim.esm|0x0E0001"));

    // No run recorded: dispel by source and say so.
    Rig f;
    auto rec2 = f.Make({ Cast(0x05AD5C) });
    f.game.ApplyEffect(F(0x05AD5C), 60);
    res = f.exec.EndRecital(rec2);
    CHECK(res.ok);
    CHECK(res.hud == "Ended Fish Mode (no run recorded, ended by source)");
    CHECK(f.game.ActiveCount(F(0x05AD5C)) == 0);
}
