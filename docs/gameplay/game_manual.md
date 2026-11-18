# The game manual

The Prepper pad's survivor's guide: the game's rules and the pad's, the backpack's and the Safe House's use, as the pages of a book on the GamePad's screen, one of the backpack's applications. `rabbids::APPGameManual` (`Rabbids/UserInterface/GamePad/`). It shares the notebook's movie and much of its behaviour ([notebook.md](notebook.md)); conventions as [flow.md](flow.md), the GamePad's framework as [inventory.md](inventory.md) 9.

What isn't mirrored is T164 in [../deviations.md](../deviations.md); the original's bug is known bug 195; the check is 6.

## 1. On PC [V]

With the backpack open (Tab), C turns the carousel to the game manual ("8 - MY SURVIVORS GUIDE"). The book opens on its summary: the four sections ("RULES of SURVIVAL", "PREPPER PAD", "BACKPACK (BUG-OUT BAG)", "SAFE HOUSE"), the first selected. W / S move the selection, E opens the section on its first page, A / D turn the spreads, R goes back to the summary. With the mouse: a click on a summary entry opens its section, a drag across the book turns it, a click on the summary's tab goes back. There is no popup: each page shows its title and paragraphs on the page itself.

## 2. The class and its data [V]

`rabbids::APPGameManual` (hash `0xE2D0F83A`, size `0x1A8`, registration `0x10235EA0`, constructor `0x10233AE0`, vtable `0x10342D48`): `DRC_APPGameManual.obj` (`DRC_APPGameManual.reflx` `6E001BB7`), the DRC manager's application 32 (its `m_nameID` 24) of group 1. Its reflected fields: `m_controlList` (`+0xD8`, empty in the data), `m_survivalRulesList` (`+0xE8`, 11 pages), `m_prepperPadList` (`+0xF8`, 2), `m_backpackList` (`+0x108`, 7), `m_safehouseList` (`+0x118`, 5), `m_distanceToSlide` (`+0x128`), `m_flipSpeed` (`+0x12C`), `m_gotoPageSpeed` (`+0x130`); the speeds are the class's defaults (0.1, 3.5, 1), the instance has none. Each page is a `rabbids::APPGameManual::PageGameManual` (`0x91FA8A52`, registration `0x102361E0`, 0x24 bytes): `m_PageId` (a `data::EnumRef` of the enumeration `0x6E001BBA`, `+0`), `m_TitleId` (`+8`) and `m_ContentIdList` (`+0xC`, packed u32s): entries of the application object's own text file 0; `m_Template` (`+0x1C`): the page's frame of the movie (`0x10234380`: 0 `guidpage_base`, 1 `guidpage_mappingleft`, 2 `guidpage_mappingright`, 3..5 `guidpage_postit_1`..`_3`, else ""); `m_Pageacquired` (`+0x20`), **set on every page in the data**.

