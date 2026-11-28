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
- Crash and restart (`listener` suite): test mode kills the listener mid-session. The supervisor saw the broken pipe, restarted it after 1 s, and it was ready again 2.3 s after the kill; the next audio clip worked. Across the full run that was the only restart.
- Idle cost (pipe mode, microphone open and listening, nobody talking, 60 s): 0.36% of one core, 112 MB working set (144 MB peak), no utterances from room noise. Below-normal priority.
- **Bug found and fixed:** a pipe read that completed just as it timed out was taken for a broken pipe, which restarted the listener every few minutes. `PipeChannel::ReadSome` now cancels and then collects the real result.

## S3: shouts

**Decision: for now, shouts cast the spell for the spoken word count from the voice and start the game's recovery timer, without the shout animation. Proposed change (Michael's call): one vtable hook on `PlayerCharacter::Update` so the shout control can be fed from the main thread, with the animation.**

**What failed.** Feeding the shout control the way native casts feed the attack controls didn't work:
- The game's `ShoutHandler` accepted every event (`CanProcess` true, `ProcessButton` called).
- The voice slot held the shout and its words were taught and unlocked, both by form flags and by the console's own `TeachWord`/`UnlockWord`.
- Even so, `IsShouting` never turned on and no recovery timer started, at any hold time.

Spell Hotbar NG feeds the same events from a `PlayerCharacter::Update` hook, on the main thread. Our ticks run as SKSE tasks, which on 1.6.1170 run on rotating job threads (see S8). The attack handler doesn't mind that; the shout handler apparently does.

**What works now** (`shouts` suite):

| Said | Spell cast | Recovery started |
| --- | --- | --- |
| "Fus" | Unrelenting Force, 1 word | 15 s |
| "Fus Ro" | 2 words | 20 s |
| "Fus Ro Dah" | 3 words | 45 s |

- The recovery is the variation's time times the player's Shout Recovery multiplier, so perks and amulets apply.
- The next "Fus" during it is refused with "Your voice is recovering (30 s)".
- "Unrelenting Force" (the name) equips the shout without firing it.

**The gap.** Shouts whose effect comes from the animation don't work this way. Whirlwind Sprint's dash didn't move the player, though its recovery started. Shouts whose effect is the spell (Unrelenting Force, Fire Breath, Become Ethereal, Clear Skies and so on) should be unaffected, but only Unrelenting Force's word mapping and recovery were checked. Its push needs a target in front, which the test cell doesn't set up. Checklist item 3 covers this by eye.

**Also found:**
- **Words of power store their names for the dragon font**, with a digit per compound vowel ("D4" is Dah, "K1n" is Kaan, "V3k" is Viik). The vocabulary used them as is, so most shouts past their first word couldn't be matched. They are now decoded with a table read from the vanilla and DLC string files.
- **Hold times.** For the input path (`dev.shoutViaInput`), the hold times stay settings (`shoutHold2Sec` 0.55, `shoutHold3Sec` 1.25). Their calibration script, `shout_calibrate`, runs only by name until that path works.

## S4: native casts and concentration

**Decision: keep native casts as the default for the player.** Feeding the game's own attack handlers by control name works from either hand, sheathed or readied, with no hooks and no OS keypresses.

`casts` and `concentration` suites, all passing:

- "Cast Oakflesh" with weapons sheathed: the right hand drew magic and cast, and both hands were empty again afterwards. Oakflesh was active and the cast cost 91.5 magicka, the same as the spell's computed cost.
- "Cast Stoneflesh left" with weapons drawn: cast from the left hand.
- "Hold Flames right": magicka drained while held (23 in 1.5 s). "Release" stopped it (magicka then rose with regeneration).
- "Hold Flames both" with 25 magicka: the hold ended by itself when magicka ran out, so the next "release" had nothing to release.
- "Release" with no hold, and "Hold Oakflesh" (not a concentration spell), are refused with a message.

**Changed during the spike:** the plugin ended a hold only at zero magicka and could believe it was still holding after the stream had stopped. It now also ends the hold when magicka falls below max(2, a quarter of the per-second cost), on stagger or death, and when the caster is no longer charging or casting.

Animations, gamepad and VR controllers are on the checklist (items 3 and 4).

## S5: follower casts

**Decision: follower casts are script casts with the follower as the target, for every delivery type, including aimed spells.** Nothing needs aiming and the follower can be anywhere in range.

`followers` suite, all passing:

- Lydia (moved to the player by the fixture and made a teammate) is in the vocabulary by name.
- "Cast Heal Other on Lydia" (an aimed spell) healed her by more than 10 points without aiming.
- "Cast Oakflesh on Lydia" is refused ("can only be cast on yourself"), and "Cast Fireball on Lydia" is refused as harmful.
- "Cast Courage on Lydia" runs, but Courage only affects targets up to level 9, so its effect isn't checked.

Not automated: a follower behind a wall or out of sight. Checklist item 7 covers a follower not in front of you.

## S6: quick-cast costs and XP

**Decision: keep the quick-cast cost rule; the XP rule needs Michael's call (checklist item 8).**

`casts` suite, vanilla plus Apocalypse:

| | Hand (native) cast | Voice quick cast |
| --- | --- | --- |
| Oakflesh magicka cost | 91.5 | 91.5 |
| Cost with the magicka multiplier at 2.0 | | 183.0 |
| Alteration XP, out of combat | 0 | 311 |

