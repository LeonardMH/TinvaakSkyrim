# Spike results

M0 ran as part of the one-shot build (2026-11-27), not on a throwaway branch: each spike is an automated test or a measurement, and each has a result and a decision here. Spikes that need eyes, ears, a gamepad, Requiem or a VR headset finish on Michael's checklist (`docs/checklist.md`).

## S1: recognizer bake-off (first pass, synthetic voices)

**Decision: ship `sherpa-onnx-zipformer-small-en-2023-06-26` (int8 encoder and joiner) with per-utterance hotwords at score 3.5.** Michael's real-voice run (checklist item 1) confirms or overturns this.

**Set:** `tests/harness/synthetic.json`, built by `tools/make_synthetic_set.py` and rendered by `tools/synth_clips.ps1`. It has 287 vocabulary entries: 58 vanilla and 60 Apocalypse spell names, 25 shouts with every word prefix, powers, items, potions, effects, outfits, recitals and followers. There are 161 command utterances and 30 chatter phrases, each spoken by 3 of 8 Windows voice variants (David, Zira, Mark; desktop and OneCore; rates from -2 to +2). That makes 573 clips: 483 commands and 90 chatter. Scored as "right command" through the real `core` matcher, at open-mic thresholds, on 2 threads.

| Model | Correct | False triggers | Decode p50 / p95 | Peak RAM |
| --- | --- | --- | --- | --- |
| zipformer-small, hotwords 3.5 | 86.5% | 0 / 90 | 30 / 43 ms | 246 MB |
| zipformer-small, hotwords 2.0 | 85.7% | 0 / 90 | 30 / 43 ms | 246 MB |
| zipformer-small, hotwords 1.0 | 84.9% | 0 / 90 | 30 / 43 ms | 246 MB |
| zipformer-small, 15 dB added noise | 81.2% | 0 / 90 | 35 / 47 ms | 248 MB |
| Moonshine base (quantized) | 79.3% | 0 / 90 | 29 / 46 ms | 423 MB |
| Moonshine tiny (quantized) | 77.6% | 0 / 90 | 15 / 23 ms | 221 MB |

**What changed during the spike**

- **VAD pre-roll.** Silero marks speech a little late, so the first consonant was lost: "cast" was heard as "asked" or "past", "Ice Storm" as "thy storm". The VAD now keeps 300 ms of audio before each detected segment. Zipformer went from 73.1% to 85.7%.
- **Filler words.** The recognizer adds a leading "the", "a", "and", "to" or "with" from breath noise. The matcher skips up to two leading fillers and a trailing "please" or "now", at 0.03 each. "an" is deliberately not a filler, because "an equip" is usually a misheard "unequip".
- **Exact transcripts win.** When the words heard are exactly one name, a sound-alike that was not heard exactly can no longer make the command ambiguous.
- **Dovahzul sound-alikes.** Each shout's words also get an English spelling ("zun hal veek" for "zun haal viik", "fus ro da"). Shouts went from 15 to 17 of 48 and overall from 86.5% to 87.0%, still with no false triggers.
- **Hotwords tokenizer.** The zipformer release has no `bpe.vocab`, which plain-text hotwords need. `tools/fetch_models.py` fetches the training repo's `bpe.model` at a pinned revision and converts it.

**Against the pass bar**

- Correct command: 87.0% with the sound-alikes (bar: 95%). Not met on synthetic voices. The misses are mostly:
  - Dovahzul (17 of 48 shout clips right). Windows voices don't know the words and mangle them; real players say them as the game does.
  - Single short words ("halt", "kaan").
  - Invented names the TTS mispronounces ("Hethoth's Grimoire").
- False triggers: 0 of 90 chatter clips (bar: at most 1). Met. The 10-minute open-mic recording needs the real microphone and is on the checklist.
- Latency: decode p50 30 ms. End of speech to result is about 280 ms, because 250 ms of it is the VAD's end-of-utterance silence. That is just over the 250 ms bar; `minSilenceSec` can come down to 0.2 if real speech allows it.
- Listener RAM: 246 MB (bar: 400 MB). Met.
- Idle CPU: measured in the live pipeline (see S2).

**If the real-voice run falls short:** teach the problem names (Teach writes aliases), raise the hotword score, or try `zipformer-en-2023-06-26` (307 MB download, more accurate, slower).

## S2: listener under MO2 with Defender on

**Decision: keep the design.** The plugin starts `TinvaakListener.exe` itself, inside a kill-on-close job object, from the real path of its own DLL.

- Under MO2 2.5.2 (usvfs 0.5.6.1) with Windows Defender real-time protection on, the listener started and completed its handshake 1.1 s after the plugin loaded, every run. Defender raised nothing.
- The plugin resolves its DLL's real location with `GetFinalPathNameByHandleW`, so the listener and models are found in `mods\Tinvaak (dev)` whether or not the child process sees MO2's virtual file system.
- The listener exits with the game (job object, plus a parent-process check) and when the pipe closes. No orphan `TinvaakListener.exe` was left after any run.
- Outside the game, a Python client on the same pipe protocol got `Hello` in 0.89 s, and injected clips decoded in 25–33 ms, each with a biased and an unbiased hypothesis.
- Crash and restart: see the `listener` suite results below.

## S3: shouts

_Pending._

## S4: native casts and concentration

_Pending._

## S5: follower casts

_Pending._

## S6: quick-cast costs and XP

_Pending._

## S7: items and outfits

_Pending._

## S8: Tinvaak Dev profile and automated test mode

**Decision: works unattended.** `python tools/run_game_tests.py --suite <names>|all` builds nothing; it deploys, launches, waits for the report, closes the game, and restores everything.

- **Profile.** `tools/setup_dev_profile.py` creates `profiles\Tinvaak Dev`: 10 mods (SKSE, Address Library, Menu Framework, Engine Fixes, CrashLogger, vanilla textures and masters, Apocalypse, `Tinvaak (dev)`), local saves and INIs, windowed 1280x720, `bAlwaysActive=1`, no intro. It reads Ultra and writes nothing there.
- **Launch.** `ModOrganizer.exe -p "Tinvaak Dev" "moshortcut://:LoreRim"` runs headless. RootBuilder deploys SKSE into Stock Game and clears it again when the game exits, and MO2 exits on its own.
- **MO2 side effects, both undone by the runner:**
  - MO2 rewrites `selected_profile` to the launched profile. The runner restores the Ultra line.
  - RootBuilder syncs `overwrite\Root\d3dx9_42.log` and CrashLogger writes `overwrite\skse\plugins\CrashLogger.ini`. The runner restores the first and moves the second to `out\game-runs\<time>\overwrite-captures`.
- **Fixture.** From the main menu, test mode runs `coc QASmoke`, then grants spells (resolved through the spell tome that teaches them, because several NPC spells share player spell names), two shouts with their words unlocked, items (one Steel Sword tempered to 1.2), and Lydia, moved over by her own reference. It saves `TinvaakFixture` and reloads it before each later script. Placing a second copy of Lydia with `PlaceObjectAtMe` crashed in `Actor::MoveToHigh`, so the fixture moves her instead.
- **Timing.** The smoke suite ran 6 s after launch, built the fixture and finished in 32 s of game time.
- **Bug found by the first launch.** CommonLib's `InitInfo::logRotate` is a count of files, not a size. Passing 5 MB made spdlog throw inside the `noexcept` `SKSE::Init`, which terminated the game with no crash log. It is now 2 (rotated at each launch).

## S9: VR input

Needs a VR tester; runs in M3.
