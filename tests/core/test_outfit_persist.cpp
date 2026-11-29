// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include <filesystem>

#include <nlohmann/json.hpp>

#include "core/exec/executor.h"
#include "core/log/recognition_log.h"
#include "core/outfit/wear.h"
#include "core/persist/persist.h"
#include "fake_game.h"
#include "sample_vocab.h"

using namespace tvk;
using namespace tvk::test;

namespace {

OutfitPiece Armor(std::uint32_t id, std::uint32_t mask, std::string fp = {})
{
    return { PieceKind::Armor, F(id), mask, std::move(fp), {} };
}

}  // namespace

TEST_CASE("outfit wear plan: order, already worn, covered slots, remove others")
{
    Outfit o;
    o.pieces = { { PieceKind::Ammo, F(10), 0, "", "" }, Armor(2, 1u << 1), { PieceKind::RightHand, F(11), 0, "", "" },
                 Armor(1, kBodySlotMask), Armor(3, 1u << 5) };
    std::vector<OutfitPiece> worn = { Armor(3, 1u << 5), Armor(9, 1u << 7), Armor(8, kBodySlotMask) };
    auto plan = outfit::PlanWear(o, worn);
    REQUIRE(plan.equipOrder.size() == 4);  // piece 3 already worn
    CHECK(plan.equipOrder[0].form == F(1));   // body first
    CHECK(plan.equipOrder[1].form == F(2));   // other armor
    CHECK(plan.equipOrder[2].form == F(11));  // hands
    CHECK(plan.equipOrder[3].form == F(10));  // ammo last
    CHECK(plan.unequipMask == (kBodySlotMask | (1u << 1)));
    o.removeOthers = true;
    plan = outfit::PlanWear(o, worn);
    CHECK(plan.unequipMask == (kBodySlotMask | (1u << 1) | (1u << 7)));

    // Fingerprints pick the copy: a different enchanted copy is not "already worn".
    Outfit e;
    e.pieces = { Armor(5, kBodySlotMask, "ench=fortify health") };
    CHECK(outfit::PlanWear(e, { Armor(5, kBodySlotMask, "plain") }).equipOrder.size() == 1);
    CHECK(outfit::PlanWear(e, { Armor(5, kBodySlotMask, "ench=fortify health") }).equipOrder.empty());
}

TEST_CASE("executor outfits: save, wear, missing pieces, previous outfit")
{
    FakeGame game;
    Settings settings;
    CharacterData data;
    Executor exec(game, settings, data);
    game.worn = { Armor(1, kBodySlotMask), Armor(2, 1u << 1) };
    game.inventory[F(1).Key()] = 1;
    game.inventory[F(2).Key()] = 1;
    Command save;
    save.kind = CommandKind::SaveOutfit;
    save.freeText = "town clothes";
    auto r = exec.Execute(save);
    CHECK(r.ok);
    CHECK(r.vocabularyChanged);
    REQUIRE(data.outfits.size() == 1);
    CHECK(data.outfits[0].name == "Town Clothes");

    game.worn = { Armor(7, kBodySlotMask) };
    game.inventory[F(7).Key()] = 1;
    game.inventory[F(2).Key()] = 0;
    r = exec.WearOutfit(data.outfits[0]);
    CHECK(r.hud == "Town Clothes (1 piece missing)");
    CHECK(game.worn.size() == 1);
    CHECK(game.worn[0].form == F(1));

    Command prev;
    prev.kind = CommandKind::PreviousOutfit;
    r = exec.Execute(prev);
    CHECK(r.ok);
    REQUIRE(game.worn.size() == 1);
    CHECK(game.worn[0].form == F(7));
    CHECK_FALSE(exec.Execute(prev).ok);
}

