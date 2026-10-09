# The tutorials

The tutorial window on the TV's HUD: the level scripts show and hide a tutorial by its id, and the tutorial manager shows its text as the tutorial's template allows (once, a number of times, always) and hides it again after a time. Conventions as [../flow.md](../flow.md): `0x10xxxxxx` addresses are in the gamecode, [V] read in code or data, [I] inferred.

## 1. The manager [V]

`rabbids::TutorialManager` (hash `0x603312C2`, `0x58` bytes; registration `0x102F1CD0`, constructor `0x102F12A0` (a copy's `0x102F1330`), each setting the global `DAT_10396E60`, destructor `0x102F13A0` clearing it; vtable `0x1034FFB8`): `Mng_Tutorial.obj` in `_kit_fixe`, one object for the whole game; `rabbids/managers/tutorial_manager.h`. Its one field is `m_tutorialList` (`+0x34`; data `+0x38`, count `+0x3C`), 19 entries of `0x1C` bytes (struct registration `0x102F1A80`):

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

**Init** (vt+`0x14`, `0x102F1770`): not restored, the duration −1, the time 0, no tutorial; the window hidden (`DisplayTutoWindowEvent("0", "")`); then the save manager's tutorial records (`0x101BE730`: `SM+0xD80`'s `{id, …, count}`) restored (`0x102F18E0`): each record's tutorial (by id) takes its count, template 1 can show again only with a count of 0, template 2 while the count is below `m_nbCanTrigger`; restored (`+0x44` 1). [I] The save manager keeps no tutorial records yet: none are restored (docs/deviations.md T87).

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

The DLL's other users of the manager, not mirrored [I] (docs/deviations.md T87): `0x102AE110` (the display), `0x100DD790` (the death's start), `0x1012DAD0`, `0x1012E9F0` (the HUD) and `0x102AB000` read the global.

## 3. In the engine

`zd_player --flow` prints the window's events (`flow tutorial shown: TEXT`, `flow tutorial hidden: TEXT`; the tools' log, not the original's). The Nightmare's route (`flow_nightmare_run`): hidden at the init (B0), tutorial 0 shown at 52 and hidden at 182, tutorial 1 shown at 363 and hidden at 664.
