# The notebook

The Prepper pad's notebook: the documents the survivors collect (the letters of Dee, the newspapers, the Queen's letters, the prophecy notes, the survivors' notes), kept as the pages of a book on the GamePad's screen, one of the backpack's applications. `rabbids::APPNotebook` (`Rabbids/UserInterface/GamePad/`). Conventions as [flow.md](flow.md); the GamePad's framework (`rabbids::DRCApplication`, the DRC manager, the carousel, the touch) is [inventory.md](inventory.md) 9.

What isn't mirrored is T163 in [../deviations.md](../deviations.md); the check is 7.

## 1. On PC [V]

With the backpack open (Tab), C and V turn the carousel to the notebook ("MY NOTEBOOK"). The book opens on its summary: one entry for each section that has pages, the first one selected. W / S (the menus' stick) move the selection, E opens the section on its first page. On the pages, A / D turn to the left or right page and then the spread before or after, E opens the selected page's text in a popup, W / S (or the right stick) scroll it and E closes it; R goes back to the summary. With the mouse (the GamePad's touch, inventory.md 9.4 *The touch*): a click on a summary entry opens its section, a click on a page opens its popup, a drag across the book turns it, the summary's tab goes back, and the popup's scrollbar drags. The movie (`HUD_DRC_APPLICATION`, FIRe's player 1) draws the pages: each is a frame of the movie named by the page (`news_0`, `queen_2`, `dee_3b`…); the text in the popup is the application's own.

## 2. The class and its data [V]

`rabbids::APPNotebook` (hash `0xDE54F9BA`, size `0x200`, registration `0x1021CE10`, constructor `0x10219060`, vtable `0x10340B48`): `DRC_APPNotebook.obj` (`DRC_APPNotebook.reflx` `330059CD`), the DRC manager's application 25 (its `+0x310`) of group 1. Its reflected fields:

| Field | Offset | Data |
|---|---|---|
| `m_letterDeeList` | `+0xD8` | pages 1..7, contents 1..7 |
| `m_newspapersList` | `+0xE8` | pages 14..20, contents 8..14 |
| `m_queenLettersList` | `+0xF8` | pages 21..26, contents 15..20 |
| `m_prophecyNotesList` | `+0x108` | pages 27..31, contents 21..25 |
| `m_survivorNotesList` | `+0x118` | page 32, content 0 |
| `m_variousItemsList` | `+0x128` | none |
| `m_distanceToSlide` | `+0x138` | the touch's slide that turns a page |
| `m_popupTimeToClick` | `+0x13C` | a touch on the popup shorter than this closes it |
| `m_flipSpeed`, `m_gotoPageSpeed` | `+0x140`, `+0x144` | the movie's speeds for a page turned and a section opened |

Each list holds `rabbids::APPNotebook::PageNotebook` (`0x5A72E049`, registration `0x1021D1C0`, 0x10 bytes): `m_PageId` (a `data::EnumRef`, its value and key, `+0`, `+4`), `m_Pageacquired` (`+8`, false in the data) and `m_contentID` (`+0xC`): the entry of the application object's own text file 0 that holds the page's text. Every page's key is the pages' enumeration `0x6E001435`.

The constructor makes its elements on player 1: `dps_notebook_summary`, `dps_notebook_entry_1` .. `_6` (one per section), `dps_notebook_popup_scrollbar` and `dps_notebook_popup_content`. The readiness (vt+`0x80`, `0x1021A2D0`: the base's, the game player's actor with an inventory, the HUD's GamePad part, the DRC manager) creates them and restores the profile's pages (4). The reset (`0x1021CD70`) forgets the touch zones (`0x80`, not freed) and the readiness.

## 3. Acquiring a page [V]

`0x10219560(page)`: the page of that id (value and key compared, `0x102FE290`) is looked for in the first five lists (the various items' list isn't searched). Found, it's acquired (`m_Pageacquired`), the profile's notebook written (`0x101BFC80`, 4) and, with the HUD's GamePad part, a line added to the loot log (`0x1012D4C0(text, 7, −1, 1)`, kind 7): the menu bank's file 7 entry `0x1A` with the letter's number for a letter of Dee ("%ls %d" into 0x20 wide characters), `0x1B` "Newspapers", `0x1C` for the Queen's letters, `0x1D` the prophecies, `0x1E` the survivors' notes. An unknown page does nothing.

Two paths call it:

- **`Exec_AddNewNotebookPage`** (`0x10219030` → `0x1021A070`, `NewNotebookPageParam` {`_PageId`}): a trigger's parameter gives the page; a script's stock call its first word, with the default key. In the data, 11 pickups call it from their `m_PickedUpExecTriggers` (`tools/level_scripts.py --methods`): the seven newspapers (`PFB_Pick_Collectible_Newpaper01` .. `07`, pages 14..20), the chronicle (`Quest_Chronicle`, 27), Dee's seventh letter (`LetterOfDee_07`, 28), the tarot card (`CardTarot`, 29) and the sand letters' card (`CardSandLetters01`, 31). These pickups are of type 601 (`0x259`), which the inventory's add refuses ([inventory.md](inventory.md) 3): the page and its log line are all they leave.
- **The inventory's add** (`0x101F31E0`) of a map piece, not naked: the item's page (`0x1021A0E0`: a letter of Dee `0x260`..`0x266` → pages 1..7, a piece of the Queen's letters `0x25A`..`0x25F` → `0x15`..`0x1A`, key `0x6E001435`; any other type page 0, which no list holds), through the DRC manager's notebook (`0x102AAF10`).

**Letter counts** (`0x101F6E30` → `0x1021A260`): types 608..614 read their acquired page in `m_letterDeeList`, including while naked. The physical quest entry is aggregate type 536; it is not the individual letter count. Mission 18 objectives 3..8 use these page queries; its seventh aggregate letter unlocks objective 9 (`0x102E80D0`). The doctor’s shipped `SEQSAV_M99` drawer sequence removes the seven aggregate items, plays his event and validates delivery.

So pages 30 and 32 have no giver in the PC data: no trigger asks for them, and the item path gives only 1..7 and 21..26.

## 4. The save [V]

The profile's `notebook` (`rabbids_save::Notebook`, registration `0x101C6C00`, the save manager's `+0xE04`): six lists, `m_letterDeeList`, `m_newspapersList`, `m_queenLettersList`, `m_prophecyNotesList`, `m_survivorNotesList`, `m_variousItemsList`, of `rabbids_save::PageNotebook` (`0x101C6F00`: `m_PageId`, a `data::EnumRef`, and `m_Pageacquired`, a bool). Each page acquired writes it (`0x101BFC80` → `0x1021A540` → `0x1021A4A0`: each list emptied, then its acquired pages); the notebook's readiness reads it back (`0x101BE2F0` → `0x1021A420` → `0x1021A3B0`: each saved page acquires the pages of its list with that id). It's the profile's, outside the player state a rebirth replaces: a reborn survivor keeps the book. The file is the save manager's ([flow/saves.md](flow/saves.md)).

## 5. The screen [V]

**On** (vt+`0x70(1)`, `0x1021A5C0`): the GamePad part's health bar hidden, the DRC manager's elements shown (`0x102AF880`), `displayNotebookEvent("1")`, then the book is made page by page (`0x10219B50`: `addNotebookPagesEvent(name)`, the page kept unless "start" or "end", the count + 1): "start", a blank page, then each section in order from the book's next page (its entry's first page): its acquired pages ("news_<n>", "queen_<n>", "prophecy_<n>", "survivor_<n>", "various_<n>" by the page's place in its list; a letter of Dee "dee_<n>" below the pad's level 4, else "dee_<n>b", each followed by its illustration "dee_<n>illu"), then a blank page when the count is odd; a section without pages has no entry (−1). Then a blank page, "end", `resetNotebookEvent`, the selection the first section with pages, the touch zones (the summary's tab 307..349 × 213..299 on 1280 × 720, the left page 0.072..0.5 × 0.229..0.966, the right one 0.5..0.927), the scrollbar at frame 1 and its zone, the entries' frames (1, the selected one's 2), and the count less 3. **Off**: the entries at frame 1, the key guide cleared, `displayNotebookEvent("0")`, `ResetNotebookValueEvent`, the health bar shown, the zones freed, the popup hidden.

**The update** (vt+`0x1C`, `0x1021B700`), while on or asked for by the carousel: the book at the carousel's slide (`dps_notebook_application`, the DRC manager's `+0x6B0`). The movie's fscommands say where it is (`NotebookPage`, `NotebookIsFlipping`, read off the FIRe manager, `0x102F33F0`): on the summary (page 0, not flipping, no page asked) the summary and the entries with pages are shown, each entry with a touch zone at its element's place, and `setSummaryEntriesEvent` gives the sections' titles (the menu bank's file 7 entries `0x12`, `0x15`, `0x16`, `0x13`, `0x14`, `0x17`; "" for a section without pages); elsewhere they're hidden and their zones freed. With no page asked:

- the menus' stick (action `0x110`): on the summary up and down to the previous or next section with pages (`0x1021A230`, `0x1021A1F0`); on the pages left to the left page then the spread before, right to the right page then the next spread;
- E (action `0x103` in the menus' set, or the keyboard's slots `0x65` / `0x63`): on the summary the selected section's first page at `m_gotoPageSpeed`; on a spread the selected page's popup;
- the touch released: a tap (moved no more than `m_distanceToSlide`) on a summary entry opens its section, on a page its popup; a slide begun on the left page to the right turns back, one begun on the right page to the left turns on; with the popup a touch shorter than `m_popupTimeToClick` closes it, and the scrollbar's drag ends;
- a page asked is clamped to the book (the last even page) and sent (`0x1021CB80`: `gotoPageNotebookEvent(page, "%.2f" speed)`; back to the summary, the selection the first section with pages);
- `UpdateNotebookEvent(x, y)`: the touch's place on the book while held (`0x1021B550`);
- R (action `0x101`'s binding): back to the summary; a press on the summary's tab too; a press on a page readies its slide; a press on the popup's scrollbar starts its drag;
- the popup's scroll (0..161): the right stick (action `0x107`, inverted unless the options' invert), W (`0x202`) and S (`0x203`) at 200 a second, or the scrollbar's drag (the touch's move on 720 lines); the scrollbar's frame 1..100 follows it, its zone moves, and the text's element goes to 205 + (250 − its height) × the scroll / 161; the scrollbar shows only for a text taller than 250.

