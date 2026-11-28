"""Build the synthetic recognition test set manifest (spike S1, first pass).

Writes tests/harness/synthetic.json: a vocabulary like a real character's (vanilla names,
spell-pack names, shouts, items, outfits, recitals, followers), ~200 command utterances with
the command each should produce, and non-command chatter that must not trigger anything.
Each utterance is assigned three synthetic voices; tools/synth_clips.ps1 renders the WAVs.

Usage: python tools/make_synthetic_set.py [--pack-names apoc_spells.json]
  --pack-names: output of tools/esp_names.py for a spell pack (adds its spell names).
"""

from __future__ import annotations

import argparse
import json
import random
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "tests" / "harness" / "synthetic.json"

VOICES = [
    ("Microsoft David Desktop", 0), ("Microsoft Zira Desktop", 0), ("Microsoft Mark", 0),
    ("Microsoft David Desktop", 2), ("Microsoft Zira Desktop", -2), ("Microsoft Mark", 2),
    ("Microsoft Zira", 1), ("Microsoft David", -1),
]

SPELLS = ["Flames", "Frostbite", "Sparks", "Firebolt", "Ice Spike", "Lightning Bolt", "Fireball", "Ice Storm",
          "Chain Lightning", "Incinerate", "Icy Spear", "Thunderbolt", "Wall of Flames", "Fire Rune", "Frost Rune",
          "Healing", "Fast Healing", "Close Wounds", "Healing Hands", "Heal Other", "Grand Healing", "Lesser Ward",
          "Steadfast Ward", "Greater Ward", "Turn Undead", "Oakflesh", "Stoneflesh", "Ironflesh", "Ebonyflesh",
          "Dragonhide", "Candlelight", "Magelight", "Detect Life", "Waterbreathing", "Telekinesis", "Paralyze",
          "Equilibrium", "Clairvoyance", "Muffle", "Invisibility", "Fury", "Calm", "Courage", "Fear", "Pacify",
          "Frenzy", "Conjure Familiar", "Conjure Flame Atronach", "Conjure Frost Atronach", "Conjure Storm Atronach",
          "Conjure Dremora Lord", "Bound Sword", "Bound Bow", "Raise Zombie", "Reanimate Corpse", "Soul Trap",
          "Banish Daedra", "Stendarr's Aura"]
SHOUTS = [("Unrelenting Force", "fus ro dah"), ("Whirlwind Sprint", "wuld nah kest"), ("Fire Breath", "yol toor shul"),
          ("Frost Breath", "fo krah diin"), ("Become Ethereal", "feim zii gron"), ("Aura Whisper", "laas yah nir"),
          ("Slow Time", "tiid klo ul"), ("Disarm", "zun haal viik"), ("Ice Form", "iiz slen nus"),
          ("Marked for Death", "krii lun aus"), ("Call Dragon", "od ah viing"), ("Animal Allegiance", "raan mir tah"),
          ("Kyne's Peace", "kaan drem ov"), ("Dragonrend", "joor zah frul"), ("Storm Call", "strun bah qo"),
          ("Throw Voice", "zul mey gut"), ("Elemental Fury", "su grah dun"), ("Clear Skies", "lok vah koor"),
          ("Dismay", "faas ru maar"), ("Call of Valor", "hun kal zoor"), ("Cyclone", "ven gaar nos"),
          ("Drain Vitality", "gaan lah haas"), ("Soul Tear", "rii vaaz zol"), ("Bend Will", "gol hah dov"),
          ("Battle Fury", "mid vur shaan")]
POWERS = ["Dragonskin", "Ancestor's Wrath", "Battle Cry", "Histskin", "Highborn", "Command Animal",
          "Adrenaline Rush", "Voice of the Emperor", "Berserker Rage"]
WEAPONS = ["Steel Sword", "Iron Sword", "Iron Dagger", "Steel Dagger", "Hunting Bow", "Long Bow", "Daedric Bow",
           "Steel Battleaxe", "Elven Mace", "Orcish War Axe", "Glass Greatsword", "Dawnbreaker"]
SHIELDS = ["Steel Shield", "Iron Shield", "Hide Shield"]
AMMO = ["Iron Arrow", "Steel Arrow", "Ebony Arrow"]
ARMOR = ["Steel Helmet", "Hide Boots", "Fur Gauntlets", "Iron Armor"]
SCROLLS = ["Scroll of Fireball", "Scroll of Fast Healing", "Scroll of Lightning Bolt"]
POTIONS = ["Potion of Minor Healing", "Potion of Healing", "Potion of Plentiful Magicka", "Potion of Vigorous Stamina",
           "Philter of the Phantom"]
