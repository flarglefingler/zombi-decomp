# FIRe: the HUD and menus (`.feu`, `.ffd`, `.fir`)

ZOMBI's HUD, menus and GamePad screens are Flash movies played by **FIRe**, a Flash player Ubisoft built into `ZOMBI.exe`. The gamecode never draws HUD elements: it sends the movies named events with string arguments through `FIRe::FIRe_Interface`, and the movies' ActionScript does the rest. Research of 2026-09-30. The engine's own FIRe (`engine/src/fire`) reads the movies, draws their display lists and text and runs their ActionScript (section 8); the gamecode doesn't drive them yet (stage 4), so in play the interaction prompts are still shown by a stand-in ([../deviations.md](../deviations.md) T23), while the debug path sends the movies the gamecode's events by hand (8.4).

Readers: `python -m zombi.feu` (movies, with an ActionScript disassembler), `python -m zombi.ffd` (fonts), `python -m zombi.fir` (the manager), in `tools/zombi/`.

## 1. What FIRe is

- **A Flash 8 player** [V]. The exe carries the ActionScript 2 runtime (AVM1) with the Flash 8 class set: the built-ins' method lists with their Flash-version prefixes (`0xCFE3B5`…: `ASSetPropFlags`, `ASnative`, `MovieClip` with `attachMovie,swapDepths,…,8attachBitmap`, `TextField`, `TextFormat`, `Stage`, `Selection`, `Sound`, `XML`, `LoadVars`, `SharedObject`, `LocalConnection`, `flash.display.BitmapData`, `flash.geom.*`; no `flash.filters` classes), the blend mode names (`0xCFC468`), HTML text (`<FONT`, `<TEXTFORMAT`, `<IMG SRC=`…, `0xD05694`…). Its `$version` is `"FIRE 9,1,116,0"` (`0xD04658`). It has Flash Lite's extras: `fscommand2` (action `0x2D`), `ExtendedKey`, `ExtendedEvents`, the phone keys (`ENDCALL`, `CAMERA`…). And its own: `FireTween`, `TweenEx`, `DataProvider`, `TextFieldManagerPrivate`, `Localizer.getText`, `Timer.getMicroSec`, `fireRenderOptions` / `_fireRenderOptions`, `fireDPSId` (`0xCFD4A8`–`0xD050FB`). No ActionScript 3.
- **Where in the exe** [V]: the player is roughly `0xAB0000`–`0xB10000` (the tag reader `0xAE5710`, an event call `0xAB2A80`), its drawing layer `0xB3B000`–`0xB54000` and its calls into the device `0xC3B000`–`0xC3E900`; its K3D integration, the render device, is `0x4BF600`–`0x4C3300`; the resource provider (textures, fonts and atlases by key) `0xC37000`–`0xC3D000`; the manager of movies and players `0x628000`–`0x62C000` (`0x62A360` returns it); the interface the DLL gets `0x6E4340`–`0x6E5900`. RTTI names only the interface and `FIRe::FIRe_Implementation`; the rest is unnamed.
- **The movies' code** is plain ActionScript 2, compiled by the Flash IDE into `DoAction` / `DoInitAction` bytecode, classes under `__Packages.hud.*`, and GreenSock's **TweenLite / TweenMax** (AS2, v12) for every animation. Across the nine movies: 710 KB of bytecode, 133,710 instructions, only 53 distinct actions and End (Push, GetMember, CallMethod, SetMember… DefineFunction2, Extends, InitObject, NewMethod, InstanceOf, Enumerate2, FSCommand2; 8.3), `htmlText` 407 times, `gotoAndStop` 348, `TweenLite` 272, `attachMovie` 36, `onEnterFrame` 46, `filters` 36, `ExtendedEvents` 48, `Localizer` 70 [V, `tools/zombi/feu.py` over all nine].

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
u8 9                                   [I] the same in all five
u16 960                                [I] the atlas em x 20 (48 px), the same in all five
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

