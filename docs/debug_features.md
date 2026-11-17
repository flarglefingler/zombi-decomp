# The retail game's own developer features

What `ZOMBI.exe`, `Rabbids.win32.f.dll` and the data still hold of the developers' tools, where each lives, how the original reached it, whether we have it, and what could not be traced. Everything we implemented is **off by default**, switched on by environment variables read at start, and changes nothing else (normal play, the baselines). Marks: **[V]** verified in the binaries (Ghidra, 2026-11-12), **[I]** inferred and logged in [deviations.md](deviations.md) (T346, T347). It is the game's own tools; the status overlay (`ZD_OVERLAY`, [engine.md](engine.md)) is ours. The Wii U builds say the same of the developers' tools ([wiiu_debug.md](wiiu_debug.md), [wiiu_map.md](wiiu_map.md)); the Wii U **demo** (build of 2012-11-23) adds no tool but shows, in the exe, the printer's implementation, font and layout rules ([demo_debug.md](demo_debug.md) 3: **7 x 14 pixel glyphs, positions as fractions of the render size, no centring**), which sections 1 and 9 below predate. The Wii U build's developers used a pad; their tools are mostly a text overlay, and the retail PC build never wired that overlay up (section 1), so most of what follows is dormant code, brought back here.

## 0. Turning it on

One master switch, `ZD_DEBUG`, a comma list; `all` is every feature, `-name` takes one out (`ZD_DEBUG=all,-launcher`). Each feature also has its own variable. At start the window prints one stderr line, `ZD_DEBUG: ...`, saying what is on and how to use it.

**`ZD_DEBUG=all` makes the tools available and turns nothing on.** The menus, the map launcher, the Cheat page and the Display page are there; every cheat flag and every display flag starts off, as in retail, and the pages toggle them. A flag is on from the start only when asked: `ZD_CHEATS=god,buddha,...` (or `ZD_CHEATS=all`), `ZD_DEBUG_DISPLAYS=enemycount,...` (or `all`, every display flag of the DLL's), or the words `cheatson` / `displayson` in `ZD_DEBUG` (`ZD_DEBUG=all,cheatson`). The mission tree is only ever asked by its own name (`missiontree`): the DLL has no page row for it, and `all` doesn't include it.

| Variable | Feature | Use |
|---|---|---|
| `ZD_DEBUG=menu` / `ZD_DEBUG_MENU=1` | the DLL's developer menus (section 2) | in play, **F10** (or `]`) opens the pause menu: Resume / Options / Debug / Cheat / Restart. W S or Up Down move, Return or Space confirms, Backspace or Esc goes back (the Debug and Cheat pages and OPTIONS; the pause list has no back, as in the DLL), F10 again (or a pad's Start) resumes; A D and Left Right do nothing (no page of the DLL's reads left or right). A pad's D-pad, A, B and Start do the same. No key repeat: the DLL's tests are "just pressed". The retail keyboard binds only W, S, D, A and Return in the pages' action set (section 2), so the other keys are ours (T346 (2)) |
| `ZD_DEBUG=launcher` / `ZD_MAP_LAUNCHER=1` | the top menu's **MAP LAUNCHER** row (section 4) | on the title screen, past "Press to start": CAMPAIGN, OPTIONS, **MAP LAUNCHER**, QUIT; Return on it lists the 26 levels, Return loads one, Esc goes back |
| `ZD_DEBUG=cheats`, `ZD_CHEATS=<list>` | the Cheat page; the Universe's `m_CheatMode_*` flags, on from the start only when listed (section 3) | words: `god`, `buddha`, `invisible`, `switchweapon`, `fly`, `ammo`, `perk`, `adrenalin`, `speed`, `stamina`, `xp=0..4`, `drc=0..5`, or `all` / `1` (every flag); `ZD_DEBUG=...,cheatson` is the same as `ZD_CHEATS=all` |
| `ZD_DEBUG=displays`, `ZD_DEBUG_DISPLAYS=<list>` | the Display page; the `m_DebugMode_*` / `m_DebugOptions_*` flags (and the mission tree), on from the start only when listed (section 3) | words: `enemycount`, `feedback`, `hud`, `drc`, `bonus`, `lookat`, `mapping`, `padmotion`, `weaponsxp`, `drctouch`, `anim`, `score`, `spray`, `shakecam`, `jumprecord`, `speedfactor`, `missiontree` (by name only), or `all` (every flag but the tree); `displayson` in `ZD_DEBUG` is `all` |
| `ZD_REGION=EU\|US\|JP\|GER` | the exe's `/Region:` switch (section 6) | `JP` is the Japanese version (tamer gore) |
| `ZD_EXE_FLAGS="/forcedtframes:1 /maxdtframes:6 /RagdollMaxCount:2"` | the exe's command-line switches that reach this port (section 6) | space-separated, in the exe's own spelling |

`ZD_DEBUG=menu` also makes the DLL's debug text appear: the pages, and the `LOADING...` / `LOADING OUTGAME MAP...` lines of the loading states. **The text is placed in the game's own screen**: the DLL passes its printer fractions of the screen, and the host takes the game's viewport (the 16:9 rectangle the game draws everything into, letterboxed in a window of another aspect) as that screen, about 47 lines of text to its height (narrow enough that the longest value ends before the marker column), kept inside it, with a one-pixel shadow and a dim over the game while a page is up (T346 (3)).

`ZOMBI --list-switches` prints every `ZD_*` variable the engine reads, these seven among them ([debug_switches.md](debug_switches.md) is the same table, generated).

The headless mode takes the same variables; `ZOMBI --headless ... --debug-text` prints the text lines when they change (`tools/check_debug_features.py`, regress case `debug_features`, runs the checks).

## 1. What retail leaves of them

- **The text printer is never set [V].** The menus, the loading texts and a few displays draw through `DAT_10397C88`'s vtable `+0x18` (this, x, y, 0, ARGB, 0, text). Not one instruction of the DLL writes that global, and `rabbids_Library_start` (`0x1000C320`) fills only the 44 named interfaces. It is the Wii U developer overlay's printer; on PC it stays null, and every `if (DAT_10397C88)` is false. **The printer's implementation is in the exe** though (font, `tech_debug_text`, a `vsnprintf` front end `0x5B33D0` whose arguments are this call's, a per-frame flush at EndScene `0x5A9610`): only the pointer is missing ([demo_debug.md](demo_debug.md) 3). Of the 27 readers (`0x10034540` a trigger's timer, `0x10276320` a stance label, `0x1028C660` a list of timers, `0x101469B0`, `0x1019DA00` "LOADING...", `0x1019F440` "Save disabled...", `0x1019F950` "LOADING OUTGAME MAP...", `0x101AA460` "Erasing save slot", `0x101AC6E0` "Loading save slot", `0x101ADBB0` "Refreshing save slots", `0x1029F970` the AI director's four statistics, the menu pages) none ever ran in the PC release.
- **The game flow's event `0xE` is never posted [V].** State `0x16` (`0x1019D010` / `0x1019D060` / `0x1019CFE0`), the developer pause, is entered by `(0x14 or 0x15, 0xE)` and no call with a literal `0xE` reaches the game flow (322 callers of `0x100144C0` / `0x100144F0` were scanned: the one literal `0xE` is the Debug page's own, `0x10121146`; the 32 callers that take the event from a variable are the menus' delayed events and the `Exec_` methods, whose posting of `0xE` isn't excluded but isn't found either). `0x1019CFC0` (`0x17`, the in-game menu) is the Wii U home menu's, the same enter as the normal pause.
- **The exe's debug natives are stubs [V].** 204 entries of the AI function table point at `0x829D80` (a bare `ret`): every `DBG_Trace*`, `DBG_Render*`, `DBG_Assert`, `DBG_Breakpoint`, `DBG_CheckMemory`, `PHOTO_Dump`, `RDP_DisplayDebugInfo`, `EVE_Skip`, `TIME_SetForceDT`, `EDITOR_*` writers, `PPF_GraphDisplay` and the MOTION body natives. `DBG_DisplayInt` / `DBG_DisplayStr` return 1; `DBG_SelectedObjectsGet` returns 0. The DLL calls none of them (`dll_call_sites` 0) but `EVE_Skip` and `MATANIM_AddHole`, once each.
- **What does still run on PC [V]:** the Universe's cheat flags where the DLL reads them (section 3), the engine text (STR) displays, which need no printer (the mission manager's tree, section 5), the main menu's launcher row (section 4) and the exe's command-line switches (section 6).

