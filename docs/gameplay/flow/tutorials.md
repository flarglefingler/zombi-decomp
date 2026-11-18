# The tutorials

The tutorial window on the TV's HUD: the level scripts show and hide a tutorial by its id, and the tutorial manager shows its text as the tutorial's template allows (once, a number of times, always) and hides it again after a time. Conventions as [../flow.md](../flow.md): `0x10xxxxxx` addresses are in the gamecode, [V] read in code or data, [I] inferred.

## 1. The manager [V]

`rabbids::TutorialManager` (hash `0x603312C2`, `0x58` bytes; registration `0x102F1CD0`, constructor `0x102F12A0` (a copy's `0x102F1330`), each setting the global `DAT_10396E60`, destructor `0x102F13A0` clearing it; vtable `0x1034FFB8`): `Mng_Tutorial.obj` in `_kit_fixe`, one object for the whole game; `Rabbids/UserInterface/Hud/TutorialManager.h`. Its one field is `m_tutorialList` (`+0x34`; data `+0x38`, count `+0x3C`), 19 entries of `0x1C` bytes (struct registration `0x102F1A80`):

| Offset | Field | |
|---|---|---|
| `+0x00` | `m_TutorialId` | a `data::EnumRef` (its `m_value`, enum `6E000E50`) |
| `+0x08` | `m_template` | 1 once, 2 `m_nbCanTrigger` times, 3 always, 4 as 2 |
| `+0x0C` | `m_nbCanTrigger` | |
| `+0x10` | `m_oasisId` | the text: the entry of the manager's own object's TXT modifier, file 0 |
| `+0x14` | `m_nbTriggered` | how many times it showed |
| `+0x18` | `m_canBeTriggered` | |

Run time: `+0x44` restored from the save, `+0x48` the shown tutorial's duration (−1: until hidden), `+0x4C` its time, `+0x50` the tutorial last asked for.

The data: ids 0–18 in order; templates 1 but ids 3 and 9 (3) and 15 and 17 (2, twice each); id 2 has template 1 with `m_nbCanTrigger` 2 (unread by template 1); id 11 and 14 have no text (`m_oasisId` −1), id 18 entry 0; ids 8 and 10 share entry 232, 12 and 16 entry 231, 13 and 17 entry 233.

**Init** (vt+`0x14`, `0x102F1770`): not restored, the duration −1, the time 0, no tutorial; the window hidden (`DisplayTutoWindowEvent("0", "")`); then the save manager's tutorial records (`0x101BE730`: `SM+0xD80`'s `{id, …, count}`) restored (`0x102F18E0`): each record's tutorial (by id) takes its count, template 1 can show again only with a count of 0, template 2 while the count is below `m_nbCanTrigger`; restored (`+0x44` 1). [V] TutorialManager capture/restore is wired to SaveManager's tutorial records ([saves.md](saves.md)).

**Update** (vt+`0x1C`, `0x102F17E0`): once restored and with a duration, the time gains dt; at the duration the duration goes back to −1 and the window is hidden (`"0"`, `""`).

**The display** (`0x102F1410`, `visible`, the id, a time): the tutorial of that id (none: nothing). To hide: the window hidden with the tutorial's text (`"0"`, the text), the duration −1, the time 0, no tutorial. To show: it becomes the tutorial asked for (`+0x50`); unless it can't be triggered (`m_canBeTriggered` 0: nothing), by its template:

```
1: show its text (unless m_oasisId is −1); m_nbTriggered + 1; m_canBeTriggered 0
2, 4: while m_nbTriggered < m_nbCanTrigger: show; m_nbTriggered + 1; at m_nbCanTrigger m_canBeTriggered 0
      past it: (4: m_canBeTriggered 0) m_nbCanTrigger 0, nothing shown
3: show
any shown: with a time other than −1, the duration that time and the time 0; templates 1 and 2/4 then record
           the count in the save (0x101C0200: [I] no records)
another template: m_nbCanTrigger 0, nothing shown
```

The text is the manager's object's TXT modifier's file 0, entry `m_oasisId`, sub-entry 0 (`0x100061D0`, `0x1004EF70`, `0x10010D10`: the text service's line, its `<n>` control marks kept); showing it is the HUD's `DisplayTutoWindowEvent` (`0x102F1830`) on FIRe player 4 (the TV's HUD, [../../formats/fire.md](../../formats/fire.md) 2.3) with `"1"` and the text.

## 2. The scripts [V]

`Exec_DisplayTutorial` (`0x102F1200` → `0x102F16F0`) {`m_visible`, `m_tutorialId` (an EnumRef), `m_time`}: the display, its result (1 when shown). 49 calls in the data's triggers, 39 in 14 sequencers: the Nightmare's (`SEQ_Default_Tuto` shows tutorial 0, moving and looking, and 1, running; `SEQ_Dialogue_M00ZombsAhead`, `SEQ_LookAtDRC`), 25 in M01a's (`SEQ_Default_TUTO_Scan`, `_HANDGUN`, `_BASEBALL`, `_BASEBALL_Mainhall`, `_BaCKPACK`, `SEQ_NewTuts`, `SEQ_Dialogue_M01($DAD)`), the supermarket's hint zones and two of M11 and M15.

