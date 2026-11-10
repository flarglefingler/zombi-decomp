# Dialogues

The voices the levels' scripts play, the Prepper's on his radio above all, and their subtitles. Part of the game flow's package 6 ([plan.md](plan.md) 2). [V] unless marked.

## 1. Summary

- A level's lines live in a **dialogue object** (`rabbids::Dialog`: `LD_Dials_Root_M00.obj`, `LD_Dials_Root_M01.obj`...), whose TXT modifiers each hold text files of entries by rank (`.txd`), each entry one or more lines (`.oli`): the line's label, its speaker (an attribute, `LYN_Output`), and per language its text and its voice (a `.set`).
- The scripts play a line with **`Exec_Dialog_Play`** (the dialogue object's: its TXT modifier of rank `m_Rank`, the entry of rank `m_TxdRank`) or **`Exec_PlayDialog`** (the dialogue manager's: a text owner's TXT modifier, its file `m_Rank`). They wait for its end with **`Test_IsDialogFinished`**.
- The **dialogue manager** (`rabbids::DialogManager`, `Mng_Dialog.obj` in `_kit_fixe`) plays one voice at a time. A line of priority 0, or of a priority above the line playing, starts at once and stops the previous one; a lower one is dropped.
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
- **Play** (`0x10298AC0`, through `0x10298AA0`): a rank to skip (`+0xEC`, set by the cinematics') equal to `m_TxdRank` is skipped once. Otherwise, when the priority is 0 or above the current one: without `random`, the cursor at the entry of `m_TxdRank` (its sub-entry `m_TxdSubRank` unless −1; nothing when `m_TxdRank` is −1); with `random`, at a random entry (`DAT_1035C010`'s step modulo the file's count); then the entry's lines (TeXTs vt+`0x34`), and **the last of them** plays (the pick's counter never moves: known bug #109), kept with its priority.
- **The line** (`0x102988A0`): nothing without its voice (TeXTs vt+`0x5C`). The voice and the radio's static are stopped (`slib::ai` vt+`0x68`), the radio's state cleared. Outside a cinematic, a line with a speaker (TeXTs vt+`0x50`, the `LYN_Output` attribute) gets its bank: the speaker's type (`0x10298660`: AnsweringMachine 0, AudioLog 1, CB-DRC 2, HP-SAFEHOUSE 3, Megaphone 4, Megaphone_Multi 5, Narrator 6, Other 7, PA System 8, PlaySchool 9, Radio 10, TubeSpkr 11, Voice 12; anything else 2) and `m_dialogSpecificBank`'s `m_ID` for it (`0x10298620`, −1 for none). With a bank and the radio: the bank's item 1 (the click) plays (`0x1003A4C0`), and with it the radio's state is 1. The voice plays (`slib::ai` vt+`0x64`, no owner), paused while the click plays (vt+`0x6C`); at the speaker's position (vt+`0x9C`), the speaker then let go. Its text (vt+`0x4C`) and its duration (`slib::ai` vt+`0x34`): the subtitle (`0x10298D60`) unless the universe's `+0x10D5` hides it; the duration is the voice's time left (`+0x100`).
- **Update** (`0x102992D0`, nothing while the game flow's flag `0x10` is up): the voice over, no line (`+0xE0` −1, priority 0); the cinematic's timers (`0x10298370`); more than three subtitles: the oldest dropped; the subtitles' expiry and count-down (section 4); then the radio:
  - state 1: once the click is over, state 2, the voice resumed (vt+`0x70`), the bank's item 3 (the static) started;
  - state 2: the voice's time counted down; once it's over, the helper's tracked sound stopped (`0x1003A4B0`) and state 3;
  - state 3: state 0, the static stopped and the bank's item 2 (the end click) played (`0x10298BF0`).
- **`Exec_PlayDialog`** (`0x10297E90` → `0x10298490`, `DialogParam {m_TextOwner, m_Random, m_Rank, m_TxdRank, m_TxdSubRank, m_Speaker, m_priority}`): the text owner kept (`+0xD0`), the speaker when it resolves, the owner's TXT modifier (class 8), its file `m_Rank` (TeXTs vt+`0x20`) and the play. No mission gate. **`Exec_PlayCineDialog`** (`0x10297E60` → `0x10298420`) acts only on an EVE type-21 cue stock (`0x841960`): its `.oli` key at +0 and cue duration at +0x14. It closes the previous cinematic line if none is active, sets `+0xDC`, stores the cue and voice durations at `+0xD4/+0xD8`, and plays the line through `0x102988A0`. `0x10298370` ends it when either timer runs out. The reflected `DialogCineParam {m_KeepDialogAtTheEnd}` does not take the stock path in this function.

- **`Exec_DialDirectPlay`** (`sharedLib::TriggerExec`'s, `0x1001B550` → `0x1001F5D0`, parameters class `0xBB722C47` {`TXDOwner` `+0`, `TXDRank` `+8`}, copied by `0x10019AA0`): the owner's TXT modifier (`OBJ_MDFGet` class 8), its file 0 (TeXTs vt+`0x20`), the entry of rank `TXDRank` (vt+`0x30`), its lines (vt+`0x34`) and, with one, the **first** line's voice (vt+`0x5C`) played through `slib::ai` vt+`0x64` with the flags 3, no owner and no position. Returns 1. The manager's fields aren't touched: its voice (`+0x84`) keeps playing, the new instance isn't kept (nothing can stop it and `Test_IsDialogFinished` doesn't see it), and there's no priority test, mission gate, speaker, radio click or subtitle. So this is how two voices overlap; every other path (`0x102988A0`) stops the manager's voice first.

- **The end** (`0x10298CC0`: a cinematic line's end, and the game flow's return to the front end, `0x1019F710`): the subtitles emptied (`0x10299270`) and, with player 0, the HUD's hidden (`0x1012ED30(0, "", 0)`), the voice stopped (`+0x84`, `slib::ai` vt+`0x68`), the cinematic's timers −1 and its flag cleared. The radio's static (`+0xF8`) and state (`+0xF0`) aren't touched: a quit during a radio line leaves the static playing through the pause menu until the front end's commit, whose world reinit destroys every SLib instance ([../../formats/sound.md](../../formats/sound.md), The world's pause) [V, `wake_resume`].

In the opening's data: the Nightmare's lines speak through the tube speakers (`TubeSpkr`: no bank, no click); M01–M03's through the Prepper's walkie-talkie (`CB-DRC`: bank 0, `Sfx_Speaker_*`) and the Safe House's loudspeaker (`HP-SAFEHOUSE`: bank 3).

## 4. Subtitles

- **Shown** (`0x10298D60`): with `m_Subtitles_Display` and player 0, on the HUD (`0x1012ED30(1, text, duration)`); kept for the voice's duration × `m_Subtitles_Overtime` (1.5) when it's below `m_Subtitles_Max_Duration` (15 s), else plus `m_Long_Subtitles_Overtime` (5 s); pushed at the deque's front (`0x10299750`).
- **Kept** (the update): the oldest dropped past three; from the front, each whose time is over erased (`0x10298E10`), and when none is left the HUD's hidden (`0x1012ED30(0, "", 0)`); the times counted down, a negative one put to 0 (`0x10299000`).
- **The HUD** (`0x1012ED30`, FIRe's player 9, `HUD_VIDEO`): `pushSubtitleTextEvent("0", "")`; the text in pieces of 254 characters (`pushSubtitleTextEvent(show, piece)`); `displaySubtitleEvent(show, duration in ms ("%f"), the text language Japanese (TeXTs vt+`0x18` = `0x1A`))`.
- **The option**: the line's subtitle needs the universe's `+0x10D5` clear. It's a byte of the options block at `+0x10D0` (`0x1018E0D0` puts 1 in its first six bytes). The options' reset (`0x1018E490`, category 4) sets it to "the audio language is the text language" (TeXTs vt+`0x10` = vt+`0x18`), or 0 for the Japanese version (`+0x1139`). The in-game options menu's item 7 toggles it (`0x101A9BF0`) and hands the change to an interface (`DAT_10397C84` vt+`0x48`). So with English voices and English texts the subtitles are off until the player turns them on.

## 5. `Test_IsDialogFinished`

`sharedLib::TriggerTest` (`0x1002E3A0` → `0x10030CC0`; its `m_Invert` isn't read): false while one of the two held missions (section 2) is active and the game flow holds the dialogues (flag `0x200`, or the FIRe players `0x240`); otherwise true once the manager's voice is over (`0x10298800`: `SND_InstanceIsPlaying(+0x84)`). 155 calls in the data, 77 on the opening's path.

## 6. The engine's side

- **TeXTs::DialogSDK** (the exe's `0xC9D4D8`): vt+`0x10` / +`0x18` the audio and text languages (`DAT_00DA7650`, `DAT_00DA7658`); vt+`0x20` a cursor on a TXT modifier's file (`0x6E2680`: the file `0x70BFF0`, its entry count, rank 0), vt+`0x24` the file count, vt+`0x2C` / +`0x30` the entry by rank and sub-entry (`0x6E2950`), vt+`0x34` the entry's lines (`0x709550`: its four text entries up to the first empty one; with the attribute `0x1000`, a pick among its variants by their period, `0x70AD30`), vt+`0x4C` a line's text in the text language, vt+`0x50` its `LYN_Output` (`0x6A19B0`: the first attribute's value when it's that one), vt+`0x5C` its voice in the audio language (`0x6E2380`: the line's `+0x28 + language × 0x14`, none for 0 or −1).
- **The line** (`.oli`, [I] the layout read off the data: the loader isn't traced): 13 bytes, the label, a byte 0, the attribute count, the attributes (name, value), then per language the text, the voice's key (a reference resolved by the loader) and 8 bytes. 2,827 lines in the data, 869 with `LYN_Output`; every voice is a `.set` (859).
- **slib::ai**: vt+`0x34` a sound's duration (`0xC323A0`: its wave's frames over its rate; a set's wave `0x5E4E80`: in play mode 7 its audio language's file, else its first file with one), vt+`0x68` `SND_InstanceStop`, vt+`0x6C` / +`0x70` `SND_InstancePause` / `Resume` (the instance's flag `0x800`), vt+`0x9C` `SND_InstancePosSet`.

## 7. In the engine

Package 6, round 2 ([plan.md](plan.md) 2): `rabbids::Dialog` (`rabbids/dialog/dialog.cpp`), `rabbids::DialogManager` (`rabbids/dialog/dialog_manager.cpp`, `dialog_manager_line.cpp`, `dialog_manager_subtitles.cpp`), the HUD's subtitle (`rabbids/hud/hud_subtitle.cpp`), `Test_IsDialogFinished` (`rabbids/scripts/trigger_test_dialog.cpp`); `Exec_DialDirectPlay` (`rabbids/scripts/trigger_exec_dialog.cpp`); the engine's text service (`txt/dialog_sdk.cpp`, the lines' attributes and voices in `txt/text_file.cpp`) and the sound interface's slots (`snd/slib/slib_ai.cpp`, the system's pause and duration). What isn't mirrored: T85. The tools: the headless mode's `--dialogs` (the lines, their ends, the subtitles; a direct line as "plays direct"), `--sound-spans SET[,SET…]` (the frames a set's live instance count changes: whether two voices overlapped) and `--subtitles` (the option on). Without `--sound` there's no sound system: a voice ends at once, so the scripts run on without waiting.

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
