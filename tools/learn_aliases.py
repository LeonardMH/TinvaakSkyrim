"""Learn how the recognizer writes your pronunciations, from a scored voice test.

For each phrase you said as a bare name (a shout's words, a spell or item said on its own)
that Tinvaak missed, the recognizer's transcript becomes an alias of that name in
Documents\\My Games\\Skyrim Special Edition\\SKSE\\Tinvaak\\aliases.json, the file Teach writes.
"Yol Toor" heard as "gaul tour" makes "gaul tour" another way to say Yol Toor.

Not learned, so they can't fire in conversation:
  - a single common English word ("brown" for Raan, "these" for Iiz): use Teach for those;
  - a transcript that is already another name or starts with a command word;
  - phrases said with a command word ("Cast Inferno"): the name can't be cut out reliably.

Usage (game closed; it loads aliases.json at start):
  python tools\\learn_aliases.py [--results recordings\\personal\\results\\manifest.json] [--dry-run]
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
USER_DIR = Path(os.environ["USERPROFILE"]) / "Documents" / "My Games" / "Skyrim Special Edition" / "SKSE" / "Tinvaak"

HANDS = {"left", "right", "both", "offhand", "dual", "main hand", "off hand", "both hands"}
DEFAULT_COMMAND_WORDS = [
    "cast", "hold", "channel", "release", "equip", "ready", "unequip", "un equip", "remove", "drink", "quaff", "eat",
    "apply", "wear", "put on", "end", "dispel", "halt", "clear hands", "empty hands", "begin recital", "seal recital",
    "save outfit", "previous outfit", "tinvaak rest", "tinvaak listen", "torch",
]
# Common English words: one of these alone would fire in ordinary talk. Kept in step with
# kCommon in src/core/vocab/alias_rules.cpp.
COMMON = set("""
a about above after again against all almost alone along already also always am among an and another any anyone
anything are around as ask at away back bad be because been before behind being below best better between big black
blue both brown but by call came can cannot car change clear close cold come could cut day dead did do does done
door down dragon draw each early east easy eat end enough even ever every eye face fall far fast feel few fight find
fine fire first five fly follow food for four free friend from full gave get give go gold good got great green grey
had half hand hard has have he head hear heard help her here high him his hold home horse hot house how i if in into
is it its just keep kill kind king know land last late left less let life light like line little long look lot love
low made make man many may me mean men might more most move much must my name near need never new next nice night
no none north not nothing now of off old on once one only open or other our out over own part past people place
play point pull push put quick ran rather read ready real red rest result right road room run said same saw say see
seem self set she short should show side since six small so some something soon south stand start still stop such
sure take talk tell ten than that the their them then there these they thing think this those though three through
time to today together told too took tour town tree troubled true try turn two under until up upon us use very
wait walk wall want war was watch water way we well went were west what when where which while white who whole why
will wind with without word work world would yeah year yes yet you young your yours yourself zero zone
""".split())


def norm(s: str) -> str:
    s = s.lower().replace("'", "")
    return " ".join(re.sub(r"[^a-z0-9]+", " ", s).split())


def spoken_name(display: str) -> str:
    return re.sub(r"\s*[\(\[][^\)\]]*[\)\]]\s*$", "", display).strip() or display


def strip_hand(text: str) -> tuple[str, str]:
    for h in sorted(HANDS, key=len, reverse=True):
        if text.endswith(" " + h):
            return text[: -len(h) - 1], h
    return text, ""


def game_running() -> bool:
    r = subprocess.run(["tasklist", "/FI", "IMAGENAME eq SkyrimSE.exe", "/NH"], capture_output=True, text=True)
    return "SkyrimSE.exe" in r.stdout


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", type=Path, default=ROOT / "recordings" / "personal" / "results" / "manifest.json")
    ap.add_argument("--manifest", type=Path, help="the recorded manifest (default: next to the results folder)")
    ap.add_argument("--aliases", type=Path, default=USER_DIR / "aliases.json")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    manifest_path = args.manifest or args.results.parent.parent / "manifest.json"
    results = json.loads(args.results.read_text(encoding="utf-8"))
    results = results[0] if isinstance(results, list) else results
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    entries = {e["key"]: e for e in manifest["vocabulary"]}

    # Every way a name is already said, and the command words, so a learned form never shadows them.
    taken: dict[str, str] = {}
    for e in manifest["vocabulary"]:
        for form in [e["display"], spoken_name(e["display"]), *e.get("extraForms", [])]:
            taken.setdefault(norm(form), e["key"])
    words = list(DEFAULT_COMMAND_WORDS)
    settings = USER_DIR / "settings.json"
    if settings.exists():
        try:
            for forms in json.loads(settings.read_text(encoding="utf-8")).get("commandWords", {}).values():
                words.extend(norm(f) for f in forms)
        except (OSError, json.JSONDecodeError):
            pass
    first_words = {w.split()[0] for w in words}

    existing = {"schema": 1, "aliases": {}}
    if args.aliases.exists():
        existing = json.loads(args.aliases.read_text(encoding="utf-8"))
        existing.setdefault("aliases", {})
    learned: list[tuple[str, str]] = []
    skipped: list[tuple[str, str, str]] = []

    for miss in results.get("misses", []):
        key = miss.get("expectTarget") or ""
        entry = entries.get(key)
        if not entry:
            continue
        said, hand = strip_hand(norm(miss["said"]))
        names = {norm(spoken_name(entry["display"])), norm(entry["display"]), *(norm(f) for f in entry.get("extraForms", []))}
        if said not in names:
            skipped.append((miss["said"], "", "said with a command word"))
            continue
        label = miss["said"] if entry["kind"] == "dovahzul" else entry["display"]
        for h in miss.get("heard", []):
            alias = norm(h["text"])
            if hand and alias.endswith(" " + hand):
                alias = alias[: -len(hand) - 1]
            reason = ""
            if not alias or alias in names:
                continue
            if alias in taken and taken[alias] != key:
                reason = f"already a name ({entries.get(taken[alias], {}).get('display', taken[alias])})"
            elif alias.split()[0] in first_words:
                reason = "starts with a command word"
            elif len(alias.split()) == 1 and (alias in COMMON or len(alias) <= 3):
                reason = "a common word: use Teach"
            if reason:
                skipped.append((label, alias, reason))
                continue
            current = existing["aliases"].setdefault(key, [])
            if alias not in current:
                current.append(alias)
                taken[alias] = key
                learned.append((label, alias))

    for name, alias in learned:
        print(f"  learned  {alias!r:32} -> {name}")
    for name, alias, reason in skipped:
        print(f"  skipped  {alias or '-'!r:32} -> {name}: {reason}")
    print(f"{len(learned)} learned, {len(skipped)} skipped")
    if args.dry_run or not learned:
        return 0
    if args.aliases.resolve() == (USER_DIR / "aliases.json").resolve() and game_running():
        print("Skyrim is running: close it first (Tinvaak reads aliases.json when the game starts)")
        return 2
    args.aliases.parent.mkdir(parents=True, exist_ok=True)
    if args.aliases.exists():
        shutil.copy2(args.aliases, args.aliases.with_suffix(".json.bak"))
    args.aliases.write_text(json.dumps(existing, indent=2, ensure_ascii=False), encoding="utf-8")
    print(f"wrote {args.aliases}; they show on the Vocabulary page and can be removed there")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
