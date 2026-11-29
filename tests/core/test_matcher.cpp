// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include <chrono>

#include "core/match/matcher.h"
#include "sample_vocab.h"

using namespace tvk;
using namespace tvk::test;

namespace {

MatchResult M(const Vocabulary& v, std::string text, MatchSettings s = {}, const CommandWords& w = CommandWords{})
{
    return Match({ Hypothesis{ std::move(text), 1.0f } }, v, w, s);
}

std::string Target(const MatchResult& r) { return r.command && r.command->target ? r.command->target->display : ""; }

}  // namespace

TEST_CASE("vocabulary: short forms, aliases, exclusions, clashes, bias phrases")
{
    CHECK(Vocabulary::ShortForms("Apocalypse: Ash Shell") == std::vector<std::string>{ "ash shell" });
    CHECK(Vocabulary::ShortForms("[Apoc] Ash Shell") == std::vector<std::string>{ "ash shell" });
    CHECK(Vocabulary::ShortForms("Fireball").empty());

    AliasTable aliases{ { "skyrim.esm|0x01C789", { "fire orb" } } };
    auto v = SampleVocabulary(aliases, { "skyrim.esm|0x02B96B" });
    const auto* fireball = v.Find("skyrim.esm|0x01C789");
    REQUIRE(fireball);
    CHECK(std::ranges::find(fireball->spoken, "fire orb") != fireball->spoken.end());
    CHECK_FALSE(v.Find("skyrim.esm|0x02B96B"));  // Frostbite excluded
    const auto* ash = v.Find("apocalypse - magic of skyrim.esp|0x000AB1");
    REQUIRE(ash);
    CHECK(std::ranges::find(ash->spoken, "ash shell") != ash->spoken.end());

    auto bias = v.BiasPhrases();
    CHECK(std::ranges::find(bias, "fus ro dah") != bias.end());
    CHECK(std::ranges::find(bias, "steel sword") != bias.end());
    // Aliases are matched but never handed to the recognizer as hints.
    CHECK(std::ranges::find(bias, "fire orb") == bias.end());
    CHECK(M(v, "cast fire orb").accepted);

    // Same name on two kinds one phrase could reach is reported as a clash.
    Vocabulary c;
    c.Add(E(EntryKind::Spell, "Oakflesh", 1));
    c.Add(E(EntryKind::Power, "Oakflesh", 2));
    c.Finalize({}, {});
    REQUIRE(c.Clashes().size() == 1);
    CHECK(c.Clashes()[0].spoken == "oakflesh");

    // A spell (said bare) and a potion effect (said after "drink") never compete.
    Vocabulary w;
    w.Add(E(EntryKind::Spell, "Waterwalking", 3));
    w.Add(E(EntryKind::Effect, "Waterwalking", 4));
    w.Finalize({}, {});
    CHECK(w.Clashes().empty());

    // Trailing brackets give a short form: "Waterskin (Full)" -> "waterskin".
    CHECK(Vocabulary::ShortForms("Waterskin (Full)") == std::vector<std::string>{ "waterskin" });
    CHECK(Vocabulary::ShortForms("Ash Shell [Apoc]") == std::vector<std::string>{ "ash shell" });
}