POISONS = ["Poison of Paralysis", "Weak Poison", "Deadly Poison"]
FOODS = ["Vegetable Soup", "Sweetroll", "Apple Pie", "Grilled Leeks", "Venison Stew", "Horker Stew"]
EFFECTS = ["Restore Health", "Restore Magicka", "Restore Stamina", "Fortify Destruction", "Resist Fire",
           "Waterbreathing"]
OUTFITS = ["Town Clothes", "Swim Gear", "Battle Armor", "Sneak Suit"]
RECITALS = ["Fish Mode", "Morning Routine", "Battle Buffs", "Mage Armor Set"]
FOLLOWERS = ["Lydia", "Serana", "Mjoll", "Aela", "Jenassa", "Inigo"]

CHATTER = [
    "what are you doing tonight", "okay let me check the map", "i think we should go north", "the weather is nice",
    "pass me the salt please", "did you see that dragon", "hold on a second", "that fireball was huge",
    "i need some healing honestly", "lets go fishing later", "release the hounds", "at the end of the day",
    "wear something nice tomorrow", "i want to drink some water", "clear skies today", "where did lydia go",
    "this sword is too heavy", "can you hear me now", "i'm going to grab a snack", "turn the volume down",
    "how much gold do we have", "brb two minutes", "nice shot", "oh no not again", "follow me",
    "what was that noise", "i love this music", "save the game first", "begin when you are ready",
    "that was close",
]


