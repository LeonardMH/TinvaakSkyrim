# Tinvaak — Implementation Plan

Nov 27, 2026 · Michael Leonard

> Exported from the living plan in Claude Docs (https://claude.ai/artifact/4h7MsFko1TSUUvpgr5iWc7). If the two disagree, the Claude Doc wins; re-export this file after changes.

## Overview

Tinvaak is a native SKSE plugin that puts equipment and magic under voice control: equip and cast spells, shouts and powers; equip weapons, drink potions and switch whole outfits; run multi-step Recitals; end specific effects; and cast on followers by name. Everything is set up inside the game. It targets a Nexus release, so compatibility drives every decision below.

**v1 goals**

- Spells, shouts and powers: equip any known spell by name with vanilla-style hand placement, or cast it. Shouts fire when you speak their Dovahzul words. Powers work by name.
- Items: equip weapons, shields, torches, ammo and scrolls; drink potions by name or by effect; eat food; apply poisons.
- Outfits: one phrase swaps a saved set of armor, clothing, jewelry, weapons and ammo.
- Recitals: one phrase runs a saved sequence of casts, potions and outfit changes, recorded by doing it once.
- Undo: "End \<recital>" or "End \<spell>" removes just those effects, never a blanket dispel.
- Follower targeting: cast a spell on a follower by name without aiming.
- Concentration spells by voice, via a hold/release pair.
- Open mic by default, push-to-talk optional.
- Recognition log and every setting in game. No .ini editing required for anything.
- VR-ready: no core feature depends on flat-screen-only UI or input (see Target environment).

**Non-goals**

- Follower orders, NPC dialogue by voice, AI conversation. Other mods cover these; probably never part of Tinvaak.
- Skyrim LE. Never.
- Languages other than English in v1. Keep strings and the vocabulary layer ready for localization.

**Guiding principles**

1. No ESP and no Papyrus in the core. Pure SKSE plugin, like Spell Hotbar NG. This avoids load-order slots, save baggage, and the PapyrusUtil version problems that broke Dragonborn Unlimited.
2. Nothing for the player to launch. The plugin starts, supervises and stops its own speech process.
3. Closed vocabulary. The recognizer only listens for names the player can actually use right now. That is what makes short commands fast and accurate, and what keeps open mic from firing on ordinary talk.
4. Call the game, never simulate OS keypresses. Equip, cast and dispel through engine calls. Where the engine has no direct call (firing a shout, a native cast), feed its own input handler by control name, so keybinds, gamepads and VR controllers still don't matter.
5. Degrade, don't break. A missing optional mod, an unknown form or a recognizer crash disables one feature with a log line, never the game.
6. One command model from day one. Spells, items, outfits and recitals share one grammar, one vocabulary and one executor, so nothing added later feels bolted on.

## Target environment

Build one DLL that runs on every current Skyrim runtime and coexists with large modlists. Michael's LoreRim install is the development and test bed, not the target. Anything that only works there is a bug.

**Compatibility targets**

| Area | v1 target | How |
| --- | --- | --- |
| Game runtime | SE 1.5.97, AE 1.6.640, 1.6.1170, 1.7.x | One DLL built on CommonLibSSE-NG with Address Library lookups. Bethesda shipped 1.7.99 in Aug 2026 ([source](https://www.digitalcitizen.life/skyrim-update-1-7-99-expands-mod-support-but-pc-players-may-want-to-protect-existing-modded-saves/)); Spell Hotbar NG's README reports testing on 1.7.104. |
| Skyrim VR | VR-ready; verified by VR beta testers before release | Build with CommonLibSSE-NG's VR support against SKSEVR and the VR Address Library. No core feature may depend on the ImGui menu, the flat HUD, or keyboard-only input; each has a VR path (see In-game UI and Game integration). Michael has no headset, so VR testers sign off in M3. |
| Skyrim LE | Never | Not supported. |
| Required mods | SKSE (or SKSEVR), Address Library (or VR Address Library), SKSE Menu Framework 3.x on flat | Nothing else is required. |
| Optional mods | Open Animation Replacer, Spell Hotbar NG | Detected at runtime. Absence disables one feature, never loads a broken path. |
| Plugins | No ESP | Nothing to put in the load order and nothing baked into saves except Tinvaak's own SKSE co-save records. |
| Light plugins (ESL) | Full support | Store every form as plugin name + local form ID, never a runtime form ID. Michael's list has 3,312 light plugins out of 3,491. |
| Input | Microphone first; keyboard, mouse, gamepad and VR controllers for optional bindings | Open mic by default. Push-to-talk and mute bind to any device. No simulated OS keypresses. |
| Other mods' rules | Respected | Use the game's own cost, duration and skill formulas so perk and overhaul mods (Requiem, Ordinator, etc.) apply. |

**Michael's dev install (bitforge, Windows x64)**

| Item | Found |
| --- | --- |
| Mod manager | MO2 2.5.2, portable instance at `C:\Modlists\LoreRim`, profile Ultra, 3,945 mods enabled |
| Game | `C:\Modlists\LoreRim\Stock Game`, SkyrimSE.exe 1.6.1170.0 |
| SKSE | 2.2.6 |
| SKSE Menu Framework | 3.9.0, menu key set to F6 by the LoreRim MCM and INI Settings mod (default F1) |
| Spell Hotbar NG | 1.9.9, source checked out at `C:\dev\SpellHotbarNG` |
| Other UI | dMenu 1.3.0, Norden UI, Infinity UI, Compass Navigation Overhaul |
| Gameplay | Requiem with Magic Redone, Ordinator, plus spell packs: Apocalypse, Triumvirate, Runemaster, Constellation, Sonic Mage, Wildwaker, Holy Templar, Wizarding Traversal and others |
| Followers | Simple Follower Framework plus several custom voiced followers |
| Logs | `Documents\My Games\Skyrim Special Edition\SKSE\` |
| Build tools | xmake present in the user profile, as Spell Hotbar NG's build expects |

Design for CPU-only speech recognition. Many players run Skyrim near their GPU's limit, and a recognizer that competes for VRAM is a compatibility problem.

## Prior art and lessons

No existing mod combines a modern recognizer, in-game setup and a native plugin. The closest, Dragonborn Unlimited, was last updated in Feb 2023 and still runs on Windows Speech Recognition, which Microsoft has deprecated.

| Mod | What it does | Borrow | Avoid |
| --- | --- | --- | --- |
| [Dragonborn Unlimited](https://www.nexusmods.com/skyrimspecialedition/mods/29828) 2.1 | Spells, shouts, powers and a few menus by voice | Hand words (Left/Right/Both, renameable), "Cast" prefix, Dovahzul shouts, "Clear Hands", sensitivity setting, auto-detected spells | Separate .exe the user launches, .ini config with TAB suffixes, PapyrusUtil file handoff, simulated keypresses, no ESL support, no concentration spells |
| [Dragonborn Speaks Naturally](https://www.nexusmods.com/skyrimspecialedition/mods/16514) | Spoken dialogue lines, favorites-menu equip, phrase-to-console bindings | Confidence thresholds, pause/resume phrases, name-simplifying map for long item names | Microsoft engine's 1024-phrase cap that fails silently; alternative engine needs Docker |
| [Way of the Voice](https://www.nexusmods.com/skyrimspecialedition/mods/16379) | VoiceMacro profiles for spells and shouts | "Best version of a spell type" commands | All configuration outside the game |
| [Spell Hotbar NG](https://www.nexusmods.com/skyrimspecialedition/mods/193653) 1.9.9 | Hotbar casting, pure SKSE, configured in SKSE Menu Framework | Build setup (xmake, CommonLibSSE-NG submodule, vendored menu API header), script casting through the shout animation, magicka cost and refund handling, shout cooldown handling, concentration interrupt handling | Its code directly: it is GPL-3.0 and Tinvaak is MIT. Study it, write our own. |
| SkyrimNet, Mantella | AI conversation with NPCs, Whisper speech to text | Local recognition, push-to-talk | GPU-bound recognizers and open dictation for short commands |

**License note for Claude Code.** Tinvaak's repo is MIT. Do not paste code from Spell Hotbar NG (GPL-3.0) into it. The SKSE Menu Framework API header is LGPL-2.1 and may be vendored unchanged with its license file, as Spell Hotbar NG does. Check every third-party library's license before adding it and record it in `THIRD_PARTY.md`.

## Architecture

Tinvaak is two processes. `Tinvaak.dll` runs inside Skyrim and owns game state, vocabulary, matching and every game action. `TinvaakListener.exe` owns the microphone, voice activity detection and speech recognition. The plugin starts, watches and stops the listener, and they talk over a named pipe.

```mermaid
flowchart LR
  subgraph Plugin["Inside Skyrim: Tinvaak.dll"]
    PTT["Push-to-talk input<br/>key, mouse or gamepad"] --> IPC["IPC client<br/>restarts the listener"]
    VOC["Vocabulary builder<br/>what the player can say"] --> MAT["Matcher (core)<br/>grammar and scoring"]
    IPC -- text --> MAT
    MAT -- command --> EXE["Command executor<br/>commands and recitals"]
    EXE --> UI["UI<br/>menu pages, HUD, log"]
    UI -- saves --> DATA["User data<br/>settings, recitals, outfits"]
    EXE -- action --> ADP["Game adapter<br/>RE:: calls, game thread"]
  end
  subgraph Listener["TinvaakListener.exe"]
    AUD["Audio capture<br/>miniaudio, 16 kHz mono"] -- audio --> VAD["Silero VAD<br/>cuts utterances"]
    VAD -- utterance --> ENG["Speech engine<br/>sherpa-onnx, biased"]
    ENG -- n-best --> SRV["IPC server<br/>vocab in, n-best out"]
  end
  IPC -- "named pipe: vocab, PTT" --> SRV
  SRV -- "named pipe: n-best text" --> IPC
```

Speech moves up the listener, crosses the pipe as text, and moves down the plugin to a game action. Nothing in the listener touches the game.

**Why a separate listener process**

- Speech libraries (ONNX Runtime, model weights) stay out of Skyrim's address space. Another plugin that ships its own `onnxruntime.dll` cannot collide with ours.
- A recognizer crash cannot take the game down. The plugin restarts it.
- The listener runs on its own, so the WAV test harness and Claude Code can exercise recognition without the game.

**Components**

| Component | Lives in | Responsibility |
| --- | --- | --- |
| `core` library | Linked into the plugin and tests | Pure C++23, no game or Windows types: command grammar, matcher, phonetic scoring, recital model and rules, JSON schemas |
| Game adapter | Plugin | Every `RE::` call: known spells, equip, cast, dispel, followers, events. Runs only on the game thread |
| Command executor | Plugin | Turns a matched command into adapter calls; owns the recital runner |
| Vocabulary builder | Plugin | Builds the live phrase list from known spells, shouts, powers, carried items, outfits, recitals, followers and aliases; pushes it to the listener |
| UI | Plugin | SKSE Menu Framework pages, HUD toasts, recognition log |
| Supervisor + IPC client | Plugin | Spawns the listener, handshake, heartbeat, restarts |
| Audio capture | Listener | WASAPI capture through miniaudio, 16 kHz mono |
| VAD + ASR engine | Listener | Silero VAD; recognizer behind an `IEngine` interface (see Speech recognition) |
| IPC server | Listener | Receives vocabulary and push-to-talk state, returns n-best transcripts |

**Threads**

- Plugin: the game thread does all `RE::` work through `SKSE::GetTaskInterface()->AddTask`. One IPC reader thread queues messages. One timer thread posts recital ticks (about 30 Hz) only while a recital runs. No engine hooks in v1.
- Listener: capture thread, inference thread, IPC thread. The process runs at below-normal priority with its inference threads capped (default 2) so it never competes with the game for a full core.

**Lifecycle**

1. `kPostLoad`: start the listener with `CreateProcess` (`CREATE_NO_WINDOW`) inside a Job Object with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, so it always dies with the game.
2. Handshake: the listener sends `Hello` with protocol version, engine name and model id. A version mismatch disables voice with a clear message in the menu.
3. After `kPostLoadGame` or `kNewGame`: build the vocabulary and send it.
4. Heartbeat every 2 s. On loss, restart after 1 s, 5 s, then 30 s; after the third failure, stop and show the reason in the menu.
5. Game exit: send `Shutdown`; the job object covers crashes.

**Pipe protocol** (`\\.\pipe\Tinvaak-<game pid>`, each message a little-endian uint32 length plus UTF-8 JSON)

| Message | Direction | Payload |
| --- | --- | --- |
| `Hello` | Listener to plugin | protocol version, engine, model id, sample rate |
| `SetVocabulary` | Plugin to listener | generation number, bias phrases (spell, shout, item, outfit, recital and follower names, Dovahzul words) |
| `SetListening` | Plugin to listener | mode (push-to-talk or open mic), active flag, VAD sensitivity |
| `PushToTalk` | Plugin to listener | down or up |
| `Utterance` | Listener to plugin | vocabulary generation, n-best transcripts with scores, audio duration, VAD-end-to-result time |
| `Level` | Listener to plugin | microphone RMS at 10 Hz, only while the settings page is open |
| `Heartbeat`, `Error`, `Shutdown` | Both | status and reason text |

**One utterance, end to end:** VAD hears speech start (or push-to-talk goes down), the listener buffers audio until VAD end (or push-to-talk up), the recognizer returns n-best text, the plugin matcher picks a command or rejects, the executor runs it on the game thread, then a HUD toast and a log entry record what happened. Target: under 300 ms from end of speech to action on a mid-range CPU.

## Speech recognition

Use sherpa-onnx (Apache-2.0) in the listener: Silero VAD to cut utterances, then a small offline English transducer biased toward the live vocabulary, then our own matcher in the plugin. Confirm the model choice with spike S1 before building on it.

**Why this shape**

- Commands come from a closed, changing set: the spells, shouts, powers, items, outfits, recitals and followers the player has right now. The recognizer only has to pick among them.
- Many names are not English: Dovahzul words, Ayleid-sounding spell names from packs. Vosk, the usual small-vocabulary choice, can only use words already in its lexicon, so those names would be dropped ([Vosk adaptation docs](https://alphacephei.com/vosk/lm)). Subword models avoid that.
- sherpa-onnx transducers accept plain-text hotwords, tokenized at load time, that bias decoding toward given phrases. Only transducer models with `modified_beam_search` support it ([hotwords docs](https://k2-fsa.github.io/sherpa/onnx/hotwords/index.html)). The listener rebuilds the recognizer in the background when the vocabulary changes and swaps it in.
- One library also brings Silero VAD, an open-vocabulary keyword spotter and Moonshine models, so the spike can compare options without new dependencies.

**Engine interface (listener)**

```cpp
struct Hypothesis { std::string text; float score; };
struct EngineResult { std::vector<Hypothesis> nbest; float audioSec; float decodeMs; };
class IEngine {
public:
    virtual ~IEngine() = default;
    virtual bool Load(const EngineConfig&) = 0;             // model paths, threads
    virtual void SetBias(const std::vector<std::string>&) = 0; // live vocabulary
    virtual EngineResult Decode(std::span<const float> pcm16k) = 0;
};
```

Ship one engine in v1. Keep the interface so a second engine can be added without touching the plugin.

**Spike S1: recognizer bake-off.** Michael records about 150 clips through the listener's `--record` mode: spell, item and outfit names from his game, hand words, Dovahzul shouts, recital names, follower names and 20 non-command phrases. Run every candidate on the same clips and pick the best that meets the bar.

| Candidate | Notes |
| --- | --- |
| sherpa-onnx offline zipformer transducer (English) + hotwords | Default pick. Smallest model that meets the bar |
| sherpa-onnx open-vocabulary keyword spotter, 3.3M-parameter GigaSpeech model ([docs](https://k2-fsa.github.io/sherpa/onnx/kws/index.html)) | Keywords must be pre-tokenized, so the listener would need SentencePiece to tokenize spell names at runtime |
| Moonshine tiny or base, via sherpa-onnx | Built for short, variable-length audio; Moonshine Tiny needs 5x less compute than Whisper tiny.en on a 10 s segment at the same word error rate ([paper](https://arxiv.org/abs/2410.15608)) |
| whisper.cpp with a GBNF grammar | Fallback only: heavier model, and its grammar is matched character by character, which has known prefix problems |

Pass bar: at least 95% correct command on the clip set, at most 1 false trigger across the 20 non-command clips plus a 10-minute open-mic recording of play with chatter and game audio, median end-of-speech to result under 250 ms on 2 threads, listener under 400 MB RAM and idle CPU under 1%.

**Matcher (core, runs in the plugin)**

1. Normalize each n-best hypothesis: lowercase, strip punctuation, collapse spaces, map number words.
2. Parse it against the command grammar (next section) with the current vocabulary as slot values.
3. Score each candidate: token-level similarity on Double Metaphone codes, plus edit distance on the raw text, plus learned aliases as exact matches. Take the best over all n-best entries.
4. Accept only if the score clears a threshold and beats the runner-up by a margin. Commands that remove effects or target followers need a higher threshold.
5. Anything rejected goes to the recognition log as a near miss with its top two candidates.

**Listening modes**

- Open mic (default): Silero VAD finds each utterance. Nothing happens unless the matcher accepts a command, so ordinary talk, voice chat and game audio fall below the thresholds. Pause and resume phrases (defaults "Tinvaak rest" and "Tinvaak listen") and a bindable mute toggle stop listening entirely. A headset is recommended; the Nexus page says so.
- Push-to-talk (optional): hold a bindable key, mouse button, gamepad or VR controller button. Thresholds can be looser because intent is explicit.
- Never listen while a menu, the console or dialogue is open, or while the game is paused. Context decides which slot values are live; for example, follower names only when a follower is loaded.

**Learned pronunciations.** In the vocabulary page, "Teach" records the player saying a name three times and stores the transcripts as aliases. This fixes odd mod names without any model training.

## Command grammar

Every v1 command is one short utterance built from fixed command words and live slot values. All command words are renameable in the menu, and each can have several spoken forms.

| Form | Example | Result |
| --- | --- | --- |
| `<spell>` | "Fireball" | Equip like the vanilla favorites hotkey: right hand first; said again while it is in the right hand, the left hand too. Configurable: vanilla, always right, always left |
| `<spell> <hand>` | "Fireball left", "Flames both" | Equip to that hand. Hand words: left, right, both, plus aliases such as "offhand" |
| `cast <spell>` | "Cast Oakflesh" | Cast once without leaving it in your hands, in the current cast mode (native or quick, see Game integration) |
| `cast <spell> on <follower>` or `<spell> <follower>` | "Cast Close Wounds on Lydia" | Cast on that follower without aiming |
| `hold <spell> [<hand>]` | "Hold Flames right" | Start a concentration spell in that hand |
| `release` | "Release" | Stop every concentration cast Tinvaak started |
| `<Dovahzul words>` | "Fus", "Fus Ro Dah" | Fire the shout at that many words, if known |
| `<shout name>` | "Unrelenting Force" | Equip the shout without firing |
| `<power>` / `cast <power>` | "Dragonskin" | Equip the power / use it |
| `<weapon or shield> [<hand>]`, `equip <item> [<hand>]` | "Steel Sword", "Equip Hunting Bow" | Equip that item. One-handed weapons follow the same hand rules as spells |
| `unequip <item>` | "Unequip Steel Shield" | Unequip it |
| `torch` | "Torch" | Equip a torch in the left hand |
| `<scroll> [<hand>]` / `cast <scroll>` | "Cast Scroll of Fireball" | Equip the scroll / use one |
| `drink <potion>` / `drink <effect>` | "Drink restore health" | Drink that potion. By effect, pick per setting: strongest, weakest, or smallest that covers what is missing |
| `eat <food>` | "Eat Vegetable Soup" | Eat it |
| `apply <poison> [<hand>]` | "Apply Paralysis Poison right" | Poison the weapon in that hand (default right) |
| `<outfit>` / `wear <outfit>` | "Wear Town Clothes" | Change into that outfit |
| `previous outfit` | "Previous outfit" | Change back to what you wore before the last outfit change |
| `save outfit [as <name>]` | "Save outfit as Town Clothes" | Save everything currently worn as an outfit |
| `clear hands` | "Clear hands" | Unequip both hands |
| `<recital>` | "Fish Mode" | Run that recital |
| `halt` | "Halt" | Stop the running recital after the current step |
| `end <recital>` | "End Fish Mode" | Undo what that recital applied |
| `end <spell>` | "End Featherfall" | Remove that spell's active effects from you |
| `begin recital` | "Begin recital" | Start recording |
| `seal recital [as <name>]` | "Seal recital as Morning Routine" | Save the recording. Without a name it is saved as "New recital N" for renaming in the menu |
| pause / resume phrases | "Tinvaak rest", "Tinvaak listen" | Stop and restart listening |

**Rules**

- Slot values come only from the live vocabulary: what the player knows, carries, has saved, or has nearby right now.
- Name clashes resolve in this order: recital, outfit, spell or shout, power, item. An explicit verb ("cast", "equip", "drink", "wear") always wins over the order. The menu warns about every clash.
- Items match on their display name, including player-renamed and enchanted items. Several copies with the same name resolve to an equipped or favorited copy first, then the most valuable.
- Long names get an automatic short form when it is unique, for example the text after a colon or a pack prefix.
- `seal recital as <name>` and `save outfit as <name>` are the only commands that keep free text from the transcript.
- The grammar is data in `core`: a table of command patterns with slot types, shared by every command kind.

## Game integration

Every action goes through the game's own systems so costs, perks, cooldowns and other mods' changes apply. All of it runs on the game thread. The CommonLibSSE-NG calls named below are the starting points; Claude Code should confirm each signature in the headers before use.

| Capability | Approach | Engine pieces to start from |
| --- | --- | --- |
| Known spells, powers, shouts | Union of the player's base spells, added spells and shouts. Keep player-castable types with a display name; drop abilities, diseases, hidden and unnamed forms | `PlayerCharacter`, `TESNPC::actorEffects`, `addedSpells`, `SpellItem::GetSpellType`, `TESShout` |
| Inventory | Items the player carries, with display names (custom names, enchantments, temper) and the instance data that tells copies apart | `Actor::GetInventory`, `InventoryEntryData`, `ExtraDataList` |
| Vocabulary refresh | Rebuild after game load, when the Magic, Inventory, Book or Stats menu closes, when inventory changes, and on a cheap 5 s diff while playing | `MenuOpenCloseEvent`, `TESContainerChangedEvent` sinks |
| Equip spells | Equip to left, right, both or voice slot; vanilla hotkey placement by default | `ActorEquipManager::EquipSpell`, `EquipShout`, default equip slots from `BGSDefaultObjectManager` |
| Equip items | Equip the specific copy (its extra data list), so the right enchanted or tempered item is used | `ActorEquipManager::EquipObject` / `UnequipObject` |
| Potions and food | Use them the way the game does: equipping an alchemy item consumes it | `EquipObject` on `AlchemyItem` |
| Poisons | Apply to the weapon in the chosen hand, respecting perks that add doses | Poison data on the inventory entry (spike S7) |
| Outfits | Unequip what the outfit replaces, then equip pieces in order: body, other armor, hands, ammo | equip manager, `BGSBipedObjectForm` slot masks |
| Cast once, native mode | Equip to the target hand, feed that hand's attack control as an in-engine button event held for the spell's charge time, release, then restore the hand. The game plays its own animation and applies cost, XP and perks itself | `PlayerControls` handlers, `ButtonEvent`, `GetMagicCaster` |
| Cast once, quick mode | Script cast from the matching caster. Charge magicka first with the game's cost formula; refund if the cast fails, for example a target-location spell with no valid spot | `MagicCaster::CastSpellImmediate`, `SpellItem::CalculateMagickaCost`, `DamageActorValue` / `RestoreActorValue` |
| Skill XP, quick mode | Award the cast's skill experience so quick casts level like normal casting. Spike S6 matches it to vanilla values; a setting can turn it off | `PlayerCharacter::AddSkillExperience` |
| Concentration | Start the cast on the hand's caster with its per-second cost set on the caster, so the game drains magicka; stop on `release`, when magicka runs out, or on a stagger | `MagicCaster::currentSpellCost`, `InterruptCast` |
| Shouts | Put the shout in the voice slot and feed the shout control a held button state for as long as the spoken word count needs, so the game plays the animation, checks unlocked words and sets the cooldown. Restore the previous power after | `PlayerControls::shoutHandler`, `ButtonEvent`, `"IsShouting"` graph variable, `voiceRecoveryTime` |
| End a spell | Dispel the player's active effects whose source spell or potion matches | `MagicTarget::GetActiveEffectList`, `ActiveEffect::Dispel` |
| Followers by name | Candidates: loaded actors that are player teammates, alive, within a configurable range (default 4,000 units). Match on display name plus nicknames | `ProcessLists` high actors, `Actor::IsPlayerTeammate` |
| Cast on a follower | Cast with the follower as target. Refuse self-only spells and, by default, hostile spells | `CastSpellImmediate` target argument, `MagicItem::IsHostile` |
| Action tracking (recital recording) | Listen for the player's casts, consumed items and equipment changes | `TESSpellCastEvent`, `TESEquipEvent` sinks |
| Interruptions | Watch knockdown, stagger, death and menu state | actor state, `TESHitEvent` |
| Form references | Resolve stored plugin + local ID at load | `TESDataHandler::LookupForm` |
| Bindings | Own input event sink for push-to-talk and mute: keyboard, mouse, gamepad, and VR controller events on SKSEVR | `BSInputDeviceManager` event source; VR input path checked in S9 |

**Quick casts and perks.** Some perks only notice casts made from the hands. Ordinator's Vancian Magic is one: Spell Hotbar NG counts those casts itself. Tinvaak should do the same through a small "cast observers" list, and document known gaps on the Nexus page.

**Spikes for this section**

- **S3 shouts:** fire 1-, 2- and 3-word shouts from voice with remapped keys and with a gamepad.
- **S4 native casts and concentration:** both feed a hand's attack control. Native-cast a fire-and-forget spell from each hand with magic sheathed and readied; sustain Flames from both hands; stop cleanly on `release` and on magicka exhaustion.
- **S5 follower casts:** test each delivery type (touch, aimed, target actor, target location) against a follower beside you and one behind an obstacle. For aimed spells that miss, decide between "face the follower first" and "apply directly".
- **S6 quick-cast costs and XP:** compare magicka cost and skill XP for 10 spells cast by hand and by quick cast, with Requiem loaded and without it.
- **S7 items and outfits:** equip a specific enchanted copy among duplicates, drink by effect, eat, apply a poison, and swap a 10-piece outfit in combat.
- **S9 VR input:** confirm on SKSEVR that the input sink sees VR controller buttons. Needs a VR tester; can run late.

**Cast modes.** Equip commands leave the spell in your hand and you cast it yourself, with the game's normal animations. For `cast <spell>`, follower casts and recital steps there are two modes, set globally and overridable per recital:

- **Native** (default for single casts): the game's own casting animation, cost, XP and perks. Takes the spell's charge time and briefly borrows a hand, then puts back what was there.
- **Quick** (default for recitals): a script cast, near-instant, with no hand animation; only the spell's effect art and sound show. Tinvaak charges the cost and awards XP itself.

No custom voice-cast animations in v1.

## Recitals

A recital is a named, ordered list of steps (casts, potions, outfit changes) that runs from one phrase and can be undone as a unit. Its rules live in `core` as a state machine driven by a fake clock in tests and by the timer thread in game.

**Data model** (one recital, as stored in the co-save and in `library.json`)

```json
{
  "id": "b1f3c2",
  "name": "Fish Mode",
  "aliases": ["fish form"],
  "steps": [
    { "kind": "cast", "form": { "plugin": "Skyrim.esm", "id": "0x000AAAAA" }, "skipIfActiveSec": 30, "undo": "dispel" },
    { "kind": "cast", "form": { "plugin": "SomeSpellPack.esp", "id": "0x000812" }, "skipIfActiveSec": 0, "undo": "recast" },
    { "kind": "consume", "form": { "plugin": "Skyrim.esm", "id": "0x000BBBBB" }, "skipIfActiveSec": 60, "undo": "dispel" },
    { "kind": "outfit", "outfit": "swim-gear", "undo": "restoreOutfit" }
  ],
  "castMode": "quick",
  "magickaPolicy": "castWhatFits",
  "afterRun": { "restoreHands": true, "equip": null },
  "onStagger": "pause",
  "stepGapMs": 350,
  "order": "asRecorded"
}
```

Form IDs above are placeholders for the schema; real recitals store whatever was recorded.

**Recording.** "Begin recital" starts capturing the player's cast events. Every spell, power or shout cast, potion or food consumed, and outfit change, by hand or by voice, becomes a step, and duplicates in a row collapse. "Seal recital" saves it. A HUD line shows "Recording: 3 steps" until sealed. Recording times out after 3 minutes. The menu can also build or edit a recital from a searchable list of known spells.

**Running**

1. Resolve every step. Steps whose form is missing or unknown to this character are skipped and listed in the log.
2. Drop steps whose effect is already active with more than `skipIfActiveSec` remaining (0 means always cast).
3. Check magicka against the sum of the remaining costs and apply `magickaPolicy`: `cancel` (do nothing, say why), `castWhatFits` (cast in order until the next one doesn't fit), or `waitForRegen` (pause until it fits, give up after 20 s).
4. Snapshot both hands and the voice slot.
5. Run each step through the same path as its single command, in the recital's cast mode, `stepGapMs` apart so effects and sounds don't pile up. `order: shortestLast` is an option so short buffs are freshest when the recital ends.
6. After the last step, apply `afterRun`: restore the snapshot, or equip a chosen loadout instead.
7. Record each applied effect instance (spell, start time) in an in-memory ledger keyed by recital id, for undo.

**Stopping.** "Halt" stops after the current step. Stagger, knockdown or a blocking menu applies `onStagger`: `pause` (resume when control returns) or `cancel`. Death always cancels.

**Undo ("End \<recital>")**

- `dispel` steps (spells and potions): dispel only the effect instances in the ledger. If the ledger has no entry, fall back to dispelling all effects from that source and say so in the log.
- `recast` steps: cast the spell again. This is for toggle spells that switch off when cast a second time.
- `removeSpell` steps: remove the spell from the player. Only for spells that are abilities, which dispel cannot remove ([CK wiki](https://ck.uesp.net/wiki/DispelAllSpells_-_Actor)).
- `restoreOutfit` steps: put back what was worn before the recital changed outfits.
- Default undo per step is chosen from its type and shown in the editor, so the player can override it.
- A transformation only fully reverts if its own script cleans up when the effect ends. Note that in the editor tooltip.

**Storage and sharing.** Recitals belong to the character. They live in the SKSE co-save, so they follow that character's saves and never leak into another playthrough. A shared library (`library.json`) holds recitals and outfits across characters: "Save to library" in one character and "Add from library" in another, one click each, with a preview of which steps this character can't use. Exporting or importing the library file covers sharing between players. Library entries that reference missing plugins stay and show as "missing".

## Outfits

An outfit is a named set of worn equipment that one phrase puts on. Outfits are per character, like recitals, and can go through the same shared library.

- **Contents:** armor, clothing and jewelry by body slot, plus both hands, ammo, and optionally the spells in your hands. Each piece is stored as a form reference plus a fingerprint of the copy (enchantment, temper level, custom name) so the right copy is found among duplicates.
- **Saving:** "Save outfit as \<name>" captures everything worn. The menu can add, remove and reorder pieces, or build an outfit from the inventory.
- **Wearing:** unequip what is worn in the slots the outfit covers, then equip in order: body, other armor, hands, ammo. Pieces no longer carried are skipped and reported on the HUD.
- **Remove everything else:** per-outfit option, off by default, that also empties slots the outfit doesn't cover.
- **Previous outfit:** the last thing worn before each change is remembered, which is what `previous outfit` and recital undo use.
- **In recitals:** an outfit change is a step like any other, so "Fish Mode" can swap into swim gear and cast Waterbreathing in one phrase.

## In-game UI

All setup happens in a "Tinvaak" section of SKSE Menu Framework, the same menu Spell Hotbar NG uses. Its API header (vendored at `lib/SKSEMenuFramework/`) provides section pages (`AddSectionItem`), extra windows (`AddWindow`), HUD drawing (`AddHudElement`), input callbacks and `IsAnyBlockingWindowOpened`.

**Pages**

| Page | Contents |
| --- | --- |
| General | Enable voice; listening mode (open mic or push-to-talk); push-to-talk and mute bindings (keyboard, mouse, gamepad, VR controller); pause and resume phrases; microphone device; live level meter; sensitivity and acceptance threshold; equip style for bare spell names (vanilla, always right, always left); default cast modes; listener status with restart button |
| Vocabulary | Every live spell, shout, power, item, outfit, recital and follower with its spoken forms; add or remove aliases; "Teach" to record a pronunciation; exclude an entry from listening; warnings for name clashes |
| Recitals | This character's recitals with run, edit, duplicate, delete, save to library; "Add from library"; step editor with drag to reorder, per-step skip threshold and undo method, cast mode, magicka policy, after-run loadout, stagger behaviour; "missing" markers |
| Outfits | This character's outfits with wear, edit, delete, save to library; "Save current outfit"; piece editor built from the inventory; remove-everything-else option |
| Command words | Spoken forms for left, right, both, cast, hold, release, equip, unequip, drink, eat, apply, wear, end, halt, clear hands, begin and seal recital, save outfit, previous outfit, pause, resume |
| Followers | Followers in range, their names as heard, nicknames, allow hostile spells (off by default) |
| Balance | Magicka multiplier, cooldown, skill XP for quick casts on or off, optional unlock |
| Log | Last 200 utterances, newest first: time, transcript n-best, matched command or reject reason, score and margin, latency, result. Filter by accepted or rejected; copy one entry; export to a file for bug reports |

**HUD feedback.** One small line through `AddHudElement`, top right by default and movable: what was heard and what happened ("Fireball, right hand", "Didn't catch that", "Not enough magicka"). It fades after 2 s. A small indicator shows the listening state: listening, paused, or push-to-talk held. Both can be hidden. If the HUD element fails to register, fall back to the game's corner notification.

**VR.** SKSE Menu Framework's ImGui menu is not known to render inside the headset, and nobody on the project can check yet. Keep every setting in a UI-independent model in `core`, so a second front end is cheap. On SKSEVR, the listener opens a small desktop settings window (`TinvaakListener --settings`) that edits the same model and applies changes live over the pipe, and HUD feedback uses the game's own notifications, which VR shows. Voice itself needs no UI, so open mic works in VR from the first launch. S9 and the VR testers confirm all of this.

**Text and localization.** All UI strings come from a JSON string table under `Data/SKSE/Plugins/Tinvaak/lang/`, so translators can work without code. English only in v1.

## Data and persistence

User data lives in the SKSE folder under My Games, next to the logs, as Spell Hotbar NG does (`...\SKSE\SpellHotbarNG\settings.json` on Michael's machine). This keeps it out of mod-manager overwrite folders and survives reinstalls.

| Data | Location | Contents |
| --- | --- | --- |
| `settings.json` | `Documents\My Games\Skyrim Special Edition\SKSE\Tinvaak\` | Global settings, command words, bindings |
| `aliases.json` | same | Spoken aliases and taught pronunciations, keyed by form reference. Global, because they describe the player's voice, not the character |
| `library.json` | same | Shared library of recitals and outfits |
| Recitals and outfits | SKSE co-save, record `TVKR` | This character's recitals and outfits; they travel with its saves |
| Undo ledger | SKSE co-save, record `TVKL` | Recital effect instances and previous outfits, so undo stays precise after a reload |
| `Tinvaak.log` | `...\SKSE\` | Plugin log (spdlog), rotating, 2 files of 5 MB |
| `TinvaakListener.log` | `...\SKSE\` | Listener log, same rotation |
| Models | `Data\SKSE\Plugins\Tinvaak\models\<model id>\` | Shipped with the mod, read-only |
| Listener | `Data\SKSE\Plugins\Tinvaak\TinvaakListener.exe` plus its DLLs | Shipped with the mod |

Resolve the My Games path through SKSE's log directory helper, not a hard-coded path. That covers OneDrive-redirected Documents folders and the GOG build's folder name.

**Rules**

- Every form reference, in files and in the co-save, is `{ "plugin": "<file name>", "id": "0x<local id>" }`. Light plugins store the 12-bit local ID. Never store runtime form IDs, because load orders change between sessions.
- Each file and co-save record carries a schema version. `core` owns migrations and unit tests cover each one.
- Write files atomically: write `<name>.tmp`, flush, then replace. Keep one `.bak` of the previous version.
- Recitals and outfits are per character. Settings, aliases and the library are global. Steps or pieces a character can't use are skipped, not deleted.
- Never write audio to disk except during an explicit "Teach" or `--record` session, and delete teach audio once its transcripts are stored.

## Balance and the optional unlock

Voice casting is a convenience, and everything that would change difficulty is off or neutral by default.

| Setting | Default | Effect |
| --- | --- | --- |
| Voice cast magicka multiplier | 1.0 | Applied after the game's own cost formula |
| Recital magicka multiplier | 1.0 | Applied per step on top of the above |
| Voice cast cooldown | 0 s | Minimum time between voice casts |
| Skill XP from voice casts | On | Matches hand casting (spike S6) |

**Lore unlock (lowest priority; cut it if it costs more than a day).** When enabled, voice commands stay locked until a condition is met, and the HUD says why. No ESP, so conditions only read existing game state:

- The player has learned at least one Word of Power.
- Or the player has read a book chosen in the menu from a searchable list of books, for example a tome about the Voice.

Unlock state is checked when voice input arrives, so there is nothing to save. Default: off.

## Repo, build and conventions

Work in [LeonardMH/TinvaakSkyrim](https://github.com/LeonardMH/TinvaakSkyrim) (MIT; today it holds only the license). Mirror Spell Hotbar NG's proven build setup: xmake, MSVC, C++23, CommonLibSSE-NG as a pinned git submodule from the `ng` branch of [alandtse/CommonLibVR](https://github.com/alandtse/CommonLibVR/tree/ng).

**Layout**

```text
TinvaakSkyrim/
  xmake.lua                 targets: tinvaak_core (static), Tinvaak (SKSE DLL), TinvaakListener (exe), tinvaak_tests
  build.bat                 configure + build; reads build.local.bat (not in git)
  deploy.bat                copy DLL, PDB, listener, models into TINVAAK_DEPLOY_DIR
  CLAUDE.md                 working rules for Claude Code (below)
  THIRD_PARTY.md            every dependency, version, license
  docs/PLAN.md              this plan, exported
  lib/commonlibsse-ng/      submodule, pinned
  lib/SKSEMenuFramework/    vendored API header + LICENSE, unchanged
  src/core/                 grammar, matcher, phonetics, recital engine, schemas (no RE::, no windows.h)
  src/plugin/               SKSE entry, game adapter, executor, vocabulary, UI, supervisor, IPC client
  src/listener/             audio, VAD, IEngine + sherpa-onnx engine, IPC server, --record and --harness modes
  src/shared/ipc/           message structs + JSON (de)serialization used by both sides
  tests/core/               doctest unit tests, run on Windows and Linux
  tests/game/               in-game test scripts (JSON) for test mode
  tests/harness/            WAV clip sets + expected commands (clips git-ignored, manifest committed)
  tools/                    fetch_models.py (SHA-256 checked), package.py (Nexus archive), deploy helpers
  res/lang/en.json          UI strings
```

**Dependencies**

| Dependency | Use | License |
| --- | --- | --- |
| CommonLibSSE-NG (alandtse) | Game API, multi-runtime | MIT |
| SKSE Menu Framework API header | Settings pages, HUD | LGPL-2.1, vendored unchanged |
| sherpa-onnx, prebuilt Windows x64 release, pinned | VAD and recognition in the listener | Apache-2.0 |
| ONNX Runtime (bundled with sherpa-onnx) | Inference | MIT |
| miniaudio | Microphone capture | Public domain or MIT-0 |
| nlohmann\_json | Files and IPC | MIT |
| spdlog (through CommonLib) | Logs | MIT |
| doctest | Unit tests | MIT |

Write our own Double Metaphone or use an MIT-licensed one. Record every addition in `THIRD_PARTY.md` before merging.

**Dev loop on bitforge**

1. `build.bat releasedbg` builds all targets.
2. `deploy.bat` copies output to `TINVAAK_DEPLOY_DIR`, set in `build.local.bat` to `C:\Modlists\LoreRim\mods\Tinvaak (dev)`.
3. Two MO2 profiles in the LoreRim instance. **Ultra** stays Michael's full game and is never modified. **Tinvaak Dev** is a new, minimal profile on the same Stock Game: SKSE and whatever LoreRim needs to boot it, Address Library, SKSE Menu Framework, a few spell packs, a follower, and `Tinvaak (dev)`. It starts in a fraction of the full list's time.
4. Launch through MO2's command line with the profile and its SKSE executable entry. Claude Code confirms the exact syntax for MO2 2.5.2 in spike S8.

**Automated in-game tests.** A dev-only setting turns on test mode. When the main menu opens, the plugin loads a named test save, runs a script from `tests/game/*.json` (commands injected after the recognizer, or WAV clips played through the listener), checks results through the game adapter (equipped forms, active effects, magicka, inventory counts), writes `TinvaakTestReport.json` to the SKSE log folder, and quits the game. Claude Code runs this loop on its own. Michael's checklist then covers only what needs eyes and ears: animations, HUD look, the real microphone.

**CI.** A GitHub Actions workflow on `windows-latest` builds every target, runs `tinvaak_tests`, and uploads the DLL, listener and PDBs as artifacts. A second job runs the core tests on `ubuntu-latest`, which keeps `core` honest about having no Windows or game dependencies.

**CLAUDE.md rules to write first**

- Claude Code may create the Tinvaak Dev profile (approved by Michael) and launch Skyrim, only through that profile, for automated test runs, and must close it afterwards. It never changes the Ultra profile, LoreRim's mod folders or the Stock Game.
- After automated tests pass, end each milestone with a short checklist for Michael covering what automation can't see, and wait for his results before the next milestone.
- Build and deploy on Windows. A Linux session can only work on `core`, `shared` and their tests.
- No `RE::` types or `windows.h` in `src/core`. Game-facing code goes through the adapter.
- Every `RE::` call runs on the game thread, null-checks its pointers, and logs and returns on failure. Never throw across the SKSE boundary.
- Never copy code from Spell Hotbar NG or any GPL project. Read for understanding, then write our own.
- Confirm CommonLib signatures in the submodule headers before using them; don't rely on memory.
- Keep VR in mind: no feature may depend only on the ImGui menu, the flat HUD or keyboard input.
- Keep commits small, one concern each, with the milestone in the message.

## Milestones

Four milestones. Spikes run as one batch, and each milestone ends with one combined test pass: Claude Code's automated in-game runs first, then a single checklist for Michael.

| # | Milestone | Scope | Done when |
| --- | --- | --- | --- |
| M0 | Spike batch | S1 recognizer bake-off (spells, items, outfits, Dovahzul, followers, chatter); S2 listener spawn under MO2 with antivirus on; S3–S7 game mechanics (shouts, native casts and concentration, follower casts, quick-cast costs and XP, items and outfits); S8 Tinvaak Dev profile and automated test mode. Throwaway branch; findings in `docs/spikes.md` | Every spike has a result and a decision; S1 meets the pass bar or the plan is revised; Claude Code can launch, test and close the game unattended |
| M1 | Voice control | Repo skeleton, CI, `CLAUDE.md`, `THIRD_PARTY.md`; listener supervision; open mic and push-to-talk; vocabulary, grammar and matcher for every command kind; spells (vanilla-style equip, native and quick casts), shouts, powers, scrolls; weapons, torches, ammo, potions, food, poisons; HUD line; General, Vocabulary, Command words and Log pages | Automated suite passes; in a 30-minute play session at least 95% of intended commands work first try, with no more than one false trigger |
| M2 | Recitals, outfits, undo, followers | Recitals (recording, editor, runner, every rule, cast modes); outfits; co-save storage and the shared library; undo by recital and by spell; follower casts; concentration hold and release; Recitals, Outfits and Followers pages | Michael's own buff and water recitals and two outfits work, survive save and reload, and undo precisely; heal-type spells reach a named follower |
| M3 | Polish and release | Teach pronunciations, aliases, context vocabularies, balance, lore unlock if cheap, performance pass, VR build with the desktop settings window, packaging (`tools/package.py`, optional FOMOD), README, Nexus page, compatibility matrix | Listener idle CPU under 1%; plugin under 0.05 ms per frame; clean installs on 1.5.97, 1.6.640, 1.6.1170 and current 1.7.x; at least one VR tester confirms load, listening, bindings and HUD fallback |

M3's compatibility runs need installs Michael doesn't have: a Steam depot downgrade for older runtimes, and beta testers for other setups and for VR.

**Backlog after v1**, roughly in priority order: "best \<type>" commands (best ward, strongest heal); animations for quick casts through Open Animation Replacer; Spell Hotbar NG interop if it exposes an API; in-headset settings for VR; more languages.

## Testing

Three layers, from fastest to slowest. Most logic lives in `core` so most bugs are caught without launching the game.

| Layer | Runs where | Covers |
| --- | --- | --- |
| Unit tests (`tests/core`, doctest) | CI on Windows and Linux, every push | Grammar expansion, normalization, phonetic scoring, accept and reject thresholds, name clashes, recital and outfit logic with a fake clock and fake game (skip, magicka policies, halt, stagger, undo ledger), schema round-trips and migrations, IPC message round-trips |
| Recognition harness (`TinvaakListener --harness <manifest>`) | Michael's PC or any Windows box with the clips | Accuracy, false triggers and latency per clip set and per engine; prints a table and writes JSON so results can be compared over time |
| Automated in-game suite (`tests/game/`) | Claude Code on bitforge, Tinvaak Dev profile | Real equip, cast, shout, item, outfit, recital, undo and follower behaviour asserted on game state; listener restart; report in `TinvaakTestReport.json` |
| Manual checklist | Michael, end of each milestone | What automation can't see: animations, HUD look, the real microphone in real play, how it feels |

**Fakes for the game.** The executor talks to the game adapter through an interface. Tests use a fake adapter that records calls and simulates magicka, active effects and time, so recital and undo rules are tested without Skyrim.

**Clip sets.** Recorded with `TinvaakListener --record`, stored outside git, listed in a committed manifest with the expected command per clip. Keep Michael's set as the baseline and add other voices from beta testers before release.

**Test save.** One save made in the Tinvaak Dev profile with a known character: a set of vanilla and pack spells, a few weapons and armor pieces with duplicates, potions, poisons and a follower. Test scripts assert on game state, never on the screen, so they stay stable across UI changes.

## Risks and open questions

The biggest risk is recognition accuracy on fantasy names, which is why spike S1 comes before any feature work.

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Recognizer misses pack spell names or Dovahzul | Core feature unreliable | S1 bake-off with real names; hotword biasing; taught pronunciations; aliases |
| Open mic fires on game audio through speakers or on voice chat | Unwanted casts, the fastest way to lose users | Closed vocabulary with score and margin thresholds; no listening in menus or dialogue; pause phrases and mute key; S1 chatter test; headset recommendation |
| Item name collisions in large modlists | Wrong item equipped | Clash order, explicit verbs, copy fingerprints, clash warnings in the menu |
| Antivirus flags a game-spawned helper exe that opens the microphone (Dragonborn Speaks Naturally reports this) | Support burden, scary Nexus comments | S2 tests with Windows Defender on; ship hashes; explain on the Nexus page; consider code signing before release |
| MO2's virtual file system and the child process | Listener can't find its models | S2 under MO2; the plugin passes absolute model paths it resolved itself |
| Quick casts skip effects some perks expect | Perk mods behave differently | Native mode for single casts; cast observers list; S6 with Requiem; known gaps documented |
| Input injection for shouts, native casts or concentration breaks on some setups | Those commands fail | S3 and S4 with remapped keys and gamepad; quick mode as fallback; documented per spike |
| VR untested by the developer | VR users hit bugs nobody saw | VR-ready rules in `CLAUDE.md`; desktop settings fallback; S9; VR beta testers sign off in M3 |
| Game update changes offsets | Plugin stops loading | CommonLibSSE-NG and Address Library only; no hard-coded offsets |
| Model size inflates the download | Fewer installs | Budget 150 MB total; pick the smallest model that meets the S1 bar |
| Privacy concerns about an open microphone | Trust | Recognition runs on the PC; the listener has no network access; no audio saved outside Teach and `--record`; visible listening indicator; mute key; say all of this on the Nexus page |

**Decisions confirmed with Michael on 2026-11-27**

- Open mic by default; push-to-talk optional.
- Bare spell names equip like the vanilla hotkey (right hand, then left on a repeat); configurable in the General page.
- Recitals and outfits are per character, with a shared library for moving them between characters.
- No custom voice-cast animations in v1. Equip commands and native casts use the game's own animations; quick casts have none.
- Hostile spells on followers are blocked by default.
- Push-to-talk and mute keys stay unbound until the player sets them.
- Items, potions, weapons and outfits are in v1 scope.
- VR-ready design; VR testers verify before release. LE is never supported.
- Claude Code may create the Tinvaak Dev MO2 profile in the LoreRim instance and launch Skyrim through it for automated tests.

## Changes from the one-shot build

M0, M1, M2 and the cheap parts of M3 were built in one push on `feat/m0-m2-one-shot` (2026-11-27), and the automated layers pass: 64 unit test cases and 127 in-game checks. One decision waits on Michael: quick-cast XP. Where this section and an earlier one disagree, this section wins. Results and evidence are in `docs/spikes.md`; what automation can't check is in `docs/checklist.md`.

| Area | Change | Status |
| --- | --- | --- |
| Milestone gates | No waits between M0, M1 and M2, at Michael's request. Spikes ran as automated tests on the feature branch, not a throwaway branch. The normal gates apply again from here. | Done |
| License | CommonLibSSE-NG has been GPL-3.0-or-later with a modding exception since v5.0.0, and moved to `alandtse/CommonLibSSE-NG`; pinned at v16.13.0. Tinvaak's source stays MIT; the shipped `Tinvaak.dll` is a GPL combined work; `TinvaakListener.exe` stays MIT. This replaces "MIT" for CommonLib in the Dependencies table. | Decided by Michael |
| Toolset | MSVC from Visual Studio 2026 Build Tools instead of VS 2022, so release builds link CommonLibSSE-NG's prebuilt bundle (built with that MSVC) instead of compiling it. Debug builds still compile CommonLib from source. | Decided by Michael |
| S1 recognizer | First pass on synthetic Windows voices: zipformer-small int8 with per-utterance hotwords got 87.0% right commands and 0 of 90 false triggers, at 246 MB. That is under the 95% bar; Michael's real-voice run decides. | Waiting on Michael |
| Recognizer API | sherpa-onnx v2.0.3 sets hotwords per stream and returns 1-best only, so the listener sends a biased and an unbiased hypothesis. | Done |
| Executor | The executor and recital runner live in `core` behind `IGameAdapter`, so unit tests drive them with a fake game. | Done |
| Word names | Words of power store their names for the dragon font, with digits for vowel pairs ("D4" is Dah). The vocabulary decodes them. | Done |
| Shouts (S3) | Fed from SKSE tasks, the shout handler never shouts. One vtable hook on `PlayerCharacter::Update` (slot 0xAD, VR 0xAF) now sends all fed input from the player update: real shouts with the animation, the game's word count and recovery, and Whirlwind Sprint dashes. Without the hook, shouts fall back to casting the word-count spell. This replaces "no engine hooks"; adding another needs Michael's OK. | Decided by Michael |
| Threads | On 1.6.1170, SKSE tasks run on job threads. Equips are immediate instead of queued (a queued equip crashed), and test mode never saves the game. | Done |
| Quick-cast XP (S6) | Costs match hand casts. XP doesn't out of combat: Oakflesh gave 0 by hand and 311 by voice. Options: keep it, give it only in combat, or give none. | Needs Michael's decision |
| Test mode | Tinvaak Dev profile plus `tools/run_game_tests.py`: one new game per run, no fixture save. Run it from a normal PowerShell window (MO2 needs job breakaway). Save and reload are checked by hand. | Done |
| Deferred | VR `--settings` window, FOMOD, Nexus page, runs on 1.5.97, 1.6.640 and 1.7.x, VR sign-off, code signing, Ordinator-specific rules. | M3 |

## Sources

Local inspection of bitforge on 2026-11-27: LoreRim MO2 instance (profile Ultra, `modlist.txt`, `loadorder.txt`, plugin headers), SkyrimSE.exe version, SKSE logs, SKSE Menu Framework INI files, and the Spell Hotbar NG source at `C:\dev\SpellHotbarNG` (build setup, menu API header, casting approach; read only, not copied).

- [Dragonborn Unlimited on Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/29828) and its posts
- [Dragonborn Speaks Naturally on Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/16514)
- [Spell Hotbar NG on Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/193653)
- [Spell Hotbar (original) on Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/110763)
- [SKSE Menu Framework on Nexus](https://www.nexusmods.com/skyrimspecialedition/mods/120352) and its [API repo](https://github.com/QTR-Modding/SKSE-Menu-Framework-3-API)
- [CommonLibSSE-NG, alandtse fork, ng branch](https://github.com/alandtse/CommonLibVR/tree/ng)
- [sherpa-onnx keyword spotting](https://k2-fsa.github.io/sherpa/onnx/kws/index.html), [hotwords](https://k2-fsa.github.io/sherpa/onnx/hotwords/index.html), [C API](https://k2-fsa.github.io/sherpa/onnx/c-api/html/c-api_8h.html)
- [Moonshine paper](https://arxiv.org/abs/2410.15608) and [Moonshine Voice repo](https://github.com/moonshine-ai/moonshine)
- [Vosk language model adaptation](https://alphacephei.com/vosk/lm)
- [whisper.cpp command example](https://github.com/ggerganov/whisper.cpp/blob/master/examples/command)
- [SkyrimNet local Whisper docs](https://goncalo22.github.io/SkyrimNet-GamePlugin/Speech%20to%20Text/local-whisper)
- [CK wiki: DispelSpell](https://ck.uesp.net/wiki/DispelSpell_-_Actor), [DispelAllSpells](https://ck.uesp.net/wiki/DispelAllSpells_-_Actor)
- [Windows Speech Recognition deprecation (Windows Central)](https://www.windowscentral.com/software-apps/windows-11/microsoft-moves-on-from-speech-recognition-on-windows-11)
- [Skyrim update 1.7.99 (Digital Citizen)](https://www.digitalcitizen.life/skyrim-update-1-7-99-expands-mod-support-but-pc-players-may-want-to-protect-existing-modded-saves/)