TEST_CASE("matcher: leading words of a name after a command word; on self by default")
{
    Vocabulary v;
    v.Add(E(EntryKind::Spell, "Ebonyflesh on Self", 0x801));
    v.Add(E(EntryKind::Spell, "Ebonyflesh on Target", 0x802));
    v.Add(E(EntryKind::Spell, "Frostbite on Target", 0x803));
    v.Add(E(EntryKind::Spell, "Lesser Ward", 0x804));
    v.Add(E(EntryKind::Spell, "Lesser Fireball", 0x805));
    v.Add(E(EntryKind::Spell, "Healing", 0x806));
    v.Add(E(EntryKind::Spell, "Healing Hands", 0x807));
    v.Add(E(EntryKind::Weapon, "Iron Dagger", 0x808));
    VocabEntry lydia = E(EntryKind::Follower, "Lydia", 0x809);
    lydia.key = "follower:skyrim.esm|0x000809";
    v.Add(lydia);
    v.Finalize({}, {});

    // What Michael said in Ultra: "Cast Ebonyflesh" means the self version.
    auto r = M(v, "cast ebonyflesh");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastSpell);
    CHECK(Target(r) == "Ebonyflesh on Self");
    r = M(v, "cast ebony flesh on both");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Ebonyflesh on Self");
    CHECK(r.command->hand == Hand::Both);
    r = M(v, "equip ebonyflesh left");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Ebonyflesh on Self");
    r = M(v, "equip ebonyflesh dual");  // "dual" is one of the forms of "both"
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Ebonyflesh on Self");
    CHECK(r.command->hand == Hand::Both);

    // Saying the ending picks it; casting on a follower means the target version.
    CHECK(Target(M(v, "cast ebonyflesh on target")) == "Ebonyflesh on Target");
    r = M(v, "cast ebonyflesh on lydia");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastOnFollower);
    CHECK(Target(r) == "Ebonyflesh on Target");
    // With only one version, the leading words mean that one.
    CHECK(Target(M(v, "cast frostbite")) == "Frostbite on Target");

    // A whole name beats another name's leading words.
    CHECK(Target(M(v, "cast healing")) == "Healing");
    // Two names that start the same way: no guess.
    CHECK_FALSE(M(v, "cast lesser").accepted);
    // A bare word needs the whole name, so chatter doesn't equip things, except that a bare name
    // may leave off "on self" ("Silent Steps", as Michael said it in Ultra).
    CHECK_FALSE(M(v, "iron").accepted);
    CHECK_FALSE(M(v, "lesser").accepted);
    r = M(v, "ebonyflesh");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipSpell);
    CHECK(Target(r) == "Ebonyflesh on Self");
    CHECK(Target(M(v, "ebonyflesh left")) == "Ebonyflesh on Self");
    CHECK(Target(M(v, "frostbite")) == "Frostbite on Target");
}

TEST_CASE("matcher: what Michael's open-mic play turned up")
{
    Vocabulary v;
    v.Add(E(EntryKind::Spell, "Waterwalking", 0xA01));
    v.Add(E(EntryKind::Spell, "Featherwalking", 0xA02));
    v.Add(E(EntryKind::Spell, "Waterbreathing", 0xA03));
    v.Add(E(EntryKind::Spell, "Candlelight", 0xA04));
    v.Add(E(EntryKind::Spell, "Magelight", 0xA05));
    v.Add(E(EntryKind::Spell, "Fireball", 0xA06));
    v.Add(E(EntryKind::Spell, "Firebolt", 0xA07));
    v.Add(E(EntryKind::Spell, "Fiery Grasp", 0xA08));
    v.Add(E(EntryKind::Spell, "Dispel on Self", 0xA09));
    v.Add(E(EntryKind::Spell, "Dispel Magic", 0xA0A));
    v.Add(E(EntryKind::Spell, "Silent Steps on Self", 0xA0B));
    v.Add(E(EntryKind::Spell, "Silent Steps on Target", 0xA0C));
    VocabEntry mask = E(EntryKind::Armor, "Moon Monk's Mask - Nahfahlaar's Flame", 0xA0D);
    mask.extraForms = { "Mask of the Flame Monk (2.5)" };  // his own name for that copy
    v.Add(mask);
    VocabEntry iiz = E(EntryKind::Dovahzul, "Ice Form", 0xA0E);
    iiz.key += "#1";
    iiz.words = 1;
    iiz.extraForms = { "Iiz" };
    v.Add(iiz);
    v.Finalize({}, {});

    // "Waterwalking" and "Featherwalking" agree only in their alternate sound codes: not close.
    auto r = M(v, "dispel waterwalking");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EndSpell);
    CHECK(Target(r) == "Waterwalking");
    CHECK(r.margin > MatchSettings{}.margin);  // it was 0.016
    r = Match({ { "dispel waterwalking", 0.5f }, { "dispel water walking", 0.6f } }, v, CommandWords{}, MatchSettings{});
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Waterwalking");
    CHECK(Target(M(v, "dispel candlelight")) == "Candlelight");

    // The recognizer writes "end" as "in" and "dual" as "do": both still count.
    r = M(v, "in the candlelight");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EndSpell);
    r = M(v, "fiery grasp do");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Both);
    r = M(v, "fireball do");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Fireball");
    CHECK(r.command->hand == Hand::Both);
    // ...but those are never recognizer hints.
    const auto hints = CommandWords{}.AllForms();
    CHECK(std::ranges::find(hints, "do") == hints.end());
    CHECK(std::ranges::find(hints, "in") == hints.end());

    // A bare paired name means its self version.
    r = M(v, "silent steps");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Silent Steps on Self");

    // A copy's own name works without its trailing "(2.5)".
    r = M(v, "equip mask of the flame monk");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Moon Monk's Mask - Nahfahlaar's Flame");

    // Requiem gives a "Dispel Waterwalking" power while Waterwalking is on. Saying that is "dispel"
    // + Waterwalking and the power's name, both exactly: the command word wins, and ends it.
    v.Add(E(EntryKind::Power, "Dispel Waterwalking", 0xA0F, "Requiem - Magic Redone.esp"));
    v.Finalize({}, {});
    r = Match({ { "dispel waterwalking", 0.6f }, { "dispel water rocking", 0.5f } }, v, CommandWords{}, MatchSettings{});
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EndSpell);
    CHECK(Target(r) == "Waterwalking");
    // Without "dispel" among the end words, the words are only the power's name.
    CommandWords endOnly;
    endOnly.SetForms(Word::End, { "end" });
    r = M(v, "dispel waterwalking", {}, endOnly);
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipPower);
    CHECK(M(v, "end waterwalking").command->kind == CommandKind::EndSpell);

    // The "and" a breath leaves after a command is noise, whatever the plain decode made of it.
    r = Match({ { "and", 0.4f }, { "iiz", 0.3f } }, v, CommandWords{}, MatchSettings{});
    CHECK_FALSE(r.accepted);
    CHECK(r.reason == "noise");
    CHECK_FALSE(M(v, "but").accepted);
    CHECK(M(v, "iiz").accepted);
}