## 2. The developer menus (`rabbids::BasicGlobal`)

`_global.obj`'s AI, class `0x86A54A12`, vtable `0x10335128`, `DAT_10379DEC`; constructor `0x1018DB00` allocates three menu objects (each a state machine: `FUN_10013460`, states by `FUN_10013E20`, events by `FUN_100144C0`): `+0x38` the Debug pages (vtable `0x1032C03C`, 0x68 bytes, `0x10120900`), `+0x3C` the pause menu (`0x1032C3EC`, 0x58, `0x10122B20`), `+0x40` the Cheat page (`0x1032C744`, 0x74, `0x10124160`). The update (`0x1018DE90`) runs the three. `+0x4C` is a flag the developer pause sets. The Universe's `+0x40` is *not* this object (`m_missionList`'s array); the weapons' `DAT_10379DEC +0x40` tests are for this one and are always true. Code: `Rabbids/UserInterface/Menus/`, `Flow/GameFlow/game_flow_debug_pause.cpp`.

**How it opens.** State `0x16`'s enter (`0x1019D010`) sets `GF+0x84 |= 0x10`, `BasicGlobal +0x4C = 1`, calls the pause menu's setup (`0x10123B10`, player 0: its context, the controller's action set saved at `+0x4C`, event 8 -> state 6) and `WOR_PauseApply(0, 0, 1, 0)` (nothing else: no pause sound, the HUD stays up, the music and the world's sounds are held by the world's pause); the pause menu's update (`0x10124030`) then puts the controller in **action set 2** every frame (`0x10196A90(2)`: only the nine actions `0x200..0x208` act; the gameplay's and the HUD's menu actions are silent) until the exit restores the saved set; a mouse that the player's controller recentres each frame (`0x10004500`) is let go, since the world's pause stops that controller; the exit (`0x1019D060`) undoes it and tells the other two menus to stop (`0x10124240`); the update (`0x1019CFE0`) posts `0x13` (back to play) on a pad's Start. **[I]** the key: F10 posts the event 0xE (`GameFlow::debugMenuOpen`), the host's keys stand for the pad buttons (T346).

**The pause menu** (`0x10123C20` labels, `0x10123DD0` actions, `0x101230A0` / `0x10123390` pages, `0x101236F0` / `0x101239A0` input; 5 items, y from 0.3, 0.08 apart, x 0.4, ARGB white, selected `0xFF00FFFF`, header "PAUSE" at (0.5, 0.15), footer "Exit (Back & B)" (0.1, 0.9), "Confirm (A)" (0.6, 0.9), "Leave (Start)" (0.8, 0.9)):

| Item | Does | Ours |
|---|---|---|
| Resume | game flow event `0x13` | yes |
| Options | the OPTIONS page (state 7, 6 rows: Inverse Aim, Pad type, Display target, Force use DRC, Use gyroscope, Language) | rows and the DRC switch's text; the pad type, display target and gyroscope are the GamePad's (`0x102D8880`, `0x102DF440`, pad `+0x33A8`) and do nothing here |
| Debug | hands the screen to the Debug pages (`0x10123070`) | yes |
| Cheat | hands it to the Cheat page (`0x10123040`) | yes |
| Restart | `GF+0xD8 = 0`, `+0xD9 = 1`, `WOR_Reinit` (`0x10123C00`) | yes |

State `0xD` (`0x10123110`, "PAUSE" with Resume / Restart / Quit, grey, drawn with the engine's text, "Debug (Back)" when the four shoulders `0x10 | 0x20 | 0x40 | 0x80` are held, then event `0xD` to the list) is reached only by the machine's event `0xC`, which no caller found posts to this machine (`0x1019D315` posts a `0xC` to a machine not identified): **not reachable** [I], not built.

**The Debug pages** (`0x10121C60` top, then `0x10120FB0`, `0x10121930`, `0x10121A40`, `0x10121B50`, `0x10121D90` for the pages; labels `0x10122500`, values `0x101221C0`, actions `0x10122740`, header "Pause" / "Pause -> Debug", rows y from 0.3, 0.06 apart, label x 0.2, value x 0.6; B goes back one page):

| Page | Rows | Notes |
|---|---|---|
| top | General, Difficulty, Display, Tracking, Ai Director | |
| General | Re-init Map (`WOR_Reinit`), Kill All Bunnies (every enemy of the enemy manager destroyed, `0x102928A0`), Allow Bonus (`+0x1084`), Activate RTS (`GF+0x84 ^= 0x40`, `WOR_Reinit`, `0x10122A90`), Unlock all (game completed) ("Unavailable", no action), Force Game Over (game flow event `0x15`, `0x1019F8B0`), Start AutoTest (unavailable), Can spray paint offline (`+0x108C`) | all but the two "unavailable" |
| Difficulty | Difficulty Min, Difficulty Max, Player Level | no value, no action in the DLL either |
| Display | Display Debug Help (`+0x1081`), HUD (`+0x1082`), DRC Viewport (`+0x1083`), 3Cs Look-at HUD (`+0x1085`), 3Cs Pad Motion info HUD (`+0x1087`), Mapping (`+0x1086`, 0 or 0xFF), Weapons XP (`+0x1088`), DRC Touch (`+0x1089`), Score updates (`+0x108B`), Enemy Count (`+0x1080`) | **bug:** Score updates falls through into Enemy Count's case and flips both (known bug #247, reproduced) |
| Tracking | Curves, Statistics (the tracking graphs, `0x1028B6B0`, `0x1028CAB0` ..: analytics, not built), Anim [X] (`+0x108A`) | only Anim is live (nothing reads `+0x108A` either) |
| Ai Director | Display notes, Force Init Level, Difficulty Max (the AI manager's `+0x60`: `+0x27C`, `+0x27D`) | labels only: the difficulty manager and the director aren't mirrored (zombies.md 7.5) |

**The Cheat page** (`0x101244A0`, labels `0x10124FE0`, values `0x10124BE0`, toggles `0x101250B0`; 13 rows from y 0.3, 0.04 apart, label x 0.2, value x 0.6, a marker column "|" and "O" at x 0.9; "Exit (Back & A)", "Confirm (A)", "Change (B)"): God Mode, Buddha Mode, Invisible, Fly Mode (with LB + RB), Speed Mode, Unlimited Ammo, Unlimited Adrenalin, Switch Weapons, Fullfill Fever meter (no action), Unlimited Stamina, Weapon XP Level (-1 "inactive", 0..4), DRC Upgrade Level (-1, 0..5 with the strings "0 : NO DRC" ... "5 : add door hacking  + high rande scanner", -1 shows "Cheat disabled (level %d)"), Force Perk Weapon. Opening it sets Switch Weapons on (`0x10125260`, [I] when that runs). What each flag does is section 3.

**Audit against the DLL (2026-11-12).** Every page was read again row by row in the decompilation (labels `0x10123C20`, `0x10122500`, `0x10124FE0`; values `0x101221C0`, `0x10124BE0`; actions `0x10123DD0`, `0x10122740`, `0x101250B0`; layout `0x10123510`, `0x10121F20`, `0x101246B0`, the three footers; input `0x101236F0`, `0x101239A0`, `0x10122110`, `0x10122490`, `0x10124950`, `0x10124E90`, `0x101244A0`, the back tests; the wrap-arounds; the entry and exit `0x10123B10`, `0x10123BA0`, `0x10124210`, `0x10124240`, `0x1019D010`..). Text, order, coordinates, colours (selected `0xFF00FFFF`: the label, and the Cheat page's value too; the Debug pages' value stays white), the values' strings, the toggles (the Mapping byte's `0` / `0xFF`, the XP level's `(v + 2) % 6 - 1`, the DRC level's wrap to -1, Score updates falling into Enemy Count), the wrap-arounds and the B (back) targets match. What differed and is fixed:

- **The controller's action set** while a page is up is 2 (`0x10124030`, every frame), not the menus' set 1 the first build used.
- **Cheat > God Mode** reads `0x101242B0` with player 0's first-person puppet (it counts as On while the puppet ignores pafs), as the toggle does.
- **Cheat > Back** printed no text for one frame (the DLL prints the page once more in the frame it leaves); fixed.
- **Ai Director**: *Display notes* and *Force Init Level* are the director's `+0x27C` / `+0x27D` (100 from the constructor, so "Hard" first; confirm steps 1 / 2 / 3: Easy, Medium, Hard, from 100 to Medium), and the page's title is "DIFFICULTY" (`0x10120FB0` prints it; the DLL's quirk). *Difficulty Max*'s value (`0x1029B3A0`, the data's tuning) is a stand-in, "Medium" [I].
- **The text's place**: the host took the whole window as the DLL's screen; it is now the game's viewport (letterboxed or pillarboxed by `k3d::displayViewport` as the game's own frame is), the font about 47 lines to its height (a character at most 1/140 of its width, so the Cheat page's longest value, 42 characters from x 0.6, ends before the marker column at 0.9), a one-pixel shadow, the dim over the game's screen only, every line kept inside it. Checked at 2000 x 1000 (bars at the sides) and 1280 x 720.
- **Unchanged and faithful, worth knowing**: the pause list's footer says "Exit (Back & B)" but only Start leaves it (the list has no back state); the Cheat page's footer reads "Change (B)" / "Exit (Back & A)" the wrong way round (A changes, B leaves); opening the Cheat page turns Switch Weapons on (`0x10125260`), the one flag a page sets by itself (nothing reads it); the pause menu's *Restart* closes the pages by the game flow's reload; the Debug pages' keys are pad masks in the DLL (a keyboard has no way into them without our keys).

Not testable here (no window): the live window's mouse release and capture on opening and closing (read, not run: the world's pause stops the controller that recentres the cursor, `wantsMouseCapture` follows `cursorCentredTake`), F10 on a Mac keyboard (a media key without fn: `]` does the same), the overlay at Retina scale (its sizes are fractions of the drawable's own pixels), and the real pad's buttons (the headless `pad:` states stand for them).

## 3. The Universe's developer flags

`rabbids::Universe` (`DAT_10379E8C`, registration `0x1018F890`, constructor `0x1018F370`): `m_DebugOptions_*`, `m_CheatMode_*` and `m_DebugMode_*` at `+0x1068..+0x108C`; the class defaults (`rabbids_Universe.rflxi`) are all off (`m_CheatMode_WeaponXPLevel` / `_DRCUpgradeLevel` -1), and the instance only sets `m_DebugMode_DisplayedMapping` to `0xFF`. A scan of every DLL function that reads `DAT_10379E8C` for these offsets [V] gives the readers below. Everything else is read by the menu that shows it and nothing more.

| Flag | Offset | Read outside the menu | Effect | Ours |
|---|---|---|---|---|
| `m_CheatMode_God` | `+0x106B` | `0x101242B0` (with player 0's puppet ignoring pafs `0x10273FC0`): `0x10255280`, `0x100A1BD0`, `0x100A20A0` (the grabs' bites aren't lethal), `0x100A3C50`, `0x100A4800`, `0x100A4D90` (ladder / environment grabs), `0x100E77D0` (fall damage 0), `0x101A03E0` (no death bookkeeping) | health never goes below its value, grabs don't kill, no fall damage, no death | yes (`ZD_CHEATS=god`) |
| `m_CheatMode_Buddha` | `+0x106C` | the same functions, plus `0x10243BC0` (`MapOverwriter.m_Cheat_Buddha +0x161` sets it; no shipped overwriter does) | health at least 1; falls leave 1 hp; grabs and death as God | yes (`buddha`) |
| `m_CheatMode_Invisible` | `+0x106D` | none | nothing (a `notarget` has no DLL counterpart) | flag only |
| `m_CheatMode_SwitchWeapon` | `+0x106E` | none (the Cheat page sets it on opening) | nothing | flag only |
| `m_CheatMode_Fly` | `+0x106F` | `0x101242A0` <- `0x100DD180` (action 1: the pad's LB + RB held, the Xbox table's group 19; no keyboard slot binds it) <- `0x100EC380` (the move input `0x100EEBC0` calls it every frame), and `0x100E2350` (the scanner's key, read by `0x100F1A90` and `0x10102830`) | with the flag on and LB + RB held: **the player's steering is unbound** (`0x100EC380` ends in the first-person puppet's vt+`0xDC`, `0x10072530`, which sets the steering's `+0x22C`, `+0x1A9` `m_bSteering_ForceNoDYN` and `+0x14C` `STEERING_ON_Z`): the object is moved by the steering's velocity itself, in 3D, with no DYN (no collision, no gravity, no ground snap); the run and the U-turn are blocked; the scanner's key reads "not held". Released, vt+`0xDC(0)` binds it again (gravity comes back wherever it is). A selector over the Cheat menu's list (`+0x64`, three lines of STR text and a teleport to the chosen object) has no list: nothing fills it. See *Fly* below | **yes** (`ZD_CHEATS=fly`, the Cheat page's row; LB + RB on a pad, or `[` / F9 held on a keyboard, [I]) |
| `m_CheatMode_AmmoUnlimited` | `+0x1070` | 28 weapon functions (`0x100533B0`, `0x100533F0`, `0x10053A70`, `0x100541A0`, `0x10054210`, `0x100542C0`, `0x100550F0`, `0x10055FB0`, `0x100560E0`, `0x10056400`, `0x10056E20`, `0x10058F90`, `0x100DD410`, `0x1020CA20` ...) | the clip reads capacity - 1 (at least 1), the reserve -1, nothing writes the clip | yes (`ammo`) |
| `m_CheatMode_ForcePerk` | `+0x1071` | none | nothing | flag only |
| `m_CheatMode_AdrenalinUnlimited` | `+0x1072` | none | nothing | flag only |
| `m_CheatMode_DoubleSpeed` | `+0x1073` | none | nothing | flag only |
| `m_CheatMode_StaminaUnlimited` | `+0x1074` | `0x100E09F0` | stamina kept at 1 | yes (`stamina`) |
| `m_CheatMode_WeaponXPLevel` | `+0x1078` | none | nothing | flag only |
| `m_CheatMode_DRCUpgradeLevel` | `+0x107C` | none (the setter `0x10124250` stores it and re-tells the GamePad applications, which read the player's own level) | nothing | flag only |
| `m_DebugMode_EnemyCount` | `+0x1080` | `0x10292D70` (the enemy manager's update) | "Enemies alive=%d dead=%d cadaver=%d//%d (non-cheap=%d//%d)" and "Ragdolls=%d//%d" through the game's text displayer (`0x1014F8E0`) | yes (`enemycount`; our printer, [I]) |
| `m_DebugMode_FeedbackDisplay` | `+0x1081` | `0x10292D70` (a red line from `0x10292430(5, 20, -1)`), `0x10285A00` (a circle HUD), `0x1029FF80` ("%f s before next spawn") | the AI director's / detection feedback, engine text | flag only, **not built** (the director isn't mirrored) |
| `m_DebugMode_AllowBonus`, `_HudDisplay`, `_DrcDisplay`, `_3Cs_*`, `_DisplayedMapping`, `_DisplayWeaponsXP`, `_DisplayDRC_Touch`, `_AnimTracker`, `_DisplayScoreUpdates`, `_SprayPaintOffline` | `+0x1082..+0x108C` | none (`+0x1083` is set to 1 by the DRC manager's init `0x102AB360`) | nothing | flags only |
| `m_DebugOptions_*` (shake channels, jump record, speed-factor requests, JetPack, `m_DEBUG_Splash_Engine`, `m_DEBUG_CrossHair_Display`) | `+0x1068..+0x106A`, `+0x1094..+0x10A8` | none | nothing | no |

### Fly (`m_CheatMode_Fly`, "Fly Mode (with LB + RB)")

What the DLL does, traced (2026-11-12, `0x100EC380`, `0x100DD180`, `0x10072530`, `0x100EEBC0`, `0x100E2350`):

1. **The combination.** `0x100DD180` is true when the controller's action 1 is held (its pad binding is the Xbox table's group 19, LB and RB together; the keyboard table binds nothing to action 1) and `0x101242A0` (the flag) is set. Fly is a pad cheat: without a pad, nothing holds action 1. Our host key `[` or F9 held stands for the pair (T346 (10)).
2. **The move input** (`0x100EEBC0`, every frame) calls `0x100EC380` first. While the combination is held it zeroes the run input, refuses the U-turn request, and `0x100E2350` (the scanner's key, so the scanner and the weapon controller too) answers "not held". Every frame, held or not, `0x100EC380` ends with the first-person puppet's **vt+`0xDC`** (`0x10072530`) with the combination's state: when the steering's `+0x22C` differs from it, `+0x22C`, `+0x1A9` (`m_bSteering_ForceNoDYN`) and `+0x14C` (`STEERING_ON_Z`) all become it (the puppet's DYN apply is switched off and then put back as it was: no net change). With the three set the steering moves the object by its own velocity over the frame (`Steering::update`'s unbound branch: no DYN, so **no collision, no gravity, no ground snap**), in 3D. With the flag off the call finds `+0x22C` clear and changes nothing, which is why retail never shows it.
3. **The selector.** `0x100EC380`'s middle is a list UI over `BasicGlobal`'s Cheat menu object (`+0x64`, 8-byte entries of a reference-counted object): three lines of STR text (`/jxc/v`, `/jxr/`, `/jxl/>`: the chosen entry and its neighbours, the colours cycling) and, on actions `0x203` / `0x207` / `0x204`, the selection moved; the confirm teleports the actor (`0x1025C8C0`) beside the chosen object. **Nothing fills the list** (a scan of every DLL function that reads `DAT_10379DEC +0x40`, and of the 60 functions of `BasicGlobal`'s own range, finds no writer; `DBG_SelectedObjectsGet`, the natural source, returns 0 in the exe), so the list is empty and the selector does nothing, in retail and here.

So in the game as shipped, **Fly with LB + RB is a horizontal noclip at the player's own height** that the pad's move stick drives (the walk's speed; no run). What it can't do is climb or sink: `0x100EEBC0` builds its move vector from the object's right and sight axes and the stick's x and y (z is 0 from the stick's binding), so the player's z never changes while it is held; on release the DYN takes the player again and gravity drops it wherever it ended up. Checked in `tools/check_debug_features.py` (`check_fly`: a 300-frame walk into the Safe House room's wall stops at y 2.2 without the cheat or the combination, reaches y 9.6 with them).

**A faithful free fly (up and down, through the level) would need** what the original had and the shipped data lacks: (a) a source for the Cheat menu's list, which would give the selector its teleports (the Wii U editor's selection, or an authoring list; the Wii U cross-reference may find it); (b) a vertical input: nothing the DLL reads gives the move vector a z, so a free fly would add an axis of ours (the view's pitch, or two keys) to the steering's velocity, which a noclip would be in the game's mechanism; (c) for a keyboard, a key bound to action 1 (the shipped table binds none) in place of our `[` / F9.

## 4. The main menu

- **MAP LAUNCHER** (`rabbids::mapLauncherParams`): the top list (`0x101ADC40`) adds the row `L"MAP LAUNCHER"` (action 4) when the Universe's `+0x113A` is set; the update (`0x101ADD70`, case 4) posts event `0xD` after 0.7 s; the menu machine's state `0xA` (`0x101ACAA0` enter, `0x101ACC20` exit, `0x101AC930` update, `0x101AC7D0` list -> `0x10008490`, footer "Previous" / "Load") lists the Universe's **`m_missionList`** (`+0x3C` array, 26 `{m_wogKey, m_wogName}` in `rabbids_Universe.reflx`: M00 Nightmare, M01 Get prepared - Safehouse ... M17 Evacuate - TOWER; `m_missionListKey` is `Missions.txt` `0x0C000725`, the same names as text). Confirm: the name containing "M0" or "M1" (all do) means single player: `0x101AFEE0(&{wogKey}, 0, versus, !versus)` sets the state to load (`+0xA8`), no map, `GF+0x84` bit 6 and the menu's `+0xB4` (the developers' list: no loading cinematic, `GF+0xD8`), then event 6 -> state `0x1D`. `+0x113A` is cleared by the constructor and **never set** in retail. Ours: `ZD_MAP_LAUNCHER=1` ([I], T346); `UserInterface/Menus/MainMenu/main_menu_launcher.cpp`.
- **States 7, 8, 9** (`0x101AB7B0`, `0x101ABFF0`..), entered by the top list's action 1 (`event 0xB`): the **online lobby** (UbiServices sign-in, the multiplayer pages), not a debug tool; the PC list has no action-1 row. Dead, left as the game has it.
- The start screen's other state (`0x1019F440`) prints "Ver. %s" and, with the printer, "Save disabled..."; the PC boot skips it (known-bugs #130).

## 5. Data-driven developer switches (live on PC when the data sets them)

| Where | Switch | In the shipped data | Ours |
|---|---|---|---|
| `rabbids::MissionManager` `+0x64` `m_displayTree` | the **mission manager debug display** (`0x102E61F0`, engine text "MISSION MANAGER DEBUG DISPLAY" and each mission and objective, green validated / white active / grey): needs no printer | 0 in the data and the defaults | yes (`ZD_DEBUG_DISPLAYS=missiontree`) |
| `rabbids::MapOverwriter` `m_Cheat_Buddha` | Buddha cheat for the level | 0 everywhere | yes (the field is read) |
| `MapOverwriter.m_DbgGmat_Sound` | the sound system's ground-material debug (`slib::ai` vt `+0x12C`) | **2 in 9 shipped overwriters**, default 0 | read by nothing here (the sound-side effect untraced) |
| `MapOverwriter.m_HasFakeSave` / `m_FakeSave` | a developer start with a fake profile (John Doe's) | 24 overwriters set `m_HasFakeSave` 1 | see [firearms.md](gameplay/firearms.md), saves.md |
| `rabbids::CAM_DebugEntityCamera` (`m_DebugBind_Entity`, `m_DebugBind_Index`, ctor `0x101910B0`, 0xB4 bytes) | a free camera bound to an entity | one applied instance in the kits; nothing selects it as the view | not built |
| `rabbids::TextDisplayer` (`_textDisplayer.obj`, `BasicGlobal.m_TextDisplayer`, update `0x1014FF10`) | the game's screen / 3D text object that `0x1014F8E0(1)` duplicates (the enemy-count text, the Fly selector) | 10 objects: 8 cinematic labels ("11 - presentation de Sondra", "33 - envolee de corbeaux", ...), the template, M03's `LD_TextDisplayer` | not built (our printer stands in) |
| `AutoTestPathNode` (21) | the Nightmare's automatic-test nodes | inert | no |
| reflection fields named `m_debug*`, `m_DEBUG_*`, `m_Show*Debug*`, `m_displayDebugAttack`, `m_DebugPrepareGrab`, `m_DisplayRoamingRadius`, `m_DisplayGuardZone`, `m_DisplayProximity`, `m_Debug_MovementsHistory_Display`, `m_SphereCast_Debug`, `m_CapsuleCast_Debug`, `m_Camera_DisplayDebug`, `m_DEBUG_TraceLog`, `m_DEBUG_DisplaySpawnPoint`, `m_Ref_DEBUG_TraceLog`, `m_debug_mode` (RessourcesManager), `m_DEBUG_DisplayInformation_Sound`, `m_DEBUG_DiplayRay` (Tesla) | per-class drawing / tracing flags that draw through the DBG natives (no-ops) or the printer (null) | every one is 0 in the data and the defaults [V scan of every `.reflx` / `.rflxi`] | no: they draw nothing even if set |

## 6. The exe

**Command line** (`0x5FEA10`, called with the process's argument string; options start with `/`, the rest is the first non-option word; the retail launcher passes `/linfsz Data /nocpp`). [V] each switch with what reads it:

| Switch | Sets | Read by | Ours |
|---|---|---|---|
| `/linfsz` | (the linearized file system: `Data`) | the boot | the engine's own data folder |
| `/nocpp` | `DAT_00D9D3E4 = 0` | `0x45B830`: no "SCR2CPP" library (the SCR scripts run interpreted) | always (docs/gameplay/flow/scripts.md) |
| `/nouniverse` | `DAT_00D326DD = 0` | `0x45B830`: the Universe not applied | no |
| `/wog<hex>` / `/wol<hex>` | `DAT_00D9D408` | `0x45B830`: "Loading wog/wol %#x..." (`0x610FA0`), a level state by key | `--wog` |
| `/Region:EU\|US\|JP\|GER` | `DAT_00D326E4 = 0x70 / 1 / 2 / 0x40` | `0x607F40`: `bootEnvironment` vt+0x14; `2` is the Japanese version (Universe `+0x1139`, `_JAPAN` gore templates) | `ZD_REGION` |
| `/forcedtframes:n` | `DAT_00D93A68 = n/60` | `0x469930` TIME (every frame is that long), `0x770B90`, `0x791060` | `ZD_EXE_FLAGS` |
| `/maxdtframes:n` | `DAT_00D30204 = n/60` | `0x469930` (the frame's cap, 1/6 s otherwise) | `ZD_EXE_FLAGS` |
| `/RagdollMaxCount:n` | `DAT_00D32700` (5 by default; 0 without a number) | `0x645530` physics vt+0x10C -> the enemy manager's ragdoll cap | `ZD_EXE_FLAGS` |
| `/nosectorender`, `/nosectoapply` | `DAT_00D9D2B8` / `BC` | `0x607920`: world config `+0x22D5` / `+0x22D6` | no |
| `/skipmips[:n]` | `DAT_00D93DB0` (2, or n) | `0x479A60`: textures keep `min(mips - 1, n)` less | no |
| `/render:forward\|deferred\|lightprepass` | `DAT_00D326F8` | `0x6067E0` -> `0x41EB70` | the renderer's own path |
| `/res<w>x<h>`, `/fullscreen`, `/vsync[h][:n]`, `/msaa[:n]`, `/nodirectXhardware`, `/TextureCapture` | `DAT_00D326F0/F4`, `D9D3DC`, `D9D3EC`, `D9D3F8`, `D9D3E0`, `D9D3FC` | `0x45B590`, `0x45B710`, `0x45EE70`, `0x6D81B0` | the window's own options |
| `/LimitFrame:n` | `DAT_00D326FC` | `0x45BCD0`: the frame limiter | no (vsync) |
| `/shareableSaveGame` | `DAT_00D9D2D0` | `0xB98120`: the save is shareable (written to a shared folder) | no |
| `/forceaitarget:debug\|release\|optimized\|final` | `DAT_00DA7548`, `DAT_00D3276C` 0..3 | `0x61F240`: which gamecode DLL build is loaded (`Rabbids.win32.d/r/o/f.dll`): only the final build ships | no |
| `/cfg-define:X`, `/cfg-undef:X`, `/cfg-target:X` | the config preprocessor's define, undefine and target lists | the config processing | no (see below) |
| `/shaderlog[:n]` | `DAT_00D310F8` | `0x5B44D0`: the shader compiler's log | no |
| `/showTPInputs` | `DAT_00D9D404` | `0x625350`, `0x625670`: white squares at the touch-panel points | no (no touch list on PC) |
| `/nocrashreporter`, `/nopopup`, `/CPUProfiler`, `/GPUProfiler`, `/fpsmem`, `/checkfpsmem`, `/mempools`, `/fullversion`, `/CheckMemory`, `/gobs`, `/hiresshadowbuffer`, `/jobthd:n`, `/socketSendBufferSize`, `/socketRecvBufferSize`, `/uplaydummy`, `/nouplaydummy`, `/soundnoengine`, `/soundstub`, `/soundnodata`, `/nosound`, `/soundxaudio2dbglog`, `/soundxaudio2dbgbreak`, `/soundcafedsp`, `/whiteambiant`, `/projectid` | their own globals or `0x5C1C50` / `0x480D20` | **no reader found** for the profiler, memory, `/gobs`, crash-reporter, popup, shadow-buffer, job-thread and socket flags (the data xrefs of their globals are only the parser's writes), so they do nothing in retail; the sound flags set bits in `0x5C1C50` (sound engine off / stub / no data / no sound / XAudio2 debug log / break / CAFE DSP) and `/whiteambiant` calls `0x480D20(1)` | `--no-sound` stands for `/nosound` |

**Config** (`default.cfg`, `E11B27E3`): `SCR_Define = _DEBUGINFO_;_CHEATCODE_;_EDITOR_` are the scripts' compile-time defines (the shipped `.eru` are compiled: the conditional blocks are baked in); `/cfg-define` / `/cfg-undef` edit that list for the config pass. `AI_DLLPaths` lists `O:\DATAMANAGEMENT\Versions\AInative` first (the developers' network share, `"WiiU"`, `"."`): the retail exe finds the DLL in `.`. `BIG_DefaultRawDataDir = D:/P4_RABBIDS`, `BIG_DefaultRawDataPort = 10.0.0.20:1796` (the Perforce raw-data server). `FIR_LogVerbosityLevel=1`. There is no `.ini` the exe reads. **Registry:** `HKLM\SOFTWARE\Ubisoft\ZOMBI` `Language` (nine names) at `0x6275E0` -- a setting, not a debug flag.

**Natives that work:** `STR_GroupDebugOnOff` (`0x675A80` -> `0x517D60`) sets and clears bits of the STR system's debug-group mask (`+0x44`); `STR_GroupOnOff` the normal one; no shipped script calls them [V `tools/scr_registry.py`]. `DBG_CamViewFlagsGet` returns a view's flags. Shader names `tech_debug_text` (`0x5B2FC0`) and the `SMOG_DEBUG` define (`0x4BE810`, `0x4FCBD0`) are shader-compile switches, off.

## 7. The data

- **Levels:** `09_Test_Menu_CINE.wog` (a menu cinematic test), twelve `WOG_To_Bin_*.wog` (the level binarizer's lists), `MAP_kit.wog`, `ELLIPSE_RTC_CINE.wog`, `_kit_RTS_Objects.wog` (the real-time-strategy mode), `_kit_RDP.wog`; all 669 states load with `--wog` (`--wog`). The launcher's 26 are the campaign's.
- **Assets named Test / TEST** (435 entries by name): the zombie and survivor test families (`Casual_Third_Z_M_Reg_TEST`, `COP_*_Reg_Test`, ... : the first zombie spawned in the Safe House is `Casual_Third_Z_M_Reg_TEST.obj`), `Building_Test_*.tex`, `ChCom_*_TEST.mta`, `09_Test_Menu`. They are shipped content, in use.
- **FIRe movies:** `HUD.feu`, `HUD_MENU.feu`, `HUD_COMMANDER.feu`, `HUD_DRC_APPLICATION.feu`, `HUD_VIDEO.feu` each hold a `mc_debug` text field and a `displayDebug` handler (">>>>>> DEBUG TEXT") plus `MC_DEBUG_TEXTURE_0/1` and `TXT_DEBUG` clips; no DLL string sends a `displayDebug` event [V], so they stay hidden. `LD_Trigger_LIB.efg` has a `ti_debug` variable, `SCR_BrkLnNur_A_Mission01.mdl` a `debug_mode` one.
- **Text:** `AI_TUTO_TUTODEBUG_NEW_01_01_TX_0015034.oli`; no "cheat" string in any text file; the cheat pages' words are in the DLL.

## 8. What is implemented, by variable

| Variable | Where |
|---|---|
| `core/debug_switches.{h,cpp}` | the switches (both binaries) |
| `ZD_DEBUG`, `ZD_DEBUG_MENU` | `Rabbids/UserInterface/Menus/`, `game_flow_debug_pause.cpp`, `Host/Tools/Play/PlayerSession.cpp` (`debugKeysFrame`), `Host/DebugFeatures/` (the text over the frame), the renderer's `setDebugOverlay` |
| `ZD_MAP_LAUNCHER` | `UserInterface/Menus/MainMenu/main_menu_launcher.cpp`, `main_menu.cpp` (the row, the state), `Flow/Universe.cpp` |
| `ZD_CHEATS` | `Flow/cheat_modes.cpp`, `Flow/cheat_gate.cpp` (Fly: `cheatFlyHeld`, with `Player/PlayableActor/PlayableActorSenses.cpp`'s move input, `Puppet/Steering.h`'s `unboundSet`, `Behaviours/Player/PlayerInteraction.cpp`'s key) and the readers in `Entity/Actor.cpp`, `Behaviours/Zombies/ZombieGrabs.cpp`, `ZombieGrabs.cpp`, `Player/PlayableActor/PlayableActorHealth.cpp`, `PlayableActor.cpp`, `Flow/GameFlow/game_flow_death.cpp`, `weapons/weapon_entity*.cpp` |
| `ZD_DEBUG_DISPLAYS` | `Bunnies/EnemyManager.cpp` (counts), `Flow/Missions/mission_display.cpp` (the tree) |
| `ZD_REGION` | `Flow/Universe.cpp` |
| `ZD_EXE_FLAGS` | `Host/App/viewer.cpp` (`gameDt`), `LyN/Physics/Queries.cpp` |

## 9. Not traced, not reachable, not built

1. **Who posts the game flow's event `0xE`** (state `0x16`) on a retail Wii U or the developers' PC build: nothing in the DLL. Perhaps a script (`SCR_*`) or the exe's console of the time; none of the shipped scripts' rules do. F10 stands in.
2. **The text printer's provider** (`DAT_10397C88`): the Wii U's `trace`/debug overlay; its vtable `+0x18` signature is read from 27 call sites; its other slots are unknown. The exe holds everything behind it: its font, glyph size (7 x 14), layout (x, y fractions of the render size; y + 0.025; `\n` 14 px; `\t` 56 px) and shader are recovered in [demo_debug.md](demo_debug.md) 3 (from the PC exe, with the Wii U exes carrying the same font); what stays unknown is the exe class the DLL's pointer was meant to be.
3. **The pause menu's state `0xD`** and the Debug pages' *Curves* / *Statistics* graphs (`0x1028B6B0`..`0x1028CCC0`, a play-test analytics tracker), the *Ai Director* page's values (the AI manager's `+0x60`), the OPTIONS page's pad/DRC rows: not built.
4. **`m_CheatMode_Fly`**'s selector (`BasicGlobal`'s cheat menu `+0x64`): nothing fills the list; the selector UI (`0x100EC380`, `0x100EC5C0`: three lines of text and a teleport to a listed object) can't be used, and isn't built. The unbound steering, the part of Fly that does run, is (*Fly*, section 3). **`Invisible`, `SwitchWeapon`, `ForcePerk`, `AdrenalinUnlimited`, `DoubleSpeed`, `WeaponXPLevel`, `DRCUpgradeLevel`** have no reader.
5. **`m_DebugMode_FeedbackDisplay`**: the three displays need the AI director and the detection HUD (`0x10285A00`'s circle, `0x10292430`): not built.
6. **Fall damage under `0x101242B0`:** the unmirrored rest of `0x100E77D0` (the puppet-immune case) is now mirrored for the fall (T347).
7. **Exe:** `/nouniverse`, `/skipmips`, `/LimitFrame`, `/shareableSaveGame`, `/forceaitarget`, `/cfg-*`, `/shaderlog`, `/showTPInputs` and the sound-engine bits are traced but not built; the flags with no reader are listed as such.
8. **`MapOverwriter.m_DbgGmat_Sound = 2`** (9 worlds): the sound-side consumer (`slib::ai` vt `+0x12C`) not read.
9. **`CAM_DebugEntityCamera`**: its update is mirrored nowhere; no switch selects it.
10. **The Wii U GamePad's own debug draws** (`m_DEBUG_*` fields in 40-odd DRC classes) all go through the printer or the DBG natives, so they draw nothing on PC either.
