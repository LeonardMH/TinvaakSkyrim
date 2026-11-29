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

## S1, second pass: Michael's voice and open-mic play (2026-11-28)

**Decision: keep `zipformer-small` with hotwords.** No bigger model does better on Michael's own recordings; the misses from his play were mostly the matcher's, and are fixed.

**Models on his recordings** (92 commands and 24 chatter phrases from his own spells and items, `recordings/personal`; 99 shout takes, `recordings/shouts`; no aliases; same matcher for every model):

| Model | Commands | Shout takes | False triggers | Decode p50 | Hotwords |
| --- | --- | --- | --- | --- | --- |
| zipformer-small (shipped) | 81 / 92 (88.0%) | 32 / 99 | 0 / 24 | 41 ms | yes |
| zipformer-en-2023-06-26 | 76 (82.6%) | 35 | 0 | 51 ms | yes |
| zipformer GigaSpeech 2023-12-12 | 71 (77.2%) | 29 | 0 | 52 ms | yes |
| Parakeet TDT 110M int8 (NeMo) | 79 (85.9%) | 28 | 0 | 37 ms | no |
| Parakeet TDT 0.6B v2 int8 (NeMo) | 81 (88.0%) | 40 | 0 | 132 ms | no |
| Moonshine base | 60 (65.2%) | 34 | 0 | 39 ms | no |
| Moonshine tiny | 51 (55.4%) | 20 | 0 | 19 ms | no |

- Parakeet 0.6B ties on names and gets 8 more shout takes, at three times the decode time and a 650 MB encoder.
- Running zipformer-small and Parakeet 0.6B together could at best reach 83 / 92 and 49 / 99 (clips either one gets right). That is not worth two models' memory and CPU next to the game.
- With his taught and learned aliases, zipformer-small gets 86 / 92 (93.5%).
- The listener can load NeMo transducers now (`"modelType": "nemo_transducer"`, `"decoding": "greedy_search"` in `model.json`), for later comparisons.

**Open-mic play in Ultra** (about 75 minutes, 145 utterances, `Tinvaak.log` and `TinvaakListener.log`). What went wrong, and the fix:

- **A stray "and".** 51 times, about a second after a command, the listener got a third of a second of sound and the recognizer wrote "and" (once "but", once "here"). It also followed rejected commands, so it isn't the game's sound effects. Injected clips never produce it, so it comes from the microphone: a breath, or the G733's noise gate closing. Once, the plain decode of it fired Ice Form.
  - Fix: an utterance whose main transcript is only such words is noise, whatever the other hypothesis says.
  - The listener log now has each segment's loudness and its gap from the previous one, to tell breath from speech if the filter isn't enough.
  - Cause, from those log lines the next session: the segments are exact digital silence (-120 dB peak after the pre-roll). The G733's noise gate closes about a second after the last word and sends exact zeros, and the voice detector reads a third of a second of them as speech.
  - Fix: the listener drops a microphone segment whose speech part never reaches -60 dBFS, before decoding it. 20 of that session's 25 noise rejections were such segments. The other 5 ("but", "and | here") had sound in them, and the noise filter still catches those.
- **"Dispel Waterwalking" didn't catch.** Two causes:
  - Requiem gives a lesser power named "Dispel Waterwalking" while Waterwalking is on. The words were exactly "dispel" + Waterwalking and exactly that power's name, a tie, so ambiguous. (Found the next day, from the new log lines.)
    - Fix: when a command word plus a name and a bare name read the same words exactly, the command word wins, as the clash order already says.
  - Double Metaphone's alternate codes make "waterwalking" and "featherwalking" both FTRLKNK, so End Featherwalking scored 0.98 against End Waterwalking's 1.0. Michael has both spells.
  - Fix: a match through one alternate code counts 0.95, through two 0.8.
  - End Featherwalking now scores 0.90, a clear margin.
- **Bare paired names.** "Silent Steps", said exactly, scored 0.61: leading words of a name only counted after a command word.
  - Fix: a bare name may now leave off a trailing "on self" or "on target"; the self version wins, as after a command word.