TEST_CASE("matcher: recognizer slips from Michael's voice test")
{
    Vocabulary v;
    v.Add(E(EntryKind::Spell, "Draining Shroud", 0x901));
    v.Add(E(EntryKind::Spell, "Ice Armor", 0x902));
    v.Add(E(EntryKind::Spell, "Inferno", 0x903));
    v.Add(E(EntryKind::Spell, "Fury", 0x904));
    v.Add(E(EntryKind::Power, "Fire Weapon", 0x905));
    v.Add(E(EntryKind::Weapon, "Wand of Fire Rune", 0x906));
    v.Add(E(EntryKind::Armor, "Moon Monk's Mask", 0x907));
    v.Add(E(EntryKind::Armor, "Ring of Major Health", 0x908));
    v.Add(E(EntryKind::Effect, "Resist Magic", 0x909));
    v.Add(E(EntryKind::Effect, "Restore Magicka", 0x90A));
    v.Add(E(EntryKind::Poison, "Poison of Damage Magicka (Remarkable)", 0x90B));
    v.Add(E(EntryKind::Poison, "Poison of Damage Magicka Regeneration (Good)", 0x90C));
    v.Finalize({}, {});

    // A mangled first word still counts as the command word it is closest to.
    auto r = M(v, "a quick draining shroud right");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Draining Shroud");
    CHECK(r.command->hand == Hand::Right);
    CHECK(Target(M(v, "with a quick ice armor left")) == "Ice Armor");
    // ...but never as an opposite: a clear "equip" isn't "unequip", nor "unequiped" "equip".
    r = M(v, "equip moon monks mask");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipItem);
    r = M(v, "unequiped ring of major health");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::UnequipItem);

    // A command word run into the name, and a doubled word.
    r = M(v, "casinferno");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastSpell);
    CHECK(Target(r) == "Inferno");
    r = M(v, "drink drink resist magic");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Resist Magic");

    // A strict reading ("end fury") that can't reach its own bar doesn't block a plain one.
    r = M(v, "wand of fire room");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Wand of Fire Rune");

    // An exact transcript wins even when the decoder rated it low and another hypothesis higher.
    r = Match({ { "apply poison of damage magicka right", 0.09f }, { "apply poison of damage magic a right", 0.86f } }, v,
              CommandWords{}, MatchSettings{});
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Poison of Damage Magicka (Remarkable)");
}