The exe hands the DefineFont3 part to its SWF font parser: `0xAE1940` points the tag reader at it (`0xB07530` → `0xC38E80`: the font resource's `+0x3C` / `+0x40`) and calls `0xAE4580` with tag code `0x4B` [V]. The atlas part is read off the data [I: the loader isn't traced]: all five fonts parse to their last byte, the codes are sorted, the pages are BC4 textures (coverage in red, the shader's `TEX_IN_BC4`), and the rectangles land on the glyphs once the page is flipped (`python -m zombi.ffd … --atlas`). (u0, v0) is the glyph's top-left in the page and (u1, v1) its opposite corner; a glyph the packer turned 90° has u1 < u0 (48 of FetteMitD's 251). (x, y, w, h) place the glyph's pixels from the pen at the line's top, at the size the pages were drawn at, 48 px [I: the header's 960 = 48 × 20, the em the glyph quads divide by (`0xC3E180`: the size in twips × 4 / the font's vt+8, which for FIRe's other font class is the em × 20, `0xAC8AB0`; the `.ffd` class isn't located); FetteMitD's E spans 555 / 1024 × 48 = 26.0 px, its box's x 5 + w 21, its O 27.7, x 4 + w 24]. The glyph quads read the record as laid out here (`0xC3D150`) [V].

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

- **The shader** [V]: `Shaders/material/G0/basic_Rendering.fx`, techniques `tech_FireBasicTex` (positions with UVs) and `tech_FireBasicTexUVGen` (UVs from the position through `mat_FireUV`), with the defines `FIRE_USE_TEX`, `FIRE_USE_COLOR`, `FIRE_VS_UV_INPUT`, `FIRE_VS_COLOR_INPUT`, `FIRE_USE_MULT_ALPHABLEND`, `TEX_IN_BC4`, looked up by `0x4C1780`. Position through `mat_WVP`; colour × `colorTransformMul` (vertex shader); the texture's v flipped (`UV.y = 1 − UV.y`); `color *= tex`, then `lerp(color, color + colorTransformAdd, tex.a)`; a BC4 texture is coverage (`a = r`, `rgb = 1`); the multiply blend `c·a + (1 − a)`.
- **The render device** (K3D's implementation of FIRe's callbacks; the object is 0x460 bytes at the view's `+0x2F3C` and in `0xD94488`) [V]: its vtable is `0xC6BC58` (`+0` the destructor `0x4BF630`): `+4` BeginDisplay `0x4BF7C0`, `+8` EndDisplay `0x4BFF70`, `+0xC`…`+0x18` vertex buffers from the player's pool (`0x4BF970`: formats 0–3 of 8, 16, 12, 20 bytes: xy; + uv; + colour; + both), `+0x1C` DrawUP `0x4C0FB0` (triangle lists: the player never asks for strips), `+0x20` / `+0x24` a quad batch (only with movie flag `0x40`, which no movie has [I]), `+0x28` SetColor `0x4C12F0` (`+0x50` = the bytes / 255), `+0x2C` SetBitmap `0x4BF700`, `+0x34` SetWrap `0x4C12A0`, `+0x38` SetColorTransform `0x4C1350` (`+0x60` mult, `+0x90` add, the blend mode), `+0x3C` the gradient texture `0x4BF660`, `+0x4C` / `+0x50` / `+0x54` / `+0x5C` the masks (below). A second vtable at `+8` (`0xC6BCC0`) is K3D's renderer interface: its `+8` is the shader set-up `0x4C1780`, which also precompiles the shader table (`0x4C1910`, 20 entries at `+0xAC`).
- **Shaders by draw** [V]: the entry is the vertex format + the blend's shader byte (4, multiply's 8) + 8 for a BC4 texture (texture flag `0x400`, the font pages); formats 0 and 2 take `tech_FireBasicTexUVGen`, 1 and 3 `tech_FireBasicTex`; every draw has `FIRE_USE_TEX | FIRE_USE_COLOR` (a solid fill samples the default texture, white [I]), the vertex inputs by format, `FIRE_USE_MULT_ALPHABLEND` for multiply, `TEX_IN_BC4`. A mask's draws take no defines. The player picks formats 1 or 3 with the UVs computed on the CPU from its texture-matrix stack (`0xC3B800`, `0xC3BC70`), 0 or 2 only when the movie's `+0xF8` is set and the mesh is larger than its `+0xFC` [I: not seen set].
- **Colour** [V]: the player's state flush (`0xB02B20`) multiplies a colour by the colour transform on the CPU when no multiplier is negative (and its state byte `+0x2F` is 0): each byte × mult >> 8, kept to a byte with no clamp (a multiplier over 1 would wrap a bright colour; no timeline transform in the nine movies has one), the device's multipliers then 1; otherwise the colour goes as it is with the multipliers / 256. The additions go / 255 (`0xC3AAE0`). `colorTransformMul` = `+0x50` × `+0x60`, `colorTransformAdd` = `+0x90` (`0x4C0800`). A bitmap's colour is white once its texture is loaded (`0xC39CF0`: 1 transparent white, 0 red [I: loading, missing]); a text run's is its format's RGB with alpha 255.
- **Blend modes** [V]: the SWF's byte maps to FIRe's (`0xB0E700`) and to the device's index in the Flash IDE's menu order (`0xC3C4E0`; the names at `0xCFC468`). The device's states (`0x4C1EA0`, separate alpha never on): normal SRCALPHA / INVSRCALPHA (straight alpha); darken MIN; multiply DESTCOLOR / ZERO with `FIRE_USE_MULT_ALPHABLEND`; lighten MAX; add SRCALPHA / ONE; subtract REVSUBTRACT SRCALPHA / ONE; the others (layer, screen, overlay, hardlight, difference, invert, alpha, erase) fall back on BLENDFACTOR / ONE with the factor `0xFFFF7F00`, an orange add. The TV movies use only normal; HUD_DRC_APPLICATION places two clips with multiply; no script sets `blendMode`.
- **Sampling** [V]: the sampler table (`+0x370`, `0x4C1EA0`): POINT without mipmaps, or LINEAR with them (LOD bias 0), clamp or wrap. A bitmap fill's `+0x70` bit 0 clamps and bit 1 turns smoothing off (`0xB3BE40`) [I: the SWF types 0x40–0x43 less 0x40], but the device smooths every bitmap of a player with flag 4 (`0x4BF700`), which the `.fir`'s 0x137 has [I: that the word is the player's `+0x18`]: every bitmap and glyph is bilinear. HUD.feu's 181 textures have one mip level each. Gradients use the global sampler 2 (LINEAR, clamp). Nothing is sRGB-decoded or -encoded.
- **The stage on the screen** [V]: the root's matrix (`0xADF8F0`) maps twips to quarter pixels of the display, the device's `+0xA4` / `+0xA8` (`0x4C1620`: the render size), by the scale mode (root `+0xCA8` & 0xF: 0 showAll, 1 noBorder, 2 exactFit, 3 noScale, set to 0 at `0xAF16EF`; no movie changes it): the stage scaled to fit, centred, its translation floored to a whole pixel, no safe area. `0xC3B5C0` then scales by 1/4 to pixels, and `0x4C0800` projects the display orthographically (`0xB63A40`, with D3D9's half pixel). A 1280×720 stage fills a 16:9 window; on 1920×1200 it's 1920×1080 at y 60, the 3D scene showing above and below.
- **Masks** [V]: the stencil, no scissor. The player's driver (`0xAD8050`) submits the masks in force as a chain each time it changes: the first through BeginSubmitMask (`0x4C1440`: the reference `+0x304` up by one from 0x7F, the stencil cleared on the frame's first mask and when the reference passes 0xFF, colour writes off, ALWAYS / REPLACE), each further one through NextNestedMask (`0x4C0240`: EQUAL / INCR, then the reference up by one), then EndSubmitMask (`0x4BFE90`: EQUAL / KEEP) for what's masked, until DisableMask (`0x4BFF40`). Masks draw white with an identity colour transform.
- **Where in the frame** [V]: `0x47FD00` draws the scene, the transparency list, the post chain (`0x4B8BE0`) and the cinematic bars, then the HUD: the players advance (`0x62A9A0`, those with movie flags & 0xC = 0xC) and draw (`0x62A6D0` → … `0xAD8220` → `0xC3B5C0` → `0x4BF7C0`) into the post chain's output [I: the back buffer], depth ALWAYS without writes, no culling, no alpha test (`0x4AB820`). Nothing is gamma-corrected but the display's gamma ramp (`0x5A02B0`). The background fill (`0x4BFA10`, its colour with alpha forced to 0xFF) needs the player's flag 2, which nothing sets (the DLL only clears it, `0x1019F929`) [I]. Movies placed in the world (player flag bit 0 clear) draw before the transparency list with alpha test and LESSEQUAL; none of ZOMBI's players is one.
- **Anti-aliasing** [V]: no MSAA. The tessellator can add fringe triangles with alpha (formats 2 and 3, `0xB52B80`) per fill kind, from option bits that only movie flag `0x80` turns on (`0x628C90`), which no movie has [I: that the `.fir`'s movie word is those flags]. Edges come from the textures' alpha and the glyphs' coverage.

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
- **Text fields** are SWF edit texts with `HTML` and `UseOutlines`: the prompts' fields are FetteMitD, white, 15 or 20 px. FIRe lays them out (`0xB15280` draws a field's lines, `0xB4FC20` builds its glyph runs) [V]: the field's rectangle inset 40 twips (2 px) on every side (`0xB13A80` → `0xB04670(0x28)`); a line as tall as its formats' largest ascent and descent plus the format's leading (`0xB12270`), its glyphs from the line's top; a glyph's advance DefineFont3's × the size in twips >> 10, / 20, the letter spacing after every glyph but the last, its pen's x rounded to a whole pixel (its y not); spaces (0x20, 0xA0) advance without a quad; a quad the glyph's box × the size over the atlas em (2.2), six vertices of format 1 (`0xC3DD70`), a run per atlas page drawn with the page bound smoothed (`0xC3E8B0`); the colour the format's RGB with alpha 255. Not traced: the lines' alignment (`0xB11930`), the wrapping, `autoSize`, and an optional clip of the quads to the field's x bounds ± 1 px (with a quirk: the right clip uses the left-clipped u0).

## 5. HUD.feu

The root's only action makes the HUD: `var hud = new hud.HUD(ExtendedEvents);` (and the stub `getText`). The class (`__Packages.hud.HUD`, 12 KB of bytecode) keeps the root's parts, sets their `platform` from `setInitalizeEvent`, and subscribes 60 handlers (`hud.HUD.initEvents`: 43 with an `onEvent`). The root's parts (PlaceObject on the stage, 1280×720) include:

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
- `transIn`: `TweenLite.to(clip, 0.5, {_x or _y, _alpha: 100, easing: Quad.easeIn})` for each: the bottom button to y 44 and its text to y 44 + its own `_height` / 2 + 5; the top button to y −44 and its text to −44 − (the button's `_height` / 2 + 5); the left and right buttons to x ∓(24 + `_width` / 2) and their texts `_width` / 2 + 5 further out. `transOut` (0.3 s, `easing: Quad.easeIn`) slides them back to the `reset` places at alpha 0; its last tween's `onComplete: this.onTransOutComplete` was meant to hide the clip and empty the texts, but it's given without `onCompleteScope`, and TweenLite calls it with the tween as `this` (`vars.onComplete.apply(vars.onCompleteScope || this, ...)`), so it sets `_visible` on the tween and finds no buttons: the cross stays visible at alpha 0 with its old texts ([../known-bugs.md](../known-bugs.md) #47) [V: HUD.feu's bytecode, and the engine's run of it].
- `ButtonIcons.button` (`MC_BTN`, `#930`): `_visible = (id ≠ 10)`; platform 0 → frame 1 and `mc_pc.setButton(id, keymap)`, with the quick-slot (24), controls (19) and double-key (40, 41) layouts; other platforms → frame 50·platform + id − 1.
- `ControlsPC.setButton(id, keymap)` (`MC_PC_BTNS`, `#931`): the cap by the key name: up to two characters frame 1, `PCHELP_Standard` 33×33; `RMB` 5, `LMB` 4, `Mouse` 7, the wheel (`MWUp`, `MWDn`, `MW`) 13; three characters frame 2 (`PCHELP_Medium`, 54×32); longer frame 3 (`PCHELP_Long`, 88×32). Ids 7 and 28 show the hold arrow `mc_hold` (`ICN_ARROW`, 19×18) above the cap, 26 is frame 9, and 10 and 11 hide the cap. The name goes in `mc_txt` (`TXT_PC_BUTTON_LABELS`, `hud.common.TextW`), centred.
- The other path, `HUD.displayActiveText2.onEvent(visible, text, button, text2)`: hides the cross and shows `mc_base_message` (`MessageBase`, `#955`): button "10" → `displayPriorityMessage(text)` (centred, no button), else `displayFinishMove(text, button)`: `txt1` (`TXT_USE_MACHINEGUN_HOLD`, `hud.common.TextBW`: a white field at (2, 2) over a #333333 one at (4, 4), FetteMitD 20 px; `alignLeft` puts both at x 0) to the right of `btn1` (at (−32, 0)), the button from `_controls[button]`; `transIn` fades the button in over 0.5 s and slides the text from x 150 to 0 (Quad.easeIn); `hideMessage` reverses it (0.5 s, Quad.easeOut).
- **The easing** is GreenSock's (`com.greensock.easing.Ease.getRatio`, `#935`; `Quad` is power 1): easeIn p², easeOut 1 − (1 − p)². But `Interactions` (like `MessageSkip`, `MessageTutorial` and `MessageAchievements`: 44 of the movies' 50 tweens) passes the ease as `easing`, which TweenLite v12 doesn't read (it reads `vars.ease`, and `easing` isn't in `_reservedProps`), so its tweens run with `TweenLite.defaultEase`, `new Ease(null, null, 1, 1)`: 1 − (1 − p)², Quad.easeOut, and `easing` is tweened as a property of the clip [V: HUD.feu's bytecode] ([../known-bugs.md](../known-bugs.md) #41). Only `MessageBase` uses `ease`. TweenLite times its tweens in seconds from `getTimer` (`GetTime`, action `0x34`), which FIRe answers from the wall clock (`0xB21639`: QPC milliseconds since the movie loaded), while the frames run on the engine's dt (8.2) [V].

### 7.3 What it looks like (PC, keyboard, campaign)

From the placements and assets above [V], with Flash's text alignment and auto-size assumed [I]; `ZD_FIRE_SET` sets these by hand in the engine (8.4): at the end of the 0.5 s fade-in, a **key cap** (`PCHELP_Standard_SHARED_DA`, `000041A0`: a dark rounded square, a lighter band along its bottom) of 33×33 stage pixels centred on (641.75, 559.5), the key's name (**E**) on it in FetteMitD 15 px white, centred; the action's text (**OPEN**, "CROUCH IN", "Locked Door"…) below, FetteMitD 15 px white, centred on x ≈ 641, its field's top at y ≈ 580.4 (its line's at 582.4). On a 16:9 window the stage scales by width / 1280 (showAll, 2.4). Each time a slot's text changes the cap slides up 73 px (from y 632.5) and the text 77 px, both fading in (Quad.easeOut, 7.2, 0.5 s); when the slots empty the prompt vanishes at once (the button hides, the text empties; the `ClearCross` fade-out only follows a button on frame 11).

**Run by the engine** (8.5; `zd_fire --run HUD`, the regression's `fire_run_prompt` and `fire_prompt`): `setInitalizeEvent(0, 0)`, `setKeyMappingEvent(2, E)` and `displayActiveTextEvent(1, 0, OPEN, "", "", "")` through HUD.feu's own handlers give this, frame by frame at 30 fps (the event at getTimer 66, the frame after it at 100): `button_down._y` 117 → 107.4, 98.7, 90.7, 83.1, 76.35, 70.25, 64.65, 59.85, 55.65, 52, 49.15, 46.9, 45.25, 44.3, 44 (at getTimer 566, the tween's 0.5 s), its `_alpha` 0 → 12.9 … 99.2, 100 together; `mc_down._y` 136 → 59.4 (`44 + _height / 2 + 5` with its `_height` 20.85, kept in whole twips), the cap's `_height` 33. That's 1 − (1 − p)², Quad.easeOut, the default ease: bug #41 coming out of the movie's own TweenLite (an ease-in would have the cap at 116.7 on the first frame). The clip's `easing` property ends NaN, TweenLite having tweened it as a number. The end state draws as the hand-set one of 8.4 (the cap and E pixel-identical; OPEN 0.025 px higher, its `_y` truncated to twips, which moves 101 of its pixels by up to 19 levels at 1600×900). `displayActiveText2Event` (MessageBase, which passes `ease`) runs with Quad.easeIn: `txt1._x` 150 → 149.3, 147.3, 144 … 0.

### 7.4 "Locked Door", the hold bar

- "Locked Door" (`0x1015DF70`): the callback swaps its text for `m_Text_LockedOtherSide`, shows it through vt+`0x58` (the same icon, so the same slot, re-animated), and its update hides it after 1.5 s ([../gpe/doors.md](../gpe/doors.md) 7) [V].
- **The hold bar is not FIRe** [V]: a held use (press mode 1) draws it every frame with the engine's STR text module (`0x10161B70` from `0x101614C0`): `STR_DisplayViewport_W("/jxcyc//S", (0.5, 0.5, 0), …)` in the player's viewport, then `STR_InsFloat`, and 20 segments, each `/c`, a colour (`0x7C797B` done, `0xC9C1C5` to do: segment i is done while held ≥ hold time × 0.05 × i), `/I` [I: the codes' meaning]. STR draws with the K3D font of `_kit_fixe` (`Fonts.PC.geo`, `FONTS.mat`, the `.fod` glyph tables).

## 8. The engine's FIRe

`engine/src/fire/` is FIRe written for the engine: the standard tags from the public SWF specification, FIRe's own from sections 2 and 4, its behaviour as traced there; Ruffle (MIT) was read for Flash's text layout rules and, for the ActionScript, for Flash 8's semantics where FIRe's aren't traced. Stages 1 to 3 of the plan (8.3) are in. A player runs its movie's ActionScript when asked (8.5): HUD.feu's HUD class then hides most of the root and fills the texts, and the gamecode's events drive it. Without scripts (the static view, `fire_hud`) a movie shows what its timelines place, every clip at its first frame: HUD.feu's is every element at once with the IDE's placeholder texts.

### 8.1 What the movies use, and what's drawn

| Feature | The nine movies | Engine |
|---|---|---|
| DefineShape 1, 2, 3, 4 | 1,259, 55, 8, 1 | read; fills tessellated (8.2), the one stroke (DefineShape4, 1 px) as quads |
| Solid fills | 19 | drawn |
| Clipped bitmap fills (0x41, 0x43) | 89, 2,370 | drawn: tag 246's texture, UVs from the tag's size, clamped, bilinear |
| Linear gradients (0x10) | 4, in DefineShape3s (none in HUD.feu) | not drawn: FIRe's ramp texture (`0xB3C4B0` → `0xB07730`) isn't traced |
| FIRe's gradient tag 250 | 4, one id (HUD_DRC_APPLICATION) | read, not drawn |
| DefineMorphShape | 1 (HUD.feu) | read, not drawn |
| DefineSprite, ShowFrame, PlaceObject2, RemoveObject2, FrameLabel | 1,780, 14,241, 22,616, 1,213, 170 | the timeline (8.2) |
| PlaceObject3 | 55: 49 glow, 2 drop shadow, 1 blur filters; 2 multiply blends | placed; filters not drawn (FIRe has no filter code [I]); the blend modes drawn as the device does them |
| Colour transforms | 7,184 multiply, 2,436 add | drawn |
| Clip depths (masks) | 62 | the stencil chain |
| DefineEditText | 323: all read-only with a font, a colour and a layout, all `UseOutlines`, 288 HTML, 214 word-wrapped | laid out and drawn from the `.ffd` atlases |
| HTML | `<p align>`, `<font face size color letterSpacing kerning>`, `&nbsp;` `&quot;` `&apos;` | parsed (with `<br>`, `<b>`, `<i>`, `<u>`, `<textformat>`, `<span>` and the other entities) |
| FIRe's bitmap, font tags 246, 251; tag 249 | 1,269, 11, 9 | read |
| DoAction, DoInitAction | 3,942, 417 | run (8.5) |
| ExportAssets, SetBackgroundColor, FileAttributes | 460, 9, 9 | read |
| PlaceObject, RemoveObject, DefineText, DefineButton, DefineBits*, DefineFont 1-3, sounds, video | none | not read |

`zd_fire --check` reads all nine movies, the five fonts and the manager to their last byte, with the Python readers' counts (HUD_DRC_APPLICATION has one character more: the gradient tag, which `feu.py` doesn't keep).

### 8.2 How it's built

| File | What |
|---|---|
| `records` | the SWF's bit-packed RECT, MATRIX and CXFORM, colours, the tags' fields |
| `movie` | the `.feu`: the header, the tags as `0xAE5710` dispatches them, the characters by id, each sprite's frames as their control tags, the exports and init actions; FIRe's bitmap (246), gradient (250) and font (251) tags |
| `shape`, `place_object`, `edit_text` | DefineShape 1–4 (fill and line styles, the records as edges, the style layers), PlaceObject2/3 (with the filter list stepped over), DefineEditText |
| `font` | the `.ffd`: the DefineFont3 layout (ascent, descent, leading, advances, kerning), the atlas pages and the glyph records |
| `manager` | the `.fir`: the movies and the players |
| `display_object`, `movie_clip`, `text_field` | the display list: shapes, clips and text fields by depth (a script's depth d at d + 16384); a clip's timeline (place, move, replace, remove; frame labels; Flash's gotos: the frames between merged by depth, a rewind keeping the children that would be there and those scripts made, only the target frame's scripts queued [I: Ruffle's `run_goto`]); a text field's text, rectangle, formats, `autoSize`, `wordWrap`, `multiline` |
| `tessellator` | a shape's fills as trapezoids between its edges, scanline by scanline, even-odd or non-zero, the curves flattened by FIRe's rule (2^k segments, k the least with 4^k ≥ max \|P0 − 2C + P2\| × 0.3536 quarter pixels, `0xB3FDF0`), cached per power of two of the scale they're drawn at (`0xB3CCE0`) |
| `html_text`, `text_layout` | the HTML into paragraphs of formatted runs; the lines and glyph quads (section 4) |
| `render_device`, `draw` | the device the player draws through (the exe's vtable `0xC6BC58`: BeginDisplay, EndDisplay, DrawUP, the four mask calls) and the draw: the stage's matrix (showAll, `0xADF8F0`), each object depth by depth, matrices and colour transforms concatenated (`0xADBA60`: mult × mult >> 8, add × parent mult >> 8 + parent add), a subtree with alpha mult + add ≤ 0 skipped (`0xB0B440`), the colour multiplied on the CPU (`0xB02B20`), bitmaps' UVs from scale(1 / w, 1 / h) × the fill's inverse (`0xB3BE40`), the masks' chain (`0xAD8050`), text runs per page |
| `player` | a movie on its stage: its root, its clock (the engine's dt summed in microseconds; a frame each 1000 / rate whole milliseconds, 33 at 30 fps, `0xAEB158`; at most one a tick, the debt dropped past a period, `0xAF5A7F`), its ActionScript runtime when it runs scripts (a frame: the timers, then the clips' enterFrame and steps, then their actions; the event call), the meshes, layouts and fonts it caches; its flags (0x137, smoothing every bitmap) |
| `script_host`, `as/` | the timelines' hooks for the scripts (DoAction, DoInitAction, a clip made, loaded, removed) and the ActionScript runtime (8.5) |
| `debug_run` | the debug path's run of a scripted player: frames and the gamecode's events by hand (`ZD_FIRE_RUN`) |
| `movie_element` | the interface's movie element operations (`x`, `y`, `xscale`, `yscale`, `rotation`, `visible`, `alpha`, `text`, `frame`, `label`) and a text field's script properties, by instance path: the debug path's `ZD_FIRE_SET` now, the interface's with stage 4 |

The Metal side is `render/metal/fire.mm` (`FirePass`, a `fire::RenderDevice`): the shader table's technique and defines per draw as function constants of `shaders/material/G0/basic_Rendering.metal` (`VS_FireBasicTex`, `VS_FireBasicTexUVGen`, `PS_FireBasicTex`, after the `.fx`), the device's blend states, its sampler table, its stencil chain (with the reference's 0x7F–0xFF cycle and clears), the default white texture, an orthographic projection of the display. `Renderer::setFire` draws a player over every frame, after the post chain and the debug overlays.

### 8.3 Stages

| Stage | What | Status |
|---|---|---|
| 1 | movies, display list, timeline, tessellation, the render device on Metal | done (2026-10-01) |
| 2 | text: HTML, layout, glyph quads from the `.ffd` pages, fonts by language | done, the alignment and wrapping by Flash's rules [I] |
| 3 | ActionScript 2 | done (2026-10-01), 8.5; left: FIRe's native tween (`FireTween`, the credits), `Localizer`'s texts (stage 4's host), script masks (`setMask`, one use), the methods no movie calls |
| 4 | the interface and the HUD's gamecode: the `.fir`'s ten players run with their scripts, advanced and drawn by the manager (`0x62A9A0`, `0x62A6D0`); `abi/fire.h` (`FIRe::FIRe_Interface`: the event call onto `Player::event`, the players' flags, the movie elements through the scripts' display properties); the host's fscommand2 (`ClearCross` for `0x102F33F0`), `Localizer` (`rabbids::FireLocalizer`) and DPS ids (`0x101284C0`); the HUD manager (`0x1012E530`'s slots, `0x10130020`'s flush, `0x1012F200`'s icons, `0x10001E90`'s key names, `0x101990B0`'s platform); retire T23 (1) | to do |
| 5 | gradients (the ramp texture), morph shapes, the GamePad movies into textures, the rest of the HUD | open |

**Stage 3, sized from what the scripts use** (the survey that sized it) [V: an abstract stack walk over every block of the nine movies, nested functions included; the names pushed before GetMember / SetMember / CallMethod]. 710 KB of bytecode, 133,710 instructions (HUD.feu 158 KB, 36,231); 3,029 of HUD.feu's 3,057 frame scripts are just `stop()`.

- **Opcodes**: 53 actions and End. By use: Push (47,963), GetMember (22,489), Pop, CallMethod, SetMember, GetVariable, Not, If, Stop (3,851), StoreRegister, Jump, DefineFunction2 (1,416), Add2, Equals2, NewObject, CallFunction, PushDuplicate, StrictEquals, Return, Subtract, Multiply, Greater, Divide, Less2, ConstantPool, Extends (197), InitObject, Decrement, Increment, InitArray, TypeOf, NewMethod, DefineFunction (111, 98 of them empty), InstanceOf, ToNumber, DefineLocal, GotoFrame, Enumerate2 (for-in), Play, BitRShift, CastOp, BitAnd, Trace, ToString, Delete, GetTime, SetVariable, Modulo, FSCommand2 (7: `"Send"` with ClearCross, CreditsFinished, NotebookPage, NotebookIsFlipping), BitOr, GoToLabel, BitLShift, DefineLocal2. Never: Try / Throw, With, Enumerate, SetTarget, GetURL, Call, WaitForFrame, GotoFrame2, Next / PreviousFrame, Get / SetProperty, Clone / RemoveSprite, the drag ops, SWF 4's string and arithmetic ops, RandomNumber, TargetPath, Delete2, StackSwap, BitXor, BitURShift, ImplementsOp. Push takes every type but float (constant8 45,322, registers 23,066, int 9,503, double 4,848). DefineFunction2 always preloads or suppresses `this`, `arguments` and `super` (`_root` preloaded 232 times, `_global` 2, `_parent` never), at most 25 registers. No clip actions, no buttons.
- **MovieClip**: gotoAndStop (348), gotoAndPlay (83), stop, getNextHighestDepth, attachMovie (36), removeMovieClip, createEmptyMovieClip, getInstanceAtDepth, duplicateMovieClip, setMask (1), swapDepths (1), loadMovie (1), getBytesLoaded; `_visible` (597 sets), `_x`, `_y`, `_width`, `_height`, `_alpha`, `_xscale`, `_yscale`, `_rotation`, `_currentframe`, `_totalframes`, `_parent`, `_url`, `_xmouse` / `_ymouse` (1 each); `onEnterFrame` (42 sets), `onLoad` (1); FIRe's `_fireDPSId` (478 sets). Never: hitTest, getBounds, local / globalToLocal, the drawing API, startDrag, attachBitmap, createTextField.
- **TextField**: htmlText (369 sets), text, autoSize (59), wordWrap, multiline, textWidth (12), textHeight (1), textColor, setTextFormat (18, none in HUD.feu), styleSheet (credits); TextFormat (size, color, leading).
- **Core**: Array (length, join, push, splice, concat, shift, slice, pop, unshift), String (split, substr, indexOf, charAt), Math (floor, sqrt, max, round, random, abs, cos, tan, sin, min, asin, atan2), Object (prototype, registerClass 184, addProperty 84, toString, hasOwnProperty), Function (apply 36, call 8), parseInt (489), ASSetPropFlags (233), isNaN, parseFloat, Boolean(), trace, getTimer, setInterval / clearInterval (credits). Color and Sound only in GreenSock's unused plugins. Never: Key, Mouse, Selection, Date, XML, LoadVars, SharedObject, MovieClipLoader, System, BitmapData, flash.geom; `flash.filters` is referenced by GreenSock's filter plugins only, and FIRe has no filter classes.
- **FIRe's**: `ExtendedEvents` (234 addListener calls; HUD.feu subscribes 60 events), `fscommand2`, `Localizer.getText` (70, none in HUD.feu), `FireTween` (credits), `_fireDPSId`.
- **GreenSock** (TweenLite / TweenMax v12, 53% of HUD.feu's bytecode, 28 classes) needs `getTimer`, a ticker clip made with `createEmptyMovieClip` whose `onEnterFrame` the runtime calls, for-in over `_root` (`_findSubloadedSWF`), `Function.apply`, closures and prototype chains; TweenMax constructs its 17 plugins at load. HUD.feu's 33 tweens animate `_alpha`, `_x`, `_y` with `onComplete`.
- **Size**: the interpreter and its decoder ~1.5k lines, values and conversions ~0.8k, the object model, functions and scopes ~1.5k, the core built-ins ~1.2k, MovieClip ~1.5k, TextField and TextFormat ~0.8k, FIRe's extensions ~0.4k: 7–9k lines; HUD.feu needs about 80% of it.

### 8.4 Looking at a movie

`ZD_FIRE=<movie>[:frame]` (zd_viewer) draws a movie over the frame, `ZD_FIRE_SET` sets movie element properties by instance path, `ZD_FIRE_SOLO` hides everything beside a path, `ZD_FIRE_ADVANCE` / `ZD_FIRE_PLAY` run its clock ([../engine.md](../engine.md), debug variables); `zd_fire --movie <movie> --tree / --draws` prints its display list or its draws. With its scripts: `ZD_FIRE_SCRIPTS=1`, or `ZD_FIRE_RUN="frames N;event NAME ARG,...;..."`, which runs frames and sends the gamecode's events first (`zd_fire --run <movie> --frames N --event NAME ARG... --tree --get PATH.NAME` without a window). The prompt of 7.3 from HUD.feu's own code:

```
ZD_FIRE=HUD ZD_FIRE_RUN="frames 2;event setInitalizeEvent 0,0;event setKeyMappingEvent 2,E;
  event displayActiveTextEvent 1,0,OPEN,,,;frames 20"
```

and by hand, as `Interactions`, `ButtonIcons`, `ControlsPC` and `TextW` leave it at the end of `transIn` (`C` = `mc_cross_hud.cross_hud`, `P` = `C.button_down.mc_pc`; the stage-2 check):

```
ZD_FIRE=HUD ZD_FIRE_SOLO=C ZD_FIRE_SET="C.button_up:visible=0;C.button_left:visible=0;C.button_right:visible=0;
  C.mc_up.txt:text=;C.mc_left.txt:text=;C.mc_right.txt:text=;C.button_down:y=44,alpha=100,frame=1;
  P:y=0,alpha=100,frame=1;P.mc_hold:visible=0,y=9;P.mc_txt1.txt:text=;P.mc_txt2.txt:text=;P.mc_txt3.txt:text=;
  P.mc_txt4.txt:text=;P.mc_txt.txt:wordwrap=0,multiline=0,autosize=center,text=E;
  C.mc_down:y=59.425,alpha=100;C.mc_down.txt:text=OPEN"
```

(the paths written out in full, the line breaks removed). Over the Safe House bedroom door at 1600×900 it lands on the research's mock-up: the cap at the same pixels, E's bright pixels at (799, 694)–(806, 705) against the mock-up's (798, 693)–(805, 704), OPEN's at (782, 734)–(821, 745) against (781, 733)–(821, 744); the glyphs are a pixel lower and 7% larger, the mock-up having assumed a 51.2 px atlas em where the header gives 48.

### 8.5 ActionScript (stage 3)

`engine/src/fire/as/` runs the movies' ActionScript 2: AVM1 bytecode as the public SWF specification lays it out (SWF 5–8), with Flash Player 8's semantics, FIRe's own where they're traced. A player made with scripts has a runtime of its own (FIRe sets one up per player root, `0xAF9170`); its root's first frame runs when it's made, its frames as its clock gives them (8.2), the gamecode's events when they come.

**What FIRe sets up** [V]: `0xAF9170` makes `_global`, `ASnative` and `ASconstructor` (the native tables, `0xAD72F0`: 101 Object, 252 Array, 251 String, 900/901 MovieClip, 104 TextField, 2400 ExtendedEvents…), `NaN`, `Infinity`, FIRe's `fire.utils.Tween` and `FireTween` (`0xB10610`, `0xB10A10`), `Localizer.getText` (`0xB10030`), `Timer.getMicroSec` (`0xB105A0`) and `ASClass.register` (`0xB0FF60`), then runs two SWF files embedded in the exe (`0xAEB700`): an uncompressed SWF 7 at `0xCFE390` (15,567 bytes, one DoAction) and a SWF 8 at `0xD02060` (9,267 bytes: `flash.display.BitmapData` and `flash.geom`), and last flags every `_global` property DontEnum. The first is Flash's bootstrap: `ASSetPropFlags` / `ASSetNative` / `ASSetNativeAccessor` from ASnative 1; each class's prototype methods from their native lists (`ASSetNative(Object.prototype, 101, "6watch,6unwatch,6addProperty,valueOf,toString,hasOwnProperty,6isPrototypeOf,6isPropertyEnumerable")`, the digit the Flash version a method needs), each prototype `ASSetPropFlags(…, null, 3)`; `AsBroadcaster` in script (`addListener` removes then pushes, `removeListener` splices the first `==`); and a `_global.__resolve` that makes the other classes on first use from its `__nameTable` (`Math`, `Sound`, `Color`, `Key` and `ExtendedKey` (the same object), `TextField`, `TextFormat`, `ExtendedEvents`, `Error`…). FIRe's `Number.MIN_VALUE` and `MAX_VALUE` are this bootstrap's, about 1e-13 and 2^47 (the doubles `0x3D3C25C268497682`, `0x42DFFFFFFFFFF900`), not IEEE's. The engine makes the classes at once rather than on first use, which only enumerating `_global` could tell (every one DontEnum either way) [I].

| File | What |
|---|---|
| `value`, `conversions`, `operators` | values; ToNumber, ToString (Flash's number formatting: 15 digits rounded half up on the 16th, exponents outside 1e-5–1e15, after Ruffle's reproduction of it), ToInt32; UTF-8 ↔ UTF-16; Add2, Equals2, StrictEquals, Less2, InstanceOf |
| `gc`, `object`, `array_object`, `super_object` | the heap (marked from the globals, the queue and the display list, swept between frames); objects: properties in creation order with ASSetPropFlags' attributes, virtual ones (`addProperty`), `__proto__` a property, `__resolve`; arrays (`length` and indices as properties); `super` |
| `function`, `scope`, `activation`, `action_names` | functions (natives; DefineFunction / DefineFunction2 with their registers, preloads, closures), the scope chain, the dispatcher (`0xB201F0`'s role) |
| `runtime`, `action_queue`, `timeline_scripts` | the runtime (conversions that call, calls, registered classes, errors, the trace switch); the queued actions; the timelines' scripts and Flash's frame order |
| `stage_object`, `display_bounds` | a clip's or text field's script object: path names, children, display properties; bounds for `_width` / `_height` |
| `extended_events`, `intervals` | FIRe's ExtendedEvents; `setInterval` |
| `builtins/` | one file a class: Object, Function, Array, String, Number, Boolean, Math, the global functions, AsBroadcaster, MovieClip, TextField (and its properties), TextFormat, Error, Color, Sound, FIRe's globals |

**The dispatcher.** Every action of SWF 3–8 and FIRe's FSCommand2 but Try, Throw, With and Call (which no movie has; they stop the block with an error), and GetURL (loading isn't FIRe's). FIRe's own [V, `0xB201F0`]: **Trace is a Pop** (case `0x26` shares `0x17`'s code: nothing is printed); **GetTime** is the wall clock in milliseconds since the movie loaded (`0xB21639`; `zd_fire` and `ZD_FIRE_RUN` use the engine's clock instead, so runs repeat); **FSCommand2** (`0xB1EC10`) pops the count, the command and its arguments and hands them to the host, and answers −1 to `"Send"` (FIRe's command table `0xB00CD0` is Flash Lite's; "send" falls to `0xB01950`'s default). The rest is Flash 8's, Ruffle (MIT) read for the edge cases [I]: SWF 7+ conversions (undefined → NaN, case-sensitive names), the constant pool kept between blocks, DefineFunction2's registers without the global ones beyond them (Flash Player ≤ 10), its preloads in order from register 1 (`this`, `arguments`, `super`, `_root`, `_parent`, `_global`; a root's missing `_parent` shifts `_global` down), the arguments' registers or locals, closures over the scope they were defined in (SWF 6+), a method's prototype depth for `super` (`super.name` read from the level above with the method's `this`; `super(...)` by CallFunction too; its `__constructor__` found without `__resolve`), a function that preloads or suppresses `this` reading its caller's `this` by name, CallFunction's `this` the object the function was found on (a scope's), else the target clip, ImplementsOp's interfaces (their own stored `prototype`s, SWF 7+) followed by InstanceOf, which takes the class's own stored `prototype` and never answers true for a primitive, `_global` without a prototype (it traces `[type Object]`), `Object()` without an argument an object without one too, a getter without a setter on the prototype chain taking an assignment to nowhere, after a call a block stops if its own clip is gone, Enumerate2 the prototypes' names first then the object's from the most recent, StrictEquals true for NaN === NaN, a recursion limit of 256 calls.

**Gotos** [V]: GotoFrame2 (`0xB1F510` → `0xAFCAB0`) makes its frame a string; one that doesn't start with a number may be a path (`"clip:3"`, `0xAFCC00`; not supported: a script error); a whole decimal integer (spaces and a sign before it, wrapping at 32 bits, `0xAF3480`) is the frame, anything else a label (`0xAE64E0`, which compares through `0xB31F00`'s table at `0xD08FA8`: ASCII letters in either case). No frame, or one below 1, does nothing, the clip not even stopped (gotoAndStop(4.123) is a label that isn't there); else the clip stops, goes there (`0xAEC650`; with the scene bias added) and plays for gotoAndPlay. GotoLabel does the same with its label, GotoFrame with its number. A goto past the last frame (`0xAE5E30` seeks to the frame before with actions off, then can't step on) shows the last frame without running its scripts. [I] MovieClip's `gotoAndStop` / `gotoAndPlay` resolve their frame as the action does; the steps between are Flash's (Ruffle's `run_goto`).

**Checked against Flash's own tests.** `zd_fire --run-swf` runs Ruffle's AVM1 test movies, whose expected output is Flash Player's: of 147 picked (the actions, objects, functions, `super`, arrays, strings, gotos, clips and their events), 99 match line for line. What still differs isn't in the nine movies: Try / With / GetURL (`fscommand` by URL, the tests' last line), frame paths, clip actions (`onClipEvent`: no movie has any) and the unload of a clip with an unload handler (none has one), `MovieClipLoader` / `SharedObject` / buttons, the Unicode case tables (FIRe's `toUpperCase` / `toLowerCase` aren't traced; no movie calls them), the string-to-object coercion going through `_global.String`, property recursion guards, the version bits of `ASSetPropFlags` and more of the display list's edge cases (default names after a rewind, clip events' order, `swapDepths` corners).

**The display list's objects.** A clip's or text field's script object answers its own properties first, then `_root`, `_parent`, `_global`, `_level0`, its children by instance name, a text field's own properties (`text`, `htmlText`, `autoSize`, `textWidth`…), then the display properties, which a set reaches when the object has no own property of that name. The display properties [V the table, `0xD05028`, and the getter / setter `0xAF79F0` / `0xAFDFB0`]: Flash's 22 by their GetProperty indices, then FIRe's `_forceframerate`, `_blendmode`, `_fireDPSId` (24: a string registers the object under it with the host, `0xC3A150`; the getter asks the host back) and `_fireRenderOptions`, never case-sensitive. As in Flash [I]: positions kept in whole twips (`_x = 59.425` reads 59.4), `_alpha` the 8.8 alpha multiplier (`_alpha` 13.1 reads 12.890625), `_xscale` / `_yscale` / `_rotation` kept beside the matrix once read, a transform set by a script freezing the object against its timeline's PlaceObject tags, a text field's `_width` / `_height` resizing its rectangle (from its auto-sized one) rather than scaling its text, unnamed clips and text fields named `instance1`, `instance2`… in the order they're made, a script's depth d kept at d + 16384, `removeMovieClip` only above 16384.

**A frame** [V the steps, `0xAF5620`]: FIRe walks its timelines (the player's list at `+0x5B4`, linked by `+0x6C`) and for each (`0xAE51E0`) first dispatches its clip's enterFrame (`0xB40BA0` with event 2, once a frame: its `onClipEvent` code and its `onEnterFrame` method queued through `0xADF070`; only while the clip's flag `+0x88` bit 15 is set: on when the clip is made, `0xAE0DF6`, and when a script sets its `onEnterFrame`, `0xAEDF9D`, off after a frame that finds no handler), then runs its next frame (`0xAE5E30`: the frame's tags, a DoAction queued, `0xAEB520`, a DoInitAction on the init list, `0xAE4670`); then the init list is put ahead of the action list (`0xADF030`) and the actions run (`0xB22D00` → `0xB201F0`). [I] As in Flash 8 (Ruffle's AVM1 execution list): the timelines from the most recently made clip; a placed clip gets its script object with its symbol's registered class as prototype, runs its first frame at once and queues its constructor, which runs before the frame's other actions; a removed clip queues its `onUnload`, its children's first; a clip's actions are skipped once it's gone (but unloads); actions queue more as they run. A clip a script makes (`attachMovie`, `createEmptyMovieClip`, `duplicateMovieClip`) runs its first frame, takes its init object and runs its constructor at once. A frame's DoInitActions run once each, before its other tags (FIRe's run from the init list, before the frame's actions: the same order for what they define). The timers (`setInterval`, credits only) run before the clips.

**ExtendedEvents** [V]: the bootstrap makes `_global.ExtendedEvents` an empty object, calls ASnative(2400, 256) once (`0xB0F7E0` → `0xB0FCC0`: the dispatcher's two lists) and gives it a `__resolve(name)` that sets `ExtendedEvents[name] = {}` and calls ASnative(2400, 0) with the name (`0xB0F380`): a name not yet registered gets its record and its event object's `addListener` and `removeListener` (flags 7), natives bound to the record (`0xB0F600`; the bootstrap's `ASSetPropFlags(ExtendedEvents.__resolve, null, 7)` flags the function's own properties, so `__resolve` stays enumerable). `addListener(o)` (`0xB0F580` → `0xB0F4E0`) adds the record and the object to the dispatcher's list once (a second add changes nothing) and counts the record's listeners; `removeListener` (`0xB0FD90`) drops the entry and, at no listeners, deletes `ExtendedEvents[name]` (`0xB0FF00`) and frees the record. The interface's event call (`0x6E5540` → `0xAB2A80` → `0xAD27A0`, refused while a player already runs one, → `0xB0FA70`) finds the record by name (`0xB0F890`) and, for each list entry up to the count at the start, makes an onEvent action (type `0xF011`) with the arguments as strings and runs it at once when no script is running (`0xAF2050` → `0xAF4400`; else it's queued): `listener.onEvent(arg, ...)` (`0xB0F8E0`). [I] What the handlers queue (a goto's frame scripts) runs before the call returns. HUD.feu listens to 60 events, the nine movies to 234.

**The nine movies run** (`zd_fire --run-all 300`, the regression's `fire_run_all`): all load and run 300 frames without a script error, listening to 60 (HUD), 33 (HUD_ASYMETRIC), 31 (HUD_COMMANDER), 36 (HUD_DRC_APPLICATION), 37 (HUD_MENU), 10 (HUD_MENU_COMMANDER), 15 (HUD_ONLINE_DRC), 4 (HUD_ONLINE_TV) and 8 (HUD_VIDEO) events. HUD.feu's scripts leave every element hidden until the gamecode's events show them; GreenSock's ticker is `_root._gsAnimation12_1_3` at depth 999, its `onEnterFrame` driving TweenLite on getTimer (the prompt, 7.3).

**Left** (each logged as a script error if a movie reaches it): FIRe's native tween (`FireTween`, `fire.utils.Tween`: the credits), `Localizer.getText`'s texts (the host's, stage 4), `ASClass.register`, script masks (`setMask`, drawn as no mask), the MovieClip methods no movie calls (`hitTest`, `getBounds`, `localToGlobal`, the drawing API, `createTextField`, `loadMovie`…), TextField's character methods; `sort` / `sortOn` are plain stable sorts. `htmlText` reads back as it was set, not regenerated from the formats [I]; formats set by `setTextFormat` cover the whole text [I].

## 9. Open questions

1. ~~How the stage maps to the window~~: showAll, centred, no safe area; after the post chain; no colour-space conversion (2.4). Open: whether the post chain's output is the back buffer.
2. ~~FIRe's clock~~: the engine's dt summed, a frame each 33 ms at most once a tick (8.2); `getTimer` is the wall clock (7.2). Open: whether the players' flag bit 0 (dt every update rather than only on displayed frames, `0x628990`) is the `.fir`'s 0x137.
3. Whether FIRe draws a bitmap at its tag's size or its texture's: the UVs divide by the fill object's `+0x48` / `+0x4A` (`0xB3BE40`), most likely the tag's (PCHELP_Standard's 32×32 texture over 33×33 px) [I]. ~~How it samples~~: bilinear for every bitmap of ZOMBI's players (2.4).
4. The `.ffd` header's byte 0 (9) and hash, the atlas em (48 px [I], 2.2), the `.ffd` font class and its loader; the `.fir`'s constants (`0x137`, 1, the flags 0x20 values, screen 1).
5. The text entry's `+0x3C` field that makes a callback drop its button (`0x10010C50`).
6. Whether a keyboard player in the campaign can ever be type 5 (`0x1019CD10` switches to 5 only when `io::Interface` vt+`0x10` returns 1, which the exe's `0xBA0970` never does: 2 or 3).
7. The asymmetric multiplayer's keyboard player: its E prompt goes to `MessageBase` with button 5, whose key is `_controls[5]`, which no `setKeyMappingEvent` to player 4 sets (only 1, 2, 4, 7), so the cap would read "5" [I: not checked in the game; multiplayer isn't in scope].
8. ~~Whether FIRe draws PlaceObject3's filters~~: no filter code reaches the device (`_fireRenderOptions` only reaches the stub hooks vt+`0x44` / `0x48`) [I].
9. The lines' alignment (`0xB11930`) and wrapping, `autoSize`, the stroke (fill kind 3), the gradient ramp's image (the host factory `0xAB3880`), the text quads' x clip and when it applies, the font's `+0x4E` (state `+0x2F`, which stops the colour's CPU multiply for text).
10. The ActionScript runtime's untraced parts (8.5): the order of the timelines in `0xAF5620`'s list (`+0x5B4`) and where a new clip enters it, how a timeline-placed clip's constructor is queued, what a "Send" fscommand2 hands the host before `0xB00FC0` answers −1, what `_fireDPSId`'s host registry (`0xC3A150`, `0xAC3610`) is for (the DLL makes objects for such ids, `0x101284C0`: the crosshairs `viseur0` / `viseur1`, `viseur_wiiMote_1` / `_2`, the menus' `dps_mainmenu_popup_left`…), `Localizer`'s host call (`0xB079D0`), FIRe's native tween (`0xB10610`), the "Startup" event `0xAF5620` sends through ExtendedEvents on a player's first frame when the host's flags 0x10 and 0x40 are set.