Then the entries' elements updated while on the summary, `selectScrapbookEvent(side)` when the selected page's side changes, and a new `NotebookPage` from the movie ends the page asked and plays the DRC manager's sound `0x1E` (`0x102ABF90`). That sound is the pad's only page flip (`HUD_DRC_Mng.snk` item `0x1E`, `HUD_DRC_TurnPages.set`, bus 10); the DLL's callers of `0x102ABF90` with `0x1E` are this update and the game manual's (`0x102351A0`), which read the same `NotebookPage`, so only a command that differs from the application's count plays it. Readiness resets the count to 0 (`0x1021A2D0`, `+0x1B4`) and no movie sends the command until a book is open, so **a level load plays no page flip** [V, 2026-11-12: the playtest report of one at every load; the port's loads (a new game, an area change, a save continued with the notebook's pages) start none, `load_no_page_flip`]. The sound a load does play that is close to a page turn is the equipped weapon's draw ([sound_audit/retail-checks.md](../sound_audit/retail-checks.md) R28).

**The popup** (`0x10219C30`, `0x10219DC0`): `AddPopupTextContentEvent("0", "")`, then the page's text (the application object's text file 0, entry `m_contentID`) in pieces of 254 wide characters (`AddPopupTextContentEvent("1", piece)`), the content element's place read; shown or hidden at y 205, the scrollbar at frame 1, the time and scroll 0, the scrollbar's zone made again, `DisplayPopupNotebookEvent("1"/"0")`. The flag `+0x1BA` is set either way; the callers clear it after a close.