TEST_CASE("matcher: stays fast with a full modded vocabulary")
{
    // About the size of Michael's LoreRim character (505 entries), most with two or three words.
    Vocabulary v;
    const char* first[] = { "Ebony", "Iron", "Stone", "Oak", "Frost", "Fire", "Shock", "Lesser", "Greater", "Steel",
                            "Glass", "Daedric", "Elven", "Dwarven", "Orcish", "Leather", "Hide", "Scaled", "Minor", "Major" };
    const char* second[] = { "Flesh", "Ward", "Bolt", "Cloak", "Rune", "Sword", "Dagger", "Shield", "Bow", "Armor",
                             "Helmet", "Boots", "Gauntlets", "Potion", "Spike", "Storm", "Blade", "Mace", "Axe", "Hammer",
                             "Arrow", "Ring", "Necklace", "Spear", "Staff" };
    const char* third[] = { "", " on Self", " on Target" };
    std::uint32_t id = 0x1000;
    for (const auto* a : first) {
        for (const auto* b : second) {
            const auto name = std::string(a) + " " + b + third[id % 3];
            v.Add(E(id % 2 ? EntryKind::Spell : EntryKind::Weapon, name, id));
            ++id;
        }
    }
    v.Finalize({}, {});
    REQUIRE(v.Entries().size() == 500);
    const auto start = std::chrono::steady_clock::now();
    for (const char* said : { "cast ebony flesh on self both", "equip steel sword left", "cast frost bolt",
                              "had been flesh on himself both", "what are you doing tonight" }) {
        (void)M(v, said);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 5.0;
    MESSAGE("average match time with 500 entries: " << ms << " ms");
    CHECK(ms < 250.0);
    CHECK(Target(M(v, "equip steel sword left")) == "Steel Sword");  // a weapon in this data
}

TEST_CASE("matcher: drink and eat take potions and food-flagged drinks")
{
    Vocabulary v;
    v.Add(E(EntryKind::Food, "Waterskin (Full)", 0x801));
    v.Add(E(EntryKind::Food, "Nord Mead", 0x34C5E));
    v.Add(E(EntryKind::Potion, "Potion of Minor Healing", 0x39BE4));
    v.Finalize({}, {});
    auto r = M(v, "drink waterskin");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::DrinkPotion);
    CHECK(Target(r) == "Waterskin (Full)");
    r = M(v, "eat waterskin");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Eat);
    r = M(v, "drink nord mead");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Nord Mead");
    r = M(v, "eat potion of minor healing");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Potion of Minor Healing");
}

TEST_CASE("matcher: bare spell names and hands")
{
    auto v = SampleVocabulary();
    auto r = M(v, "Fireball");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipSpell);
    CHECK(Target(r) == "Fireball");
    CHECK_FALSE(r.command->hand);

    r = M(v, "fireball left");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Left);
    r = M(v, "flames both");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Both);
    r = M(v, "healing offhand");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Left);
    r = M(v, "oak flesh");  // split word from the recognizer
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Oakflesh");
    r = M(v, "ash shell");  // automatic short form
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Apocalypse: Ash Shell");
}

TEST_CASE("matcher: cast, hold, release, follower casts")
{
    auto v = SampleVocabulary();
    auto r = M(v, "cast oakflesh");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastSpell);

    r = M(v, "cast close wounds on lydia");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastOnFollower);
    REQUIRE(r.command->follower);
    CHECK(r.command->follower->display == "Lydia");
    CHECK(r.command->follower->handle == 0x1234);

    r = M(v, "healing lydia");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastOnFollower);

    r = M(v, "hold flames right");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::HoldSpell);
    CHECK(r.command->hand == Hand::Right);

    r = M(v, "release");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Release);
}

