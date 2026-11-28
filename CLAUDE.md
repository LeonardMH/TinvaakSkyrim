# CLAUDE.md

Tinvaak is a Skyrim SE/AE (and VR-ready) SKSE plugin for voice control of spells, shouts, powers, items, outfits and multi-step Recitals. It is aimed at a public Nexus release, so compatibility drives every decision.

**Read `docs/PLAN.md` before doing anything.** It is the full plan: architecture, grammar, game integration, data formats, milestones and spikes. The living copy is a Claude Doc linked at the top of that file. If the plan and this file disagree, the plan wins. If the plan looks wrong once real code or spike results are in, say so and propose a change instead of quietly working around it.

## Where we are

- The repo holds only this file, the plan and the license. Nothing has been built yet.
- Start with **M0, the spike batch** (`docs/PLAN.md`, Milestones). Do spikes on a throwaway branch and record each result and decision in `docs/spikes.md`.
- Milestones are M0 spikes, M1 voice control, M2 recitals/outfits/undo/followers, M3 polish and release. Finish a milestone's automated tests, then hand Michael one checklist, then wait for his results before starting the next.

## Layout (target; create it in M1)

```text
src/core/        pure C++23: grammar, matcher, phonetics, recital/outfit logic, schemas (no RE::, no windows.h)
src/plugin/      SKSE plugin: entry, game adapter, executor, vocabulary, UI, supervisor, IPC client
src/listener/    TinvaakListener.exe: audio, VAD, IEngine + sherpa-onnx engine, IPC server, --record/--harness/--settings
src/shared/ipc/  message structs + JSON shared by plugin and listener
tests/core/      doctest unit tests (Windows and Linux)
tests/game/      in-game test scripts for test mode
tests/harness/   WAV clip manifests (clips themselves are git-ignored)
lib/             commonlibsse-ng submodule (alandtse/CommonLibVR, ng branch, pinned); SKSEMenuFramework header + LICENSE
tools/           fetch_models.py (SHA-256 checked), package.py, deploy helpers
```

Build: xmake + MSVC (VS 2022 toolset), C++23, Windows x64. `build.bat [releasedbg|debug]`, then `deploy.bat`. `build.local.bat` (not in git) sets `TINVAAK_DEPLOY_DIR`.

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
- Store forms as plugin file name + local form ID, never runtime form IDs. Light plugins (ESL) must work.
- Keep VR in mind: no feature may depend only on the ImGui menu, the flat HUD or keyboard input.
- Never copy code from Spell Hotbar NG or any GPL project into this MIT repo. Read for understanding, then write our own. Record every dependency and its license in `THIRD_PARTY.md` before merging it.
- Confirm CommonLibSSE-NG signatures in the submodule headers before using them. Don't rely on memory.
- Keep commits small, one concern each, with the milestone in the message (for example `M1: listener handshake`).
