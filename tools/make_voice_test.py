"""Build a voice test from your own character: your spells, shouts, items and potions.

Tinvaak writes what your character can say to
Documents\\My Games\\Skyrim Special Edition\\SKSE\\Tinvaak\\vocabulary.json whenever it rebuilds its
vocabulary (load a save first). This turns it into a manifest for TinvaakListener --record:
about 150 phrases, each with the command it should produce, plus everyday chatter that must
trigger nothing. Record it, then score it with --harness:

  python tools\\make_voice_test.py
  build\\windows\\x64\\releasedbg\\TinvaakListener.exe --models models --record recordings\\personal-prompts.json recordings\\personal
  build\\windows\\x64\\releasedbg\\TinvaakListener.exe --models models --harness recordings\\personal\\manifest.json

recordings\\ is git-ignored: the phrase list holds your item names, and the recordings your voice.
"""

from __future__ import annotations

import argparse
import json
import os
import random
import re
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_IN = Path(os.environ["USERPROFILE"]) / "Documents" / "My Games" / "Skyrim Special Edition" / "SKSE" / "Tinvaak" / "vocabulary.json"
DEFAULT_OUT = ROOT / "recordings" / "personal-prompts.json"

CHATTER = [
    "what are you doing tonight", "okay let me check the map", "i think we should go north", "the weather is nice",
    "did you see that dragon", "hold on a second", "that fireball was huge", "i need some healing honestly",
    "release the hounds", "at the end of the day", "i want to drink some water", "where did lydia go",
    "this sword is too heavy", "can you hear me now", "turn the volume down", "how much gold do we have",
    "nice shot", "oh no not again", "follow me", "what was that noise", "save the game first",
    "that was close", "i should cast that again", "let me equip something better",
]
SELF = re.compile(r"\s+on\s+self$", re.I)
TARGET = re.compile(r"\s+on\s+(target|others?)$", re.I)
DRINKS = re.compile(r"waterskin|mead|ale\b|wine|milk|water|tea|coffee|juice|brandy|rum|mazte|sujamma|flin|cyrodilic", re.I)


def norm(s: str) -> str:
    """Close to Tinvaak's own normalization: lower case, letters and digits, single spaces."""
    s = s.lower().replace("'", "")
    return " ".join(re.sub(r"[^a-z0-9]+", " ", s).split())


def spoken_name(display: str) -> str:
    """How a person says a name: without a trailing "(Full)" or "[Pack]"."""
    return re.sub(r"\s*[\(\[][^\)\]]*[\)\]]\s*$", "", display).strip() or display


