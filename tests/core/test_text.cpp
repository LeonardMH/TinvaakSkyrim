// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include "core/match/similarity.h"
#include "core/model/form_ref.h"
#include "core/text/normalize.h"

using namespace tvk;

TEST_CASE("normalize: case, punctuation, apostrophes, spacing")
{
    CHECK(text::Normalize("  Fus   Ro  DAH!! ") == "fus ro dah");
    CHECK(text::Normalize("Ancestor's Wrath") == "ancestors wrath");
    CHECK(text::Normalize("Ancestor\xE2\x80\x99s Wrath") == "ancestors wrath");  // curly apostrophe
    CHECK(text::Normalize("Apocalypse: Ash-Shell") == "apocalypse ash shell");
    CHECK(text::Normalize("") == "");
    CHECK(text::Normalize("!!!") == "");
}

TEST_CASE("normalize: accents fold to ASCII")
{
    CHECK(text::Normalize("D\xC3\xA6mon Br\xC3\xBC" "ck") == "daemon bruck");  // Dæmon Brück
    CHECK(text::Normalize("Se\xC3\xB1or") == "senor");
}

TEST_CASE("normalize: numbers and roman numerals")
{
    CHECK(text::Normalize("New recital 2") == "new recital two");
    CHECK(text::Normalize("Fireball II") == "fireball two");
    CHECK(text::Normalize("II") == "ii");  // a roman numeral first is left alone
    CHECK(text::Normalize("arrow21") == "arrow twenty one");
    CHECK(text::Normalize("105") == "one hundred five");
    CHECK(text::NumberToWords(0) == "zero");
    CHECK(text::NumberToWords(40) == "forty");
    CHECK(text::NumberToWords(1999) == "one thousand nine hundred ninety nine");
}

TEST_CASE("split and join")
{
    auto w = text::SplitWords("a bb  ccc");
    REQUIRE(w.size() == 3);
    CHECK(text::JoinWords(w) == "a bb ccc");
    CHECK(text::JoinWords(w, 1, 3, "") == "bbccc");
    CHECK(text::SplitWords("").empty());
}

TEST_CASE("edit similarity")
{
    CHECK(match::Levenshtein("kitten", "sitting") == 3);
    CHECK(match::Levenshtein("", "abc") == 3);
    CHECK(match::EditSimilarity("", "") == doctest::Approx(1.0));
    CHECK(match::EditSimilarity("abc", "abc") == doctest::Approx(1.0));
    CHECK(match::EditSimilarity("abcd", "abce") == doctest::Approx(0.75));
}

TEST_CASE("phrase similarity handles mishearings and split words")
{
    auto sim = [](const char* a, const char* b) {
        return match::PhraseSimilarity(match::MakePhrase(text::Normalize(a)), match::MakePhrase(text::Normalize(b)));
    };
    CHECK(sim("fireball", "fireball") == doctest::Approx(1.0));
    CHECK(sim("fire ball", "fireball") > 0.9);
    CHECK(sim("fus row da", "fus ro dah") > 0.85);
    CHECK(sim("oak flesh", "oakflesh") > 0.9);
    CHECK(sim("candle light", "candlelight") > 0.9);
    CHECK(sim("scroll fireball", "scroll of fireball") > 0.85);
    CHECK(sim("frostbite", "fireball") < 0.6);
    CHECK(sim("what a lovely day", "fireball") < 0.4);
    CHECK(sim("", "fireball") == doctest::Approx(0.0));
}

TEST_CASE("form refs: keys, JSON, ESL ids, case-insensitive plugins")
{
    FormRef a{ "Skyrim.esm", 0x12FCD };
    CHECK(a.Key() == "skyrim.esm|0x012FCD");
    auto b = FormRef::FromKey("Skyrim.esm|0x012fcd");
    REQUIRE(b);
    CHECK(*b == a);
    CHECK(FormRef{ "SKYRIM.ESM", 0x12FCD } == a);
    CHECK_FALSE(FormRef::FromKey("nobar"));
    CHECK_FALSE(FormRef::FromKey("x.esp|zz"));

    nlohmann::json j = FormRef{ "Light.esl", 0x812 };
    CHECK(j["plugin"] == "Light.esl");
    CHECK(j["id"] == "0x000812");
    auto back = j.get<FormRef>();
    CHECK(back.id == 0x812);
    CHECK(ParseFormId("0x000AAAAA") == 0xAAAAAu);
    CHECK_FALSE(ParseFormId("0x123456789"));
}
