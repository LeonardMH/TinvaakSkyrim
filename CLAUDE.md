# CLAUDE.md

Tinvaak is a Skyrim SE/AE (and VR-ready) SKSE plugin for voice control of spells, shouts, powers, items, outfits and multi-step Recitals. It is aimed at a public Nexus release, so compatibility drives every decision.

**Read `docs/PLAN.md` before doing anything.** It is the full plan: architecture, grammar, game integration, data formats, milestones and spikes. The living copy is a Claude Doc linked at the top of that file. If the plan and this file disagree, the plan wins. If the plan looks wrong once real code or spike results are in, say so and propose a change instead of quietly working around it.

## Where we are

- M0, M1, M2 and the cheap parts of M3 were built in one push on `feat/m0-m2-one-shot` (2026-11-27), at Michael's request, without waits between milestones. Spike results and decisions are in `docs/spikes.md`; what automation can't check is in `docs/checklist.md`.
- **Next:** wait for Michael's checklist results (his own voice for S1, open-mic play, animations, gamepad, HUD look), then fix what they turn up. After that, the rest of M3: the VR `--settings` window, FOMOD, the Nexus page, runs on 1.5.97 / 1.6.640 / 1.7.x, VR sign-off.
- From here on the normal gates apply again: finish a milestone's automated tests, hand Michael one checklist, wait for his results.
- Test layers:
  - Unit: `build\windows\x64\releasedbg\tinvaak_tests.exe`.
  - Recognition: `TinvaakListener --harness tests\harness\synthetic.json` (render the clips first with `tools\synth_clips.ps1`).
  - Startup: `python tools\launch_stress.py --count 25` launches to the main menu again and again and counts startup crashes (`--no-tinvaak`, `--no-parallax-fix`, `--vsync N`; spike S8). It and the in-game runner add every launch's startup to `out\startup-log.jsonl` and print a tally per setup.
  - In game: `python tools\run_game_tests.py --suite all` through Tinvaak Dev. Run it from a normal PowerShell or cmd window: MO2 can't start the game from a shell whose job object forbids breakaway, and the runner refuses to start in one.

## Layout

```text
src/core/        pure C++23: grammar, matcher, phonetics, recital/outfit logic, schemas (no RE::, no windows.h)
src/plugin/      SKSE plugin: entry, game adapter, executor, vocabulary, UI, supervisor, IPC client
src/listener/    TinvaakListener.exe: audio, VAD, IEngine + sherpa-onnx engine, IPC server, --record/--harness/--settings
src/shared/ipc/  message structs + JSON shared by plugin and listener
tests/core/      doctest unit tests (Windows and Linux)
tests/game/      in-game test scripts for test mode
tests/harness/   WAV clip manifests (clips themselves are git-ignored)
lib/             commonlibsse-ng submodule (alandtse/CommonLibSSE-NG, ng branch, v16.13.0); SKSEMenuFramework header + LICENSE
tools/           fetch_deps.py, fetch_models.py (SHA-256 checked), package.py, deploy.py, setup_dev_profile.py, run_game_tests.py
```

Build: xmake + MSVC from Visual Studio 2026 Build Tools, C++23, Windows x64. `build.bat [releasedbg|debug]`, then `deploy.bat`. Release builds link CommonLibSSE-NG's prebuilt release bundle (SHA-256 checked); debug builds, or `TINVAAK_COMMONLIB_PREBUILT=0`, compile it from source. `build.local.bat` (not in git) sets `TINVAAK_DEPLOY_DIR`.

## Michael's machine (bitforge, Windows)

- MO2 2.5.2 portable instance: `C:\Modlists\LoreRim` (Skyrim 1.6.1170.0 in `Stock Game`, SKSE 2.2.6).
- Profiles: **Ultra** is Michael's full game. **Tinvaak Dev** is the minimal test profile you create (approved by Michael).
- Dev mod folder: `C:\Modlists\LoreRim\mods\Tinvaak (dev)`.
- Logs: `Documents\My Games\Skyrim Special Edition\SKSE\`.
- Reference implementation for build setup and engine techniques: `C:\dev\SpellHotbarNG` (GPL-3.0; read only, never copy).
- SKSE Menu Framework 3.9 is installed; LoreRim binds its menu to F6.

## Rules

- You may create the Tinvaak Dev MO2 profile and launch Skyrim, only through that profile, for automated test runs. Close the game afterwards. Never change the Ultra profile, LoreRim's mod folders (other than `Tinvaak (dev)`) or the Stock Game.
- After automated tests pass, end each milestone with a short checklist for Michael covering what automation can't see (animations, HUD look, the real microphone), and wait for his results.
- Build and deploy on Windows. A Linux session can only work on `core`, `shared` and their tests.
- No `RE::` types or `windows.h` in `src/core`. Game-facing code goes through the game adapter interface, which tests fake.
- Every `RE::` call runs on the game thread (SKSE task interface), null-checks its pointers, and logs and returns on failure. Never throw across the SKSE boundary.
- No ESP and no Papyrus in the core. No simulated OS keypresses; where the engine has no direct call, feed its own input handlers by control name.
- The plugin has one engine hook: `PlayerCharacter::Update` through its vtable (SE/AE slot 0xAD, VR 0xAF). Fed input is sent from there, because the shout handler ignores events fed from SKSE tasks, which run on job threads on 1.6.1170 (spike S3). Ask Michael before adding another hook.
- Store forms as plugin file name + local form ID, never runtime form IDs. Light plugins (ESL) must work.
- Keep VR in mind: no feature may depend only on the ImGui menu, the flat HUD or keyboard input.
- Never copy code from Spell Hotbar NG or any GPL project into this MIT repo. Read for understanding, then write our own. Record every dependency and its license in `THIRD_PARTY.md` before merging it.
- CommonLibSSE-NG is GPL-3.0-or-later (with a modding exception) since v5.0.0. Tinvaak's own source stays MIT, but the shipped `Tinvaak.dll` links it and is a GPL combined work; `TinvaakListener.exe` doesn't and stays MIT (Michael's decision, 2026-11-27).
- Some CommonLib getters create engine data when it is missing (`TESNPC::GetSpellList()` allocates a spell list). Read members directly in code that should only read.
- Confirm CommonLibSSE-NG signatures in the submodule headers before using them. Don't rely on memory.
- Keep commits small, one concern each, with the milestone in the message (for example `M1: listener handshake`).