TEST_CASE("settings: defaults, round trip, lenient load, clamping")
{
    Settings s;
    s.mode = ListenMode::PushToTalk;
    s.pushToTalk = { InputDevice::Gamepad, 0x1000 };
    s.pushToTalkToggle = true;
    s.words.SetForms(Word::Cast, { "invoke" });
    s.lore.books = { F(0xED5D3) };
    s.followers.nicknames["follower:skyrim.esm|0x0A2C94"] = { "housecarl" };
    s.excluded = { "skyrim.esm|0x012FCD" };
    s.hud.line = { false, 0.4f, 0.8f, 1.5f, HudAlign::Center };
    s.hud.fadeSec = 5.0f;
    nlohmann::json j = s;
    CHECK(j["schema"] == Settings::kSchema);
    auto back = j.get<Settings>();
    CHECK_FALSE(back.hud.line.show);
    CHECK(back.hud.line.x == doctest::Approx(0.4f));
    CHECK(back.hud.line.y == doctest::Approx(0.8f));
    CHECK(back.hud.line.scale == doctest::Approx(1.5f));
    CHECK(back.hud.line.align == HudAlign::Center);
    CHECK(back.hud.indicator.align == HudAlign::Right);  // the default
    CHECK(back.hud.indicator.show);
    CHECK(back.hud.fadeSec == doctest::Approx(5.0f));
    CHECK(back.mode == ListenMode::PushToTalk);
    CHECK(back.pushToTalk == s.pushToTalk);
    CHECK(back.pushToTalkToggle);
    CHECK(back.words.Forms(Word::Cast) == std::vector<std::string>{ "invoke" });
    CHECK(back.lore.books.size() == 1);
    CHECK(back.followers.nicknames.size() == 1);
    CHECK(back.excluded.contains("skyrim.esm|0x012FCD"));
    CHECK_FALSE(back.mute.Bound());

    auto partial = nlohmann::json::parse(R"({ "acceptThreshold": 5, "mode": "bogus", "hud": { "x": "nope" }, "inferenceThreads": 99 })");
    auto p = partial.get<Settings>();
    CHECK(p.acceptThreshold == doctest::Approx(0.99f));
    CHECK(p.mode == ListenMode::OpenMic);
    CHECK(p.hud.indicator.x == doctest::Approx(0.97f));
    CHECK(p.inferenceThreads == 8);

    auto wild = nlohmann::json::parse(
        R"({ "schema": 2, "hud": { "indicator": { "scale": 10, "x": -1, "align": "sideways" }, "line": { "align": "left" }, "fadeSec": 0 } })");
    auto w = wild.get<Settings>();
    CHECK(w.hud.indicator.align == HudAlign::Right);
    CHECK(w.hud.line.align == HudAlign::Left);
    CHECK(w.hud.indicator.scale == doctest::Approx(3.0f));
    CHECK(w.hud.indicator.x == doctest::Approx(0.0f));
    CHECK(w.hud.fadeSec == doctest::Approx(0.5f));

    nlohmann::json old = nlohmann::json::object();
    CHECK(MigrateSettings(old) == 1);
    CHECK(old["schema"] == Settings::kSchema);
}

TEST_CASE("settings: schema 1 HUD (one shared position) becomes two elements")
{
    auto v1 = nlohmann::json::parse(
        R"({ "schema": 1, "hud": { "showLine": false, "showIndicator": true, "x": 0.5, "y": 0.2, "fadeSec": 4 } })");
    auto s = v1.get<Settings>();
    CHECK(s.hud.indicator.show);
    CHECK_FALSE(s.hud.line.show);
    CHECK(s.hud.indicator.x == doctest::Approx(0.5f));
    CHECK(s.hud.line.x == doctest::Approx(0.5f));
    CHECK(s.hud.indicator.y == doctest::Approx(0.2f));
    CHECK(s.hud.line.y > s.hud.indicator.y);  // still one row below, as schema 1 drew it
    CHECK(s.hud.line.scale == doctest::Approx(1.0f));
    CHECK(s.hud.fadeSec == doctest::Approx(4.0f));

    nlohmann::json again = s;
    CHECK(again["schema"] == 2);
    CHECK_FALSE(again["hud"].contains("showLine"));
    CHECK(again["hud"]["line"]["show"] == false);
}

TEST_CASE("recital JSON matches the plan's data model")
{
    const auto j = nlohmann::json::parse(R"({
      "id": "b1f3c2", "name": "Fish Mode", "aliases": ["fish form"],
      "steps": [
        { "kind": "cast", "form": { "plugin": "Skyrim.esm", "id": "0x000AAAAA" }, "skipIfActiveSec": 30, "undo": "dispel" },
        { "kind": "cast", "form": { "plugin": "SomeSpellPack.esp", "id": "0x000812" }, "skipIfActiveSec": 0, "undo": "recast" },
        { "kind": "consume", "form": { "plugin": "Skyrim.esm", "id": "0x000BBBBB" }, "skipIfActiveSec": 60, "undo": "dispel" },
        { "kind": "outfit", "outfit": "swim-gear", "undo": "restoreOutfit" }
      ],
      "castMode": "quick", "magickaPolicy": "castWhatFits",
      "afterRun": { "restoreHands": true, "equip": null },
      "onStagger": "pause", "stepGapMs": 350, "order": "asRecorded"
    })");
    auto r = j.get<Recital>();
    CHECK(r.name == "Fish Mode");
    REQUIRE(r.steps.size() == 4);
    CHECK(r.steps[0].form.id == 0xAAAAA);
    CHECK(r.steps[0].skipIfActiveSec == doctest::Approx(30));
    CHECK(r.steps[1].undo == UndoMethod::Recast);
    CHECK(r.steps[2].kind == StepKind::Consume);
    CHECK(r.steps[3].outfit == "swim-gear");
    CHECK(r.steps[3].undo == UndoMethod::RestoreOutfit);
    CHECK_FALSE(r.afterRun.equip);
    nlohmann::json again = r;
    CHECK(again.get<Recital>().steps == r.steps);
    CHECK(again["afterRun"]["equip"].is_null());

    r.afterRun.equip = Loadout{ F(1), F(2), std::nullopt };
    nlohmann::json withLoadout = r;
    auto r2 = withLoadout.get<Recital>();
    REQUIRE(r2.afterRun.equip);
    CHECK(*r2.afterRun.equip->right == F(2));
    CHECK_FALSE(r2.afterRun.equip->voice);
}