- **"dual" heard as "do", "end" as "in".** "Fiery Grasp do" equipped the right hand only, and "in the candlelight" was rejected.
  - Fix: command words can have matching-only forms ("do", "dew", "doo", "duel" for "dual"; "in" for "end"). They are never recognizer hints, which would pull other speech toward them.
- **Renamed items.** A copy's own name ("Mask of the Flame Monk (2.5)") was only matched with "two five" said.
  - Fix: custom names get the same short forms as display names.
- **Command words trimmed during play.** At 17:12 the "end", "both", "left", "right", "drink" and "wear" rows on the Command words page were cut to their first form, so "dispel" and "dual" stopped working; from then on "Dispel Waterwalking" only equipped the power. Most likely an edit on that page (each row saved separately), testing whether extra forms confused the matcher; the page round-trips forms correctly. **Default** on each row restores them.
- **The plugin log** now has one line per utterance: both hypotheses, the decision, and the runner-up.
  - Before, rejections were only on the in-game Log page.
  - This session's plain-decode hypotheses are lost, which is why some in-game results (two "Dispel Waterwalking" rejections, two "Dispel Candlelight" with no response at all) can't be fully explained.
- **Vocabulary churn.** The 5 s check found a "change" almost every time (904 rebuilds in 75 minutes, same 505 entries). Each rebuild resent the hints, logged and rewrote `vocabulary.json`.
  - Fix: now only when the content really changed.

Replaying the session's 145 transcripts through the old and the new matcher (main hypothesis only; the plain one wasn't logged):

- 9 transcripts that were rejected or went to the wrong hand now work.
- The 7 "Dispel Waterwalking" and "Dispel Candlelight" that failed in game match on their main transcript in both versions: the Requiem power (17:05, 17:10) and the trimmed command words (from 17:12) explain them.
- Nothing that worked stopped working.
- The synthetic set and his recordings score exactly as before, still with no false triggers.

What a better matcher can't fix: the recognizer writing "by the walking" for Featherwalking, "claimed foot" for Flame Cloak, or "Bruce" for Iiz. Those need Teach, Meant… on the Log page, or a recognizer that knows Dovahzul. Shouts remain the weakest kind.

**Third session, the same evening** (Ultra, about 80 minutes, the build before the "Dispel" tie-break; logs kept in `out/play-2026-11-28-evening/`). 65 utterances:

- 33 accepted, 25 noise (now mostly dropped in the listener, above), 3 bits of conversation rejected, so no false triggers, and 4 misses.
- **Misses**, all the recognizer's: "there came to light" (Candlelight), "about a rocking both" (Waterwalking both), "for minora" (Warming Aura), "let it mask of the flame monk" ("equip").
- **"Dispel Waterwalking" equipped Requiem's power** twice: the command words were still trimmed, and this build had no tie-break.
- **"shiel accelerate both" became "Hold Accelerate on Self"**, refused as not a concentration spell; the next try, "accelerate both", worked.
  - Fix: the vocabulary now knows which spells are concentration spells, and "hold" only takes those.
- **"Hold Featherwalking both" let go almost at once.** The cast started, then stopped. A hold ended once the right hand's caster wasn't charging or casting, from 1.5 s after the command, so a dual cast, or a slow draw and cast animation, could end it early, and the log didn't say why. See S4.

Two requests from that session, built since:

- **Shouts by the English meaning of their words.** The game doesn't show the Dovahzul spelling in the shout menu, only the dragon script and an English translation under each word (the word of power's TNAM). "Force", "Force Balance", "Force Balance Push" now fire Unrelenting Force with that many words. These forms give way to any other name that says the same words ("Fear" stays the Fear spell, not Dismay's first word; "Animal Allegiance" stays the shout's name, which equips). They are recognizer hints too. A switch on the Vocabulary page turns them off. His shout recordings are Dovahzul, so they don't measure this yet.
- **Maintain mode.** "Maintain <spell> [hand]" keeps a self buff up: it is cast again shortly before it runs out (10 s, or a quarter of the duration for short spells), with the hand animation, dual cast when a perk and the magicka allow it, else from one hand. Michael's call: out of combat only by default, with a switch for combat; I also held it off while sneaking, since a cast makes noise, with its own switch. "End <spell>" removes the effect and stops maintaining it. Recasts wait for recitals, recording, holds and busy hands, and a spell that twice doesn't take effect waits a minute.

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

