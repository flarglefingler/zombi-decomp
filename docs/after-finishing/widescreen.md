# Widescreen: the picture fills the window

Status: built on `enhancements` (2026-12-07), behind the setting **Aspect: Letterbox (classic) / Fill**, `Fill` the default there. A plan and its record, not a specification of the original: the original draws a 16:9 picture centred in any window and clears the rest; [formats/postprocess.md](../formats/postprocess.md) (The game's viewport in the window) and [deviations.md](../deviations.md) T313 describe what retail does and what the faithful line mirrors. This file is the survey of where the 16:9 lives in the code, the design that replaces it under `Fill`, and what was checked. Deviations: T650 and the rows after it in [deviations.md](../deviations.md).

Ghidra was not reachable while this was written (`http://127.0.0.1:8089` gave no answer), so nothing here is newly traced: the exe facts are the ones [formats/postprocess.md](../formats/postprocess.md) and [formats/fire.md](../formats/fire.md) already hold (`[V]` there), the rest is read from our code and the movies' data (`python -m zombi.feu`).

## 1. Survey: where the 16:9 lives

### 1.1 Window, back buffer, viewport

| What | Where | Fact |
|---|---|---|
| The window | `Host/Platform/MacOS/App.mm` (SDL3 window, `CAMetalLayer`) | Resizable; the drawable's size is handed to `AppHandler::render(commandBuffer, pass, width, height)` every frame, so the renderer always knows the real size. Offscreen runs (`--screenshot --size WxH`) take the same path with a texture of that size. |
| The game's viewport | `LyN/Camera/View.cpp` `displayViewport` (`0x48D2D0`), `ratioAspect` (`0x48D240`) | The window letterboxed or pillarboxed to the ratio the gamecode set (`K3D_RatioSet(3)`: 16:9) and centred. Ratio 0 ("free") is the whole window. |
| The bars | `Host/Render/Metal/Renderer.mm` `encode` (`boxed`, `viewportTarget`, the `viewportPass` and `gammaViewportPass`) | The whole frame is drawn at the viewport's size into a target, then set into the window over black (the retail bars are black, T313 (2)). |
| The target size | `Renderer::Impl::frameTargetSize`, `encode` | `width`, `height` become the viewport's size and every pass below sizes from them: G-buffer, lights, post chain, FIRe, STR. |
| The pointer | `LyN/Input/Input.cpp` `pointerInWindow` (`0x45EB30`, `0x45EE70`), fed by `App.mm` | Normalised to the 16:9 rectangle centred in the window (a cursor in a bar reads below 0 or above 1). |
| Debug text | `Host/DebugFeatures/DebugFeatures.cpp` | Lines are fractions of the viewport. |

Everything after the target size is chosen is already resolution- and aspect-agnostic: the retail game runs at any `W x H` and the passes size from the target. That is the reason the 3D part of `Fill` is cheap and the work is in the 2D.

### 1.2 What assumes a shape

| Part | Where | Assumption | Under `Fill` |
|---|---|---|---|
| 3D projection | `Host/Render/FrameSubmission.h` `Camera::projection`, `Renderer::Impl::encodeView`/`encodeScene` (`aspect` = the target's) | vertical field of view from the view's focal, aspect from the target; nothing fixed at 16:9 | Window-sized target: wider windows widen the picture (Hor+) with no change; taller ones need the field widened (4.2) |
| Item view distances | `Renderer.mm` `encodeScene` (`itemViewScale`: the smaller of `_11` and `_22`, `0x47C7B0`) | `_11 = cot(f/2) / aspect` is the smaller one in any window wider than 1:1, so a wider aspect would pull every prop's authored view distance in | Computed as if 16:9 (the retail picture), 4.3 |
| LOD levels | `Renderer.mm` `encodeView` (`viewFovY`), `Scene.cpp` `updateLods` | measured with the camera's field | The game's own focal, 4.3 |
| AO, bloom, flare, DOF, TAA, shafts | `AmbientOcclusionBloom.mm`, `PostProcessing.mm`, `PostEffects.mm` | per-texel or from the target's aspect: `AO` scales y by the aspect, bloom's taps are in texels with the settings' own aspect factor | nothing to change |
| Shadows, lights, tiles | `Shadows.mm`, `Lights.mm` | from the camera and the target size | nothing to change |
| The cinematic bars | `PostProcessing.mm` `encodeBorder` (`0x4B8F70`) | two bars, each a fraction of the *height* | bars measured on the safe area's height (4.4) |
| The post chain's own letterbox | exe `0x4B9120` (fire.md / postprocess.md) | bars a target wider than 16:9; draws nothing at ratio 3 | not implemented here, nothing to do |
| Videos and the boot image | `UserInterface.mm` `encodeFullScreenVideo`, `encodeBootImage` | the clip fitted inside the target at its own aspect, black around | with a window-sized target they pillarbox or letterbox by themselves |
| FIRe (HUD, menus, GamePad screens) | `LyN/FIRe/Draw.cpp` `fireDisplaySize` (`0x4C1620`: ratio 3 is **800 x 450**), `stageMatrix` (`0xADF8F0`), `Host/Render/Metal/UserInterface.mm` `FirePass::encode`/`flush` (`0x4C0800`) | the stage is show-all fitted into an 800x450 display, which is stretched over the view's rectangle; nothing is drawn outside it | 4.5 |
| STR (2D text, the menu cursor, the sonar's dots) | `UserInterface.mm` `encodeStr` | laid out and placed in fractions of the view's rectangle | 4.6 |
| 2D from 3D | `LyN/Camera/View.cpp` `CAM_View3Dto2D` (`0x649DF0`, `0x48C7A0`), `CAM_View2Dto3D`, `View3Dto2DRect` | vertical focal over a fixed 1280x720 logical display (view 1: 854x480): results are 0..1 across the **16:9 viewport** | unchanged: they are fractions of the safe area, which is exactly what the HUD's 1280x720 stage needs (4.7) |
| The minimap's picture in picture | `Viewer.cpp` `pcPlayerDisplays`, `Renderer.mm` `encodeDisplayView`, `Camera/View.cpp` `viewRect`/`viewProjection` (`0x48CDA0`, `0x48C9F0`) | the view's rectangle (0.68, 0.68, 0.28, 0.28) of the 16:9 viewport; its FIRe player and STR viewport 1 in the same rectangle | the rectangle moves with its screen corner (4.8) |
| Menus' pointer | `MenuControls.cpp` (`mousePosition`), `GameFlowSession.cpp` (touch) | fractions of the 16:9 rectangle | unchanged, and right under `Fill` because the menus stay in that rectangle (4.9) |
| Gamma ramp | `Renderer.mm` `encode` (`gammaTarget`) | one target of the frame's size | window-sized |

### 1.3 The HUD movies

The nine movies are loaded by the `.fir` manager; each is an SWF with FIRe's tags. Every movie's scale mode is show-all (`0xAF16EF`, `fire.md` 2.4): the stage is fitted into the 800x450 display, centred, and **no movie has safe-frame or resize handling** (no `Stage.onResize`; the exe never resizes a movie). So retail's HUD is exact at 16:9 and every other shape is a bar.

The movies place their elements on the root's timeline, by instance name, at fixed stage positions (`python -m zombi.feu <key> --tree`). HUD.feu (`44D01C30`, 1280x720) has about 30 root children; those that matter for edges (stage x, y of their origin):

| Instance | Place | Edge it belongs to |
|---|---|---|
| `mc_XP_Bar` (57, 542), `mc_levelNr_player` (85, 619), `mc_logLoot` (57, 500), `mc_logInfoMessage` (63, 123), `mc_CCTV_Log` (25, 456), `mc_missionRecap` (171, 112) | left | left (and bottom for the first four) |
| `mc_Weapon` (1257, 625), `mc_skip` (1121, 601), `mc_infoscore` (1278, 142), `mc_rebirth_message` (1011, 335), `mc_ammo` (1071, 63), `mc_battery` (1117, 38) | right | right |
| `mc_healthBar` (711, 38, rotated) | top | top |
| `mc_hit` (640, 360) | the hit flash | covers the whole window (stretched) |
| `mc_sniper_scope` (640, 360) | the scope's black surround | covers the whole window without stretching |
| `mc_sniper/mc_X2` (0, 138), `mc_sniper/mc_X4` (1214, 155) | the zoom labels | left, right |
| `mc_scanner`, `mc_Viseur*`, `mc_Title`, `mc_base_message`, `mc_cross_hud`, `mc_new_area`, `mc_tuto_popup` | centre | centre |

HUD_MENU (`6E000CD9`): `mc_MenuChoose` (640, 360, the pause and main menus; its children, which the table names too: `instance93`, the grey wall behind the pause menu, `mc_description_bg` and `mc_buttons_bg`, the two bands across the screen), `mc_DeadScreen`, `mc_loading` (0, 0: the "Loading..." box, at the top right of the stage), `mc_popup`, `mc_credits_container`, `mc_Leaderboard`, `mc_gamma_pic`. HUD_VIDEO (`6E001D80`): `mc_skip_button` (1012, 566: right), `mc_subtitle` (114, 599), `mc_saving` (the saving icon, top left). The GamePad screens (`HUD_DRC_APPLICATION`, 854x480: the inventory, the map, the notebook, the scanner's pad) are drawn full screen on the PC's TV.

The front end's backdrop is the 3D scene (`09_Test_Menu_CINE`, rendered by the game's own camera), so it fills a wider target by itself. The pause menu's is not: it is the movie's own picture (`instance93`) over the paused level, so under `Fill` it has to be scaled out (4.5).

### 1.4 What is not a problem

Per-texel post effects, shadow cascades, light tiles, SSAO, DOF, motion blur (no velocity buffer is aspect-bound), the scanner's fullscreen colour (a fullscreen quad), bloom and lens flare (the flare takes the target's aspect), particles and the renderer's culling (frustum from the camera and aspect).

## 2. The setting

`Aspect: Letterbox (classic) / Fill`. Letterbox is the faithful line, bit for bit; Fill is the default on `enhancements`.

- The build's default (the CMake option `-DZD_ASPECT_DEFAULT=fill|letterbox`, `fill` unless set; `Host::Render::kDefaultAspectMode`) is the mode of a run that none of the three below sets. There is no in-game page: a build chooses the starting mode, the user's `aspect.cfg` and the console's `aspect` command change it per machine.
- `ZD_AspectMode`, read once through `Gear::switchGet("ZD_ASPECT")`: `letterbox` or `fill` (anything else is Fill with a warning).
- Else `aspect.cfg` in the config folder (`ZD_CONFIG_DIR`, else the OS's folder): one word.
- Else Fill.
- Live: the developer console's `aspect [letterbox|fill]` (changes the mode for the next frame and writes `aspect.cfg`), and `Host::Render::aspectModeSet`. The swapchain never changes: Fill and Letterbox are both a drawable of the window's size, so the switch needs no new targets beyond the ones the size change makes.

At a 16:9 window the two modes are pixel-identical: the safe area is the whole window and there is nothing outside it. The regress baselines are made with Letterbox; the regress runner exports `ZD_ASPECT=letterbox` for the existing cases that render other shapes, and the new `widescreen_*` cases name Fill.

## 3. Terms

- **Real viewport**: the whole drawable, `windowWidth x windowHeight`.
- **Safe area**: the largest centred 16:9 rectangle inside the real viewport, the rectangle retail draws everything into (`displayViewport`). In a 16:9 window it is the real viewport.
- **Margins**: what the real viewport has outside the safe area on each side, in pixels.
- **Anchor**: the edge of the real viewport that a HUD element keeps its distance to (left, right, top, bottom) instead of to the safe area.

One accessor, `Host::Render::screenLayout(windowWidth, windowHeight)` (`Host/Render/ScreenLayout.h`), gives the safe area, the margins, `fill`, the field of view and the mapping of a safe-area fraction to the window. Everything below is written against it, and the co-op branch's name tags use the same accessor (`ScreenLayout::worldToWindow`).

## 4. Design

### 4.1 One layout, three kinds of draw

1. **3D** draws into the whole real viewport.
2. **Centred 2D** (menus, the pause and inventory screens, subtitles, STR text, cinematics' stage) draws in the safe area exactly as retail does: the same display, the same scale, centred.
3. **Edge 2D** (the HUD's gauges, messages, the minimap's picture in picture) is drawn in the safe area's coordinates but moved by the margin of the edge it belongs to.

### 4.2 The field of view

The retail picture is the safe area. Its vertical field is the view's focal (`CAM_ViewFocalSet`). For the real viewport of height `H` with the safe area of height `Hs = min(H, W x 9 / 16)`:

    tan(fovY' / 2) = tan(fovY / 2) x H / Hs

So a wider window keeps the vertical field (**Hor+**): the safe area shows the retail picture and the sides show more of the world. A taller window (16:10, 4:3, 5:4) widens the vertical field instead and keeps the retail picture's horizontal extent (the safe area is full width and its middle shows exactly the retail picture). `[I]`: the exe has no such mode. `Camera::gameFovY` keeps the focal the game set for the things that must not change with the window (3, below).

### 4.3 Things that keep the game's numbers

The item view distance scale (`encodeScene`: `itemViewScale`) and the LOD measure (`viewFovY`) are computed from the game's own focal and 16:9, so a window's shape changes neither what is culled by distance nor which LOD shows (`Camera::gameFovY`). The pointer and `CAM_View3Dto2D` stay in fractions of the safe area.

### 4.4 The cinematic bars

`encodeBorder`: each bar is `fraction x Hs` high, from the real viewport's top and bottom edge outwards: the bar covers everything above the safe area's first `fraction` of rows, so the cinematic keeps retail's aspect and the rest of the window is black.

### 4.5 FIRe

The display stays 800x450 (`0x4C1620`) stretched over the **safe area**, so the stage fits exactly as in retail and nothing moves. What changes:

- The scissor of an anchored draw is the real viewport, not the display's rectangle (the others keep the display's): only the elements the table names reach outside the safe area, so what a movie parks off the stage (the menu's lists sit at x = -1600) never shows in the margins.
- Each draw carries the anchor of the element it belongs to (`DrawState::anchor`, set by `Draw.cpp` from `FIRe/EdgeAnchors.cpp`: the table of instance names, looked up for the root's children and their children, 1.3). At replay, `EdgeShiftDevice` (`FIRe/EdgeShift.cpp`) changes a draw's matrix by the margin of its anchor in display pixels (`margin x 800 / safe width`): Left, Right, Top, Bottom and the corners move it; `Cover` stretches the display's rectangle over the real viewport; `SpanX` does so sideways only (the menus' bands); `Backdrop` scales about the centre by the larger of the two ratios (a picture covers the window without being stretched: the pause wall, the scope's surround).
- A movie or an element with no entry (the GamePad screens, the menus' lists) is centred: nothing moves, nothing is stretched, and what lies outside the safe area is the 3D scene.

### 4.6 STR

`encodeStr`: the layout takes the safe area's size, the origin is the safe area's, the scissor is the real viewport, so the menu pointer (STR's `+`) follows the pointer fractions out of the safe area.

### 4.7 2D from 3D

`CAM_View3Dto2D` is not touched: it gives fractions of the safe area, and the gamecode places the HUD's markers with them in stage coordinates. A point in the side margins reads as off screen (below 0 or above 1) to the gamecode, which is what it does at retail. `ScreenLayout::worldToWindow` (for the co-op name tags) projects a world point through the real camera into window pixels and the safe area's fraction.

### 4.8 The minimap

The view's rectangle `(0.68, 0.68, 0.28, 0.28)` is mapped from the safe area to the window and moved by the margin of the corner it is nearest to, both for its 3D view and its FIRe and STR layers.

### 4.9 Menus

The main menu, the pause menu and every GamePad screen stay centred in the safe area (the menus' hit tests are fractions of it and do not change). The front end's backdrop is the 3D scene, which fills the window; the pause menu's wall and the two bands of the menus are scaled out as in 4.5. The "Loading..." box is at the window's top right corner. The pointer (STR's `+`) follows the pointer's fractions of the safe area out into the margins, since STR draws with the real viewport's scissor.

## 5. What was built

The code, in the order a frame meets it:

- `Host/Render/ScreenLayout.{h,cpp}`: the mode (`aspectMode`, default Fill), the layout of a window (`screenLayout`: safe area, margins, `fill`), `fovY` and `cameraFor` (4.2), `mapRect` (4.8), and the accessors for 2D from 3D (`worldToWindow`, `windowToSafe`, `safeToWindow`) the co-op name tags use.
- `Host/Render/Metal/Renderer.mm` `encode`: under Fill the frame target, the post chain, the gamma ramp and the displays' targets are the window's; the camera is `layout.cameraFor(gameCamera)`; `frameTargetSize` gives the window size; the TV displays go through `mapRect`; the main FIRe players and STR are drawn into the safe area's rectangle with the margins; `Camera::gameFovY` and `gameAspect` keep the item view distances and the LOD measure at the game's numbers (4.3). The Letterbox path is the old one, untouched (`boxed`, `viewportTarget`).
- `PostProcessing.mm` `encodeBorder`: the cinematic bars on the safe height (4.4); with Letterbox's arguments the same pixels as before.
- `LyN/FIRe/EdgeAnchors.{h,cpp}`, `EdgeShift.{h,cpp}`, `Draw.cpp` (`AnchorTagDevice` in front of the device in `drawPlayer`): the tagging and the moving of the draws (4.5). `Host/Render/Metal/UserInterface.{h,mm}`: `FirePass::encode(..., margins)` and the wide scissor; `encodeStr(..., layoutSize, scissor)`.
- `Host/App/AspectSetting.{h,cpp}`, `Main.cpp`, `Console/ConsoleCommands.cpp`: `ZD_ASPECT`, `aspect.cfg` (read by the windowed game only: the offline runs read the variable alone, so a player's file never changes a render), the console's `aspect [letterbox|fill]`, which applies at the next frame and writes the file (unless `ZD_ASPECT` fixed the run's mode).
- `ZD_ASPECT` is in the switch table and `docs/debug_switches.md`; the new names are in `docs/names.csv`; the deviations are T650 to T653 in `docs/deviations.md`.

To try it live (own save and config folders; another size is `--size WxH`, or drag the window):

    ZD_SAVE_DIR=/tmp/zd-wide ZD_CONFIG_DIR=/tmp/zd-wide/config ZD_ASPECT=fill ZD_CONSOLE=1 engine/build-wide/ZOMBI.app/Contents/MacOS/ZOMBI --size 2560x1080

(`ZD_ASPECT=letterbox` is the classic picture; with the console open, `aspect fill` and `aspect letterbox` switch it live).

## 6. What was checked

Offscreen renders (no window, no audio) with Fill at 16:9, 16:10 (1440x900), 21:9 (2560x1080), 32:9 (3840x1080) and 4:3 (1024x768), looked at and iterated: the HUD view (health bar top centre, the text centred, the damage overlay and post chain over the whole window), the front-end menu (the 3D backdrop fills, the bands span the window, the cursor sits where the pointer's fractions put it: `pointer=0.3,0.55` is at (894, 586) of 2560x1080), the pause menu (the wall covers the window, the bands span, the list is centred), the inventory (the pad's list on the left edge, the panel centred), the minimap (the picture in picture in the bottom right corner of the window, 21:9 and 4:3), the scanner (its frame and range scale centred, the camera icon out at the top right edge), the lockpick screen (the red cross at the pointer's fractions), a cinematic frame (the bars measured on the safe height; at 4:3 they also take what is above and below it) and the Remington's scope (the circle round, the crosshair and the surround out to the window's edges). The regress has them as `widescreen_*` cases (no baseline until a later `--update`).

- At 16:9 Fill and Letterbox are pixel-identical. The five existing cases that render other shapes (`ui_pause_tall`, `ui_pause_wide`, `view_viewport_tall`, `view_viewport_wide`, `minimap_pip_tall`) are pinned to `ZD_ASPECT=letterbox` in `tools/regress.sh` and come out identical to their baselines.
- The pointer and `CAM_View3Dto2D` are not touched, so the menus', the inventory's and the lockpick's hit tests are the retail fractions of the safe area by construction; what was looked at is that the drawn cursor and the lockpick's pointer land on those fractions at 21:9.
- Letterbox code paths are the old ones, so `tools/cleanup_fingerprint.py` was not asked.

## 7. Not done / open

- **Ghidra was not reachable**: nothing here is newly traced; the field of view for a taller window, the anchors and the pause wall's scaling are `[I]`.
- **Not rendered**: the dead screen, the credits, the leaderboard, the loading box and the popup were not looked at at the wide shapes (the loading box is anchored to the top right by its instance name, the others are centred by default). Only the HUD's side elements seen in the renders above were seen in place.
- **Videos** (Bink) and the boot image fit inside the window-sized target and pillarbox or letterbox in black by themselves; checked by reading, not rendered.
- **A live resize** (dragging the window, full screen) applies Fill at the next frame because every target follows the drawable's size; this was not exercised on a live window in this work (the offline runs have a fixed size). Both modes use the same drawable, so no swapchain change is involved.
- **The field is Hor+ with no cap**: a very wide window shows a strongly stretched edge of the picture; a limit (as many ports have) is a choice for the maintainer.
- **No in-game settings page**: the setting is the environment variable, `aspect.cfg` and the console's `aspect` command; the game's own options menu is the DLL's and was left alone.
- **The pause wall at 32:9** is scaled 3x about its centre (the texture is soft); a tiled or other treatment is a matter of taste.
- The 'Window aspect' row of [enhancements.md](enhancements.md) and T313 point here.