TEST_CASE("co-save records round trip, reject bad versions and bad data")
{
    CharacterData d;
    Recital r;
    r.id = "abc123";
    r.name = "Buffs";
    r.steps = { { StepKind::Cast, F(0x5AD5C), {}, 30, UndoMethod::Dispel, "Oakflesh" } };
    d.recitals.push_back(r);
    Outfit o;
    o.id = "o1";
    o.name = "Town";
    o.pieces = { Armor(1, kBodySlotMask, "temper=1.2") };
    d.outfits.push_back(o);
    d.ledger.Add("abc123", { StepKind::Cast, F(0x5AD5C), UndoMethod::Dispel, { { F(0x5AD5C), 7, 12.5f, 60 } }, {} });
    d.previousOutfits.push_back({ Armor(9, kBodySlotMask) });

    CharacterData back;
    REQUIRE(persist::DecodeCharacter(persist::EncodeCharacter(d), persist::kCharacterVersion, back));
    REQUIRE(persist::DecodeLedger(persist::EncodeLedger(d), persist::kLedgerVersion, back));
    CHECK(back.recitals.size() == 1);
    CHECK(back.recitals[0].steps == r.steps);
    CHECK(back.outfits[0].pieces[0].fingerprint == "temper=1.2");
    const auto* run = back.ledger.Find("abc123");
    REQUIRE(run);
    REQUIRE(run->entries[0].instances.size() == 1);
    CHECK(run->entries[0].instances[0].elapsed == doctest::Approx(12.5f));
    CHECK(run->entries[0].instances[0].token == 0);  // tokens are per session
    CHECK(back.previousOutfits.size() == 1);

    std::string err;
    CHECK_FALSE(persist::DecodeCharacter("{}", 99, back, &err));
    CHECK(err.find("version") != std::string::npos);
    CHECK_FALSE(persist::DecodeCharacter("not json", 1, back, &err));
    CHECK(persist::kRecordCharacter == 0x54564B52u);  // 'TVKR'
}

TEST_CASE("library and aliases files")
{
    persist::Library lib;
    Recital r;
    r.id = "x";
    r.name = "Water";
    lib.recitals.push_back(r);
    nlohmann::json j = lib;
    CHECK(j["schema"] == 1);
    CHECK(j.get<persist::Library>().recitals[0].name == "Water");

    AliasTable a{ { "skyrim.esm|0x01C789", { "fire orb", "fireball" } } };
    auto back = persist::AliasesFromJson(persist::AliasesToJson(a));
    CHECK(back == a);
    CHECK(persist::AliasesFromJson(nlohmann::json::parse("[1,2]")).empty());
}

TEST_CASE("atomic file writes keep a backup and recover from a corrupt file")
{
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "tinvaak_test_atomic";
    fs::remove_all(dir);
    const auto file = dir / "settings.json";
    REQUIRE(persist::WriteFileAtomic(file, R"({"a":1})"));
    REQUIRE(persist::WriteFileAtomic(file, R"({"a":2})"));
    CHECK(persist::ReadFile(file) == std::optional<std::string>(R"({"a":2})"));
    auto bak = file;
    bak += ".bak";
    CHECK(persist::ReadFile(bak) == std::optional<std::string>(R"({"a":1})"));
    CHECK_FALSE(fs::exists(dir / "settings.json.tmp"));
    // A corrupt main file falls back to the backup.
    REQUIRE(persist::WriteFileAtomic(file, "{ broken"));
    auto j = persist::ReadJsonFile(file);
    REQUIRE(j);
    CHECK((*j)["a"] == 2);
    fs::remove_all(dir);
}

TEST_CASE("recognition log keeps the newest 200 and formats entries")
{
    RecognitionLog log;
    for (int i = 0; i < 250; ++i) {
        LogEntry e;
        e.unixMs = 1'800'000'000'000 + i;
        e.heard = { { "fireball", 0.9f } };
        e.accepted = i % 2 == 0;
        e.command = "Fireball, right hand";
        e.reason = "below threshold";
        log.Add(e);
    }
    auto snap = log.Snapshot();
    REQUIRE(snap.size() == RecognitionLog::kCapacity);
    CHECK(snap.front().unixMs == 1'800'000'000'000 + 249);
    log.SetResult(1'800'000'000'000 + 249, "ok");
    CHECK(log.Snapshot().front().result == "ok");
    const auto line = RecognitionLog::Format(log.Snapshot().front());
    CHECK(line.find("\"fireball\"") != std::string::npos);
    CHECK(line.find("=> ok") != std::string::npos);
    CHECK(log.Export().size() > 1000);
}