**Decision: shouts go through the game's own shout control, fed from one engine hook on `PlayerCharacter::Update` (Michael approved the hook, 2026-11-28). Real shouts, with the animation, the game's word count and its recovery.**

**Without the hook it failed.** Fed from SKSE tasks the way native casts feed the attack controls, the game's `ShoutHandler` accepted every event (`CanProcess` true, `ProcessButton` called), but `IsShouting` never turned on and no recovery started, at any hold time.
- The voice slot held the shout, and its words were taught and unlocked both by form flags and by the console's `TeachWord`/`UnlockWord`.
- Spell Hotbar NG feeds the same events from a `PlayerCharacter::Update` hook. SKSE tasks on 1.6.1170 run on rotating job threads (S8); the attack handler doesn't mind, the shout handler does.

**The hook.** One vtable hook on `PlayerCharacter::Update`, slot 0xAD on SE and AE and 0xAF on VR (CommonLib's `Actor::Update`), written at plugin load.
- It calls the original update, then sends the input feed's button events with that frame's delta.
- The 30 Hz plugin tick still runs the sequences; a mutex guards the presses between the two threads.
- All fed controls go out from the update now, the attack controls too.
- If the hook can't be written, the feed ticks from the plugin as before. Shouts then cast their word-count spell and start the recovery themselves (`dev.shoutViaInput` off does the same): no animation, and Whirlwind Sprint doesn't dash.

**Result** (`shouts` and `shout_calibrate` suites, all passing):

| Said | The game cast | Recovery it started |
| --- | --- | --- |
| "Fus" | Unrelenting Force, 1 word | 15 s |
| "Fus Ro" | 2 words | 20 s |
| "Fus Ro Dah" | 3 words | 45 s |

- "Wuld Nah Kest": Whirlwind Sprint dashes (the player moved more than 150 units).
- The next "Fus" during a recovery is refused with "Your voice is recovering".
- "Unrelenting Force" (the name) equips the shout without firing it.

**Hold times** (`shout_calibrate`):
- 0.35, 0.55 and 0.8 s all gave two words.
- 0.9, 1.25 and 1.8 s all gave three.

The settings stay at 0.55 s and 1.25 s, in the middle of each range.

**Changed with the hook:** a native cast with sheathed hands pressed too soon. The state reports drawn before the hands can cast, and an attack fed from the update lands in that gap. A draw from sheathed now waits 0.5 s.

**Also found:** words of power store their names for the dragon font, with a digit per compound vowel ("D4" is Dah, "K1n" is Kaan, "V3k" is Viik). The vocabulary used them as is, so most shouts past their first word couldn't be matched. They are now decoded with a table read from the vanilla and DLC string files.

## S4: native casts and concentration

**Decision: keep native casts as the default for the player.** Feeding the game's own attack handlers by control name works from either hand, sheathed or readied, with no hooks and no OS keypresses.

`casts` and `concentration` suites, all passing:

- "Cast Oakflesh" with weapons sheathed: the right hand drew magic and cast, and both hands were empty again afterwards. Oakflesh was active and the cast cost 91.5 magicka, the same as the spell's computed cost.
- "Cast Stoneflesh left" with weapons drawn: cast from the left hand.
- "Hold Flames right": magicka drained while held (23 in 1.5 s). "Release" stopped it (magicka then rose with regeneration).
- "Hold Flames both" with 25 magicka: the hold ended by itself when magicka ran out, so the next "release" had nothing to release.
- "Release" with no hold, and "Hold Oakflesh" (not a concentration spell), are refused with a message.

**Changed during the spike:** the plugin ended a hold only at zero magicka and could believe it was still holding after the stream had stopped. It now also ends the hold when magicka falls below max(2, a quarter of the per-second cost), on stagger or death, and when the caster is no longer charging or casting.

**Changed after Michael's play (2026-11-28):** "Hold Featherwalking both" let go almost at once in Ultra. The idle check looked only at the right hand's caster, and started 1.5 s after the command, before a slow draw and cast had begun. Now:

- A both-hands hold counts as busy while either hand's caster is.
- The idle check starts from the button press, and ends a hold only after a caster was seen busy, or if none starts within 3 s.
- `Tinvaak.log` gives the reason for every release, with the casters' states as they change.
- The suite now also holds Flames with both hands, with and without the Destruction Dual Casting perk, and checks that the drain is still going 2.5 s in.

The new log lines show the cause. Without the perk, both casters go none, start, pre-start, casting (states 0, 1, 4, 6) within 0.6 s of the press. With it, the dual cast runs on the left hand's caster alone: the right stays at 0 throughout. So the old check, which watched only the right hand, ended a dual-cast hold at its first look; Michael has the perk in Ultra. Both holds now pass.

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

**Decision: keep the design. Equip immediately rather than through the game's equip queue, and name a particular copy only when a fingerprint asks for one.**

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

- **A crash in the game's equip code** (`Actor::AddWornItem`), twice: once with the equip queued, once immediate, both times equipping the fixture's Steel Sword with that copy's extra data list named. The plugin named a copy on every equip, even when nobody asked for one. Now a copy is named only when a fingerprint asks for it (outfits and recitals record them); otherwise the game picks, as it does from its inventory menu. Unequips never name one. Equips are immediate, which also keeps them in order.
- **Ammo never showed as worn** while the equip was queued. With immediate equips it does. Skyrim.esm also has four forms named "Iron Arrow"; the fixture now gives the standard one by form ID.
- **A getter that writes.** CommonLib's `TESNPC::GetSpellList()` creates a spell list when the actor base has none. The vocabulary builder called it on every rebuild. It now reads the list directly and never creates one.

## S8: Tinvaak Dev profile and automated test mode

**Decision: works unattended.** `python tools/run_game_tests.py --suite <names>|all` builds nothing; it deploys, launches, waits for the report, closes the game, and restores everything.

- **Profile.** `tools/setup_dev_profile.py` creates `profiles\Tinvaak Dev`: 11 mods (SKSE, Address Library, Menu Framework, Engine Fixes, LeveledList Crash Fix, CrashLogger, vanilla textures and masters, Apocalypse, `Tinvaak (dev)`), local saves and INIs, windowed 1280x720, `bAlwaysActive=1`, no intro. It reads Ultra and writes nothing there.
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
- **The Dev profile needs LeveledList Crash Fix.** Without it, the Creation Club start-up scripts' `LeveledItem.AddForm` crashed in Papyrus, and every save that wrote one of those lists crashed. Ultra already has it; `setup_dev_profile.py` now enables it.
- **Saving from test mode still crashes at times**, with the fix or without it: from an SKSE task in the save's leveled-list code, from the player update in `PlayerCharacter::WriteToSaveGame`. `saveload.json` (a recital across a save and reload) runs only by name. It passed once and showed a real bug: after a load, "End <recital>" left the effects in place. The undo ledger matched effects by their saved elapsed time once, on the first tick, before the loaded effects were there. It now keeps trying for 10 s and allows for the game time since the load. That fix hasn't passed an automated run yet (the save crashed first); checklist item 6 covers it.
- **Console commands from test mode crash at times** in Engine Fixes' allocator, so the fixture uses engine calls. The follower is moved to the player on a player update, because moving it from an SKSE task crashed in `Actor::MoveToHigh`. Only `coc` at the main menu still uses the console.
- **Startup crash: Engine Fixes, not Tinvaak.** Now and then the game closed about 4.5 s after plugins loaded, before the main menu. Every time it was an access violation at `SkyrimSE.exe+0x14ddb9d`, and CrashLogger wrote nothing.
  - **Where.** CrashLogger's PDB and the Address Library put that address in `BSLightingShader::SetupGeometry` (AE ID 107300), at +0xB5D.
  - **What runs then.** Engine Fixes 7.0.19 installs three late fixes on the data-loaded message, while the main menu is already rendering. One, the BSLightingShader parallax fix, writes a 6-byte jump into that same function at +0xB7F, 0x22 bytes from the crash. Its source does nothing to keep the render code from running during the write. It skips the fix when Community Shaders is loaded.
  - **Launch-only stress runs** (`tools/launch_stress.py`, about 23 s a launch, 2026-11-28):

    | Setup | Launches | Crashed at 0x14ddb9d |
    | --- | --- | --- |
    | Tinvaak removed | 25 | 1 |
    | Tinvaak loaded | 25 | 0 |
    | Earlier test runs that night | about 18 | 3 |
    | Tinvaak loaded, parallax fix off | 60, plus 5 suite runs | 0 |

    On counts alone that isn't conclusive (about 1 chance in 15 by luck). The crash address and the timing are what tie it to the patch.
  - **Ultra has the same race; its frame rate probably keeps it rare.** LoreRim's own `EngineFixes.toml` is identical to the stock one (parallax fix on), Ultra has no Community Shaders, and its main menu wallpaper uses the same lighting shader. What differs is the frame rate. LoreRim's SSE Display Tweaks settings turn vsync on (a 164 Hz monitor). Tinvaak Dev has vsync off, no ENB or frame limiter and a 1280x720 window, so its main menu redraws as fast as the GPU allows and the game is far more often inside that function during the write. The Windows event log (back to 2026-03-20) has no `0x14ddb9d` crash outside the Dev runs on 2026-11-28, across 25 days of Ultra play (446 saves), and in Dev this crash left an event every time. Dev's frame rate isn't measured.
  - **Ruled out.** The VS 2026 switch and the prebuilt CommonLib bundle: it happens with no Tinvaak at all. The C++ runtime: the System32 runtime DLLs didn't change when VS 2026 was installed. The graphics-driver "LiveKernelEvent" reports in the same second: this PC logs 40 to 140 of them a day, and Windows files queued ones whenever it reports a crash.
  - **What we do (Michael's call, 2026-11-28): vsync on, and watch.** Tinvaak Dev now has vsync on (`iVSyncPresentInterval=1`, set by `setup_dev_profile.py`), and the test tools keep the parallax fix on.
    - `run_game_tests.py` and `launch_stress.py` add every launch's startup to `out\startup-log.jsonl` (git-ignored): the vsync setting, whether the fix was on, and any crash event. At the end of each run they print a tally per setup. The log starts with the uncapped stress runs above.
    - After a startup crash, `run_game_tests.py` launches once more, so the run still finishes.
    - `--no-parallax-fix` on either tool turns the fix off for one run, through Engine Fixes' own override file (`EngineFixesCustom.toml` with `bBSLightingShaderParallaxBug = false`), written into `mods\Tinvaak (dev)` and removed afterwards.
    - Manual launches aren't logged.
  - **Open: is vsync enough?** Uncapped it was about 1 launch in 17. About 50 logged launches with vsync and no startup crash would make the frame-rate explanation very likely (by luck, about 1 chance in 20). A startup crash with vsync on means it isn't enough; then the runner goes back to turning the fix off.
  - Release builds link the prebuilt bundle again.
- **Open: a crash in Papyrus `LeveledItem.AddForm`** during the test session, 12–30 s into the new game: 3 times in about 20 full runs on 2026-11-28, with the source and the prebuilt build, with LeveledList Crash Fix and without it. Apocalypse's start-up script adds its spell tomes to vanilla leveled lists, and the game writes a new entry through a list pointer that points into the game's read-only data. No Tinvaak code is on the stack, but Tinvaak's tasks run on job threads at the same time, so it isn't ruled out. Rerun when it happens.
- **Timing.** A full run (`--suite all`, 9 scripts, 130 checks) takes about 2 minutes:
  - the game is up 4–6 s after launch;
  - the main menu loads, the new game starts 5 s later, and the first script runs 13 s after the main menu;
  - all scripts finish in 80 s of game time.

  The runner closes MO2's session cleanly every time. Final run: 130 passed, 0 failed.
- **Bug found by the first launch.** CommonLib's `InitInfo::logRotate` is a count of files, not a size. Passing 5 MB made spdlog throw inside the `noexcept` `SKSE::Init`, which terminated the game with no crash log. It is now 2 (rotated at each launch).

## S9: VR input

Needs a VR tester; runs in M3.
