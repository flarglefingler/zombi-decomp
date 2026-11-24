# Dialogues

The voices the levels' scripts play, the Prepper's on his radio above all, and their subtitles. Part of the game flow's package 6 ([plan.md](plan.md) 2). [V] unless marked.

## 1. Summary

- A level's lines live in a **dialogue object** (`rabbids::Dialog`: `LD_Dials_Root_M00.obj`, `LD_Dials_Root_M01.obj`...), whose TXT modifiers each hold text files of entries by rank (`.txd`), each entry one or more lines (`.oli`): the line's label, its speaker (an attribute, `LYN_Output`), and per language its text and its voice (a `.set`).
- The scripts play a line with **`Exec_Dialog_Play`** (the dialogue object's: its TXT modifier of rank `m_Rank`, the entry of rank `m_TxdRank`) or **`Exec_PlayDialog`** (the dialogue manager's: a text owner's TXT modifier, its file `m_Rank`). They wait for its end with **`Test_IsDialogFinished`**.
- The **dialogue manager** (`rabbids::DialogManager`, `Mng_Dialog.obj` in `_kit_fixe`) plays one voice at a time. A line of priority 0, or of a priority above the line playing, starts at once and stops the previous one; a lower one is dropped.
- The gamecode starts lines itself too, not only the scripts: the Prepper's first-time remark on an item, the objectives' voice lines, the reminders, the death remark, the doors' hack lines, the Safe House chest's. Section 9 lists every source with its address, section 10 the lines nothing starts.
- **`Exec_DialDirectPlay`** (`sharedLib::TriggerExec`) plays a line's voice without the manager: it stops nothing, isn't waited for and has no subtitle, so it overlaps the manager's voice. Two calls in the data, both in the Circus's outbreak (section 8).
- A line whose speaker is a radio (the Prepper's walkie-talkie `CB-DRC`, the Safe House's loudspeaker `HP-SAFEHOUSE`...) starts with the radio's click, carries its static, and ends with its end click: `SND_PrepperVoice_Radio.obj`'s kit, the bank `m_dialogSpecificBank` names for the speaker.
- The subtitle goes to the TV's video movie (FIRe's player 9, `HUD_VIDEO`) with the voice's length, and is hidden again once 1.5 times that is over and no other is left, when the subtitles option is on. **By default it's off for an English game**: the option is "the voice language is the text language" (section 4).

## 2. `rabbids::Dialog`

Hash `0xE3CFD15F`, 0x58 bytes, registration `0x1017AF00`, constructor `0x1017AE70`, vtable `0x10333FD8`, base `rabbids::AIBasic`. 51 instances in the data.

| Offset | Field | Use |
|---|---|---|
| `+0x30` | `m_RandomSpeech` | a random line every `m_RandomSpeech_Delay` |
| `+0x34` | `m_RandomSpeech_Delay` (s) | |
| `+0x38` | `m_RandomSpeech_TxtRank` | the entry (TXT modifier) of the random lines |
| `+0x3C` | `m_RandomSpeech_TxdRank` | |
| `+0x44` / `+0x48` | the entries (0x30 bytes each) | `+0` the TXT modifier, `+4` the text service's cursor on its file (0x24 bytes, section 6), `+0x28` its rank, `+0x2C` enabled |
| `+0x50` | the random speech's timer | |