TEST_CASE("matcher: shouts by words, shouts and powers by name")
{
    auto v = SampleVocabulary();
    auto r = M(v, "fus");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Shout);
    CHECK(r.command->target->words == 1);

    r = M(v, "fus ro dah");
    REQUIRE(r.accepted);
    CHECK(r.command->target->words == 3);
    r = M(v, "fus row da");  // as a recognizer might write it
    REQUIRE(r.accepted);
    CHECK(r.command->target->words == 3);
    r = M(v, "wuld nah");
    REQUIRE(r.accepted);
    CHECK(r.command->target->display == "Whirlwind Sprint");
    CHECK(r.command->target->words == 2);

    r = M(v, "unrelenting force");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipShout);

    r = M(v, "dragonskin");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipPower);
    r = M(v, "cast dragonskin");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::UsePower);
}

TEST_CASE("matcher: items, potions, food, poisons, scrolls, torch")
{
    auto v = SampleVocabulary();
    auto r = M(v, "steel sword");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipItem);
    r = M(v, "equip hunting bow");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Hunting Bow");
    r = M(v, "iron dagger left");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Left);
    r = M(v, "unequip steel shield");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::UnequipItem);
    r = M(v, "equip steel helmet");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Steel Helmet");
    r = M(v, "torch");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Torch);
    r = M(v, "drink restore health");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::DrinkEffect);
    r = M(v, "drink potion of minor healing");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::DrinkPotion);
    r = M(v, "eat vegetable soup");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Eat);
    r = M(v, "apply paralysis poison right");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::ApplyPoison);
    CHECK(r.command->hand == Hand::Right);
    r = M(v, "cast scroll of fireball");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastScroll);
    r = M(v, "scroll of fireball");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipScroll);
}

TEST_CASE("matcher: outfits, recitals and fixed commands")
{
    auto v = SampleVocabulary();
    struct Case {
        const char* said;
        CommandKind kind;
    };
    const Case cases[] = {
        { "town clothes", CommandKind::WearOutfit },
        { "wear town clothes", CommandKind::WearOutfit },
        { "previous outfit", CommandKind::PreviousOutfit },
        { "save outfit", CommandKind::SaveOutfit },
        { "clear hands", CommandKind::ClearHands },
        { "fish mode", CommandKind::RunRecital },
        { "halt", CommandKind::Halt },
        { "end fish mode", CommandKind::EndRecital },
        { "end featherfall", CommandKind::EndSpell },
        { "begin recital", CommandKind::BeginRecital },
        { "seal recital", CommandKind::SealRecital },
        { "tinvaak rest", CommandKind::Pause },
        { "tinvaak listen", CommandKind::Resume },
    };
    for (const auto& c : cases) {
        CAPTURE(c.said);
        auto r = M(v, c.said);
        REQUIRE(r.accepted);
        CHECK(r.command->kind == c.kind);
    }
}

TEST_CASE("matcher: free text names for seal recital and save outfit")
{
    auto v = SampleVocabulary();
    auto r = M(v, "seal recital as morning routine");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::SealRecital);
    CHECK(r.command->freeText == "morning routine");
    CHECK(r.command->Describe() == "Seal recital as Morning Routine");
    r = M(v, "save outfit as swim gear");
    REQUIRE(r.accepted);
    CHECK(r.command->freeText == "swim gear");
}

TEST_CASE("matcher: rejects chatter and far-off names")
{
    auto v = SampleVocabulary();
    for (const char* chatter : { "what are you doing tonight", "okay let me check the map", "uh huh",
                                 "i think we should go north", "the weather is nice", "pass me the salt please",
                                 "did you see that dragon", "hold on a second" }) {
        CAPTURE(chatter);
        CHECK_FALSE(M(v, chatter).accepted);
    }
    CHECK_FALSE(M(v, "").accepted);
}

TEST_CASE("matcher: verbs win over clash order; clash order settles ties")
{
    Vocabulary v;
    v.Add(E(EntryKind::Spell, "Oakflesh", 1));
    v.Add(E(EntryKind::Power, "Oakflesh", 2));
    VocabEntry r;
    r.kind = EntryKind::Recital;
    r.display = "Oakflesh";
    r.key = "recital:x";
    v.Add(r);
    v.Finalize({}, {});
    auto bare = M(v, "oakflesh");
    REQUIRE(bare.accepted);
    CHECK(bare.command->kind == CommandKind::RunRecital);  // recital first
    auto cast = M(v, "cast oakflesh");
    REQUIRE(cast.accepted);
    CHECK(cast.command->kind == CommandKind::CastSpell);  // spell before power
}

