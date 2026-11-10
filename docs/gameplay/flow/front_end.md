# The game flow: the PC menus

Part 10 of [../flow.md](../flow.md) (conventions there). The start screen, the main menu, its options pages, the save slots and the in-game pause list: the game flow's menu object (`GF+0xCC`) and the HUD_MENU movie it drives. Code: `engine/src/gamecode/rabbids/flow/main_menu/`.

## 1. The menu object and its machines [V]

`GF+0xCC` is made by the game flow's constructor (`0x1019B040` → `0x101A16C0`, 0x258 bytes). It holds two of the gamecode's state machines: the menu's own (`+4`, context `+0x1C`) and the overlays' (`+0x44`, context `+0x5C`, built and started by `0x101A38E0`). It draws through two FIRe players: HUD_MENU (player 8) and its GamePad twin HUD_MENU_COMMANDER (player 7).

The menu machine's states (`0x101A16C0`, enter / exit / update):

| State | Parent | Handlers | Role |
|---|---|---|---|
| 4 | – | | the root |
| 5 | 4 | `0x101AEB30` / `0x101AF180` / `0x101AE920` | the start screen ("Press <8> to start", rank `0x9D`); the menu music on |
| 6 | 4 | `0x101A7800` / `0x101A7890` / `0x101A7690` | the idle movie: 30 s on the start screen (`+0x238`) post `0x1D`; it plays the universe's `m_LoadingCine` (`U+0x54`) with the music off; any input or its end posts `0x1E` back to 5 |
| `0x16` | 4 | `0x101AAC10` / `0x101AAC30` / `0x101AAB30` | waits for the save manager's slot listing (`U+0xFCB`, `SM+0xF27`); after 0.5 s the loading screen (file 7 rank `0x33`) |
| `0x17` | 4 | `0x101AE230` / `0x101AE2B0` / `0x101ADD70` | the top menu (CAMPAIGN, OPTIONS, QUIT; Uplay with UbiServices) |
| `0x18` | 4 | `0x101ACBC0` / `0x101ACC20` | the slots' parent: sound parameter `0xA9` at 2 |
| `0x19` | `0x18` | `0x101ADC20` / – / `0x101ADBB0` | the slots' listing asked (`0x101BDDD0`), on when it's done (`0x101BD1B0`) |
| `0x1A` | `0x18` | `0x101A8580` / – / `0x101A79A0` | the save slots (section 5) |
| `0x1B` | `0x18` | – / – / `0x101AC6E0` | a continue's profile read (`0x101BD160`), then its resume state (`0x101BE240`) |
| `0x1C` | `0x18` | – / – / `0x101AA460` | a slot's erase (`0x101BD0A0`) |
| `0xA` | 4 | `0x101ACAA0` / `0x101ACC20` / `0x101AC930` | the developer's level list (the top menu's action 4, only with `U+0x113A`) |
| `0x1D`, `0x1E` | 4, `0x1D` | `0x1E`: `0x101AC6C0` | a game chosen: the game flow's players made (`0x1019CDE0`); the game flow's `0x1019E0E0` reads it |
| 7, 8, 9 | 4, 7, 7 | `0x101AB7B0`…, `0x101ABFF0`… | developer pages (event `0xB`) |
| `0xB` | 4 | `0x101AAA30` / `0x101AAA90` | the options' parent: the options snapshot (`+0`), parameter `0xA9` at 0 |
| `0xC` | `0xB` | `0x101ACF10` / – / `0x101ACD40` | the options list (section 4) |
| `0xD`…`0x15` | `0xB` | | the options pages: controller, controls, keyboard and mouse, remap (`0x10`), display, sound, language, credits (`0x14`), Uplay rewards (`0x15`) |
| `0x1F` | 4 | `0x101ACF90` / `0x101ACFF0` / `0x101ACF40` | the pause list (section 6) |
| `0x21` | 4 | `0x101AF790` | multiplayer |