The constructor makes `dps_notebook_summary` and `dps_notebook_entry_1`..`_5` on player 1 (the notebook's elements); the readiness (`0x102343F0`: the base's, the actor with an inventory, the HUD's GamePad part, the DRC manager) creates them and restores the profile's pages (3); the reset (`0x10235E00`) forgets the six zones and the readiness.

## 3. The pages acquired and the save [V]

`Exec_AddNewGameManualPage` (`0x10233AB0` → `0x10234180`, `NewGameManualPageParam` {`_PageId`}; a script's stock its first word with the default key): the page of that id in the five lists acquired and the profile's game manual written (`0x101BFB40` → `0x102345B0`), 1. A page not found adds the loot log's "New Entry in you Game Manual" (kind 7) with the HUD's GamePad part and gives 0: the notice is on the wrong branch (known bug 195). Nothing in the PC data calls it (`tools/level_scripts.py --methods`), and every page is acquired already.

The profile's `gamemanual` (`rabbids_save::GameManual`, registration `0x101C6930`, the save manager's `+0xDB4`): five lists, `m_controlList`, `m_survivalRulesList`, `m_prepperPadList`, `m_backpackList`, `m_safehouseList`, of `rabbids_save::PageGameManual` (`0x101C6E50`: `m_PageId`, `m_Pageacquired`). Only the method above writes it (each list emptied, then its acquired pages); the readiness reads it back (`0x101BE080` → `0x102344D0` → `0x10234540`: each saved page acquires the pages of its list with that id). In the PC game the lists stay empty.

## 4. The screen [V]

**On** (`0x102346D0`): the count, the flips, the page asked (−1) and the selection reset, the GamePad part's health bar hidden, the DRC manager's elements shown, `displayNotebookEvent("1")`, then the book (`addGuidebookPagesEvent`, twelve arguments): "start" and a blank page (`0x10234100`: the frame's name and eleven ""), then the four sections after the controls' (`0x10235120`: the entry's first page the book's next; each acquired page `0x10233FF0`: its template's frame, its title, its first ten paragraphs, "" past them; a blank page when the count is odd; −1 without pages); the controls' list is never added and the fifth entry stays −1. Then a blank page, "end" (32 pages in all), `resetNotebookEvent`, the touch zones (the left page 0.072..0.5 × 0.229..0.966, the right one 0.5..0.927, the summary's tab 307..349 × 213..299 on 1280 × 720), the menus' stick kept, the first entry at frame 2 and the others at 1, the count less 3. **Off**: the entries at frame 1, the key guide cleared, `displayNotebookEvent("0")`, `ResetNotebookValueEvent`, the health bar shown, all eight zones freed.

**The update** (`0x102351A0`), while on or asked for: the book at the carousel's slide; on the summary (the movie's `NotebookPage` and `NotebookIsFlipping` 0, no page asked) the summary and the entries with pages shown, each entry with a zone at its element's place, and `setSummaryEntriesEvent` (`0x10234D90`: the application object's text file 0 entries `0x1B`, `0x42`, `0x4B`, `0x6B`, "" for a section without pages, then two ""); elsewhere hidden, their zones freed. Then the input (`0x10235940`):

- the menus' stick: left, the spread before; right, the next; on the summary up to the previous section (any) and down to the next one when it has pages (`0x10096440`: the old entry frame 1, the new 2);
- E (action `0x103` in the menus' set, or the keyboard's slots `0x65` / `0x63`) on the summary: the selected section's first page at `m_gotoPageSpeed`;
- the touch released: a tap on a summary entry opens its section; a slide begun on the left page to the right turns back, one begun on the right page to the left turns on;
- the page asked clamped to the book and sent (`0x10235570`: `gotoPageNotebookEvent(page, "%.2f")`; to the summary the selection 0, the first entry at frame 2, the others at 1), the stick kept, `UpdateNotebookEvent` (`0x10234F10`: the touch's window-normalised position on 854 × 480 from the centre while held);
- with no page asked: R (action `0x101`'s binding held and changed), or a press on the summary's tab, goes back to the summary; a press on a page readies its slide.

Then the entries' elements updated while on the summary, a new `NotebookPage` ends the page asked and plays the DRC manager's sound `0x1E`, and the summary's element updated.

**The key guide** (`0x10235030`): on the summary `0x12` (the first selected, a next one with pages), `0x13` / `0x11` (another, with or without a next one), `0xE` with pages, `0x19` on a section with pages; on the pages `0x10` and `0xF` before the last spread, else `0xD`; always 1, `0xB`, `0xC`.

## 5. Mirrored [V, 2026-10-16]

`Rabbids/UserInterface/GamePad/APPGameManual.cpp`, `APPGameManual.h` (the class, the method, the save's part), `APPGameManual.cpp` (on and off, the pages, the summary, the page asked, the pointer, the key guide), `APPGameManual.cpp` (the update and the input); the save manager's `gamemanual` (`Rabbids/Save/SaveManager/SaveManager.cpp`).

## 6. Checks

`game_manual_book` (`tools/check_game_manual.py`): in the Safe House's room with the pad and the bag, Tab, C: the book's pages (their frames, the 25 titled pages, the blank pages after the odd sections), the summary's four titles; E opens page 2, D turns to 4 at 3.50, R goes back, S four times stops on the fourth section, E opens it on page 24.