TEST_CASE("matcher: thresholds, margin, strict commands, push-to-talk")
{
    auto v = SampleVocabulary();
    MatchSettings strict;
    strict.acceptThreshold = 0.99;
    CHECK_FALSE(M(v, "fire bawl", strict).accepted);
    MatchSettings ptt = strict;
    ptt.pushToTalk = true;
    ptt.pushToTalkRelief = 0.3;
    CHECK(M(v, "fire bawl", ptt).accepted);

    // "end" needs a stricter match than a bare name.
    MatchSettings s;
    auto r = M(v, "end feather fall", s);
    CHECK(r.threshold == doctest::Approx(s.acceptThreshold + s.strictBonus));

    // Two equally close spells: ambiguous.
    Vocabulary amb;
    amb.Add(E(EntryKind::Spell, "Fire Bolt", 1));
    amb.Add(E(EntryKind::Spell, "Fire Bold", 2));
    amb.Finalize({}, {});
    auto a = M(amb, "fire bolt");
    CHECK(a.accepted);  // exact match beats the near one by a margin
    auto b = M(amb, "fire boled");
    CHECK_FALSE(b.accepted);
    CHECK(b.top.size() == 2);
}

TEST_CASE("matcher: only resume while paused; n-best picks the better hypothesis")
{
    auto v = SampleVocabulary();
    MatchSettings paused;
    paused.onlyResume = true;
    CHECK_FALSE(Match({ { "fireball", 1.0f } }, v, CommandWords{}, paused).accepted);
    auto r = Match({ { "tinvaak listen", 1.0f } }, v, CommandWords{}, paused);
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Resume);

    auto n = Match({ { "fire bowl lift", 0.6f }, { "fireball left", 0.5f } }, v, CommandWords{}, MatchSettings{});
    REQUIRE(n.accepted);
    CHECK(Target(n) == "Fireball");
    CHECK(n.command->hand == Hand::Left);
}

TEST_CASE("matcher: renamed command words")
{
    auto v = SampleVocabulary();
    CommandWords w;
    w.SetForms(Word::Cast, { "invoke", "Cast" });
    auto r = M(v, "invoke fireball", {}, w);
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastSpell);
    w.SetForms(Word::Cast, {});  // empty restores the default
    CHECK(w.Forms(Word::Cast) == CommandWords::Defaults(Word::Cast));
}

TEST_CASE("matcher: leading and trailing filler words are skipped with a small penalty")
{
    auto v = SampleVocabulary();
    auto r = M(v, "the fireball");
    REQUIRE(r.accepted);
    CHECK(Target(r) == "Fireball");
    CHECK(r.score < 1.0);
    r = M(v, "and to cast oakflesh");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::CastSpell);
    r = M(v, "fireball left please");
    REQUIRE(r.accepted);
    CHECK(r.command->hand == Hand::Left);
    // "an" is not a filler: "an equip" is usually a misheard "unequip".
    r = M(v, "un equip steel shield");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::UnequipItem);
}

TEST_CASE("vocabulary: Dovahzul sound-alikes")
{
    CHECK(Vocabulary::DovahzulSoundAlike("zun haal viik") == "zun hal veek");
    CHECK(Vocabulary::DovahzulSoundAlike("fus ro dah") == "fus ro da");
    CHECK(Vocabulary::DovahzulSoundAlike("feim zii gron") == "feim zee gron");
    CHECK(Vocabulary::DovahzulSoundAlike("fus").empty());
    auto v = SampleVocabulary();
    auto r = M(v, "fus ro da");
    REQUIRE(r.accepted);
    CHECK(r.command->target->words == 3);
}

