# FIRe: the HUD and menus (`.feu`, `.ffd`, `.fir`)

ZOMBI's HUD, menus and GamePad screens are Flash movies played by **FIRe**, a Flash player Ubisoft built into `ZOMBI.exe`. The gamecode never draws HUD elements: it sends the movies named events with string arguments through `FIRe::FIRe_Interface`, and the movies' ActionScript does the rest. Research of 2026-09-30; nothing of it is implemented yet. The interaction prompts are shown by a stand-in ([../deviations.md](../deviations.md) T23), and section 8 is the plan.

Readers: `python -m zombi.feu` (movies, with an ActionScript disassembler), `python -m zombi.ffd` (fonts), `python -m zombi.fir` (the manager), in `tools/zombi/`.

## 1. What FIRe is

- **A Flash 8 player** [V]. The exe carries the ActionScript 2 runtime (AVM1) with the Flash 8 class set: the built-ins' method lists with their Flash-version prefixes (`0xCFE3B5`…: `ASSetPropFlags`, `ASnative`, `MovieClip` with `attachMovie,swapDepths,…,8attachBitmap`, `TextField`, `TextFormat`, `Stage`, `Selection`, `Sound`, `XML`, `LoadVars`, `SharedObject`, `LocalConnection`, `flash.display.BitmapData`, `flash.geom.*`; no `flash.filters` classes), the blend mode names (`0xCFC468`), HTML text (`<FONT`, `<TEXTFORMAT`, `<IMG SRC=`…, `0xD05694`…). Its `$version` is `"FIRE 9,1,116,0"` (`0xD04658`). It has Flash Lite's extras: `fscommand2` (action `0x2D`), `ExtendedKey`, `ExtendedEvents`, the phone keys (`ENDCALL`, `CAMERA`…). And its own: `FireTween`, `TweenEx`, `DataProvider`, `TextFieldManagerPrivate`, `Localizer.getText`, `Timer.getMicroSec`, `fireRenderOptions` / `_fireRenderOptions`, `fireDPSId` (`0xCFD4A8`–`0xD050FB`). No ActionScript 3.
- **Where in the exe** [V]: the player is roughly `0xAB0000`–`0xB10000` (the tag reader `0xAE5710`, an event call `0xAB2A80`); its K3D integration, the render device, is `0x4BF600`–`0x4C3300`; the resource provider (textures, fonts and atlases by key) `0xC37000`–`0xC3D000`; the manager of movies and players `0x628000`–`0x62C000` (`0x62A360` returns it); the interface the DLL gets `0x6E4340`–`0x6E5900`. RTTI names only the interface and `FIRe::FIRe_Implementation`; the rest is unnamed.
- **The movies' code** is plain ActionScript 2, compiled by the Flash IDE into `DoAction` / `DoInitAction` bytecode, classes under `__Packages.hud.*`, and GreenSock's **TweenLite / TweenMax** (AS2, v12) for every animation. Across the nine movies: 710 KB of bytecode, 133,710 instructions, only 54 distinct opcodes (Push, GetMember, CallMethod, SetMember… DefineFunction2, Extends, InitObject, NewMethod, InstanceOf, Enumerate2, FSCommand2), `htmlText` 407 times, `gotoAndStop` 348, `TweenLite` 272, `attachMovie` 36, `onEnterFrame` 46, `filters` 36, `ExtendedEvents` 48, `Localizer` 70 [V, `tools/zombi/feu.py` over all nine].

## 2. Files

All in the kit world `_kit_fixe` (`44D02A7A`), loaded with every level, except the textures' descriptions and the fonts, which are in `Gen_Common_0`:

| Files | Count | What |
|---|---|---|
| `.feu` (`FEU_`, version 0) | 9 | the movies (2.1) |
| `.ffd` (`FFD_`, version 0) | 5 | the fonts (2.2) |
| `.fir` (`FIR`, version 8) | 1 | the manager: the movies and the players (2.3) |
| `.tex` / `.tdt` | ~700 (`HUD_*`, `PCHELP_*`, `XB1_BTN_*`, `PS4_BTN_*`, `ICN_*`, the fonts' pages) | the movies' bitmaps and the fonts' atlases, ordinary textures (`tools/zombi/texture.py`) |
| `FireGlobalMng.obj` (`44D02AB7`) | 1 | the object holding the `.fir` (class `0x38`, `ViD_ENGTYPE_FIRe`), a text list `FireGlobalTextList.txi` and the AI `rabbids::FireManager` (`FireGlobalMng.ai`) |

### 2.1 Movies (`.feu`)

The resource's data section is an uncompressed SWF file whose signature is `UEF` instead of `FWS` [V, all nine]: u8 version 8, u32 length (= the data section), the stage RECT in twips, u16 frame rate (8.8), u16 frame count, then the tags. Standard tags keep their SWF layouts; FIRe adds four, dispatched by the tag reader `0xAE5710` [V]:

| Tag | Loader | Payload |
|---|---|---|
| 246 (`0xF6`), a bitmap | `0xAE4250` (also 243, 245, 254) | u16 character id, u16 width, u16 height, the `.tex` key as a hex string (`"44D3"` is `000044D3`), u16 0. With a list of atlases the loader asks them first (`0xB07510` → `0xC38D10`: a rectangle and texture by the key string), otherwise it loads the texture by key (`0xB07540` → `0xC38EA0`) [V]; the shipped movies have none [I: the tags that would fill it, 244 / 247 / 248 / 252 / 253, don't occur]. The texture's size can differ from the tag's (PCHELP_Standard is 32×32, its tag 33×33). |
| 249 (`0xF9`) | `0xAE71B0` | u32, kept at the root's `+0x404` and tested by tags 57 / 71 (`< 2`) [V]; 2 in every movie [I: an exporter version] |
| 250 (`0xFA`) | `0xAE3FD0` | a gradient character (type `0xD`): u16 id, a flags byte (bit 4: the stops have alpha, low nibble [I]), the stop count, the stops (ratio, RGB[A]) [V reader, I use]; only in HUD_DRC_APPLICATION |
| 251 (`0xFB`), a font | `0xAE3D30` (also 252) | u16 font id, the default `.ffd` key (hex), the font's name, 2 bits (bold, italic) [V], u16 count, then per language its name and `.ffd` key; the loader takes the key of the language the system names (`+0xC3C`), or the default without one, and loads the `.ffd` (`0xAE1810`) [V] |

HUD.feu (`44D01C30`, 333 KB): stage 1280×720, 30 fps, one root frame; 357 sprites, 263 + 11 + 1 shapes (DefineShape, 2, 4) and one morph shape, 272 bitmaps, 53 edit texts, one font (`FetteMitD`: English and the default `44D05544`, Japanese `6E002E2D`, Russian `F60045A9`), 114 exports, 111 init actions (the classes), 3,057 frame actions, 8,689 PlaceObject2 and 50 PlaceObject3 (with filters). Most bitmaps are a texture each; 90 of HUD.feu's share `HUD_0_DA` (`6E00263D`, 1024×1024; every movie has its `<movie>_0_DA`), and the exporter baked their places into the shapes: a bitmap fill on such a bitmap has the scale 1024 × 20 / the tag's width (and height), so the whole page spans 1024 stage pixels at one texel each, and its translation puts the bitmap's rectangle of the page under the shape (shape 358: bitmap 8, 37×37, scale 553.514 = 20480 / 37, translation (−284.8, −848.15) px) [V: every one of the 90].

**Textures are stored bottom-up** [V]: FIRe's vertex shader samples at `1 − v` (2.4), and decoded as stored the mouse glyphs have their buttons at the bottom and the font pages are upside down; flipped, both are right.

### 2.2 Fonts (`.ffd`)

```
u8 9, u8 0xC0, u8 3                     [I] the same in all five
u8 page count                           the atlas textures: 1 (Latin) or 3-4 (Japanese)
u16 glyph count
u16 32, 32 bytes                        [I] a hash
u32 size, a DefineFont3 tag's payload   font id, flags, name, the glyphs' shapes (empty), the code
                                        table, the layout: ascent, descent, leading, advances (in
                                        the 1024 em × 20 units), bounds, kerning
page count × hex string                 each page's .tex key, null-terminated
glyph count × 27 bytes                  u16 code, u8 page, f32 u0, v0, u1, v1, s16 x, y, w, h
u16 0
```

The exe hands the DefineFont3 part to its SWF font parser: `0xAE1940` points the tag reader at it (`0xB07530` → `0xC38E80`: the font resource's `+0x3C` / `+0x40`) and calls `0xAE4580` with tag code `0x4B` [V]. The atlas part is read off the data [I: the loader isn't traced]: all five fonts parse to their last byte, the codes are sorted, the pages are BC4 textures (coverage in red, the shader's `TEX_IN_BC4`), and the rectangles land on the glyphs once the page is flipped (`python -m zombi.ffd … --atlas`). (u0, v0) is the glyph's top-left in the page and (u1, v1) its opposite corner; a glyph the packer turned 90° has u1 < u0 (48 of FetteMitD's 251). (x, y, w, h) place the glyph's pixels from the pen at the line's top, at the size the pages were drawn at: FetteMitD's caps start at y = 13 and are 33 tall, so the baseline is at ~46, its ascent (934 of 1024) at an em of about 50–51 px [I].

| Font | Key | Glyphs | Pages | Used by |
|---|---|---|---|---|
| FetteMitD_Default | `44D05544` | 251 | `44D05540` (512×512) | every movie, the default and English |
| ZU_SURVIVOR_Default | `6E000C67` | 251 | `6E000C63` | HUD_COMMANDER, HUD_DRC_APPLICATION |
| UbiGame_Text_TMP3_Default | `F60045A9` | 251 | `F60045A5` | Russian |
| DFHSGothic-W5_JapaneseOnly | `6E002E2D` | 1,801 | 4 | Japanese (for FetteMitD) |
| DFRuLei-W5_JapaneseOnly | `6E002E3D` | 1,801 | 3 | Japanese (for ZU_SURVIVOR) |

### 2.3 The manager (`.fir`)

`FireGlobalMng.fir` (`44D02AB8`) lists the movies and the **players**, the running instances [I layout, read off the data; every byte accounted for, and the reference table's 19 entries are the keys at the offsets read]:

```
modifier header (C0DEC0DE, u16 4, u16 flags, u16 0, u32 class 0x38, u32 0)
u8 1, u32 movie count, u32 0, u32 player count
movies:  u32 .feu key, u32 flags, + u32 when flags & 0x20
players: u32 name size, name, u32 0x137, u32 1, u32 .feu key, u16 screen
u32 0
```

| Player | Movie | Stage | Screen | What it receives (the DLL's events) |
|---|---|---|---|---|
| 0 | HUD_ASYMETRIC | 854×480 | 0 | the asymmetric multiplayer's HUD |
| 1 | HUD_DRC_APPLICATION | 854×480 | 2 | the GamePad's applications (`setGuideKeyMappingEvent`) |
| 2 | HUD_COMMANDER | 854×480 | 2 | the multiplayer commander's GamePad |
| 3 | HUD | 1280×720 | 0 | the second player's HUD (`0x1012E530`'s `+4 ≠ 4`) |
| **4** | **HUD** | 1280×720 | 0 | **the TV HUD**: health, battery, ammo, prompts, scanner, messages |
| 5 | HUD_ONLINE_DRC | 854×480 | 2 | |
| 6 | HUD_ONLINE_TV | 1280×720 | 0 | |
| 7 | HUD_MENU_COMMANDER | 854×480 | 1 | |
| 8 | HUD_MENU | 1280×720 | 0 | the menus, loading and saving screens (`SetMainMenuPopupEvent`, `displayLoadingScreenEvent`) |
| 9 | HUD_VIDEO | 1280×720 | 0 | |

The player is the index the DLL passes to every interface call [V: `0x6E5580` takes the manager's player array, `+0x224`, count `+0x228`]. Every movie runs at 30 fps; the GamePad's stages are its 854×480. The screen [I] is 0 for the TV movies and 2 for the GamePad's (HUD_ASYMETRIC's 0 and HUD_MENU_COMMANDER's 1 aren't explained). The two flagged movies' values (8, 256) aren't traced.

### 2.4 Rendering

- **The shader** [V]: `Shaders/material/G0/basic_Rendering.fx`, techniques `tech_FireBasicTex` (positions with UVs) and `tech_FireBasicTexUVGen` (UVs from the position through `mat_FireUV`: bitmap fills), with the defines `FIRE_USE_TEX`, `FIRE_USE_COLOR`, `FIRE_VS_UV_INPUT`, `FIRE_VS_COLOR_INPUT`, `FIRE_USE_MULT_ALPHABLEND`, `TEX_IN_BC4`, looked up by `0x4C1780`. Position through `mat_WVP`; colour × `colorTransformMul` (vertex shader); the texture's v flipped (`UV.y = 1 − UV.y`); `color *= tex`, then `lerp(color, color + colorTransformAdd, tex.a)`; a BC4 texture is coverage (`a = r`, `rgb = 1`); the multiply blend `c·a + (1 − a)`.
- **The render device** (K3D's implementation of FIRe's callbacks, vtable from `0xC6BC5C`) [V]: vertex formats 0–3 of 8, 16, 12, 20 bytes (xy; + uv; + colour; + both, `0x4BF970`), triangle lists and strips (`0x4C0FB0`), the shader set-up `0x4C1780`. A viewport that shows a player (`0x4BF7C0` → `0x62B230(viewport)` → `0x4BFA10`) first fills the movie's rectangle with its background colour when that colour's alpha isn't 0 (`0xAB2330`) [V; I: where the alpha comes from: `SetBackgroundColor` is RGB, white in HUD.feu, which clearly doesn't paint the screen]; players drawn into textures (the viewport's `+0x18` bit 0) use `Fire_RenderTargetColor` / `Fire_RenderTargetZ` (`0x628B30`, `0x4BF7C0`) [V].
- **The stage on the screen** [I]: the movie's rectangle comes from its `+0xC4`…`+0xCA` or its render target (`0xAB2670`, `0xAB26E0`); the stage's scale mode (`noBorder`, `exactFit`, `noScale`, `showAll` are FIRe's strings, `0xD05B88`), the safe area, where in the frame (before or after the post-processing, gamma) the HUD draws, and how FIRe advances its movies (30 fps frames; the tweens run on time, below) aren't traced.

## 3. The interface the gamecode gets

`FIRe::FIRe_Interface` (exe `0x6E4340`, vtable `0xC9D7C8`, 0x34 bytes, registered by `0x607F40`; the DLL's global `0x10397C80`) [V]. The DLL calls it from 1,088 places; a movie element is a handle the interface makes for an instance path in a player's movie (vt+`0x58`, `0x628A90`).

| vt | Exe | What [V unless marked] | DLL sites |
|---|---|---|---|
| `0x00`–`0x08` | `0x6E4420`, `0x6E4980`, `0x6E4970` | destructor, version (6), name | |
| `0x0C`, `0x10` | `0x6E5540` | **the event call** (player, `wchar_t*` name, argument count, `wchar_t**` arguments) → `0x6E5580` → the player's movie `0xAB2A80`; true when sent | 462, 1 |
| `0x14` | `0x6E46B0` | every player's flag `0x10` set or cleared (`0x62B6D0`) [I: a pause] | |
| `0x18` | `0x6E4820` | a player's per-viewport camera block (`0x70E100`, `0x70E780`) [I] | |
| `0x1C`, `0x20`/`0x24`, `0x28`/`0x2C` | `0x6E52D0`, `0x6E4450`/`0x6E4A70`, `0x6E57B0`/`0x6E4C60` | a player's flags `0x80`, `0x10`, `0x100`: set / get [I: active, visible…] | 1, 3/17, 2/1 |
| `0x30`/`0x34`, `0x3C`/`0x40` | `0x6E44C0`/`0x6E4AE0`, `0x6E5700`/`0x6E4B70` | bits 4 and 2 of the movie's flags: set / get | 3/5, 1/– |
| `0x38` | `0x6E4C00` | the player's `+0x28` [I: its movie, loaded] | 4 |
| `0x44` | `0x6E4930` | a movie's index from its key (`0x62B940`; `FIR_GetMovieIndexFromKey`) | |
| `0x48` | `0x6E5670` | a player's movie set (`0x629580`; `FIR_PlayerSetMovie`) | |
| `0x4C`–`0x54` | `0x6E5830`, `0x6E5610`, `0x6E4570` | a player's `+0x16`; the movie's `+0x58`; `0xAB2010(0)` and `(1)` [I] | 8, –, 1 |
| `0x58`, `0x5C` | `0x6E45E0`, `0x6E4650` | make / remove a movie element by path (`0x628A90`, `0x628C00`) | 73, 33 |
| `0x60`–`0x80` | `0x6E5280`…`0x6E51E0` | movieElementSet WorldPos, PosXY, Scale, Size, Rotation (radians → degrees), Visible, Alpha, Text (`0x7C` converts a `char*` and calls `0x80`) | 26 (`0x64`), 99 (`0x74`)… |
| `0x84`, `0x88` | `0x6E4DD0`, `0x6E4E40` | movieElementGotoFrame, GotoFrameLabel | 35, – |
| `0x8C`–`0x9C` | `0x6E4990`…`0x6E4CE0` | isMovieElementValid, isMovieElementVisible, movieElementGet Size, Scale, Position | 42, 216, 10, 1, 7 |
| `0xA0`, `0xA4` | `0x6E5490`, `0x6E5890` | a listener's registration in the interface's 8 slots, and its removal | |

**Events.** Every argument is a wide string; the DLL formats numbers with `%d` (`0x102FDC20`, `0x102FDCD0`). In the movie the event lands on the `ExtendedEvents` object FIRe gives the root: each `<name>Event` member is a broadcaster, and the HUD class subscribes its handler objects to it (`_extendedEvents.displayActiveTextEvent.addListener(this.displayActiveText)`), whose `onEvent(…)` receives the arguments [V: HUD.feu's `hud.HUD` constructor]. The DLL uses about 175 event names (`setBatteryEvent`, `displayAmmoEvent`, `updateChronoTextEvent`, `AddMiniMapObjectiveEvent`, `watchYourDRCEvent`…). The engine also registers `FIR_*` script natives (`FIR_EventCall_*`, `FIR_CreateMovieElement`, `FIR_PlayerSetMovie`…, `0xCA1CC8`), which the DLL doesn't use.

## 4. Text

- **The gamecode's texts** reach the movies as event arguments. The DLL reads them through `TeXTs::DialogSDK` ([../player.md](../player.md), Interactions: a template's `rabbids::StringStruct`, `0x10010D10`), so the prompts' words are the `.oli` lines, already in the language. The movies' own labels are in their text fields; HUD.feu's root defines `getText(ref)` returning `"FAIL"`, and the movies call FIRe's `Localizer` 70 times [I: with `{FIRELOC:%s}`, `0xCFD27C`, and the DLL's `rabbids::FireLocalizer`; not traced].
- **Fonts** come from tag 251 by language (2.1, 2.2). The language the HUD class gets with `setInitalizeEvent` is always `"0"` (`0x101990B0`) [V].
- **Text fields** are SWF edit texts with `HTML` and `UseOutlines`: the prompts' fields are FetteMitD, white, 15 or 20 px. Their layout (Flash's 2 px gutter, `autoSize`, alignment) is FIRe's text engine [I: not traced; Flash's rules assumed in 7.4].

## 5. HUD.feu

The root's only action makes the HUD: `var hud = new hud.HUD(ExtendedEvents);` (and the stub `getText`). The class (`__Packages.hud.HUD`, 12 KB of bytecode) keeps the root's parts, sets their `platform` from `setInitalizeEvent`, and subscribes ~100 handlers. The root's parts (PlaceObject on the stage, 1280×720) include:

| Instance | Sprite (class) | At |
|---|---|---|
| `mc_cross_hud` | `MC_CROSS_HUD` (`hud.hud_main.Cross`) → `cross_hud`, `MC_interactions` (`hud.shared.Interactions`) at (9.25, 0) | (632, 515) |
| `mc_base_message` | `MC_BASE_MESSAGE` (`hud.hud_main.MessageBase`) | (641, 516) |
| `mc_battery` | `MC_INDICATOR_BATTERY` | (1116.55, 38) |
| `mc_healthBar` | `MC_HEALTHBAR` (turned 90°) | (711.3, 38.3) |
| `mc_ammo` | `MC_INDICATOR_AMMO` | (1070.6, 62.6) |
| `mc_Weapon`, `mc_Title`, `mc_missionRecap`, `mc_scanner`, `mc_sniper`, `mc_hit`, `mc_skip`, `mc_new_area`, `mc_tuto_popup`, `mc_logLoot`, `mc_CCTV_Log`… | | |

`python -m zombi.feu HUD.feu --tree [--actions]` lists every sprite's frames; `--init all` disassembles the classes.

## 6. Other HUD paths the prompt touches

- **Key names on PC** [V]: `0x10001E90` sends each movie the names of the keys bound to the actions it shows, from the keyboard table (`0x100017C0`: the action's slot in the input map, its name in the table at `0x10355200` for the layout `+0x42C`; `"NONE"` when unbound). Player 4 (HUD) gets `setKeyMappingEvent` 1 → action 8 (Q), 2 → action 10 (**E**), 4 → action 20 (R), 7 → action 6 (the left button), and `setTuteKeyMappingEvent` for 26 tutorial slots (5 → action 10…), of which only 3, 27 and 28 also reach `mc_base_message`. The HUD class hands `setKeyMapping` to `mc_cross_hud` and `mc_base_message` (`UIBase.setKeyMapping`: `_controls[index] = name`; `_controls[i]` starts as `String(i)` for 0–60).
- **The platform** [V]: `setInitalizeEvent(platform, "0")` to all ten players (`0x101990B0`): 0 while the keyboard is used (no pad, or `io::Interface` vt+`0x2C` / +`0x64` false), else `[0x10379E8C]+0x10D8` + 1 (the pad's glyph set). Platform 0 draws key caps (`ControlsPC`), the others the pad's buttons: `MC_BTN`'s frame 50·platform + button − 1, the `XB1_BTN_*` / `PS4_BTN_*` bitmaps.
- **The device type** [V]: a player's input map has a type (`+0x2C54`) that picks the pad table its HUD icons come from (`0x1012F200`): 1 `m_PadMapping_Xbox360Pad` (`+0x8B0`), 2 / 3 `m_PadMapping_WiiUPaddle` (`+0xE80`), 4 `m_PadMapping_WiiUDRC` (`+0xA70`), 5 `m_PadMapping_WiiUMoteWithNunchuck` (`+0xD20`) (`0x102D90A0`). The game's start (`0x1019CF30` → `0x1019CDE0`) makes player 0 **type 1** in the campaign, where `0x101A79A0` clears flag bit 6 (`0x101AFEE0(…, 0)`); with bit 6 set (the asymmetric multiplayer, `0x101AC930`) player 0 is type 5 when the keyboard flag `0x1000` is set, else 1, and player 1 type 1.

## 7. The interaction prompt

### 7.1 The gamecode's side [V]

1. A template shows its prompt (vt+`0x58`; crouch areas `0x101799D0`, obstacles `0x1016AB40`, slide areas `0x1017B6E0`, interactive callbacks `0x1015DB70`): the text from its `StringStruct` (`0x10010D10`), the **icon** from `0x1012F200(type, action, press mode)` on the game manager's HUD (`[0x1038D7B4]+0x44` → `+0x508`): the action (vt+`0x98`, 10 for E) is looked up in the device type's pad table (`0x1012F490`, `0x1012C800`, `0x1012C770`, `0x1012F4E0`, `ECX` = the player manager), and its group gives the icon: group 0 → 5, 1 → 4, 2 → 1, 3 → 2, others by type (`0xC`, `0xD`, 6 or 27, 3 or 28 for a hold, 9, 22–26), else 0. A callback whose text entry has `1` at `+0x3C` (`0x10010C50` → `TeXTs::DialogSDK` vt+`0x3C`, `0x6E27E0`) uses icon 10 [V; I: what the field is].
2. `0x1012E530(show, text, icon)`: when flag bits 6 and 12 are both set (multiplayer keyboard) the icon is taken as −1. Icons 1, 2, 4, 5 are **slots** of the cross HUD (`+0x7C`, `+0x80`, `+0x78`, `+0x74`): the text goes into its slot (an empty string to hide), and a change sets the dirty flag `+0x84`. Any other icon empties the four slots (dirty if one wasn't empty) and sends at once `displayActiveText2Event(show, text, icon < 1 ? 10 : icon, isDRC, extra)` to the HUD's player (`+4`), where `isDRC` is whether the player's type is 4 and `extra` is text 7 line 25, for icon `0x1C` only.
3. Every frame the HUD's update (`0x10130020`) sends, when dirty, `displayActiveTextEvent(visible, isDRC, slot5, slot4, slot1, slot2)` (`0x1012EEE0`; `visible` is 1 unless `0x1012F9B0`), if the interface's vt+`0x38` (the player's `+0x28`) and vt+`0x34` (its bit 4) are true [I: loaded and on]. When `0x102F33F0(L"ClearCross")` [I: the movie's `fscommand2` received] and every slot is empty, it sends `visible` 0.
4. **In the campaign on PC**, E's icon is 5 (type 1, `m_PadMapping_Xbox360Pad` group 0 holds actions `0x200`, `0x103` and 10): the prompt is the **cross HUD's bottom slot**. (A multiplayer keyboard player, type 5, gets icon 5 too, sent as `displayActiveText2Event`: open question 7.)

### 7.2 The movie's side (HUD.feu's ActionScript) [V, disassembled]

- `HUD.displayActiveText.onEvent(visible, isDRC, A, B, X, Y)`: with `visible ≥ 1`, `mc_base_message.hideMessage()`; then `mc_cross_hud.displayActiveText(…)`.
- `Cross.displayActiveText` (`#951`): `cross_hud.platform = platform`; `cross_hud.setKeyMap(key(3), key(4), key(2), key(1))` (`key` = `getKeyMap`, so the bottom button's key is `_controls[2]`, **E**); visible > 0 → `_visible = true`; `cross_hud.displayActiveText(…)`.
- `Interactions.displayActiveText(visible, isDRC, t1, t2, t3, t4)` (`#952`): visible > 0 → `reset()` (every button and text at alpha 0; the left and right buttons at x ∓117 and texts at ∓136, the top button at y −117 and its text −163, the bottom button at y 117 and its text 136), `button_left.button = t3 ? 1 : 10` and `mc_left.htmlText = t3`, right `t2 ? 4`, up `t4 ? 2`, **down `t1 ? 5`**; `fscommand2("Send", "ClearCross", …)` when a button shows its frame 11; `transIn()`; `_visible = true`. Otherwise `transOut()`.
- `transIn`: `TweenLite.to(clip, 0.5, {_x or _y, _alpha: 100, ease: Quad.easeIn})` for each: the bottom button to y 44 and its text to y 44 + its own `_height` / 2 + 5; the top button to y −44 and its text to −44 − (the button's `_height` / 2 + 5); the left and right buttons to x ∓(24 + `_width` / 2) and their texts `_width` / 2 + 5 further out. `transOut` (0.3 s, Quad.easeIn) slides them back to the `reset` places at alpha 0, then hides the clip and empties the texts (`onTransOutComplete`).
- `ButtonIcons.button` (`MC_BTN`, `#930`): `_visible = (id ≠ 10)`; platform 0 → frame 1 and `mc_pc.setButton(id, keymap)`, with the quick-slot (24), controls (19) and double-key (40, 41) layouts; other platforms → frame 50·platform + id − 1.
- `ControlsPC.setButton(id, keymap)` (`MC_PC_BTNS`, `#931`): the cap by the key name: up to two characters frame 1, `PCHELP_Standard` 33×33; `RMB` 5, `LMB` 4, `Mouse` 7, the wheel (`MWUp`, `MWDn`, `MW`) 13; three characters frame 2 (`PCHELP_Medium`, 54×32); longer frame 3 (`PCHELP_Long`, 88×32). Ids 7 and 28 show the hold arrow `mc_hold` (`ICN_ARROW`, 19×18) above the cap, 26 is frame 9, and 10 and 11 hide the cap. The name goes in `mc_txt` (`TXT_PC_BUTTON_LABELS`, `hud.common.TextW`), centred.
- The other path, `HUD.displayActiveText2.onEvent(visible, text, button, text2)`: hides the cross and shows `mc_base_message` (`MessageBase`, `#955`): button "10" → `displayPriorityMessage(text)` (centred, no button), else `displayFinishMove(text, button)`: `txt1` (`TXT_USE_MACHINEGUN_HOLD`, `hud.common.TextBW`: a white field at (2, 2) over a #333333 one at (4, 4), FetteMitD 20 px; `alignLeft` puts both at x 0) to the right of `btn1` (at (−32, 0)), the button from `_controls[button]`; `transIn` fades the button in over 0.5 s and slides the text from x 150 to 0 (Quad.easeIn); `hideMessage` reverses it (0.5 s, Quad.easeOut).
- **The easing** is GreenSock's (`com.greensock.easing.Ease.getRatio`, `#935`; `Quad` is power 1): easeIn p², easeOut 1 − (1 − p)². TweenLite times its tweens in seconds from the movie's clock (`GetTime`, action `0x34`) [V the code; I: FIRe's clock].

### 7.3 What it looks like (PC, keyboard, campaign)

From the placements and assets above [V], with Flash's text layout assumed [I]: at the end of the 0.5 s fade-in, a **key cap** (`PCHELP_Standard_SHARED_DA`, `000041A0`: a dark rounded square, a lighter band along its bottom) of 33×33 stage pixels centred on (641.75, 559.5), the key's name (**E**) on it in FetteMitD 15 px white, centred; the action's text (**OPEN**, "CROUCH IN", "Locked Door"…) below, FetteMitD 15 px white, centred on x ≈ 641, its field's top at y ≈ 580.4 (its line's at 582.4). On a 16:9 window the stage scales by width / 1280 [I: the scale mode]. Each time a slot's text changes the cap slides up 73 px (from y 632.5) and the text 77 px, both fading in (Quad.easeIn, 0.5 s); when the slots empty the prompt vanishes at once (the button hides, the text empties; the `ClearCross` fade-out only follows a button on frame 11).

### 7.4 "Locked Door", the hold bar

- "Locked Door" (`0x1015DF70`): the callback swaps its text for `m_Text_LockedOtherSide`, shows it through vt+`0x58` (the same icon, so the same slot, re-animated), and its update hides it after 1.5 s ([../gpe/doors.md](../gpe/doors.md) 7) [V].
- **The hold bar is not FIRe** [V]: a held use (press mode 1) draws it every frame with the engine's STR text module (`0x10161B70` from `0x101614C0`): `STR_DisplayViewport_W("/jxcyc//S", (0.5, 0.5, 0), …)` in the player's viewport, then `STR_InsFloat`, and 20 segments, each `/c`, a colour (`0x7C797B` done, `0xC9C1C5` to do: segment i is done while held ≥ hold time × 0.05 × i), `/I` [I: the codes' meaning]. STR draws with the K3D font of `_kit_fixe` (`Fonts.PC.geo`, `FONTS.mat`, the `.fod` glyph tables).

## 8. Implementation plan

A faithful prompt is the movie running: the cross HUD's look, its slide and fade, the key cap chosen by the key's name and the key's name itself all come from HUD.feu's ActionScript, not from the engine. So the first stage that puts the prompt on screen the game's way needs a player, and that isn't small. Sizes are estimates in lines of C++.

| Stage | What | Size | Shows |
|---|---|---|---|
| 1 | **Movies and the display list** (`engine/src/fire/`): the `.feu` reader (tags, characters, sprites, exports, the FIRe tags), the `.ffd` and `.fir` readers, the players and their movies, a sprite instance's timeline (place, move, remove, ratio, names, colour transforms, clip depths, frame labels), shape tessellation (solid and bitmap fills, the HUD's are mostly rectangles), the render device as a Metal pass (`shaders/material/G0/basic_Rendering.metal`: `VS_FireBasicTex`, `VS_FireBasicTexUVGen`, `PS_FireBasicTex`, BC4 and the v flip) over the final frame, the stage scaled to the window; a `zd_fire` tool rendering a sprite's frame to PNG | 2,500 | any sprite's frames, static |
| 2 | **Text**: HTML text (`p`, `font`, `br`, `textformat`), Flash's layout (gutter, autoSize, alignment, letter spacing, word wrap), glyph quads from the `.ffd` pages, fonts by language | 1,200 | text fields |
| 3 | **ActionScript 2**: the 54 opcodes, scopes and registers (DefineFunction2's preloads), the object model (prototypes, `addProperty`, `ASSetPropFlags`, `registerClass`, `Function.apply`), Object, Array, String, Number, Boolean, Math, `MovieClip` and `TextField` as script objects (`_x`… `_alpha`, `gotoAndStop`, `attachMovie`, `onEnterFrame`, `htmlText`, `autoSize`, `textWidth`), `setInterval`, `GetTime`, FIRe's `ExtendedEvents`, `fscommand2`, `Localizer`; TweenLite/TweenMax run as the movies' own code | 6,000–8,000 | the HUD class running |
| 4 | **The interface and the HUD's gamecode**: `abi/fire.h` (`FIRe::FIRe_Interface`, the 42 slots, the event call first), the engine's implementation on stage 3, and in the gamecode the HUD manager (`0x1012E530`'s slots, `0x10130020`'s flush, `0x1012F200`'s icons with the device type, `0x10001E90`'s key names with the key table `0x10355200`, `0x101990B0`'s platform); retire T23 (1) | 800 + 700 | **the prompt, the game's way** |
| 5 | The rest of the HUD (health, battery, ammo, scanner, messages, the hold bar in STR), the menus, the GamePad movies into textures, filters, masks, blend modes, morph shapes | open | |

So the prompt comes with stage 4, after about 11,000–13,000 lines. A shortcut exists: stages 1, 2 and 4 with the prompt's ActionScript (`Cross`, `Interactions`, `ButtonIcons`, `ControlsPC`, `TextW`, Quad easing) transcribed into C++ instead of run, logged as a temporary deviation until stage 3, about 5,000 lines. It would draw the same thing for the prompt but hard-codes data the game reads from the movie (the 0.5 s, the 44 px, the frames), and every further HUD element would need the same treatment; this is a decision to make before stage 1 starts.

Checks, as for the rest of the engine: the `.feu` / `.ffd` / `.fir` readers against the Python ones (every movie, font and the manager parse to their last byte, as they do here); stage 1's PNGs against the Python data composite; stage 3 by running every movie's init actions and the HUD's constructor without errors, and the prompt's tween against `Ease.getRatio`'s values; stage 4 with `zd_player --interact` (the events the HUD gets, frame by frame) and `zd_viewer --play` screenshots.

## 9. Open questions

1. How the stage maps to the window (scale mode, safe area), where in the frame the HUD draws, and its colour space.
2. FIRe's clock (the movies' `GetTime`) and frame rate against the engine's frame.
3. Whether FIRe draws a bitmap at its tag's size or its texture's (PCHELP_Standard: 33×33 against 32×32), and how it samples (filtering, the fill types 0x40–0x43).
4. The `.ffd` header's bytes and hash, and the atlas pages' em; the `.fir`'s constants (`0x137`, 1, the flags 0x20 values, screen 1).
5. The text entry's `+0x3C` field that makes a callback drop its button (`0x10010C50`).
6. Whether a keyboard player in the campaign can ever be type 5 (`0x1019CD10` switches to 5 only when `io::Interface` vt+`0x10` returns 1, which the exe's `0xBA0970` never does: 2 or 3).
7. The asymmetric multiplayer's keyboard player: its E prompt goes to `MessageBase` with button 5, whose key is `_controls[5]`, which no `setKeyMappingEvent` to player 4 sets (only 1, 2, 4, 7), so the cap would read "5" [I: not checked in the game; multiplayer isn't in scope].
8. Whether FIRe draws PlaceObject3's filters (HUD.feu places 50 clips with them; the exe has no `flash.filters` classes, and the tag's reader is `0xAEABB0`, PlaceObject2's).