Transitions (state, event → target): (4, `0x18` → `0x1F`), (4, `0x1A` → `0x21`), (5, 6 → `0x16`), (5, `0x1D` → 6), (6, `0x1E` → 5), (`0x16`, 6 → `0x17`), (`0x17`, `0xD` / `0xA` / `0xB` / 6 / 7 → `0xA` / `0xC` / 7 / `0x18` / 5), (`0x19`, 6 → `0x1A`), (`0x1A`, 7 / 6 / 8 / 9 → `0x17` / `0x1D` / `0x1B` / `0x1C`), (`0x1B`, 7 / 6 → `0x19` / `0x1D`), (`0x1C`, 7 / 6 → `0x19`), (`0xA`, 7 / 6 → `0x17` / `0x1D`), (`0xC`, 7 → `0x1F` in session (`0x101A6CA0`), else `0x17` (`0x101A6CC0`)), (`0xC`, `0xF` / `0x10` / `0x11` / `0x13` / `0x14` / `0x15` / `0x16` / `0x17` → `0xD` / `0xE` / `0xF` / `0x11` / `0x12` / `0x13` / `0x14` / `0x15`), (`0xF`, `0x12` → `0x10`), (`0x10`, 7 → `0xF`), (the other pages, 7 → `0xC`), (`0x1F`, `0xA` → `0xC`), (`0x21`, `0x1E` → 5).

A page's choice is a delayed event: it writes the event at `+0x21C` and a delay at `+0x220` (0.7 s, `0x3F333333`; 0.3 s for the slots, `0x3E99999A`) and sends the transition frame (`0x101AFAD0`: `displaySoloMultiEvent` with the chosen row and its transition flag). The update (`0x101B0230`) adds the frame's time to the input timer (`+0x84`), counts the delay down without ticking the machine, then posts the event.

On PC the boot reaches the game flow's main menu state (`0xB`) straight from its user wait (`9`): that state's guard (`0x1019F660`) tests the save manager's machine for its state 6, which the wait's own entry (`0x1019D2F0`) asked for. The game flow's start screen (`0xA`, `0x1019F530` / `0x1019F440`, with a version line "Ver. ----") is the other branch, and can't be left ([../../known-bugs.md](../../known-bugs.md) #130): the start screen a player sees is the menu's state 5.

The reset (`0x101AFF50(start)`) clears the selections (`+0x8C`, `+0x90` options, `+0x94` pause, `+0x98` top), sets FIRe's players (`0x180`, or `0x240` with the game manager's gauges hidden), stops the machine and (`start`) starts it at the start screen; every reset but the first (`+0x104`) dispatches event 6 at once, past the start screen. It ends with an empty value strip (`displaySoloMultiScrollbarEvent("0")`). The game flow's start screen state (`0xA`, `0x1019F530`) resets it without starting it; its main menu state (`0xB`, `0x1019E270`) resets and starts it; that state's update (`0x1019E0E0`) runs the menu while the game's window is active and mutes the volume option while it isn't (`GF+0x124`, `0x1018EAE0(0)`), and once the menu is in `0x1E` (and the save manager idle) sets the load's mode (`GF+0xDC`: 0 a new game, `1 + 0x101BD1A0` a continue), the state and map the menu chose (`+0xA8`, `+0xAC`) and posts 9. Its exit (`0x1019E290`) is `0x101B0160`: the menu closed (`0x101A6B30`: the machine stopped), its music off.

## 2. The input (`0x10009A60`) [V]

Every page and the start screens read the same function: `0x10009A60(selection, count, timer, zones, mask, …)`. With the game's window active (`0x10001BB0`) and the timer at 0.05 s or more, it asks, in the mask's order, the keyboard (bit 4, `0x10007D40`), the menu's own controller (bit 2, `0x10007270`), the pads (bit 8, `0x100079B0`) and the mouse (bit 1: the popup's buttons `0x100081F0`, then the rows `0x10007F70`), stopping at the first that gives a code:

| Code | Keyboard | Pad | Mouse |
|---|---|---|---|
| 1 confirm | Return (VK `0x0D`, `0x0E`) | A | a click on a row (outside both zones) or a popup button |
| 2 | | Start | a click with no rows (the start screens) |
| 3 back | Esc | B | |
| 4 / 5 down / up (selection ± 1) | Down / Up | the D-pad, the left stick | 4: the pointer moved onto another row (the selection set to it) |
| 6 / 7 right / left | Right / Left | the D-pad, the left stick | over the popup, a move into its other half |
| 8 / 9, `0xA` / `0xB` | | the right stick | |
| `0xC` / `0xD` | | | with `zones`, a click right of a row's right edge (its value) / on the row (its label) |
| `0xE` / `0xF` | | | a click beside a list of more than 8 rows, in its upper / lower half |
| `0x10` | Delete | Y | |
| `0x11` | | X | |

A key acts on its press, and the arrows and Delete again while held once the timer passes 0.2 s; a move resets the timer (Return and Esc don't), so a held arrow repeats every 0.2 s and adjusts sliders. The sticks are read only past 0.2 s. A row's band (`dps_mainmenu_item` and the character `'0' + row`, its rectangle from `0x10006CC0`: the stage origin (2475.65, 354.85) added, over 1280 × 720) runs from its top down its height, cut to the distance from the previous row's top; the hovered row is counted from the list's first row shown (`+0x244`). The zones run from 1.045 left of the row's right edge to 0.03 right of it (the label, `0xD`), then to 1.105 right (the value, `0xC`). The popup's buttons answer anywhere in 0.35–0.65 × 0.52–0.59 while `dps_mainmenu_popup_left` is a valid element.

**Popup hover lifetime (2026-10-18):** `HUD_MENU.feu` (`6E000CD9`), `SetMainMenuPopup.onEvent`, registers the left/centre/right button DPS IDs when shown and assigns `undefined` to all three when hidden (handler offsets `0xA1`–`0xF1`). The engine setter must unregister them (`0xAFDFB0` case `0x18` → `0xC3A440` → `0xAC34D0`), so `0x100081F0` stops emitting Left/Right for that rectangle. Previously the setter cleared only its stored name, leaving a valid hidden popup: moving over Options could repeatedly adjust brightness or resolution (`0x101A9BF0`) without a click or wheel. `ui_menu_hover_after_popup` opens and cancels Quit, enters Display, then moves through the former popup rectangle with Brightness and Resolution selected. No value adjustment is allowed from that movement; ordinary row hover still selects rows. Targeted verification: the new case removes 120 erroneous adjustment updates (brightness previously fell from 60% to 0%; resolution received repeated decrement requests). Hover now follows the normal row-selection path. The seven existing cases `ui_menu_wrap`, `ui_menu_remap_clamp`, `ui_menu_credits_music`, `ui_menu_slots_banner`, `ui_menu_display_default`, `ui_menu_hover_value` and `video_front_end_options` remain identical.

After the devices: the pointer (STR's `/FFFFFFFF/+` at the mouse less (0.01, 0.04), option `0x3727C5AC`) is drawn when the menu's flag `+0xCC` (`0x101A6CE0`) is set or a code came this frame, and the flag keeps whether one did (`0x101AFED0`): it is clear from the menu's construction until the first code, then stays set. The selection then wraps when the count is under 9 and clamps at 9 rows or more (the 20-row remap list). The pages use the selection it returns: a hover is code 4 with the new row, which each page handles as the Down key (its cue, its list and value strip shown again).

The mouse buttons are io::Interface vt+`0xB0` (`0xBA0B20` → `0x45EF90`), the same as the AI table's `IO_MouseButtonJustPressed`; the pad count io vt+`0xC` (`0xB84580`) is 7; ai::EngineInterface vt+`0x88` (`0x6DB370`), the pad's confirm and back swapped, is false on PC. Code: `main_menu/menu_input.cpp`.

## 3. The list and its events [V]

A page fills a list on its stack (`0x100060C0`: the footer BACK (style 4, rank `0x52`) and OK (style 5, rank 99)), a row at a time (`0x100062E0`: label rank, action, description rank; `0x100063B0` with a key text; `0x10006290` without a label; `0x10006380` from texts), its footer (`0x100068F0`) and an optional description (`0x10006910`). `0x10006550(selection, start, keymapping, highlight)` sends `displaySoloMultiEvent`'s 21 strings: "1", the highlighted row (selection − start + 1, or 0), the transition flag, the in-session background (`GF+0x84` bit 0), the online skin (0 here), the description (the list's, else the selected row's), the eight labels from `start`, the three footer pairs (style through `0x10356270`: 0 is "10"), and a last empty string; then copies the 32 actions and the count to `DAT_1035C1B8` / `DAT_1035C1B0`, which the pages' input count and action lookups (`0x100063E0`) read until the next list; with `keymapping` the shown rows' keys (`0x10006410`, `displayKeymappingEvent`); then `displayScrollEvent` (more above, more below). The value strip is `0x10008740(row, value, count, text, colour)` (`displaySoloMultiScrollbarEvent` and its DRC twin: row + 1, the slider position, the text, the colour), with `0x10009190` (a choice of two ranks) and `0x100087F0` ("%d %"); `0x10008740(-1, …)` is a page's empty strip ("0", "1", "", colour). Popups are `SetMainMenuPopupEvent`'s nine strings: shown, the title and two buttons, the selected one (`+0x226`), "0", a flag (1 in the multiplayer pause's popup and several hides), "0", "". Code: `main_menu/menu_list.cpp`.

## 4. The options [V]

The options list (`0x101ACC50`): CONTROLLER OPTIONS, CONTROLS, KEYBOARD / MOUSE OPTIONS, DISPLAY OPTIONS, SOUND OPTIONS, LANGUAGE OPTIONS, UPLAY REWARDS, and CREDITS only outside a session (`GF+0x84` bit 0 clear): the pause's options list seven. A confirm (`0x101ACD40`) posts its action's event (`0x101ACEE4`: `0xF`, `0x10`, `0x11`, `0x13`, `0x14`, `0x17`, `0x15`, `0x16`) after the transition; pad Start in session resumes; Back posts 7 (the pause in session, else the top menu with the outgame camera's transition 7 and cue 6).

Each page's entry clears its selection and timer and snapshots the live options (universe `+0x10D0`, 0x68 bytes); its Back plays cue 3, saves the global when the options differ from that snapshot (`0x101AAAB0` / `0x1018E1A0`), empties the strip and posts 7 after the transition; pad Start in session saves and resumes. A move (codes 4/5/8/9, a hover included) plays cue 0 and shows the value strip then the list again; an adjustment (6/7/10/11, `0xC`/`0xD`; right and the value click increase) plays cue 4 and shows the value; Delete restores the page's category (`0x1018E490`) with cue 3. A confirm does nothing on the controller, display and sound pages.

`0x1018E490`'s categories (−1 runs all six, the new global's defaults): 0 the controller (`+0..+3` cleared, pad sensitivity 50, help icons 0); 1 the mouse (sensitivity 50, its factor `1.5 · 1.235^…`, inversion off); 2 the display (crosshair on, brightness 60 through `0x1018E860`, which applies it, antialiasing and vsync off, FOV 60, fullscreen on, subtitles off, 1280×720 then the display's first mode when it lists any); 3 the sound (stereo, volume 100, `+7` `PS4PrepperOnController` on; the output test's restart); 4 the languages (`-1`, and subtitles off when the texts' and voices' languages match); 5 `HasEnteredMenuOnce` cleared.

- Controller (`0x101A8BC0`, `0x101A8CD0`, `0x101A9030`): handedness, Y inversion, pad sensitivity (±5 in 0..100), vibration, aiming help, help icons (XB / PS); the footer DEFAULT (style 2, rank `0x9E`).
- Controls (`0x101A9140`, `0x101A93E0`): one unlabelled row with the description `0x13A`, not highlighted, then 24 `displayControlsLayoutEvent` rows (the second string is the game flow's pause flag); Back hides the layout (five "0" and four "").
- Keyboard and mouse (`0x101AAC80`, `0x101AAD60`, `0x101AB090`): Y inversion, mouse sensitivity (±5 in 5..100), REMAP CONTROLS (a confirm or a click on it posts `0x12`). Its entry shows the list twice: the footer reads the previous list's action.
- Remap (`0x101A8600`, `0x101A8850`): the 20 rows of `0x10359710`, description `0xC3`, the keys in `displayKeymappingEvent` ("-" unbound), DEFAULT when the selected row isn't on its default key; the selection clamps at 0 and 19 and the shown window (`+0x244`) follows it a row at a time (`0x101AFA80`), clicks beside the list scroll it a row (`0xE` / `0xF`); a confirm waits for a key (its row reads "PRESS ANY KEY TO SET", `0xC4`), Back cancels the wait, Delete restores the row's default key.
- Display (`0x101A9B00`, `0x101A9BF0`, `0x101AA2A0`): crosshair, FOV (±5 in 40..60, shown − 50), brightness (±5 in 0..100, with the brightness illustration on its row, `0x10008430`), resolution (the adapter's next mode, the first one when the current isn't listed), fullscreen, vsync, subtitles. Back compares the display the game runs with (`U+0x1123..+0x112C`, the save's command-line block) and shows the notice "will not take effect until the next time you run the game" (`0xFB`, OK) when it differs; the notice closes on a confirm, back or a click, then the page leaves.
- Sound (`0x101AE4B0`, `0x101AE530`): output (stereo / mono), volume (±5 in 0..100).
- Language (`0x101AB140`, `0x101AB1D0`): menus and subtitles, voices (`0x103598A0`'s nine languages; the voices skip the six without audio); Back shows the same notice when they differ from the languages the game runs with (`U+0x1130` / `+0x1134`).
- Credits (`0x101A9960`, `0x101A98A0`): `displayCreditsEvent` to both movies with the menu music's item 2 (`0x101AB600`); Back posts 7 at once; the movie's "CreditsFinished" (the FIRe manager's `0x102F33F0`) starts a 500 count that the input timer is taken from each update.
- Uplay rewards (`0x101AF340`, `0x101AF3F0`): the logo and the cricket bat sticker, locked without UbiServices ("… (LOCKED)", description `0x121`).

## 5. The save slots [V]

`0x101A79A0` with two rows: slot 0 the normal game, slot 1 Survival. Each update without a popup sends the save screen (`0x10008830` → `0x10009D50`, `displaySaveScreenEvent`'s 20 strings, only when they changed): the selection, the banner under the logo (the selected slot's mode: rank `0xA1` "In NORMAL mode, you play as a new survivor each time your character dies." for slot 0, `0xA2` "In SURVIVAL mode, …" for slot 1), the two slots' modes (`0x10009480`), play times, dates, slot 0's survivors and slot 1's score (else the global's `survivorHighScore`, else "NOPE"), the footer (OK, DELETE on a saved slot while `+0xCE` allows it) and the two mode texts. A confirm on an empty normal slot opens the difficulty popup (CHICKEN / STANDARD on STANDARD), whose text describes the choice under the cursor: `0x122` ("Select Difficulty / Chicken: for newbie survivors.") on CHICKEN, `0xAE` ("… / Standard: survival as it should be.") on STANDARD; confirming it starts a new game, Chicken's with `0x101BE870` and the loading bank's item `0xF`. On Survival or a saved game it starts (`0x101BB750` with `0x101BE8F0` for Survival, or the profile's read `0x101BD290`), plays the loading bank's item 10, resets the lists, stops the music and, after 0.3 s, posts 6 (a new game: the ready state) or 8 (a continue: `0x1B`). A finished or lost game asks first whether to erase it (`0x103`, or `0x106` when the summary's `dead` is set; the slots' modes and texts by profile are the table in [death.md](death.md) 5); Delete asks "ARE YOU SURE?" (`0x1A`) and erases the slot (`0x101BCAD0`, then event 9 → `0x1C`). Popups toggle with left and right only; back closes them; Up and Down keep the selection while one is up.

## 6. The pause [V]

The play update (`0x1019EFF0`) runs the menu's overlays (`0x101B0190`) every frame and, in single player, posts the pause (the game flow's event `0xD`) on keyboard action slot 0 (Esc) or a pad's Start, or with neither while the application isn't active (`ai::EngineInterface` vt+`0x7C`, `0x6DB3B0` → `0x462E70`: the window not the active one, so focus loss pauses), unless the menu shows an overlay (`0x101A6C90`); the game manager's gate `0x10288D00` and the GamePad manager's `0x102AA5C0` before it are T117. The game flow's pause state (`0x15`): its enter (`0x1019EF20` → `0x101A0290`, `0x101A46A0`) saves FIRe's mask, shows the menu players, plays the in-game menu bank's item 5 and its tracked bed (item 10), sets the pause flag (`GF+0x84` bit 4, which stops the dialogue manager's update, `0x102992D0`, so a line's timer holds through the pause), pauses the world (and with it SLib's level 0: the world's sounds fade out and are held, the menu's cues, `us_Flags` `0x8`, go on; [../../formats/sound.md](../../formats/sound.md), The world's pause), resets the menu (`0x101A4700`: the saved selections cleared, the machine started again) and dispatches its event `0x18` (→ `0x1F`). The pause list's enter (`0x101ACF90`) restores the pause selection (`+0x94`), shows the title and asks the list to be sent at the next update (`+0x24C`). Its update (`0x101ACF40`) runs `0x101AD630` in single player (`0x101AD0E0`, the multiplayer's, counts 5 rows): RESUME, OPTIONS, QUIT (Uplay with UbiServices); the selection that opened OPTIONS stays the pause's when the options return. QUIT asks `0x104` (Yes / No on No); Yes goes back to the front end (`0x101A0760`: the game flow's event `0x14`, and from the pause `GF+0x11E`, so the pause's exit keeps the menu; the game flow's return, `0x1E`, closes it after the outgame load, [campaign.md](campaign.md), and the main menu's reset opens the top list: only the first reset, the boot's or the direct start's, stops at the start screen); No or Esc closes the popup (Esc without a cue); pad Start resumes. Esc resumes with cue 3. The resume (`0x101AD5F0`) clears the saved selections, sends the transition frame and posts the game flow's `0x13`. The pause's exit (`0x1019EF80` → `0x101A0370`) restores FIRe's mask, clears the pause flag, stops the tracked bed and, unless it quits, closes the menu (`0x101B0160`: the machine's reset hides the pause list through `0x101ACFF0`), then unpauses the world.

## 7. The music [V]

`0x101AF840(on)`: `SND_Mus_StartScreen($91D).obj` (`8B0108E4`, `_kit_fixe`), its sound kit. On, unless its instance (`+0xA4`) still plays, item 0 (item 1 with the online skin) plays following that object (`SND_Play` flags 0). Off, the instance stops, then whatever of items 0 and 1 still follows the object (`SND_Stop`, [../../formats/sound.md](../../formats/sound.md)). The start screen's entry starts it with parameter `0xA9` at 0; the top menu sets 1, the slots 2, the options 0. Choosing a slot stops it; the credits swap it for item 2 (`0x101AB600`: the music off, item 2 on unless `+0xA4` plays; off, item 2's instances stopped with `SND_Stop` and the music on again).

The credits use the shipped roll and its native FIRe tweens/styles ([FIRe](../../formats/fire.md),
Native credits tweens). Menu credits retain their existing Back and completion routes;
campaign credits use the separate game-flow state ([campaign](campaign.md)).

## 8. In the engine

`rabbids/flow/main_menu/`: `main_menu.cpp` (the machine, the start screen, the top menu, the pause, the music), `main_menu_options.cpp`, `main_menu_slots.cpp`, `menu_input.cpp` (`0x10009A60`), `menu_list.cpp` (the list, the transition frame, the value strip, the popup). Remaining host/platform differences are listed in [../../deviations.md](../../deviations.md). Checks: `video_front_end_*`, `ui_cursor_*`, `ui_pause_*` and the `ui_menu_*` cases (`ZOMBI --headless --front-end-input`, [../../engine.md](../../engine.md)).

Remaining retail checks include the reported additional pre-Return music track
(no distinct PC cue has been established), native-launch fullscreen/VSync
presentation, and live pointer hit accuracy. These are separate from the traced
menu music and list/input paths above.
