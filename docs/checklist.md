# Checklist for Michael: M0–M2 one-shot build

Automation covered what it can see: unit tests, the recognition harness on synthetic voices, and the in-game suites in the Tinvaak Dev profile (results in `docs/spikes.md`). These are the things only you can check: your voice, how it looks and feels, a gamepad, and your full list. Each item says what "pass" looks like. Note anything odd with the time it happened; the Log page and `Documents\My Games\Skyrim Special Edition\SKSE\Tinvaak.log` show what was heard.

**Setup**

- Known issue: in Tinvaak Dev the game used to close about 5 s after launch, before the main menu (about 1 launch in 17). It's a race in Engine Fixes' parallax fix, not Tinvaak, and it happens with Tinvaak removed (spike S8). Tinvaak Dev now has vsync on, which should make it as rare as it is in Ultra. If it still happens, launch again and tell me: it means vsync isn't enough.

- Run Skyrim through MO2 with the **Tinvaak Dev** profile. The SKSE Menu Framework key in this profile is **F1**; Tinvaak is a section there.
- Close MO2 before asking me to run the automated tests again (the runner refuses to start while it is open).
- To run the automated in-game tests yourself, use a normal PowerShell window in the repo: `python tools\run_game_tests.py --suite all` (about 3 minutes; Skyrim opens in a small window and closes by itself).

## 1. Your voice: the real S1 bake-off (about 15 minutes)

The test is built from your own character: load a save in the game you'll test (Ultra) once with this build, so Tinvaak writes what you can say to `SKSE\Tinvaak\vocabulary.json`. Then, from a terminal in the repo:

```powershell
python tools\make_voice_test.py
build\windows\x64\releasedbg\TinvaakListener.exe --models models --record recordings\personal-prompts.json recordings\personal
```

It shows each phrase (about 150, from your spells, shouts, items and potions, plus everyday chatter); say it, pause, and it moves on. Use your normal headset (the G733), in a normal room. Then:

```powershell
build\windows\x64\releasedbg\TinvaakListener.exe --models models --harness recordings\personal\manifest.json
```

**Pass:** at least 95% correct and at most 1 false trigger. Tell me when it's done; I read the results in `recordings\personal\results\`. The phrase list and the recordings stay on your PC; `recordings\` is git-ignored.

**Then let Tinvaak learn from it** (game closed): `python tools\learn_aliases.py` adds the recognizer's version of every name or shout it missed to `aliases.json`, where Teach's forms go. It skips single common words ("brown" for Raan); Teach those in game if you want them.

**Shouts only** (about 8 minutes, every word count of every shout you know, three takes each), then learn from it:

```powershell
python tools\make_voice_test.py --only shouts --takes 3
build\windows\x64\releasedbg\TinvaakListener.exe --models models --record recordings\shouts-prompts.json recordings\shouts
build\windows\x64\releasedbg\TinvaakListener.exe --models models --harness recordings\shouts\manifest.json
python tools\learn_aliases.py --results recordings\shouts\results\manifest.json
```

## 2. Thirty minutes of open-mic play (Tinvaak Dev)

Play normally with voice: equip, cast, shout, drink, wear outfits, run a recital. Talk, have music or a video call on, let game audio play.

**Pass:** at least 95% of the commands you meant work first try; at most one command fires that you didn't say. Check the Log page for anything it rejected.

## 3. Animations and feel

- "Cast Oakflesh" with weapons sheathed, then readied, then "Cast Stoneflesh left". **Pass:** the normal casting animation plays from that hand, and your previous hands come back afterwards.
- Stand in front of an NPC and say "Fus", then "Fus Ro", then "Fus Ro Dah". **Pass:** the shout animation plays, the push gets stronger with each word, and the voice cooldown shows on the compass. Then "Wuld Nah Kest": you dash. Try any other shouts you have.
- "Hold Flames right", wait, "Release"; then "Hold Flames both". **Pass:** a continuous flame stream that stops on release or when magicka runs out.

## 4. Gamepad

Plug in a controller. Shout and native-cast by voice while using it. Bind push-to-talk to a controller button (General page, Bind), switch to Push-to-talk, hold the button and speak.

**Pass:** the same results as with keyboard and mouse; push-to-talk only hears you while the button is held. Then choose **Press to toggle** under the key: one press turns listening on (the dot says Listening), you can say several commands, and the next press turns it off ("Listening off").

## 5. HUD and menus