def usable(display: str) -> bool:
    """Names a person can read aloud from a prompt."""
    return bool(display) and not re.search(r"[0-9<>{}|_]", display) and len(display) <= 40


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--vocabulary", type=Path, default=DEFAULT_IN)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--only", choices=["shouts"], help="just the shout words, every word count of every shout you know")
    ap.add_argument("--takes", type=int, default=1, help="recordings per phrase (2 or 3 capture how the recognizer varies)")
    args = ap.parse_args()
    if args.only and args.out == DEFAULT_OUT:
        args.out = DEFAULT_OUT.with_name(f"{args.only}-prompts.json")
    if not args.vocabulary.exists():
        print(f"{args.vocabulary} not found: load a save with Tinvaak installed first")
        return 2
    vocab = json.loads(args.vocabulary.read_text(encoding="utf-8"))
    rng = random.Random(args.seed)

    by_kind: dict[str, list[dict]] = {}
    for e in vocab:
        by_kind.setdefault(e["kind"], []).append(e)
    # A name said by more than one entry can't have a single right answer; leave those out.
    said = Counter(norm(spoken_name(e["display"])) for e in vocab if e["kind"] != "dovahzul")

    def pick(kind: str, n: int, extra=lambda e: True) -> list[dict]:
        pool = [e for e in by_kind.get(kind, []) if usable(e["display"]) and extra(e)
                and said[norm(spoken_name(e["display"]))] == 1]
        return rng.sample(pool, min(n, len(pool)))

    prompts: list[dict] = []

    def add(text: str, kind: str, target: str | None = None, **expect) -> None:
        e = {"kind": kind, **expect}
        if target:
            e["target"] = target
        prompts.append({"text": text, "expect": e})

    if args.only == "shouts":
        for d in sorted(by_kind.get("dovahzul", []), key=lambda d: (d["display"], d.get("words", 1))):
            if d.get("extraForms"):
                add(d["extraForms"][0].title(), "shout", d["key"], words=d.get("words", 1))
        return write(args, vocab, prompts, rng)

    hands = [None, None, "left", "right", "both"]

    # Spells. Pairs like "Ebonyflesh on Self" / "on Target" are also said by their core name.
    spell_names = {norm(e["display"]): e for e in by_kind.get("spell", [])}
    for i, s in enumerate(pick("spell", 36)):
        name = spoken_name(s["display"])
        core = SELF.sub("", name)
        paired = core != name and norm(core + " on target") in spell_names
        hand = hands[i % len(hands)]
        hand_text = f" {hand}" if hand else ""
        if i % 3 == 0:
            add(f"Cast {core if paired else name}{hand_text}", "castSpell", s["key"], **({"hand": hand} if hand else {}))
        elif i % 3 == 1:
            add(f"Equip {core if paired else name}{hand_text}", "equipSpell", s["key"], **({"hand": hand} if hand else {}))
        else:
            add(f"{name}{hand_text}", "equipSpell", s["key"], **({"hand": hand} if hand else {}))

    for p in pick("power", 4):
        add(f"Cast {spoken_name(p['display'])}", "usePower", p["key"])
    for sh in pick("shout", 3):
        add(f"Equip {spoken_name(sh['display'])}", "equipShout", sh["key"])
    dov = [d for d in by_kind.get("dovahzul", []) if d.get("extraForms")]
    for d in rng.sample(dov, min(8, len(dov))):
        add(d["extraForms"][0].title(), "shout", d["key"], words=d.get("words", 1))

    for i, w in enumerate(pick("weapon", 12)):
        name = spoken_name(w["display"])
        if i % 3 == 0:
            add(name, "equipItem", w["key"])
        elif i % 3 == 1:
            add(f"{name} left", "equipItem", w["key"], hand="left")
        else:
            add(f"Equip {name}", "equipItem", w["key"])
    for s in pick("shield", 2):
        add(spoken_name(s["display"]), "equipItem", s["key"])
    for a in pick("armor", 3):
        add(f"Equip {spoken_name(a['display'])}", "equipItem", a["key"])
    for a in pick("armor", 2):
        add(f"Unequip {spoken_name(a['display'])}", "unequipItem", a["key"])
    for s in pick("scroll", 2):
        add(f"Cast {spoken_name(s['display'])}", "castScroll", s["key"])

    for p in pick("potion", 8):
        add(f"Drink {spoken_name(p['display'])}", "drinkPotion", p["key"])
    for e in pick("effect", 5):
        add(f"Drink {spoken_name(e['display'])}", "drinkEffect", e["key"])
    for f in pick("food", 4, lambda e: not DRINKS.search(e["display"])):
        add(f"Eat {spoken_name(f['display'])}", "eat", f["key"])
    for f in pick("food", 4, lambda e: bool(DRINKS.search(e["display"]))):
        add(f"Drink {spoken_name(f['display'])}", "drinkPotion", f["key"])
    for p in pick("poison", 2):
        add(f"Apply {spoken_name(p['display'])} right", "applyPoison", p["key"], hand="right")

    for o in pick("outfit", 2):
        add(o["display"], "wearOutfit", o["key"])
    for r in pick("recital", 2):
        add(r["display"], "runRecital", r["key"])
        add(f"End {r['display']}", "endRecital", r["key"])

    # Casting on a follower means a spell's "on Target" version.
    followers = pick("follower", 2)
    targets = [e for e in by_kind.get("spell", []) if TARGET.search(e["display"]) and usable(e["display"])]
    for f in followers:
        if targets:
            t = rng.choice(targets)
            add(f"Cast {TARGET.sub('', t['display'])} on {f['display']}", "castOnFollower", t["key"], follower=f["key"])

    for text, kind in [("Clear hands", "clearHands"), ("Release", "release"), ("Halt", "halt"),
                       ("Previous outfit", "previousOutfit"), ("Torch", "torch"), ("Begin recital", "beginRecital"),
                       ("Tinvaak rest", "pause"), ("Tinvaak listen", "resume")]:
        add(text, kind)
    for c in CHATTER:
        prompts.append({"text": c, "expect": {}})
    return write(args, vocab, prompts, rng)


def write(args, vocab: list[dict], prompts: list[dict], rng: random.Random) -> int:
    rng.shuffle(prompts)
    if args.takes > 1:
        for p in prompts:
            p["takes"] = args.takes
    keep = {"kind", "display", "key", "form", "words", "twoHanded", "extraForms"}
    manifest = {
        "name": "personal" if not args.only else f"personal-{args.only}",
        "description": f"Built by tools/make_voice_test.py from {args.vocabulary.name} ({len(vocab)} entries).",
        "vocabulary": [{k: v for k, v in e.items() if k in keep} for e in vocab],
        "clips": prompts,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(manifest, indent=1, ensure_ascii=False), encoding="utf-8")
    kinds = Counter(p["expect"].get("kind", "chatter") for p in prompts)
    print(f"{len(prompts)} phrases x {max(1, args.takes)} take(s) from {len(vocab)} vocabulary entries -> {args.out}")
    print("  " + ", ".join(f"{k} {n}" for k, n in sorted(kinds.items())))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
