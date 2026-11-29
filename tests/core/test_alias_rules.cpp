// SPDX-License-Identifier: MIT
#include <doctest/doctest.h>

#include "core/vocab/alias_rules.h"
#include "sample_vocab.h"

using namespace tvk;
using namespace tvk::test;

TEST_CASE("alias rules: what a heard phrase may become")
{
    Vocabulary v;
    VocabEntry yol = E(EntryKind::Dovahzul, "Fire Breath", 0x3F9EA);
    yol.key = "skyrim.esm|0x03F9EA#2";
    yol.words = 2;
    yol.extraForms = { "yol toor" };
    v.Add(yol);
    v.Add(E(EntryKind::Spell, "Fireball", 0x1C789));
    v.Finalize({}, {});
    const CommandWords words;
    const std::string key = "skyrim.esm|0x03F9EA#2";

    // From Michael's voice test: a phrase the recognizer wrote for "Yol Toor" is fine.
    CHECK(AliasProblem("GAUL TOUR", key, v, words).empty());
    CHECK(AliasProblem("the old tortual", key, v, words).empty());
    CHECK(AliasProblem("bookcry", key, v, words).empty());  // one word, but not an everyday one
    // One everyday or very short word would fire whenever someone says just that.
    CHECK_FALSE(AliasProblem("brown", key, v, words).empty());
    CHECK_FALSE(AliasProblem("these", key, v, words).empty());
    CHECK_FALSE(AliasProblem("abo", key, v, words).empty());
    // A command word in front, or another name, never.
    CHECK_FALSE(AliasProblem("cast gaul tour", key, v, words).empty());
    CHECK_FALSE(AliasProblem("fireball", key, v, words).empty());
    CHECK_FALSE(AliasProblem("", key, v, words).empty());
    // A trailing hand word is no part of the name.
    CHECK(AliasText("Gaul Tour left", words) == "gaul tour");
    CHECK(AliasText("frost elect both hands", words) == "frost elect");
    CHECK(IsCommonWord("brown"));
    CHECK_FALSE(IsCommonWord("bookcry"));
}