- **Cost matches.** Quick casts charge `CalculateMagickaCost` for the player, so perks and skill level apply as they do for a hand cast. The balance multiplier scales it.
- **XP doesn't match out of combat.** In two runs, the hand cast of Oakflesh out of combat gave no Alteration XP. The voice quick cast always awards the spell's base cost as skill use, which the game scales into 311 XP. The game appears to award armor-spell XP only in some situations (in combat, I believe; not confirmed), so voice casting can level Alteration where hand casts wouldn't.
- **Options:**
  - Keep it (the switch is on by default and can be turned off).
  - Award quick-cast XP only in combat.
  - Award nothing and leave XP to hand casts.

  Which one depends on how much exactness matters to players. The same comparison under Requiem and Ordinator is checklist item 8.

## S7: items and outfits

**Decision: keep the design; equip immediately rather than through the game's equip queue.**

`items` and `outfits` suites, all passing:

- "Iron Dagger" twice: the second copy goes to the left hand.
- Shield, torch, bow and ammo:
  - "Steel Shield" equips and unequips.
  - "Torch" goes to the left hand.
  - "Hunting Bow" equips, and "Equip Iron Arrow" wears the whole stack.
- Potions by name and by effect, food, a poison on the right-hand weapon, and scrolls.
- Outfits:
  - "Save outfit as Battle Armor" and "Save outfit as Hide Set" record what's worn.
  - Saying an outfit's name swaps all of its pieces.
  - "Previous outfit" goes back.
  - Copies are told apart by fingerprint (unit-tested in core). No in-game check picks out one particular copy yet, such as the fixture's tempered Steel Sword.

The automated outfits have four pieces each, out of combat. A full swap in combat is on the checklist (item 6).

**Bugs found and fixed:**

- **A crash in the game's equip code.** With a specific copy (the tempered sword, an enchanted ring), the plugin queued the equip with a pointer to that copy's extra data. By the time an AI job processed the queue, an earlier change had merged or freed that data, and it crashed in `Actor::AddWornItem`. Each script reloading a fresh save had hidden this; one long session showed it. All equips and unequips are now immediate, which also keeps them in order.
- **Ammo never showed as worn** while the equip was queued. With immediate equips it does. Skyrim.esm also has four forms named "Iron Arrow"; the fixture now gives the standard one by form ID.
- **A getter that writes.** CommonLib's `TESNPC::GetSpellList()` creates a spell list when the actor base has none. The vocabulary builder called it on every rebuild. It now reads the list directly and never creates one.

## S8: Tinvaak Dev profile and automated test mode

**Decision: works unattended.** `python tools/run_game_tests.py --suite <names>|all` builds nothing; it deploys, launches, waits for the report, closes the game, and restores everything.

- **Profile.** `tools/setup_dev_profile.py` creates `profiles\Tinvaak Dev`: 10 mods (SKSE, Address Library, Menu Framework, Engine Fixes, CrashLogger, vanilla textures and masters, Apocalypse, `Tinvaak (dev)`), local saves and INIs, windowed 1280x720, `bAlwaysActive=1`, no intro. It reads Ultra and writes nothing there.
- **Launch.** `ModOrganizer.exe -p "Tinvaak Dev" "moshortcut://:LoreRim"` runs headless. RootBuilder deploys SKSE into Stock Game and clears it again when the game exits, and MO2 exits on its own.
- **Launch only from a normal shell.** MO2 starts the game with `CREATE_BREAKAWAY_FROM_JOB`. From a shell that runs commands inside a job object without breakaway (this agent's Bash tool does), that fails with "access denied" and MO2 then waits forever behind its lock window. The runner checks for this before launching and refuses with an explanation.
- **MO2 side effects, both undone by the runner:**
  - MO2 rewrites `selected_profile` to the launched profile. The runner restores the Ultra line.
  - RootBuilder syncs `overwrite\Root\d3dx9_42.log` and CrashLogger writes `overwrite\skse\plugins\CrashLogger.ini`. The runner restores the first and moves the second to `out\game-runs\<time>\overwrite-captures`.
- **Fixture.** From the main menu, test mode runs `coc QASmoke`, then grants:
  - spells, resolved through the spell tome that teaches them, because several NPC spells share player spell names;
  - two shouts by form ID (dragons have shouts with the player's names), with their words unlocked;
  - items, including one Steel Sword tempered to 1.2;
  - Lydia, moved over by her own reference.

  Placing a second copy of Lydia with `PlaceObjectAtMe` crashed in `Actor::MoveToHigh`, so the fixture moves her instead.
- **No fixture save.** The first design saved the fixture and reloaded it before each script. Saving from test mode crashed in the game's save code in every run after the first three. It crashed writing a leveled list (a different one each time) that the Creation Club content's start-up scripts had added to, even 60 s after the new game started. The same crash came back with the earlier plugin build, so it isn't a code change. SKSE tasks, including UI tasks, run on job threads in game rather than on the main thread, where the game saves; a save from a UI task hung instead.
  - So each run now starts one new game. Scripts share that session, and test mode resets between them what a reload used to: recitals, outfits and the undo ledger, active effects of the fixture spells, hands, sheathing, the shout cooldown and actor values.
  - Tinvaak itself never saves; only test mode did.
- **Timing.** A full run (`--suite all`, 9 scripts, 127 checks) takes about 2 minutes:
  - the game is up 4–6 s after launch;
  - the main menu loads, the new game starts 5 s later, and the first script runs 13 s after the main menu;
  - all scripts finish in 80 s of game time.

  The runner closes MO2's session cleanly every time. Final run: 127 passed, 0 failed.
- **Bug found by the first launch.** CommonLib's `InitInfo::logRotate` is a count of files, not a size. Passing 5 MB made spdlog throw inside the `noexcept` `SKSE::Init`, which terminated the game with no crash log. It is now 2 (rotated at each launch).

## S9: VR input

Needs a VR tester; runs in M3.