- **Reset** (vt+`0x10`, `0x1017ACD0`): the timer at `m_RandomSpeech_Delay`; an entry per TXT modifier of the object (`OBJ_MdfByRankGet`, `MDF_GetType` 8), ranked by their order; each entry's cursor on the text file of index (player 0's `+0x3E8` ≠ 0) modulo the modifier's file count (TeXTs vt+`0x24`, `0x20`), the index of the **last** modifier taken for all. Player 0's `+0x3E8` is copied from the save's character record (`0x101BE800`): the second file is the woman survivor's lines [I: what the value is].
- **Update** (vt+`0x1C` `0x10251910` → vt+`0x48` `0x1017A7C0`): with `m_RandomSpeech`, when the timer is over it's rearmed and the entry `m_RandomSpeech_TxtRank` plays a random line from `m_RandomSpeech_TxdRank`, priority 0; otherwise the timer counts down.
- **Play** (`0x1017A940`): the first entry of that rank, if enabled, through the manager (`0x10298AA0` on `DAT_1038EAFC`, which needs the TXT modifier).
- **`Exec_Dialog_Play`** (`0x1017A6C0` → `0x1017A800`, `DialogParam {m_Rank, m_UseRandom, m_TxdRank, m_TxdSubRank, m_Speaker, m_priority}`): while one of the missions at the mission manager's list's indices `0x13` and `0x12` is active (`0x102E6B80`, `0x102E6E90`; in the data the list's 20th and 19th, Load out (M16) and Retrieve Panacea (M15)), refused when the game flow's flag `0x200` is up, or its FIRe players are `0x240` (6 and 9, a video's), or a voice plays; then the speaker (`m_Speaker`, none without one) to the manager's `+0xE8`, and the line. Returns 0.

## 3. `rabbids::DialogManager`

Hash `0x5D2EB805`, 0x110 bytes, registration `0x10299A40`, constructor `0x10297EC0` (the global `DAT_1038EAFC`), vtable `0x10349440`: reset vt+`0x10` `0x102997E0`, update vt+`0x1C` `0x102992D0`. Fields:

| Offset | Field | Value (`Mng_Dialog`) |
|---|---|---|
| `+0x32` | `m_Subtitles_Display` | 1 |
| `+0x34` | `m_Subtitles_Overtime` | 1.5 |
| `+0x38` | `m_Subtitles_Max_Duration` | 15 |
| `+0x3C` | `m_Long_Subtitles_Overtime` | 5 |
| `+0x40` | `m_dialogSpecificBank` (`{m_type, m_ID}`) | {8, 1}, {2, 0}, {4, 2}, {3, 3} |

Run time: `+0x60` the subtitles (a deque of {text, time}), `+0x74` the lines' list, `+0x84` the voice's instance, `+0x88` a sound helper on the radio, `+0xCC`, `+0xD0` the last `Exec_PlayDialog`'s text owner, `+0xD4` / `+0xD8` / `+0xDC` a cinematic's line's timers and flag (`Exec_PlayCineDialog`), `+0xE0` the line playing (−1 none) and `+0xE4` its priority, `+0xE8` the speaker, `+0xEC` a rank to skip once, `+0xF0` the radio's state, `+0xF4` its bank, `+0xF8` its static's instance, `+0x100` the voice's time left, `+0x104` the radio (`SND_PrepperVoice_Radio.obj`, `C2D02887` in `_kit_NPC`, by key: ai::EngineInterface vt+`0x18`), `+0x108` its click's instance.

- **Reset**: the subtitles and lines emptied; the cinematic's timers −1; the radio's handle and the sound helper on it (`0x10039B30`); no line (−1), priority 0, no time, the radio's state 0, no rank to skip.
- **Play** (`0x10298AC0`, through `0x10298AA0`): a rank to skip (`+0xEC`, written by one place in the DLL: the former survivor's loot handover, section 9.3) equal to `m_TxdRank` is skipped once, before the priority is looked at. Otherwise, when the priority is 0 or above the current one: without `random`, the cursor at the entry of `m_TxdRank` (its sub-entry `m_TxdSubRank` unless −1; nothing when `m_TxdRank` is −1); with `random`, at a random entry (`DAT_1035C010`'s step modulo the file's count); then the entry's lines (TeXTs vt+`0x34`), and **the last of them** plays (the pick's counter never moves: known bug #109), kept with its priority.
- **The line** (`0x102988A0`): nothing without its voice (TeXTs vt+`0x5C`). The voice and the radio's static are stopped (`slib::ai` vt+`0x68`), the radio's state cleared. Outside a cinematic, a line with a speaker (TeXTs vt+`0x50`, the `LYN_Output` attribute) gets its bank: the speaker's type (`0x10298660`: AnsweringMachine 0, AudioLog 1, CB-DRC 2, HP-SAFEHOUSE 3, Megaphone 4, Megaphone_Multi 5, Narrator 6, Other 7, PA System 8, PlaySchool 9, Radio 10, TubeSpkr 11, Voice 12; anything else 2) and `m_dialogSpecificBank`'s `m_ID` for it (`0x10298620`, −1 for none). With a bank and the radio: the bank's item 1 (the click) plays (`0x1003A4C0`), and with it the radio's state is 1. The voice plays (`slib::ai` vt+`0x64`, no owner), paused while the click plays (vt+`0x6C`); at the speaker's position (vt+`0x9C`), the speaker then let go. Its text (vt+`0x4C`) and its duration (`slib::ai` vt+`0x34`): the subtitle (`0x10298D60`) unless the universe's `+0x10D5` hides it; the duration is the voice's time left (`+0x100`).
- **Update** (`0x102992D0`, nothing while the game flow's flag `0x10` is up): the voice over, no line (`+0xE0` −1, priority 0); the cinematic's timers (`0x10298370`); more than three subtitles: the oldest dropped; the subtitles' expiry and count-down (section 4); then the radio:
  - state 1: once the click is over, state 2, the voice resumed (vt+`0x70`), the bank's item 3 (the static) started;
  - state 2: the voice's time counted down; once it's over, the helper's tracked sound stopped (`0x1003A4B0`) and state 3;
  - state 3: state 0, the static stopped and the bank's item 2 (the end click) played (`0x10298BF0`).
- **`Exec_PlayDialog`** (`0x10297E90` → `0x10298490`, `DialogParam {m_TextOwner, m_Random, m_Rank, m_TxdRank, m_TxdSubRank, m_Speaker, m_priority}`): the text owner kept (`+0xD0`), the speaker when it resolves, the owner's TXT modifier (class 8), its file `m_Rank` (TeXTs vt+`0x20`) and the play. No mission gate. **`Exec_PlayCineDialog`** (`0x10297E60` → `0x10298420`) acts only on an EVE type-21 cue stock (`0x841960`): its `.oli` key at +0 and cue duration at +0x14. It closes the previous cinematic line if none is active, sets `+0xDC`, stores the cue and voice durations at `+0xD4/+0xD8`, and plays the line through `0x102988A0`. `0x10298370` ends it when either timer runs out. The reflected `DialogCineParam {m_KeepDialogAtTheEnd}` does not take the stock path in this function.

- **`Exec_DialDirectPlay`** (`sharedLib::TriggerExec`'s, `0x1001B550` → `0x1001F5D0`, parameters class `0xBB722C47` {`TXDOwner` `+0`, `TXDRank` `+8`}, copied by `0x10019AA0`): the owner's TXT modifier (`OBJ_MDFGet` class 8), its file 0 (TeXTs vt+`0x20`), the entry of rank `TXDRank` (vt+`0x30`), its lines (vt+`0x34`) and, with one, the **first** line's voice (vt+`0x5C`) played through `slib::ai` vt+`0x64` with the flags 3, no owner and no position. Returns 1. The manager's fields aren't touched: its voice (`+0x84`) keeps playing, the new instance isn't kept (nothing can stop it and `Test_IsDialogFinished` doesn't see it), and there's no priority test, mission gate, speaker, radio click or subtitle. So this is how two voices overlap; every other path (`0x102988A0`) stops the manager's voice first.

- **The end** (`0x10298CC0`: a cinematic line's end, and the game flow's requests that load another state: a level change `0x101A0C00` (every area change, the macro map's travel and the scripts' level changes), the rebirth's load `0x101A0C70`, the direct start `0x1019CEC0`, the menu's start of a game `0x1019E0E0`, the credits `0x1019E560` and the return to the front end `0x1019F710`): the subtitles emptied (`0x10299270`) and, with player 0, the HUD's hidden (`0x1012ED30(0, "", 0)`), the voice stopped (`+0x84`, `slib::ai` vt+`0x68`), the cinematic's timers −1 and its flag cleared. The radio's static (`+0xF8`) and state (`+0xF0`) aren't touched: a quit during a radio line leaves the static playing through the pause menu until the front end's commit, whose world reinit destroys every SLib instance ([../../formats/sound.md](../../formats/sound.md), The world's pause) [V, `wake_resume`].

**The Safe House wake-up line** [V DLL/data/run, 2026-11-24]: after the Nightmare death the player's wake-up in the bed starts `SEQ_Dialogue_M01` sequence 0 (`Exec_Dialog_Play`, rank 51, "Wakey, wakey", priority 3, `m_Speaker` 0: no speaker, so the voice is never placed at an object and plays unplaced, 2D). Its output is `HP-SAFEHOUSE` (bank 3: the loudspeaker's click `Sfx_Speaker_SafeHouse_On.set`, then `Sfx_Speaker_SafeHouse_static_Lp.set` under the voice). The "room" the voice has in retail is not set by the manager: the Safe House loudspeaker's voice sets (`..._PREP_SAF_...`) carry aux sends of -25 mB (reverb slot) and -588 mB (echo slot), the radio's (`..._PREP_DRC_...`) -1331 mB and none, and the room mix adds the preset (formats/sound.md, Environmental processing; sound_audit/gaps.md SA-024). `--sound-aux` prints the slots and each voice's sends; regress `sound_wake_intercom` pins the path.

In the opening's data: the Nightmare's lines speak through the tube speakers (`TubeSpkr`: no bank, no click); M01–M03's through the Prepper's walkie-talkie (`CB-DRC`: bank 0, `Sfx_Speaker_*`) and the Safe House's loudspeaker (`HP-SAFEHOUSE`: bank 3).

## 4. Subtitles

- **Shown** (`0x10298D60`): with `m_Subtitles_Display` and player 0, on the HUD (`0x1012ED30(1, text, duration)`); kept for the voice's duration × `m_Subtitles_Overtime` (1.5) when it's below `m_Subtitles_Max_Duration` (15 s), else plus `m_Long_Subtitles_Overtime` (5 s); pushed at the deque's front (`0x10299750`).
- **Kept** (the update): the oldest dropped past three; from the front, each whose time is over erased (`0x10298E10`), and when none is left the HUD's hidden (`0x1012ED30(0, "", 0)`); the times counted down, a negative one put to 0 (`0x10299000`).
- **The HUD** (`0x1012ED30`, FIRe's player 9, `HUD_VIDEO`): `pushSubtitleTextEvent("0", "")`; the text in pieces of 254 characters (`pushSubtitleTextEvent(show, piece)`); `displaySubtitleEvent(show, duration in ms ("%f"), the text language Japanese (TeXTs vt+`0x18` = `0x1A`))`.
- **The option**: the line's subtitle needs the universe's `+0x10D5` clear. It's a byte of the options block at `+0x10D0` (`0x1018E0D0` puts 1 in its first six bytes). The options' reset (`0x1018E490`, category 4) sets it to "the audio language is the text language" (TeXTs vt+`0x10` = vt+`0x18`), or 0 for the Japanese version (`+0x1139`). The in-game options menu's item 7 toggles it (`0x101A9BF0`) and hands the change to an interface (`DAT_10397C84` vt+`0x48`). So with English voices and English texts the subtitles are off until the player turns them on.
- **Player 0 is required, not its actor**: `0x10298D60`, the cinematic line's end (`0x10298CC0`) and the expiry (`0x10298E10`) show or hide the HUD's subtitle only when `PlayerManager` slot 0 is active (`0x102DBCF0(0)`, `+0x10C4`) and holds its player (`+0x10C8`). The new game's menu makes that slot before it loads (`0x101AC6C0` → `0x1019CDE0` → `0x102DC630`: the active byte by `0x102DA610`, the 0x468-byte player by `0x102D92C0`), so the **intro film** (`m_IntroCine`'s `CineEVT_INTRO`, whose voice-over is the type-21 cue `Exec_PlayCineDialog` plays from frame 930, 35 s long) shows its subtitle on `HUD_VIDEO` while the level loads, before the actor exists, **when the option is on**. The film's `GENERIC.PC.bik` has no subtitle track of its own and the DLL never calls the exe's `TXT_SubtitleGet` (no call site in `data/abi_map.csv`): the dialogue manager is the only source. The port had tested the slot's actor (`slot(0)`), so under the loading cinematic nothing reached the HUD (live report 2026-11-18); it tests the slot's player now (`video_intro_subtitles`, `video_intro_subtitles_text`). The start-up logos (`LOGO_UBI_ZOMBIU.bik`, `SR_Logo_1080p.PC.bik`) are the exe's boot layer and have no line.

## 5. `Test_IsDialogFinished`

`sharedLib::TriggerTest` (`0x1002E3A0` → `0x10030CC0`; its `m_Invert` isn't read): false while one of the two held missions (section 2) is active and the game flow holds the dialogues (flag `0x200`, or the FIRe players `0x240`); otherwise true once the manager's voice is over (`0x10298800`: `SND_InstanceIsPlaying(+0x84)`). 155 calls in the data, 77 on the opening's path.

## 6. The engine's side

- **TeXTs::DialogSDK** (the exe's `0xC9D4D8`): vt+`0x10` / +`0x18` the audio and text languages (`DAT_00DA7650`, `DAT_00DA7658`); vt+`0x20` a cursor on a TXT modifier's file (`0x6E2680`: the file `0x70BFF0`, its entry count, rank 0), vt+`0x24` the file count, vt+`0x2C` / +`0x30` the entry by rank and sub-entry (`0x6E2950`), vt+`0x34` the entry's lines (`0x709550`: its four text entries up to the first empty one; with the attribute `0x1000`, a pick among its variants by their period, `0x70AD30`), vt+`0x4C` a line's text in the text language, vt+`0x50` its `LYN_Output` (`0x6A19B0`: the first attribute's value when it's that one), vt+`0x5C` its voice in the audio language (`0x6E2380`: the line's `+0x28 + language × 0x14`, none for 0 or −1).
- **The line** (`.oli`, [I] the layout read off the data: the loader isn't traced): 13 bytes, the label, a byte 0, the attribute count, the attributes (name, value), then per language the text, the voice's key (a reference resolved by the loader) and 8 bytes. 2,827 lines in the data, 869 with `LYN_Output`; every voice is a `.set` (859).
- **slib::ai**: vt+`0x34` a sound's duration (`0xC323A0`: its wave's frames over its rate; a set's wave `0x5E4E80`: in play mode 7 its audio language's file, else its first file with one), vt+`0x68` `SND_InstanceStop`, vt+`0x6C` / +`0x70` `SND_InstancePause` / `Resume` (the instance's flag `0x800`), vt+`0x9C` `SND_InstancePosSet`.

## 7. In the engine

Package 6, round 2 ([plan.md](plan.md) 2): `rabbids::Dialog` (`Rabbids/UserInterface/DialogManager.cpp`), `rabbids::DialogManager` (`Rabbids/UserInterface/DialogManager.cpp`, `DialogManager.cpp`, `DialogManager.cpp`), the HUD's subtitle (`Rabbids/UserInterface/Hud/HudLogs.cpp`), `Test_IsDialogFinished` (`Rabbids/Triggers/TriggerTestGamePad.cpp`); `Exec_DialDirectPlay` (`Rabbids/Triggers/TriggerExecDisplay.cpp`); the engine's text service (`Texts/DialogSDK.cpp`, the lines' attributes and voices in `Texts/DialogSDK.cpp`) and the sound interface's slots (`Sound/SLib/SlibAI.cpp`, the system's pause and duration). The sources of section 9 live in their owners: `Rabbids/Player/PlayerManager/PlayerManagerLists.cpp` (9.3), `Rabbids/Flow/Missions/MissionManager.cpp` (`objectiveStart`, 9.2), `Rabbids/Bunnies/BunnyActor/BunnyActorDamage.cpp` (the handover and its skip, 9.3), and the flow's `levelChange`, `directStartUpdate` and `mainMenuUpdate` end the dialogues (section 3). What isn't mirrored: T85, T301. Check: `dialogue_sources` (`tools/check_dialogue_sources.py`). The tools: the headless mode's `--dialogs` (the lines, their ends, the subtitles; a direct line as "plays direct", a rank skipped once), `--sound-spans SET[,SET…]` (the frames a set's live instance count changes: whether two voices overlapped) and `--subtitles` (the option on). Without `--sound` there's no sound system: a voice ends at once, so the scripts run on without waiting.

## 8. Which voices can overlap, and the Circus's outbreak

**The rule** [V]. A line started through the manager (`Exec_Dialog_Play`, `Exec_PlayDialog`, `Exec_PlayCineDialog`, the random speech, the mission reminder: all end in `0x102988A0`) stops the manager's voice before it plays its own, so those never overlap each other: a later line cuts the earlier one, a refused one is dropped, nothing is queued, and there's one voice for every speaker and kind of line. The manager tests nothing about the speaker: a missing or unloaded speaker object only leaves the voice unpositioned, and there's no distance or sight test. Two things play beside that voice: `Exec_DialDirectPlay` (section 3), and sounds that aren't dialogue at all (an event's type-10 sound track, the zombies' and the player's own voices). The voice sets set no limit of their own (`me_PlayingLimitation` 0, priority 200), so SLib refuses none of them.

A scan of every script-bearing resource for the method's hash (`0x9E5027AB`) finds `Exec_DialDirectPlay` in one file, twice: `SND_CineEVT_RTC_SoundOutBreack.tre`. Every other authored line in the game goes through the manager.

**The outbreak** (`SND_CineEVT_RTC_SoundOutBreack`, `MBrkLnCh_M14_SaveYourArse_SND`; an `ActivatorEvent` with the TXT modifier `Dials_Outbreak.txi` → `M14.txd`). `SEQSAV_M14Dials_FIN2emeVagueWolfTraps` plays ranks 35, 37 and 38 through `DIAL_ROOT_M14`, each after `Test_IsDialogFinished`, then applies the event. It doesn't wait for the button. Its track list (60 frames a second, 1,300 frames):

| Track | Frame | What | Line |
|---|---|---|---|
| 2, sound (type 10) | 0–1246 | `Evt_ChurchArena_OutBreak.set` | the crowd |
| 4, trigger (type 22) | 59 | `Exec_DialDirectPlay` {the event, 39} | Tim, `VO_ACT2_M14_FD_36_TIMCH_MEG_0009729`, 8.37 s |
| 3, dialogue (type 21) | 142, for 252 | `Exec_PlayCineDialog` | Sarah, `…FD_37_SARAH_MEG_0009731`, 4.87 s: cut 0.67 s short by the next cue |
| 3 | 394, for 778 | `Exec_PlayCineDialog` | Boris, `…FD_38_KINGB_MEG_0009732` |
| 4 | 832 | `Exec_DialDirectPlay` {the event, 42} | Sarah, `…FD_39_SARAH_MEG_0009733`, 4.6 s |
| 1, trigger | 0, 964 | `Exec_StartCinematicCamera` / `Exec_StopCinematicCamera` | the track is disabled (flags `0x1000`) |

So Tim screams from frame 59 to 561, over all of Sarah's first line and the start of Boris's, and Sarah's second line plays inside Boris's. The engine had no `Exec_DialDirectPlay`, so both direct lines were silent (fixed 2026-11-09). `M14.txd`'s ranks 5, 6, 9, 19, 20, 22, 24, 36, 43–46, 49–51, 54, 56, 59, 62–64 and 66 have lines and voices but nothing starts them: the file's three owners (`DIAL_ROOT_M14`, `cineTXD_meetCHav`, the outbreak event) are named by no other trigger in the data, and the level has no SCR rule. They don't play in the original either.

The check: `circus_campaign` (`tools/check_circus.py`) runs the ending without the scripted death and asserts the three sequencer lines' order, each of the four voices at its cue, and both overlaps from `--sound-spans`.

## 9. Who starts a line

[V] 2026-11-10, from the DLL's callers and the data. Every way into a voice is listed. The manager's play (`0x10298AC0`) is reached from `0x10298830` (21 callers; `owner, file, random, rank, sub-entry, priority`: the owner's TXT modifier, its file, then the play), from `0x10298490` (`Exec_PlayDialog`) and, through `0x10298AA0`, from `rabbids::Dialog` (`0x1017A940`); a cinematic cue goes `0x10298420` → `0x102988A0` (the line); and the only other readers of a line's voice (`TeXTs::DialogSDK` vt+`0x5C`) are `0x102988A0` and `Exec_DialDirectPlay` (`0x1001F5D0`).

### 9.1 The sources

**ours** = mirrored and checked; **new** = added 2026-11-10; **MP** = multiplayer only (GF+`0x84` bit 6); **retail** = needs a retail check.

| Source | Address | Condition | Line | Priority | Saved | Status |
|---|---|---|---|---|---|---|
| Level scripts: `Exec_Dialog_Play` (267 calls), `Exec_PlayDialog` (45) | `0x1017A6C0`, `0x10297E90` | the sequence runs; `Exec_Dialog_Play` is refused during missions 15 and 16 while the flow holds dialogues or a voice plays (section 2) | the call's file and rank | the call's | no | ours |
| Engine scripts (SCR): `LD_PlayDialog` (65 calls), `LD_Play3DDialog` (1), both → `Exec_PlayDialog` | `M10_Dialog`, `DialDocRecorder`, `SCR_M17_Dialog`, `SCR_Revisit_Dialog`, `SCR_MBukPa_M09_M10_LD_Rules`, `SCR_Mission01_B2`, `DialogDocM06` | the rule's tests | file 0, the call's rank, sub-entry 0 | 0 | no | ours |
| Cinematics: `Exec_PlayCineDialog` (28 dialogue tracks, 59 lines in 30 track lists) | `0x10298420` | the cue | the cue's `.oli` | 0 | no | ours (T113) |
| Cinematics: `Exec_PlayDialog` cue (`CineEvt_RebirthVIDEO`) and `CineTXT_Rebirth`'s sleep sequencers | `0x10298490` | the cue | the rebirth text's variant groups | 0 | no | ours |
| Random speech (`rabbids::Dialog::m_RandomSpeech`) | `0x1017A7C0` | on and the delay over | a random entry of `m_RandomSpeech_TxdRank`'s file | 0 | no | ours; no Dialog of the data has it on |
| **Objective voice** | `0x102E60A0` (`MissionManager::objectiveStart`; called by `0x102E5FC0`, `0x102E80D0`, `0x102E68E0`, `0x102E7600`) | an objective activated and not validated, `m_OasisRank_Voice` not −1 | file 2 of the menus' text owner, that rank, sub-entry 0 (9.2) | 0 | no | **new**; silent in the PC data |
| Mission reminder | `0x102E72C0` (from `0x102E8B50`) | a continued game or a rebirth, 15 frames with no cinematic locking the players | `Mng_Mission.obj` file 0 (`MissionReminder.txd`), the last `m_ReminderDialogs` entry whose mission and objective are active, sub-entry 0 | 2 | no | ours |
| **First-time item remark** | `0x102DC330`, from `0x10199D90` | an item added with the notice for the first time, outside multiplayer (9.3) | `Mng_Player.obj` file 0 (`PlayerItemDiscovery.txd`), the first `m_ItemDiscoveryDialogs` row of the item, sub-entry 0 | 1 | the seen flag: the save's `weaponProgression` | **new** (T89) |
| **Skip of the pistol's remark** | `0x10097CD7`, in the former survivor's handover `0x10097C80` | John Doe's loot taken | rank `0x8F` skipped once | | no | **new** (T85) |
| Death remark | `0x102A8290` (`ScoreManager::deathDialog`, from the dead player's update `0x100DDCC0`) | a second after the death, the random table's next value below `m_DeathDialogProba` | `Mng_Score.obj` file 0 (`PlayerDeath_PrepperDial.txd`): the `m_DeathDialogs` entry of the highest `m_ScoreToReach` not above the score, sub-entry = the generator's next modulo `m_TxdSubRankCount` | 3 | no | ours |
| Prepper's door hack | `0x1016D120` (the scan arms the lock: `m_PrepperHack_dialogInit`), `0x1016D080` (the wait is over: `m_PrepperHack_dialogEnd`) | lock type 10 | the door's own text modifier, file 0, sub-entry 0 | 3 | no | ours; M02's supermarket door and M06's own the file (`Interaction Prompt.txd`), the Nursery's door owns none (nothing plays), the Safe House's shutter doors carry ranks 10 and 8 of `The Prepper.txd` |
| Safe House chest | `0x10178420`, `m_DialogByMission` | an open, the next entry's mission active or validated | `SafeHouseChest_PrepperDial.txd`, the index's entry | 0 | the index | ours ([../loot.md](../loot.md) 4) |
| Tutorials, prompts, banners | the tutorial manager, the HUD | | text only | | | ours |
| `Exec_DialDirectPlay` | `0x1001B550` → `0x1001F5D0` | two type-22 cues of `SND_CineEVT_RTC_SoundOutBreack.tre` (M14's outbreak), `M14.txd` ranks 39 and 42 | the entry's first voice played past the manager (section 8) | | no | ours (mirrored 2026-11-09) |
| `Exec_IntroducePlayerCharacterName` | `0x1001B820` → `0x10020BB0` → `0x10298350` | none in the data | a subtitle only | | | not registered, no call |
| King of Zombies (multiplayer) | `REDGlobalManager`'s 29 `m_*` ranks (`DAT_10394124` + `0x104` to `0x164`: intro, flag captured, lead changes, countdowns, match end...), read by `0x1010F980`, `0x10116470`, `0x10116720`, `0x10116870`, `0x10117A20`, `0x10117E30`, `0x10119F70`, `0x1011B930`, `0x1011C480`, `0x1011CAC0`, `0x1011D100`, `0x102F8820` | the multiplayer classes, of which the data holds no instance (their constructors `0x10116380`, `0x101190B0`, `0x1011A8F0`, `0x1011C310` turn the manager's `m_Subtitles_Display` off) | `Multiplayer_texts.txd`, unvoiced | 0 | | MP, unreachable on PC |

The manager also refuses by its gates: the game flow's flag `0x10` stops its update; `Exec_Dialog_Play` and `Test_IsDialogFinished` are held during missions 15 and 16 (sections 2 and 5); a line is refused unless its priority is 0 or above the one playing (the shotgun's remark while the opening's priority-3 line plays: `dialog rank 67 refused`); priority 0 always plays and cuts what plays. `Exec_NoDialogByMission` (5 calls) only stops the chest's own lines.

### 9.2 The objectives' voice

The objective activation (`0x102E60A0`, once per activation, after the banner is queued and before the marker) plays the objective's `m_OasisRank_Voice`: `0x10298830(the menus' text owner, 2, 0, rank, 0, 0)`. The owner is `FireGlobalMng.obj` (`PlayerManager::m_LocalizationMenuBank`), whose file 2 is the objectives' text file, `_FINAL_MISSIONS_TEXTS_.txd`; the banners read their texts from the same file. Of the 109 objectives of `Mng_Mission.obj`, 92 name a voice rank (3 name a rebirth rank, `m_OasisRank_VoiceRebirth` +0x20, which the DLL never reads); the shipped file holds an entry at none of them but M22's objective 1 (rank 423). Only its ranks 15, 117 and 369 are spoken, and no objective names those: the Prepper's objective lines of the Wii U did not reach the PC text file. A miss finds no entry (`0x6E2950`), the cursor keeps no line and `0x10298AC0` returns before it touches the manager's state; rank 423 is text only, so the manager's line is set (`+0xE0`, priority 0) and nothing starts (`0x102988A0` needs a voice). The restore (`0x102E7600`) also runs the activation (`0x102E5FC0`, which queues the banners too) for each saved active objective, so a continue asks again; ours restores the flags directly (`MissionManager::saveRestore`): T301.

### 9.3 The first-time remarks

`rabbids::PlayerManager::m_ItemDiscoveryDialogs` (`+0x1008`, registration `0x102DE340`) in `Mng_Player.obj`: 29 rows of `{m_ItemType, m_TxdRank}`; the lines are file 0 of its text modifier, `PlayerItemDiscovery.txd` (110 entries, all spoken by the Prepper's radio, `CB-DRC`, priority 1). The rows in order, item → rank (the line's label without its `AI_`, `_PREP_DRC` and take number): 20 → 49 `WEAPAMMO_ASSLT_SA80_01_05`; 18 → 52 `…CARBIN_770_01_04`; 101 → 47 `…AMMO_ASSLT_01_05`; 109 → 46 `…AMMO_ASSLT_01_04`; 213 → 39 `COLLECTIBL_FOOD_01_14`; 201 → 41 `COLLECTIBL_MEDIPACK_01_06`; 512 → 43 `GEAR_C4_01_04`; 13 → 140 `VO_RETAKES_RTK2_01`; 81 → 61 `…GRENADE_01_04`; 303 → 65 `…TRAP_MINE_01_04`; 18 → 52 (a second row); 2 → 67 `…SHOTG_870_01_04`; 15 → 68 `…SHOTG_DBLE_01_04`; 16 → 142 `VO_RETAKES_RTK2_03`; 107 → 10 `PREP_FIRSTTIMES_WARN_01_06`; 109 → 9 (a second row); 104 → 118 `MENU_WKBENCH_01_24`; 108 → 1 `PREP_FIRSTTIMES_AIMTUTO_N_01_02`; 82 → 66 `…MOLOTOV_01_04`; 12 → 70 `…SMG_MP5SD_01_04`; 3 → 55 `…CROSSBOW_01_04`; 10 → 72 `…TURRET_01_04`; 11 → 71 `…SMG_UMP45_01_04`; 503 → 11 `PREP_FIRSTTIMES_WARN_01_07` (the torch); 519 → 74 `TUTO_GPE_01_02`; 212 → 39 (the same line as 213); 516 → 133 `PREP_MIS_INIT_BOB_N_01_02`; 85 → 60 `…FLARE_01_04`; 1 → 143 `VO_RETAKES_RTK2_04` (the pistol). The lookup takes the first row of an item, so the second rows of 18 and 109 are never reached.

- **When**: every add to the player's inventory ends in the instance lookup (`0x10249EC0(type, flag)`), which tells the game player's items seen (`0x10199D90(item, notice)`) when the player has one. The notice is the flag, and these pass it: the world pickups (`0x100DC1D0`), the scripts' `Exec_InventoryAddItem` (`0x1024A1C0`), the animals (`0x10181440`), the inventory screen's drag and keys, and John Doe's handover. The first time the item's slot isn't seen yet, with the game flow's flag `0x40` (multiplayer) clear, `0x102DC330` plays the row's line. The save's restore (`0x1019A460`) and `Exec_ForceItemHasBeenSeen` (`0x1001FDC0`) mark an item seen without the notice, and a weapon (1..0x16) marks its ammunition seen too, also without. M00 to M03's scripts force 101, 110, 202 to 208, 303, 519, 81, 82 and 85, so those rows are silent in a campaign played from the start.
- **Saved**: the seen flags are the 0x70 slots of the game player's items seen, written as `rabbids_save::WeaponProgression` (`weapons[].known`) by the snapshot a bed or a death takes (`0x1019A5C0`) and restored at the load; a continued game stays silent for them. The table is empty until a script, a pickup or a restored save fills it.
- **John Doe**: his handover (`0x10097C80`, from the loot's begin check `0x10177B70`) gives the bag (`0x214`) and every entry through the first active player's actor (`0x100DC1E0` → `Inventory::add(type, count, -1, 1)`), so each unseen item speaks (priority 1 against the opening's priority-3 lines: refused while one plays). Between the bag and the entries it writes `0x8F` into the manager's rank to skip (`0x10097CD7`): the pistol's line (rank 143) is dropped once. The skip stays set until a play of rank 143, so a handover without a pistol swallows the next pistol's remark instead (#226). The default profile's John Doe holds the pistol.
- **Single voice**: a remark that starts while another plays is refused (its priority 1 against 1 to 3); one that starts while a priority-0 line plays cuts it.

### 9.4 Checks

`dialogue_sources` (`tools/check_dialogue_sources.py`): the SA80 (item 20) given twice speaks once, a second remark while it plays is refused, the item is known in the saved profile and silent after `--continue`, a new item (MP5) still asks for its line; John Doe's handover logs `dialog rank 143 skipped once` and plays no pistol line, an ordinary first pistol asks for rank 143; M22's objective 1 plays its (voiceless) line at priority 0; an area change at 6 s cuts the opening's priority-3 line at the change's frame. A real pickup is `inventory_drop_gun`: the dropped shotgun's first pickup speaks, with the radio's click and static.

### 9.5 Retail checks

- The Circus outbreak's direct lines (section 8): are Tim's and Sarah's screams heard as described?
- A full first playthrough: which items speak the first time you pick them up, and whether a remark ever cuts or is cut by a scripted line.
- After a Continue, whether the objective banner is shown again (the DLL's restore activates each saved active objective, 8.2).

## 10. Lines nothing starts

[V] 2026-11-10: the data against section 9 (the scripts' and the engine scripts' calls, the cinematics' keys, the code's tables). 47 text files are on objects, 31 of them with spoken lines (the others are the menus', prompts' and guide's); 2,831 distinct lines. A line counts as started when any rank of any file plays its `.oli`, because the shipped files repeat a line at several ranks (an older version of a sequence, the other sex's variant) and a script starts only one: "repeat" counts those ranks, which nothing starts either. Ranks as the files give them.

| File | Spoken entries | Ranks of lines nothing starts | Repeat ranks |
|---|---|---|---|
| `M00_RunBaby.txd` | 18 | 12, 15-16, 24, 26, 28 | |
| `M01_Getprepared.txd` | 48 | 18, 43, 49 | 22 |
| `M02.txd` | 48 | 0, 7, 9, 11-12, 15-18, 26-28, 31-32, 42, 45, 49 | 3 |
| `M03_DefendSafehouse.txd` | 24 | 0, 3-5, 7-8, 13, 18-19, 21-23 | 1 |
| `M04.txd` | 81 | 0, 5-7, 9, 11-30, 32-33, 35-47, 53-56, 59-60, 63-68, 71-74, 76-78 | 7 |
| `M0506.txd` | 63 | 8-9, 12-13, 15-16, 21-24, 27-28, 31-32, 72, 74-78, 89 | 15 |
| `M0699.txd` | 11 | 9 | 4 |
| `M06BackFromPalace.txd` | 22 | 1, 4-5, 20-21, 25 | 8 |
| `M07.txd` | 6 | 0-1, 3-5 | 1 |
| `M08.txd` | 18 | 1, 7, 13, 19 | |
| `M09.txd` | 14 | 9 | |
| `M10.txd` | 77 | 4-5, 7, 11-12, 18, 25-26, 29-35, 37-39, 41, 56-57, 61, 64, 66, 68, 71, 75-76, 78 | 2 |
| `M11_RefillFuel.txd`, `M13.txd` | 6, 6 | none | |
| `M12.txd` | 97 | 2, 5-6, 8, 13-14, 19, 21-24, 26, 28, 31-33, 35-38, 40-44, 46-50, 52-54, 58-61, 72-73, 78-84, 90-93, 96, 98, 100, 108, 110-111 | 3 |
| `M12_Specifics.txd` | 4 | 0-2 | |
| `M14.txd` | 53 | 5-6, 9, 19-20, 22, 24, 36, 43-46, 49-51, 54, 56, 59, 62-64, 66 (39 and 42 are the outbreak's direct lines) | 1 |
| `M15_retrieve Panacea.txd` | 28 | 5, 7, 18-19, 24 | 1 |
| `M16_GetOut.txd` | 13 | 15 | 2 |
| `M17.txd` | 25 | 0-1, 14, 16-20, 22, 24-26 | |
| `MissionReminder.txd` | 48 | 1, 3-4, 8-9, 11, 13, 15-16, 18-19, 21-25, 27-29, 33, 41-42, 45-46, 48 | 10 |
| `Neutral.txd` | 7 | 0-4, 6 | |
| `PlayerDeath_PrepperDial.txd` | 46 | 0, 6-7, 32-46 | |
| `PlayerItemDiscovery.txd` | 110 | 5, 14, 21, 32, 36, 38, 40, 42, 44-45, 48, 50-51, 53-54, 56-59, 62-64, 69, 73, 75, 81-82, 84-94, 117, 119-132, 134-139, 141 | 24 |
| `SafeHouseChest_PrepperDial.txd` | 97 | 36, 43, 48, 60, 77, 84, 90, 97, 99, 103-104, 107-108, 115 | 9 |
| `The Prepper.txd`, `The Prepper_Man.txd` | 114, 107 | the variants no cue selects (the files are pools of variant groups; the cues pick one sub-entry of a few groups) | |
| `Tuto.txd` | 29 | 24-26, 56, 174-175, 183, 188-190, 214, 216 | 17 |
| `_FINAL_MISSIONS_TEXTS_.txd` | 3 | 15, 369 (rank 117 repeats a started line) | |
| `Interaction Prompt.txd`, `NotebookContent.txd` | 4, 2 | 80; 4 | |

Reading it:

- **No file at all.** Of the M04M05 `Dialog_*` objects only `Dialog_HandBag` (with `Neutral.txd`) has a caller; `Dialog_Generator`'s text modifier owns no text file, so its one `Exec_Dialog_Play` finds none, and `Dialog_Intro`, `_PreperHere`, `_Scanner`, `_ZombieHorde`, `_PickupThePace`, `_ComeOn`, `_Incoming`, `_Helicopter`, `_PalaceGate`, `_Crossbow` and `_Demembrement` have no caller. M04's lines belong to `Dialog_M04` and `LD_Dials_Root_M04` (19 calls), which is why `Neutral.txd`'s ranks 0-4 and 6 and much of `M04.txd` are never heard.
- **No owner.** Five `Exec_PlayDialog` calls of M17's sequencers (`SEQ_Dialog_Death` ranks 19 and 20, `SEQ_Dialog_Final` 16 and 18, `SEQ_Scan_2` 27) carry no text owner, and `SEQ_Dialogue_M00`'s asks file 8 of a one-file object with no rank: they play nothing (`M17.txd` ranks 16-20, 27).
- **Rows nobody reaches.** The item table's rows for the items the opening forces seen, its doubled rows (18, 109), and the sleep, tired and workbench-gift lines of `PlayerItemDiscovery.txd` (ranks 84-94, 117, 119-132...) have no caller in the code or the data. `PlayerDeath_PrepperDial.txd` ranks 32 and 42 are variant groups past the two ranks `m_DeathDialogs` names, and rank 1's last two variants lie beyond its 16-entry count.
- **Wii U voice.** The voiced `Tuto.txd` entries and the objective voices of `_FINAL_MISSIONS_TEXTS_.txd` belong to the Wii U's voiced tutorials and objectives: the PC manager shows their text only.
- Six `.oli` keys in cinematic tracks (`F1001DF1`, `F10030F4`, `F1003782`, `F1003783`, `F10037D4`, `F1003893`) are in no text file: lines of the intro and the endings that play by key.