- The result line (top right) and the listening dot. **Pass:** readable, fades after 2 s, says Muted, Paused or Push-to-talk when it should.
- On the General page (HUD), turn the listening indicator and the result line off and on, and move and resize each one. While that page is open both stay on screen, the result line with a sample, so you can see where they sit (if the menu hides them, close it to check). **Pass:** each changes on its own, and stays as you left it after you restart the game.
- Open every Tinvaak page under F1: General, Vocabulary, Command words, Recitals, Outfits, Followers, Balance, Log. **Pass:** nothing broken or unreadable.
- Teach, with the menu still open: on the Vocabulary page press **Teach shout** on a shout and follow the prompts at the top of the screen (each word count, three takes; after each take it shows what it heard). **Pass:** the summary says what it learned, and those dragon words work in game. Also try **Teach** on a spell name, and **Cancel teach**.
- Fix from the Log: after a missed or wrong command, open the Log page, press **Meant...** on that row and pick what you said. **Pass:** it reports what it learned, and saying it again works. Everyday single words ("brown") are refused on purpose.

## 6. Your own recitals and outfits

Make the buff recital and the water recital you actually use ("Begin recital", cast or drink, "Seal recital as …"), and two outfits ("Save outfit as …"), one of them a full set with jewelry and an enchanted or improved piece. Swap between them in a fight.

**Pass:** each runs from its name; outfits swap every piece, and the improved or enchanted copy comes back rather than a plain one. Make a save, reload, run them again, and say "End <recital>": it removes only what the recital applied.

This matters more than it looks: the automated suite can't save the game (see S8 in `docs/spikes.md`), so your save and reload is the main check that recitals, outfits and undo survive one. Also run one before you save, save, reload, and say "End <recital>".

## 7. Followers

In Tinvaak Dev the fixture's follower (Lydia) is there; in a real game, any follower. Say "Cast Heal Other on <name>" while she is hurt and not in front of you.

**Pass:** she is healed without aiming. "Cast Fireball on <name>" is refused.

## 8. Optional: your full list (Ultra)

Only if you want to. Enable `Tinvaak (dev)` in Ultra yourself; I never touch Ultra.

- Quick casts and native casts under Requiem and Ordinator: compare the magicka cost and skill XP of a voice cast and a hand cast of the same spell (this is the half of S6 automation can't reach). On vanilla the costs matched, but out of combat a hand cast of Oakflesh gave no Alteration XP while a voice quick cast gave 311. **Your call:** keep quick-cast XP as it is (there's a switch on the Balance page), give it only in combat, or give none.
- Ordinator's Vancian Magic, if you use it: voice quick casts are not counted (a known gap).
- "Cast Heal Other on <SFF follower>".

## 9. Windows Defender

**Pass:** no warning when the listener first starts. If Defender complains, tell me exactly what it said.

## 10. New after your second play session (2026-11-28), in Ultra

- **Holds with both hands.** "Hold Featherwalking both", wait ten seconds, "Release". **Pass:** the cast keeps going until you say release (or magicka runs out). If it lets go early, `Tinvaak.log` now says why, on a line starting `concentration: released`, with the casters' states just before it.
- **Maintain.** "Maintain Featherfall" and "Maintain Greater Fortify Attributes" (or whatever you keep up), then play. **Pass:** each is cast again a few seconds before it runs out, with the hand animation, and a dual cast when you have the perk and the magicka (the HUD says "Recast Featherfall, dual cast"). Nothing is recast in combat or while sneaking. "End Featherfall" removes it and it stays off. The **Maintain** page lists both with what each is waiting for; check its switches (in combat, sneaking, how early, native or quick).
- **Cast both.** "Cast Featherfall both". **Pass:** a dual cast with the perk.
- **English shout words.** "Force", "Force Balance", "Force Balance Push"; then the English words of a few other shouts you know (they're under each word on the Magic menu's shout page). **Pass:** each fires with that many words. A word that's also another name ("Fear" is a spell and Dismay's first word) means the other name.
- **The stray "and".** Nothing to do: just check, after a session, that `Tinvaak.log` has no `heard "AND"` lines. `TinvaakListener.log` should show `segment dropped: silent` about a second after most commands instead (your headset's noise gate sends exact silence, and the voice detector took a third of a second of it for speech).
- **HUD on transitions.** Quit to the main menu, load a save, go through a door. **Pass:** the listening indicator and the result line are gone on the main menu and every loading screen, like the game's own HUD, and come back in game. The General page's preview still shows them while it's open.
