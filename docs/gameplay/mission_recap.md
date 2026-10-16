# The mission recap

The Prepper pad's mission recap ("MY MISSIONS"): the active missions, the selected one's objectives and its description. One of the backpack's applications, `rabbids::MissionRecap` (`rabbids/drc/mission_recap/`). The missions themselves are the mission manager's ([flow/scripts.md](flow/scripts.md) 5); conventions as [flow.md](flow.md); the GamePad's framework as [inventory.md](inventory.md) 9.

What isn't mirrored is in T160 of [../deviations.md](../deviations.md); the check is 5.

## 1. On PC [V]

With the backpack open (Tab), V twice turns the carousel to "3 - MY MISSIONS". The screen (HUD_COMMANDER, FIRe's player 2: the GamePad part's `dps_missionRecap`) lists the active missions, one item each, the first selected; beside it the selected mission's name, its objectives (the active ones and the done ones, last first; the done ones marked) and its description. W / S (the menus' stick) select the previous or next mission, a click on an item selects it; a description taller than its box scrolls with the right stick or by dragging its scrollbar.

## 2. The class [V]

`rabbids::MissionRecap` (hash `0xDDB1F074`, size `0x190`, registration `0x1020FB80`, constructor `0x1020DE90`, vtable `0x1033DD08`): `DRC_AppMissionRecap.obj` (its `m_nameID` 9), the DRC manager's application 21 of group 1. No reflected fields of its own. The constructor makes a sound helper (`+0xD8`, `0x1001CF80`) with its list (`+0x11C`), the lists (the items `+0x144`, their touch zones `+0x154`), and the elements `dps_missionRecap_description` (`+0x168`) and `dps_missionRecap_scrollbar` (`+0x174`) on player 2. Its readiness is the base's flag (`+0xD0`'s 2), which its closing phase (`0x1020E310`: done, not ready) clears again.

- **The readiness** (`0x1020E330`): the base's and the game's HUD; not done, nothing shown yet (`+0x134`), the selection 0, rebuilt (`+0x13C`), no objective line, the two elements made, the description's place (`+0x184`) and height (`+0x180`) read, the scroll 0, the sound helper on its object (`0x10039B30`, its list `0x10039B10`), and with the HUD's GamePad part `switchMissionTypeEvent("1", "PRIMARY MISSIONS", "")` (`0x1012B220(1)`).
- **The reset** (`0x1020FAD0`): the base's; not ready, the item and zone lists' counts 0 (their elements and zones aren't freed), the selection 0, rebuilt, the scrollbar's zone forgotten.
- **On** (`0x1020EC30`): the base's; `+0x13D` and the DRC manager's `+0x6D8` cleared, the manager's elements shown, the description shown, the scrollbar's zone made at its element (x ± 18 around x + 2, y ± 45.5 around y + 46, on 1280 × 720), the scrollbar at frame 1, the scroll 0, the description at y 164. **Off**: the description's place 0, the scrollbar's zone freed.

## 3. The update [V]

`0x1020EF20`: ready once the readiness says so; the key guide (the base's). Not ready, or neither on nor asked for by the carousel: the list cleared (`0x1020E200`: each item removed, `RemoveMissionRecapItemEvent("missionItem_<n>")`, and deleted; the zones freed; each objective line removed, `RemoveRecapObjectiveEvent("<n>")`), and nothing else. Otherwise:

- the screen at the carousel's slide (the GamePad part's `dps_missionRecap`, `(0x102AAF80 − 1) · 480`);
- an item's zone released selects its mission; else the menus' stick: up (≥ 0.5, from below it) the previous, down (≤ −0.5) the next while there's one (the count less one, unsigned);
- a new selection puts the scrollbar's zone back at its top, the scroll 0, the scrollbar at frame 1 and the description at y 164;
- the description's height read; taller than 294: the scrollbar shown, a press on its zone starts the drag, the touch released ends it (the scroll at its frame's place, (frame − 1) × 1.7373737); without the drag the right stick past 0.5 scrolls (up unless the options invert it, 200 a second); while dragging or scrolled the scroll with the drag's move on 720 lines, 0..172, the frame `round(ceil(v × 0.5755814)) + 1`, and on a new frame the zone moved, the frame sent and the description at 164 + v × (264 − height) / 172; not taller: the scrollbar hidden at frame 1, the description at its place;
- the list (`0x1020E4B0`, with the HUD's GamePad part): `+0x13D` set clears it first; each new active mission (the mission manager's active list, `0x102E6A50` / `0x102E6A20`) an item: `AddMissionRecapItemEvent("missionItem_<n>", "1", its name)` (`0x10129F30`, "(.. missing MISSION NAME)" without one), its element made, placed at 0, shown, alpha 1, and a touch zone (0..0.45 × 0.368 + 0.1125 n, 0.0847 high); fewer missions remove the first item only; then each item placed at y 81 n and updated, and, rebuilt, for the selected one `selectRecapItemEvent(n)`, its objectives' lines last first (`updateRecapObjectiveDescriptionEvent(line, text, done)`, `0x1012BE10`: an active objective, or a done one but for mission 5's second and eighth; with the mission's generic objective flag the menus' file 2 entry 1 first, then the done ones), and `updateMissionDescriptionEvent(name, the lines' text, the description, "1")` (`0x1012BDB0`; the text " " and each line with a line feed); the lines past the new count removed. With no item, rebuilt: `updateMissionDescriptionEvent("", "", "", "0")`.

## 4. Mirrored [V, 2026-10-16]

`rabbids/drc/mission_recap/mission_recap.{h,cpp}` (the class, the readiness, the reset, on), `mission_recap_list.cpp` (the list and its events), `mission_recap_update.cpp` (the update); the mission manager's active list (`MissionManager::activeCount`, `activeIndexAt`).

## 5. Checks

`mission_recap_missions` (`tools/check_mission_recap.py`): a bed save continued with GET PREPARED active; the recap's item, its selection, its two objectives' lines (the generator's active, the pad's done) and the description with the objectives' text.