## 3. The GamePad's tutorials [V]

The DRC manager keeps five GamePad tutorials' states (`+0x6C4..+0x6D4`, 0 at its reset `0x102AFD30`). `Exec_DisplayDRCTutorial` (`0x102A9E50` → `0x102AA9C0`) {`m_Type` +0, `m_visible` +4} (`0x4671AA86`) sets slot `m_Type`'s state to 2 when visible, 5 when not, and returns 1. The manager's update (`0x102ACE00`, between the jamming and Tab: `0x102AE110`) moves each slot on: 2 → 3 unless the current application is the aim (18), 3 → 2 when it is, 4 → 1, and 5 shows the slot's tutorial **on the TV** (`0x102AAF90`: slots 0 to 4 are tutorials 10 to 14) through the tutorial manager (`0x102F1410(1, id, −1)`: no time), then 6. So on PC a script "hiding" a GamePad tutorial shows its TV tutorial: M01's objective 4 (`LD_MissionObj_SEQ_M01` 9, `m_visible` 0, `m_Type` 2) shows tutorial 12, the radar's ping. (With no current application the DLL reads the table's entry −1, the manager's `+0x4C`; [I] here no type.)

**What else writes the states** [V DLL 2026-11-12; `DRCManager::tutorialStateSet`, `Rabbids/UserInterface/GamePad/AppInventory/`; the check `drc_tutorials`]. The readers are `0x101EE790` (slot active: 2 or 3) and `0x101EE5F0` (slot on the TV: 5 or 6). The data's six `Exec_DisplayDRCTutorial` calls name only slots 2 (the sonar: M01's objective 4 twice, the minimap's use) and 4 (the badge: `TUTO BADGE DISPLAY` and `UNDISPLAY` of M01's locker, item 523 absent), so the inventory's own writes are the ones that move slots 1 and 4:

- **Readiness** (`0x102AB000`, each slot): 0, or 6 when the tutorial manager's tutorial 10 + slot can no longer be triggered (`0x102F1890`: its `m_canBeTriggered`, false for an id not in its list; the saved counts of a template-1 or -2 tutorial already shown).
- **The open request** (`0x102AEA00`, an open taken): slot 0 (+0x6C4) from 1 to 4 goes to 5 (the byte `+0x6D8` that would stop it is cleared by the reset and the mission recap's opening, `0x1020EC30`, and written by nothing else: always clear).
- **The inventory's update** (`0x101FFB30`, before its layout; `AppInventory::tutorialStates`): open and no request pending: not looting, slot 1 neither on the TV nor active goes to 2; looting on the loot's side (`+0x9C5`) with the touch up (`+0x33A8` & 0x10 clear) and the first loot entry the badge (`0x20B`), slot 4 neither on the TV nor active goes to 2. Closed, or a request pending: an active slot 1 and 4 goes to 4. Not on the loot's side, or the touch down: an active slot 4 goes to 4. (State 4 becomes 1 in the manager's update.)
- **The drag** (`0x101FD700`): a press that lands on no slot in the slots' column (x in 0.3197..0.8812), an active slot 4 goes to 4; a drag dropped onto a slot, slot 1 active and not on the TV goes to 5. The holsters' loops (`m_NbHolster` 0) never run, with their two writes.
- **The add** (`0x101F31E0`): item `0x20B`: slot 4 not on the TV goes to 5.
- **The minimap's sonar** (`0x101ECBE0`): slot 2 active goes to 5.

A slot at 5 shows its TV tutorial (10 + slot) and goes to 6 (`0x102AE110`). Tutorials 11 and 14 have no text (`m_oasisId` −1, template 1: `0x102F1410` only counts them shown, `m_canBeTriggered` false, and records them in the save), so the first inventory drag and the first badge pick-up show nothing on the TV; their effect is the saved count and the slot's 6 at the next readiness. The state sequences are pinned by the check `drc_tutorials` (`tools/check_drc_tutorials.py`, the `--drc` line's `tutorials` column): the inventory's slot 1 goes 3 (open) then 6 (a drag onto a slot); the badge's slot 4 goes 2, 3 (the locker opened), 1 (a press off the slots), 6, 5, 6 (the pick-up, then the sequencer's hide of the badge's tutorial sets 5 again).

`Exec_DisplayInteractMessageWithDRC` (`0x102A9E80` → `0x102AAA30`) {`m_Type`, `m_visible`}: `m_Type` 1 with the game player (`+0x5BC`) shows or hides the players list's menu bank's file 7, entry 1 as the HUD's GamePad message (`0x1012E9F0`); every call of the data has `m_Type` 0: nothing. Returns 1.

## 4. In the engine

`ZOMBI --headless --flow` prints the window's events (`flow tutorial shown: TEXT`, `flow tutorial hidden: TEXT`; the tools' log, not the original's). The Nightmare's route (`flow_nightmare_run`): hidden at the init (B0), tutorial 0 shown at 52 and hidden at 182, tutorial 1 shown at 363 and hidden at 664. The M01 run (`m01_run`): tutorial 12 (the radar) at objective 4 (1803), 2 (the bat) 1.5 s after the bat's pickup (2013), hidden 8 s after objective 5's validation (`SEQ_Default_TUTO_BASEBALL` 1, 2402).