TEST_CASE("vocabulary: dragon-script word names decode to Latin")
{
    // As stored in Skyrim.esm, Dawnguard.esm and Dragonborn.esm (English strings).
    CHECK(Vocabulary::DecodeDragonScript("D4") == "Dah");
    CHECK(Vocabulary::DecodeDragonScript("K1n") == "Kaan");
    CHECK(Vocabulary::DecodeDragonScript("F2m") == "Feim");
    CHECK(Vocabulary::DecodeDragonScript("V3k") == "Viik");
    CHECK(Vocabulary::DecodeDragonScript("3z") == "Iiz");
    CHECK(Vocabulary::DecodeDragonScript("4") == "Ah");
    CHECK(Vocabulary::DecodeDragonScript("D6") == "Dur");
    CHECK(Vocabulary::DecodeDragonScript("N7") == "Nir");
    CHECK(Vocabulary::DecodeDragonScript("T8r") == "Toor");
    CHECK(Vocabulary::DecodeDragonScript("M9") == "Mey");
    CHECK(Vocabulary::DecodeDragonScript("Sh1n") == "Shaan");
    CHECK(Vocabulary::DecodeDragonScript("Fus") == "Fus");
    CHECK(Vocabulary::DecodeDragonScript("Call Of The Wild") == "Call Of The Wild");
}

TEST_CASE("vocabulary: shouts by the English meaning of their words, giving way to other names")
{
    Vocabulary v;
    v.Add(E(EntryKind::Spell, "Fear", 0x04DEEA));
    v.Add(E(EntryKind::Shout, "Animal Allegiance", 0x05D16C));
    auto dov = [&](std::string shout, std::uint32_t id, int words, std::string said, std::string english) {
        auto e = Dov(std::move(shout), id, words, std::move(said));
        e.weakForms = { std::move(english) };
        v.Add(std::move(e));
    };
    dov("Unrelenting Force", 0x013E07, 1, "fus", "Force");
    dov("Unrelenting Force", 0x013E07, 2, "fus ro", "Force Balance");
    dov("Unrelenting Force", 0x013E07, 3, "fus ro dah", "Force Balance Push");
    dov("Dismay", 0x03CD34, 1, "faas", "Fear");                       // the Fear spell keeps "fear"
    dov("Animal Allegiance", 0x05D16C, 2, "raan mir", "Animal Allegiance");  // the shout's name equips
    dov("Shout A", 0x000801, 1, "aaa", "Storm");                      // two shouts, one English word:
    dov("Shout B", 0x000802, 1, "bbb", "Storm");                      // neither keeps it
    v.Finalize({}, {});

    auto r = M(v, "force balance push");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::Shout);
    CHECK(r.command->target->words == 3);
    r = M(v, "force");
    REQUIRE(r.accepted);
    CHECK(r.command->target->words == 1);
    r = M(v, "fear");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipSpell);
    r = M(v, "animal allegiance");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::EquipShout);
    for (const auto& e : v.Entries()) {
        CHECK(std::ranges::find(e.spoken, "storm") == e.spoken.end());
    }
    CHECK(v.Clashes().empty());
    // The English forms are hints for the recognizer too.
    const auto hints = v.BiasPhrases();
    CHECK(std::ranges::find(hints, "force balance") != hints.end());
}

namespace {

Vocabulary HoldVocabulary()
{
    Vocabulary v;
    auto flames = E(EntryKind::Spell, "Flames", 0x012FCD);
    flames.concentration = true;
    auto accelerate = E(EntryKind::Spell, "Accelerate on Self", 0x000901, "Requiem.esp");
    accelerate.concentration = false;
    v.Add(flames);
    v.Add(accelerate);
    v.Finalize({}, {});
    return v;
}

}  // namespace

TEST_CASE("matcher: hold takes only concentration spells")
{
    const auto v = HoldVocabulary();
    auto r = M(v, "hold flames both");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::HoldSpell);
    // From Michael's play: a stray word read as "hold" before a spell that can't be held.
    r = M(v, "hold accelerate both");
    if (r.command) CHECK(r.command->kind != CommandKind::HoldSpell);
}

TEST_CASE("matcher: maintain takes a spell and a hand")
{
    const auto v = HoldVocabulary();
    auto r = M(v, "maintain accelerate on self both");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::MaintainSpell);
    CHECK(r.command->hand == Hand::Both);
    r = M(v, "keep up accelerate");
    REQUIRE(r.accepted);
    CHECK(r.command->kind == CommandKind::MaintainSpell);
}