**The key guide** (vt+`0x64`, `0x1021B3D0`): on the summary, the stick's icon by which of the previous and next sections exist (`0x11`, `0x12`, `0x13`), `0xE` with pages, `0x19` to open; on the pages `0x10`, `0xF` before the last spread else `0xD`, `0x17` on a page; with the popup `0x18` and the scrollbar's place (`0x15` at the top, `0x14` at the bottom, `0x16` between); always 1, `0xB` and `0xC`.

## 6. Mirrored [V, 2026-10-15]

`Rabbids/UserInterface/GamePad/APPNotebook.cpp`, `APPNotebook.h` (the class, the acquiring, the save's part), `APPNotebook.cpp` (on and off, the pages, the summary, the popup, the key guide), `APPNotebook.cpp` (the update). The inventory's add acquires a letter's or a piece's page (`Rabbids/UserInterface/GamePad/AppInventory/AppInventoryItems.cpp`); the save manager writes and reads the profile's `notebook` (`Rabbids/Save/SaveManager/SaveManager.cpp`). The controller gained the right stick in the menus' set (action `0x107`) and the group-2 keys (W `0x202`, S `0x203`, D `0x204`, A `0x207`) as the notebook reads them (`HudElement`'s `placeKnow`, `0x101253C0`, and `framePlaySet`, `0x10096440`, are the minimap's).

## 7. Checks

`notebook_newspaper` (`tools/check_notebook.py`): in the Safe House's room with the pad and the bag, the newspaper by the safe picked up (the newspapers' loot log line), the bed's save holding page 14 of `0x6E001435` in `m_newspapersList` and nothing else; the save continued, Tab, C, C: the book is "start", "news_0", "end" with the newspapers' summary entry alone, E turns to page 2, E opens the popup with the newspaper's text in five pieces, E closes it.

`load_no_page_flip` (`tools/check_load_no_page_flip.py`): a new game, the Safe House door's area change and the notebook save continued each start none of the pad's page sounds (`HUD_DRC_TurnPages`, `HUD_DRC_OnLine_Scroll_Page`) nor anything on its UI bus from the loading video to 150 frames into the play, and the equipped weapon's draw plays once at the set-up (without a weapon, none); it fails if the notebook's count and the movie's disagree at the readiness (a page flip at the set-up).

`dee_letters` (`tools/check_dee_letters.py`) checks all seven acquisitions, individual objective completion, delivery unlock, bed save/continue and the real doctor drawer handoff. The developer give fixture accepts an optional capacity maximum to match the placed letters’ value of 1.