def key(kind: str, name: str) -> str:
    return f"{kind}:{''.join(c.lower() for c in name if c.isalnum())}"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pack-names", type=Path)
    ap.add_argument("--pack-count", type=int, default=60)
    args = ap.parse_args()
    rng = random.Random(20261127)

    vocab = []
    def add(kind, display, **extra):
        e = {"kind": kind, "display": display, "key": key(kind, display)}
        e.update(extra)
        vocab.append(e)
        return e

    spells = list(SPELLS)
    if args.pack_names:
        pack = json.loads(args.pack_names.read_text(encoding="utf-8"))
        names = sorted({r["name"] for r in pack
                        if r.get("spellType") == "spell" and " - " not in r["name"] and "<" not in r["name"]
                        and r["name"] not in SPELLS})
        rng.shuffle(names)
        spells += names[: args.pack_count]
    for s in spells:
        add("spell", s)
    for name, words in SHOUTS:
        add("shout", name)
        parts = words.split()
        for n in range(1, 4):
            add("dovahzul", name, key=key("shout", name) + f"#{n}", words=n, extraForms=[" ".join(parts[:n])])
    for p in POWERS:
        add("power", p)
    for w in WEAPONS:
        add("weapon", w, twoHanded=w in ("Hunting Bow", "Long Bow", "Daedric Bow", "Steel Battleaxe", "Glass Greatsword"))
    for s in SHIELDS:
        add("shield", s)
    for a in AMMO:
        add("ammo", a)
    add("torch", "Torch")
    for a in ARMOR:
        add("armor", a)
    for s in SCROLLS:
        add("scroll", s)
    for p in POTIONS:
        add("potion", p)
    for p in POISONS:
        add("poison", p)
    for f in FOODS:
        add("food", f)
    for e in EFFECTS:
        add("effect", e)
    for o in OUTFITS:
        add("outfit", o)
    for r in RECITALS:
        add("recital", r)
    for f in FOLLOWERS:
        add("follower", f)

    utter = []  # (text, expect)
    def u(text, kind, target=None, **extra):
        e = {"kind": kind}
        if target:
            e["target"] = target
        e.update(extra)
        utter.append((text, e))

    hands = ["left", "right", "both"]
    sample_spells = rng.sample(spells, min(70, len(spells)))
    for i, s in enumerate(sample_spells):
        k = key("spell", s)
        if i % 4 == 0:
            h = hands[i % 3]
            u(f"{s} {h}", "equipSpell", k, hand=h)
        elif i % 4 == 1:
            u(f"cast {s}", "castSpell", k)
        else:
            u(s, "equipSpell", k)
    for s, h in [("Flames", "right"), ("Healing", "left"), ("Sparks", "right"), ("Frostbite", "both")]:
        u(f"hold {s} {h}", "holdSpell", key("spell", s), hand=h)
    for s, f in [("Heal Other", "Lydia"), ("Fast Healing", "Serana"), ("Close Wounds", "Mjoll"), ("Healing Hands", "Inigo")]:
        u(f"cast {s} on {f}", "castOnFollower", key("spell", s), follower=key("follower", f))
    u("heal other lydia", "castOnFollower", key("spell", "Heal Other"), follower=key("follower", "Lydia"))
    for name, words in rng.sample(SHOUTS, 12):
        parts = words.split()
        n = rng.choice([1, 2, 3])
        u(" ".join(parts[:n]), "shout", key("shout", name) + f"#{n}", words=n)
    for name, words in SHOUTS[:4]:
        u(words, "shout", key("shout", name) + "#3", words=3)
    for name, _ in rng.sample(SHOUTS, 5):
        u(name, "equipShout", key("shout", name))
    for p in POWERS[:5]:
        u(p, "equipPower", key("power", p))
    for p in POWERS[5:8]:
        u(f"cast {p}", "usePower", key("power", p))
    for w in WEAPONS[:6]:
        u(w, "equipItem", key("weapon", w))
    u("iron dagger left", "equipItem", key("weapon", "Iron Dagger"), hand="left")
    u("equip hunting bow", "equipItem", key("weapon", "Hunting Bow"))
    u("equip steel shield", "equipItem", key("shield", "Steel Shield"))
    u("equip iron arrow", "equipItem", key("ammo", "Iron Arrow"))
    u("equip steel helmet", "equipItem", key("armor", "Steel Helmet"))
    u("unequip steel shield", "unequipItem", key("shield", "Steel Shield"))
    u("unequip iron sword", "unequipItem", key("weapon", "Iron Sword"))
    u("torch", "torch")
    u("cast scroll of fireball", "castScroll", key("scroll", "Scroll of Fireball"))
    u("scroll of fast healing", "equipScroll", key("scroll", "Scroll of Fast Healing"))
    for p in POTIONS[:4]:
        u(f"drink {p}", "drinkPotion", key("potion", p))
    for e in EFFECTS[:4]:
        u(f"drink {e}", "drinkEffect", key("effect", e))
    for f in FOODS[:3]:
        u(f"eat {f}", "eat", key("food", f))
    u("apply poison of paralysis right", "applyPoison", key("poison", "Poison of Paralysis"), hand="right")
    u("apply deadly poison", "applyPoison", key("poison", "Deadly Poison"))
    for o in OUTFITS:
        u(o, "wearOutfit", key("outfit", o))
    u("wear swim gear", "wearOutfit", key("outfit", "Swim Gear"))
    u("previous outfit", "previousOutfit")
    u("save outfit as dinner party", "saveOutfit", freeText="dinner party")
    u("save outfit", "saveOutfit")
    for r in RECITALS:
        u(r, "runRecital", key("recital", r))
    u("end fish mode", "endRecital", key("recital", "Fish Mode"))
    u("end battle buffs", "endRecital", key("recital", "Battle Buffs"))
    u("end oakflesh", "endSpell", key("spell", "Oakflesh"))
    u("end waterbreathing", "endSpell", key("spell", "Waterbreathing"))
    u("begin recital", "beginRecital")
    u("seal recital as night watch", "sealRecital", freeText="night watch")
    u("seal recital", "sealRecital")
    u("halt", "halt")
    u("clear hands", "clearHands")
    u("release", "release")
    u("tinvaak rest", "pause")
    u("tinvaak listen", "resume")

    clips = []
    n = 0
    for text, expect in utter + [(c, None) for c in CHATTER]:
        for voice, rate in rng.sample(VOICES, 3):
            n += 1
            tag = f"{voice.split()[1].lower()}{'-desk' if 'Desktop' in voice else ''}{rate:+d}"
            clips.append({"file": f"synthetic/{tag}/{n:04d}.wav", "text": text, "voice": voice, "rate": rate,
                          "expect": expect})

    manifest = {"name": "synthetic", "description": "Windows TTS voices; spike S1 first pass", "vocabulary": vocab,
                "clips": clips}
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8", newline="\n")
    print(f"{len(vocab)} vocabulary entries, {len(utter)} commands, {len(CHATTER)} chatter, {len(clips)} clips -> {OUT}")


if __name__ == "__main__":
    main()
