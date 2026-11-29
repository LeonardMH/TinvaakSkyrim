# Tinvaak

Voice control for Skyrim SE, AE (and, untested so far, VR): equip and cast spells, fire shouts by their Dovahzul words, use powers, equip weapons, drink potions, change whole outfits, and run multi-step **Recitals**, all by speaking. Speech recognition runs locally on your CPU. Nothing is sent anywhere.

> Status: early development build (0.1.0). See `docs/PLAN.md` for the design and `docs/spikes.md` for what has been measured.

## Requirements

- Skyrim SE 1.5.97 or AE 1.6.x / 1.7.x (developed on 1.6.1170), or Skyrim VR (not yet tested).
- [SKSE64](https://skse.silverlock.org/) (or SKSEVR) and [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444) (or the VR Address Library).
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) 3.x for the in-game settings pages and HUD (optional; without it Tinvaak still works with default settings and the game's own notifications).
- A microphone. A headset is strongly recommended for open-mic play.

No ESP, no Papyrus, nothing added to your load order.

## Install

Install the archive with your mod manager like any SKSE plugin. Everything lives under `Data/SKSE/Plugins/` (`Tinvaak.dll` and the `Tinvaak/` folder with the listener, the speech model and the string table).

Tinvaak starts its own helper process, `TinvaakListener.exe`, when the game starts and stops it when the game exits. You never run it yourself.

## Using it

Open mic is the default: just speak. Some examples:

| Say | What happens |
| --- | --- |
| "Fireball" | Equip Fireball like the favorites hotkey (right hand; say it again for the left) |
| "Fireball left", "Flames both" | Equip to that hand |
| "Cast Oakflesh" | Cast once, then put back what you were holding |
| "Cast Oakflesh both" | Dual cast, if you have the perk (otherwise one cast from each hand) |
| "Cast Heal Other on Lydia" | Cast on a follower by name, no aiming |
| "Hold Flames right" … "Release" | Concentration spells |
| "Fus Ro Dah", or "Force Balance Push" | Shout with that many words, in Dovahzul or by what the words mean (the English the game writes under each word) |
| "Steel Sword", "Equip Hunting Bow", "Torch" | Equip items |
| "Drink restore health", "Eat Sweetroll", "Apply Weak Poison right" | Potions, food, poisons |
| "Save outfit as Town Clothes", "Town Clothes", "Previous outfit" | Outfits |
| "Begin recital" … cast, drink, change … "Seal recital as Morning Routine" | Record a recital |
| "Morning Routine", "Halt", "End Morning Routine" | Run, stop, and undo exactly what it applied |
| "Maintain Featherfall" | Keep it up: Tinvaak casts it again shortly before it runs out, out of combat (dual cast when it can) |
| "End Featherfall" | Remove one spell's effects, and stop maintaining it |
| "Tinvaak rest" / "Tinvaak listen" | Pause and resume listening |

Every command word can be renamed, and each name can have extra spoken forms. Use the **Vocabulary** page's **Teach** button to record how you say an odd mod name. A shout's English words give way to any other name that sounds the same: "Fear" stays the Fear spell, not Dismay. The Vocabulary page can turn the English words off.

Maintained spells belong to each character. The **Maintain** page lists them with what each is waiting for, and sets whether recasts also happen in combat or while sneaking (both off by default), how early they happen, and whether they use the hand animation (needed for dual casting) or a quick cast. Recasts wait while a recital runs or is being recorded, and a spell that doesn't take effect twice in a row waits a minute before the next try.

Push-to-talk and mute can be bound to any key, mouse button (other than left and right), gamepad button or VR controller button (General page: press **Bind**, then the key; Esc cancels, Delete clears). Both are unbound until you set them. The push-to-talk key either works while held (**Hold to talk**: say one command, let go) or as a switch (**Press to toggle**: press to start listening, press again to stop; while on, it listens as open mic does).

## Privacy

- Recognition runs entirely on your PC, in `TinvaakListener.exe`. It has no network access.
- Audio is never written to disk, except while you use **Teach** (deleted as soon as the transcripts are stored) or the listener's `--record` tool.
- Tinvaak never listens while a menu, the console or dialogue is open, or while the game is paused. A HUD indicator shows when it is listening.

## Antivirus

Some antivirus products are suspicious of a game spawning a helper that opens the microphone. `TinvaakListener.exe` is a plain console program started by `Tinvaak.dll`. If yours blocks it, allow it, or use the SHA-256 hashes on the release page to check the files.

## If it doesn't hear you

- **The indicator says "Mic muted" or "No mic sound".** Windows or the headset has the microphone muted, so Tinvaak gets only silence. Unmute it with the headset's mute button, or in Windows Settings > System > Sound > Input.
- **Check the microphone outside the game.** From the folder that holds `TinvaakListener.exe` (`Data\SKSE\Plugins\Tinvaak`), run `TinvaakListener.exe --mic-check`. It opens the microphone the same way the game does for 5 seconds and prints its levels and whether Windows has it muted. Nothing is recorded. Add `--device "name"` to test another microphone (`--list-devices` lists them).
- **The Log page** shows what Tinvaak heard and why it rejected anything. `Documents\My Games\Skyrim Special Edition\SKSE\Tinvaak.log` keeps the same for the whole session: each line starting `heard` gives what the recognizer wrote, what Tinvaak made of it, and the runner-up. `TinvaakListener.log` next to it has how loud each piece of speech was.

## Data

Global settings, aliases and the shared recital/outfit library are stored in `Documents\My Games\Skyrim Special Edition\SKSE\Tinvaak\`. Recitals, outfits and maintained spells belong to each character and are stored in the SKSE co-save next to your saves.

## Known gaps

- Quick casts (the default in recitals) don't play a casting animation, and perks that only notice casts from the hands won't see them. Ordinator's Vancian Magic is one. Single `cast` commands use native casts with the game's own animation by default.
- Quick casts award skill XP from the spell's base cost every time. A hand cast of some spells gives none in some situations (Oakflesh out of combat gave none in testing), so quick casts can level those skills faster. The Balance page has a switch to turn quick-cast XP off.
- Poisons applied by voice get one dose. Perks that add doses apply when you poison from the inventory.
- VR: the menu pages need SKSE Menu Framework, which doesn't run in the headset; VR uses defaults and `settings.json`, and HUD notes appear as game notifications.

## Building from source

Windows x64, Visual Studio 2026 Build Tools (C++ workload), xmake 3.x, Python 3.12+. Release builds link CommonLibSSE-NG's prebuilt release bundle (downloaded once, SHA-256 checked); debug builds compile it (a few minutes).

```powershell
git clone --recurse-submodules https://github.com/LeonardMH/TinvaakSkyrim
cd TinvaakSkyrim
python tools/fetch_models.py
.\build.bat releasedbg
build\windows\x64\releasedbg\tinvaak_tests.exe
```

`build.local.bat` (copy `build.local.bat.example`) sets `TINVAAK_DEPLOY_DIR` for `deploy.bat`. `tools/package.py` makes a release archive.

Recognition can be measured without the game: `TinvaakListener --harness tests/harness/synthetic.json --model <id>`. Record your own clip set with `TinvaakListener --record tests/harness/synthetic.json <folder>`.

## License

Tinvaak's source code is MIT (`LICENSE`).

`Tinvaak.dll` statically links [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG). That library is GPL-3.0-or-later with a modding exception, so the compiled DLL is distributed under GPL-3.0-or-later as a combined work; its source is this repository. `TinvaakListener.exe` is MIT and uses [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) (Apache-2.0). Every dependency and its license is listed in `THIRD_PARTY.md`.
