# The developer console

ZOMBI.app's Source-style console: our tool, not the game's (the retail ZOMBI has no console). It lives in `engine/src/host/devconsole/` and builds into ZOMBI only, never into the engine library or `librabbids.dylib`. With nothing set, it changes nothing the viewer draws or prints: `tools/regress.sh` against baselines from the build before it (2026-10-02) passes with all 52 renders at 0 pixels differing (largest difference 0) and all 99 texts identical.

## The window

` (backtick; ~ on keyboards that need Shift, or any layout's key that types either) opens and closes it: a translucent black bar that drops from the top of the frame, `con_height` of its height (0.4), with the scrollback above an input line. While it's open the viewer gets no input (the game runs on, the player standing still, the free camera still) and the mouse is released; closing it gives both back. Esc closes it too.

What's typed comes through the platform's text input (SDL's, on only while the window is open), so dead keys and input methods work: é from a dead ´ then e, or an input method's candidates. What an input method or a dead key is still composing shows at the caret, underlined, until it's typed. On a layout where ` itself is a dead key, the input method takes it while the window is open, so it doesn't close it there: Esc does. The keys below are the key presses the platform hands the console before the game (`AppHandler::keyPress`).

| Key | What |
|---|---|
| Return | runs the line |
| Tab | completes the name being typed, or a command's argument (`map`'s level states, `give`'s weapons, a variable's 0 and 1, the names `help`, `toggle` and `reset` take); several candidates extend the word to what they share and are listed |
| Up, Down | the history (kept between runs in the config folder's `console_history.txt`, 500 lines) |
| Left, Right, Home, End, Ctrl+A, Ctrl+E | move the caret |
| Backspace, Delete, Ctrl+U, Cmd+Backspace | erase (Ctrl+U and Cmd+Backspace the whole line) |
| PageUp, PageDown, the wheel; Cmd+Up, Cmd+Down | scroll the scrollback; to its top and bottom |
| Cmd+V | pastes (line ends become `;`) |
| Cmd+C, Cmd+Shift+C | copies the input line; the whole scrollback |
| Ctrl+L | empties the scrollback (`clear`) |

The text is our own overlay, not the game's FIRe HUD: SF Mono (the system's monospace font, `con_font` points, 13) drawn once by CoreText into a glyph atlas (ASCII, Latin-1 and the symbols the log prints; others show as `?`), and the frame's rectangles and glyphs blended over the finished frame by a small Metal pipeline compiled from source when first drawn (`text_renderer.mm`), so nothing of ours goes into the game-mirrored `shaders/` folder. The renderer calls it after FIRe's draw through `render::Renderer::setOverlay`, in the live window and in offscreen runs alike; with the window closed it encodes nothing. Warnings show in yellow, errors in red, the lines run in blue.

Variables: `con_open` (1 opens it: `+con_open 1` shows it in an offscreen render), `con_height`, `con_font`.

## The overlay

`dev_overlay` selects a host-only debugging view. It defaults to `0` (off), draws
plain monospace text over the finished frame. `dev_overlay_scale` changes its size
(default 1, range 0.5–2, relative to 13-point text), independently of `con_font`.
Panels clip to the window and sit below the open console.

| Mode | Contents |
| --- | --- |
| `0` | Off. |
| `1` | Build only: `ZOMBI <commit> <date>`, with `+changes` for a dirty build. |
| `2` | The existing player/world status listed below. |
| `3` | Status, frame-time history, CPU timings when enabled, scene counts, render switches and the last four console warnings/errors. |
| `4` | Status and projected zombie labels, including through walls. |
| `5` | Mode 3 diagnostics and mode 4 labels together. |

The numbered presets still work. To select only the groups you need, use a
comma-separated list (case-insensitive; whitespace around names is allowed):

```text
dev_overlay "info,profiler"
dev_overlay "profiler,zombinfo"
dev_overlay_scale 0.75
```

| Group | Contents |
| --- | --- |
| `build` | Build stamp only. |
| `info` | Build and player/world status (mode 2). |
| `scene` | Loaded scene counts, camera/FOV, sectors and render switches. |
| `profiler` | Frame intervals/graph and CPU timings. |
| `logs` | Last four console warnings/errors. |
| `zombinfo` | Projected zombie labels. |
| `all`, `off` | Every group (mode 5), or none (mode 0); used alone. |

Unknown names and empty list entries are rejected without changing the current
selection. Duplicate groups are harmless. `reset dev_overlay` switches it off.

Mode 2 retains:

- the build: `ZOMBI <commit> <its date>`, with `+changes` when tracked files differed from the commit. `build_info.cmake` runs at every build and rewrites `build/devconsole_generated/devconsole/build_info_generated.h` only when that changed, so only `build_info.cpp` recompiles; the console's window shows it at its bottom right too;
- the frame rate and frame time (the live window's, smoothed over about 20 frames; an offscreen render has none);
- the level state (`--wog`'s, or `--map`'s text);
- in play, the player's feet, yaw (the sight's, degrees from +X) and pitch; its behaviour (the actor controller's leaf state, as the headless mode's table has it, and the running behaviours); its health and maximum and stamina; the weapon in use (its entity's object) with a fire-arm's clip, capacity and reserve. Flying, the free camera's position, yaw and pitch, then the viewer's status line, one part per line (what the window title showed until 2026-10-02, when the window became just "ZOMBI"): the draws, the camera as `--camera` takes it (so a view can be reproduced), the speed, the camera's sector and how many it sees, the sound areas;
- the zombies: the spawners' living and dead zombies, and the enemy manager's awake ragdolls and their cap (read four times a second: the list holds every spawner);
- the game time (TIME's clock), and the timescale when it isn't 1.

The `profiler` group (modes 3 and 5) keeps the latest 240 live frame intervals while selected: average, p95,
maximum and a graph with a 16.67 ms guide. The graph caps at 100 ms; the numeric
maximum remains uncapped. These are real, unscaled intervals including waiting
and vsync, **not GPU timings**. Offscreen captures report no live samples.
Launch with `ZD_CPU_PROFILE=1` to add the existing profiler's last completed
frame (update, object pass, MOTION, FIRe, sound mixer, render encoding, drawable
wait and event pumping). Those scopes overlap and must not be summed. `profile 1`
still reports GPU pass timings to the console. Scene parts/lights/sound sources
are loaded inventory counts, not visible draw counts or playing voices. Warnings
are retained console messages, not necessarily errors in the current area.

The `zombinfo` group (modes 4 and 5) samples the existing zombie tools ABI every rendered frame so labels follow the current pose. Labels show
spawner name, distance, health, brain/behaviour IDs, wanted/node animation actions,
path outcome/crossing state, actor/puppet apply flags, current target and movement speed. IDs are the raw tools
values (`-1` means absent where defined by that field). The debug anchor is two
metres above the puppet's feet; it is not a head-bone query. Labels show through
walls. A host-only one-metre-radius bound centred one metre above the feet
rejects bodies outside the view before laying out their labels.
Visible labels retain priority; newly visible ones are considered nearest first.
Each frame places the label directly above its projected world anchor. Overlapping
labels are omitted, never moved into another screen-space slot. Labels that would
cross the screen boundary are omitted too, so they cannot slide away from the
anchor at the edges. No screen-position offset is cached.
`dev_entity_lines 1` enables thin lines to the anchors (off by default). Text widths retain their maximum while visible so
changing values do not keep rearranging labels. Every selected panel is reserved
when placing labels. If no free space remains, excess labels are omitted.
`dev_entity_distance` defaults to 40 metres (1–500), with a one-metre exit margin
for a visible label; `dev_entity_limit` defaults to 12 (1–64). Only display values
and opaque identity numbers are cached, never dereferenced object pointers.
Placement expires when a label leaves the view; area, group and font-size changes clear it too.
Mode 4 uses compact status; mode 5 also draws the performance panels.

The values come through what the play session already exposes (`zd_PlayerState`, `zd_ZombieState` from the tools' interface, the puppet's matrix, the engine's objects' names and TIME), never the gamecode's internals.

Checks (2026-10-13): the viewer builds; the default-off `ui_pause_cursor`
regression matches its starting build exactly. Offscreen status/entity captures
and a live CPU/frame-history capture exercise the host modes with isolated saves.
The follow-up overlap fix has a data-free check for coincident targets, stable
priority after small movements and text changes, near/far camera projection,
returning from screen edges, window resizing, capacity and expiry. The 2026-10-14
anchor correction also checks the same subway zombie from 3.5 m and 8.1 m; the
default-off pause render remains pixel-identical (0 differing pixels, max 0):

```
c++ -std=c++17 -Iengine/src -Iengine/src/host tools/check_overlay_labels.cpp -o /tmp/zd-label-check
/tmp/zd-label-check
```

Mode 5 and near-edge zombie captures also pass; the default-off pause capture
remains pixel-identical. This is a developer tool change, with no retail rendering
or gameplay edits.

Checks (2026-10-14): numeric/group compatibility, invalid selections, scale bounds
and the existing placement check pass. Captures cover `profiler,zombinfo` at 0.75,
separate console/overlay fonts, and a live size change with CPU timing. The
default-off `ui_pause_cursor` still matches exactly (zero pixels changed).

```sh
c++ -std=c++17 -Iengine/src -Iengine/src/host tools/check_overlay_groups.cpp \
  engine/src/host/devconsole/registry.cpp -o /tmp/zd-overlay-groups
/tmp/zd-overlay-groups
```

An in-process play area change refreshes the overlay's WOG name and the console's scene, collision and loaded-world references at the loader commit. `nav_show` and `col_show` rebuild their debug geometry from the new play-session navigation and collision; a previous `nav_path` clears because its endpoints belonged to the old world. This follows the session's `0x60E420` scene commit and `0x60E2F0` navigation registration, rather than the initial `--wog` snapshot. The offscreen Palace SAS transition check starts in `M06_PalacetoPalaceSAS1`, crosses its door, and captures `M06_PalaceSASStoPalaceSAS1` with the newly loaded collision at `/tmp/zd-scr-area-overlay.png`.

## Collision overlay

`col_show 1` depth-tests against the scene; `col_show 2` draws through walls.
The COB triangles keep their existing face colors (green ground/ceiling, orange
walls, blue crossable, grey initially inactive), with the object's current matrix
read each frame. In addition, live rigid and keyframed bodies from MOTION's main
world draw in yellow and cyan; disabled bodies or non-collidable shapes are grey.
This includes props, moving doors and the character/ragdoll bodies registered
there. It does not invent a shape for the separate DYN movement solver.

Box extents, hull faces and mesh triangles come from the actual physics shape;
spheres and local-Y capsules are tessellated for display. Shape-local and body
transforms are composed each enabled frame, so movement, shape changes, rebirth
and removal do not leave cached shapes behind. No physics state is changed.
Geometry collection/upload runs only while `col_show` is enabled.

The data-free check covers all five shape types against their physics bounds,
local/body transforms, moving and disabled bodies, and entity removal:

```sh
c++ -std=c++20 -Iengine/src -Iengine/src/host -Iengine/src/engine/physics \
  tools/check_collision_overlay.cpp engine/src/host/render/debug_collision.cpp \
  engine/build/libzd_engine.a engine/build/libzd_core.a -o /tmp/zd-collision-overlay
/tmp/zd-collision-overlay
```

`safehouse_collision_dynamic` captures the subway's live shapes. The existing
`safehouse_collision` and default-off `ui_pause_cursor` captures remain exactly
unchanged. Dedicated captures also exercise labels without connector lines and
separate console/overlay sizes.

## Syntax

The Source console's:

- `name` shows a variable (its value, its default when it differs, its help); `name value` sets it. A value with spaces is quoted, or given as several words (`hide Door_01,Door_02` and `hide "Door 01"` both work: the words after the name are joined by spaces).
- A command takes its arguments as words: `setpos 3 5 55.5 270`.
- `;` separates commands on one line and `//` starts a comment to the line's end, outside quotes. A quote doesn't span lines.
- Names are case-insensitive.

## Launch

- **+commands.** On ZOMBI's command line, `+name value...` runs a command or sets a variable; its words run to the next word that starts with `+` or `--`, so put world keys before the +commands. `+set name value` is the same as `+name value` (Source's spelling), `+exec file` runs a config file. They run after the level loads, in order: in the live window on its first frame, in an offscreen run (`--screenshot`) before the frames are played or rendered (after the spawn with `--play`).
- **autoexec.cfg.** The config folder is `~/Library/Application Support/zdecomp/` (made when first needed; `ZD_CONFIG_DIR` to use another), outside the repository: never commit a user config. Its `autoexec.cfg` runs in the live window before the +commands. It never runs in an offscreen run, so a user's config can't change a render `tools/regress.sh` compares.
- **Variables read at load.** Before the level loads, the console sets the variables flagged [restart] (`hide`, `show_hidden`...) that autoexec.cfg and the +commands set, so `+hide Door_01` works from the command line.
- Commands run through one queue: a typed line's, the start-up's, and an exec'd file's (put first, before what followed `exec`), so a `wait` holds everything after it.
- **exec** looks for its file as given (absolute, or from the working directory), then in the config folder, adding `.cfg` when the name has no extension.

```
engine/build/ZOMBI.app/Contents/MacOS/ZOMBI --wog M01M02_SafeHouseRoomSASS --play +dev_overlay 2 +col_show 1
engine/build/ZOMBI.app/Contents/MacOS/ZOMBI --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 +exec subway.cfg
```

## Variables

Every debug switch the console knows is a variable whose value lives where it acts, read and written through it, so it can't go stale. A variable over an environment variable takes that variable as its first value: the `ZD_*` variables and existing launch commands keep working, and `tools/regress.sh` sets them as before. `cvarlist` shows each one's environment variable in brackets.

- [restart]: read when the level loads (the scene, the renderer's set-up). Setting it says so; `restart` or `map` applies it, since the new process inherits the environment the console set.

The renderer's switches that it reads every frame are a plain struct, `render::DebugSettings` (`host/render/renderer.h`), filled from the environment when the renderer is made, as before, and read by the passes every frame; the console writes its fields. The switches the code reads with `getenv` when it needs them are the environment variables themselves: the console sets them in its own process with `setenv`, so the code that reads them every frame sees the change at once, and those read at load see it at the next `map` or `restart` (the new process inherits the environment). The engine knows nothing of the console: no engine file changed.

| Variable | Environment | What |
|---|---|---|
| `debug_view` | `ZD_DEBUG_VIEW` | 1 precomputed lighting, 2 live lights, 3 albedo, 4 normals, 7 the flare buffer, 8 lights per tile, 9 smog, 10 refraction perturbation |
| `section_z` | `ZD_SECTION_Z` | drops the geometry above this height |
| `tonemap` | `ZD_TONEMAP` | the old Reinhard tone map |
| `no_bloom`, `no_sfx`, `no_particles`, `no_refraction` | `ZD_NO_BLOOM`, `ZD_NO_SFX`, `ZD_NO_PARTICLES`, `ZD_NO_REFRACTION` | skip the bloom, the forward SplashRabbids draws, the particles, the refraction post effect |
| `no_light_cull`, `no_frustum_cull`, `no_sectors` | `ZD_NO_LIGHT_CULL`, `ZD_NO_FRUSTUM_CULL`, `ZD_NO_SECTORS` | every light on every pixel; everything drawn; no sector visibility |
| `log_sectors`, `log_items` | `ZD_LOG_SECTORS`, `ZD_LOG_ITEMS` | the sectors' and the run-time items' logs |
| `smog_scale` | `ZD_SMOG_SCALE` | the smog's thickness scale |
| `profile` | `ZD_PROFILE` | the passes' GPU times, a table every 120 frames (the profiler, once made, is kept: frames in flight report to it) |
| `col_show` | `ZD_SHOW_COLLISION` | COB plus live MOTION shapes: 1 depth-tested, 2 through everything (details below) |
| `nav_show`, `nav_layer` | `ZD_SHOW_NAVMESH=<layer>` | the navmeshes of the layer (0, the zombies'; the subway also has 6 and 7). `ZD_SHOW_NAVMESH=<layer>` sets both: `nav_show 1` is on, as `col_show 1` is, rather than a layer, since the levels' layers are 0, 6 and 7 and `nav_show 1` would otherwise show nothing. Without the variable the console loads the level state's `.nav` modifiers itself the first time, as the viewer does |
| `nav_depth` | `ZD_NAVMESH_DEPTH` | 0 draws the navmesh through everything |
| `no_shafts` | `ZD_NO_SHAFTS` | skips the volumetric light shafts |
| `fog` | `ZD_FOG` | forces the fog on, "density,max" |
| `force_refraction` | `ZD_FORCE_REFRACTION` | refraction on wherever the camera is, with these `+0x16C` flags |
| `log_view` | `ZD_LOG_VIEW` | logs the combined view settings every frame |
| `snd_log` | `ZD_SND_LOG` | logs every sound the level's emitters start |
| `no_mouse_capture` | `ZD_NO_MOUSE_CAPTURE` | play mode looks by dragging |
| `hide` [restart] | `ZD_HIDE` | hides the objects whose name contains one of the texts ("a,b"), and their children |
| `show_hidden` [restart] | `ZD_SHOW_HIDDEN` | draws the objects the level hides at load |
| `no_shadows` [restart] | `ZD_NO_SHADOWS` | no spot shadow maps (the level's lights at the next load, the torch's at once) |
| `first_layer` [restart] | `ZD_FIRST_LAYER` | each material's first active layer only |
| `srgb_color_maps` [restart] | `ZD_SRGB_COLOR_MAPS` | also sRGB-decodes the colour maps |
| `no_env_capture` [restart] | `ZD_NO_ENV_CAPTURE` | environment lights without a cubemap draw nothing |
| `pc_vignette`, `pc_normals`, `pc_lens_dirt` [restart] | `ZD_PC_VIGNETTE`, `ZD_PC_NORMALS`, `ZD_PC_LENS_DIRT` | the PC build's look where we deviate ([deviations.md](deviations.md) #1–3) |
| `lens_dirt_strength` [restart] | `ZD_LENS_DIRT_STRENGTH` | scales the restored lens dirt |
| `no_sound` [restart] | `ZD_NO_SOUND` | no sound |
| `dyn_brute` [restart] | `ZD_DYN_BRUTE` | the DYN tests every triangle |
| `fire_trace` [restart] | `ZD_FIRE_TRACE` | FIRe's ActionScript trace (1, 2) |
| `scr_trace`, `scr_trace_rule` [restart] | `ZD_SCR_TRACE`, `ZD_SCR_TRACE_RULE` | the SCR modifiers' rule flags, rule control, AI method calls and take-ins; each run of the rules whose name contains the text |
| `eve_trace` [restart] | `ZD_EVE_TRACE` | the event modifiers' cues, snapshots, sound and script tracks, and the video frames they hand the renderer |
| `fire_localize_trace` [restart] | `ZD_FIRE_LOCALIZE_TRACE` | FIRe's `Localizer.getText` calls |

## Commands

| Command | What |
|---|---|
| `help [name]` | what a variable or command does |
| `find <text>` | the variables and commands whose name, help or environment variable contains the text |
| `cvarlist [text]` | every variable (with its value) and command, or those whose name starts with the text |
| `echo <text>` | prints the text |
| `exec <file>` | runs a config file |
| `wait [frames]` | holds the commands after it (on the line, in the file, in the start-up) for that many frames of the live window, 1 by default; offscreen it does nothing. `+dev_overlay 1 +wait 60 +screenshot shot.png +wait 10 +quit` |
| `toggle <variable> [a b]` | switches a variable between 0 and 1 (or a and b) |
| `reset <variable>` | sets a variable back to its default |
| `clear` | empties the scrollback |
| `quit`, `exit` | closes the viewer |
| `nav_path <x,y,z:x,y,z \| x y z x y z \| off>` | a path asked of `navigation::Interface` as the zombies ask it (radius 0.5, partial, layer `nav_layer`), drawn in red, and `nav_show 1` (`ZD_NAV_PATH`) |
| `pick [x y]` | every draw at that pixel of the last frame (the frame's pixels from the top left, its centre by default), logged (`ZD_PICK`); the live window waits for that frame's GPU work first. Offscreen it sets `ZD_PICK`, which the render's last frame reads |
| `probe <x y z>` | the instances whose world bounds contain the point, with mesh and lightmap (`ZD_PROBE`, zd_scene's) |
| `screenshot [file]` | the next frame as displayed, without the console's window (the overlay stays), to `out/screenshots/<date-time>.png` by default (live window) |
| `maps [text]` | lists the level states |
| `map <level state>` | loads a level state (below) |
| `restart` | starts the viewer again on the same level, from where the view is |

## Dev commands

Tools-only, flagged [dev] (they change the game; [deviations.md](deviations.md) #7). They reach the game only through the test hooks the play session has for the viewer's `--play-*` options, the viewer's own teleport and the console's own tools hooks (`tools/player_session.h` over `abi/tools.h`: one virtual each in `zd_RabbidsTools`, implemented in `rabbids/tools.cpp`); none includes a gamecode class. `give_item`'s hook (`zd_InventoryItemGive`) is the first of the console's own; `god` and `notarget` are to follow it the same way.

| Command | What | Through |
|---|---|---|
| `getpos` | where the view is, as `setpos` takes it: in play the player's feet and sight's yaw, flying the free camera with its pitch | the puppet's matrix, the viewer's camera |
| `setpos <x y z> [yaw [pitch]]` | in play the player's feet there, facing the yaw (degrees from +X; its own when left out), the DYN stopped; flying, the free camera | the viewer's teleport (`zd_PlayerTeleport`, Enter's) |
| `give <weapon entity>[,clip,reserve]` | a weapon given, as `--play-give` (`give WPN_HandGunBrowningMP_Entity 12 24` works too): its type in the inventory's first free slot with the clip, its ammunition's reserve in stacks after it, selected and taken out; Tab lists the `WPN_*_Entity` objects | `zd_PlayerWeaponGive` |
| `give_item <item type> [count]` | an inventory item given as a script's `Exec_InventoryAddItem` gives it ([gameplay/inventory.md](gameplay/inventory.md) 6): the slots, a line on the loot log, a weapon taken out when nothing is equipped (1 the Browning, 6 the bat, 101 handgun rounds, 202 a first-aid kit; inventory.md 2.1 lists the types); refused when it doesn't fit | `zd_InventoryItemGive` |
| `noclip [0\|1]` | play mode: W/A/S/D move along the view, Space up, Left Ctrl down, Shift three times faster (`noclip_speed`, 8 m/s), through walls. The player is teleported there every frame before the game's (the DYN stopped each time), so the mouse, the torch and the weapons still work; those keys are taken out of the game's input. Near a wall the DYN's one frame of response can nudge the view | the viewer's teleport |
| `timescale <x>` | scales the frame time the viewer hands everything: the game's frame (then clamped by TIME at 1/6 s), the engine clocks, the particles, the free camera's speed. The viewer's own frame rate (the status line) is the scaled one; the overlay's is real | the host's frame time |
| `zombie_omniscient <name>` | makes the living zombie of each spawner whose name contains the text omniscient once it spawns, as `--play-omniscient` (without a name: the list) | `zd_ZombieOmniscientSet` |
| `zombie_list [name]` | the zombie spawners and their zombies (status, place, health, brain state, behaviour) | `zd_ZombiesGet` |

`noclip`, `timescale` and `zombie_omniscient` act every frame of the live window; an offscreen run plays its frames without the console (use `--play-omniscient` there). `give`, `give_item` and `setpos` work in both: offscreen they run after the spawn, before the input script.

Not done yet: `god` (no damage: the pafs reach the player inside the gamecode) and `notarget` (zombies ignoring the player: the detector's targets are the gamecode's). Each is a tools hook in `abi/tools.h` and `rabbids/tools.cpp`, as `give_item`'s `zd_InventoryItemGive` is.

## Levels

`map <level state>` is the honest version of a level change: the viewer is started again (`execv`, the same executable and working directory) with `--wog` set to the level state (a unique part of its name is enough; Tab completes it) in place of `--wog`, `--map` and the world keys, and without `--camera`, `--play-start` and `--play-zplace`, which belong to the old level; `--play` is added when the player was playing. The console's settings carry over: the environment it set is inherited, and the variables that changed since the launch, with this launch's +commands that aren't variables (except `setpos`, `map`, `restart`, `quit`...), are passed as +commands. `restart` does the same on the same level, with `--camera` (or `--play-start` in play) where the view is. An in-process reload (the scene, the renderer's uploads, the play session and the sound world made again) is later work. Both need the live window.

## Where it touches the viewer

Everything is in `engine/src/host/devconsole/`. Outside it, the console is these lines, each marked `devconsole:`, and deleting the folder with them leaves the viewer as it was:

- `engine/CMakeLists.txt`: the `include(src/host/devconsole/devconsole.cmake)` line, which builds `zd_devconsole` and links it into ZOMBI;
- `engine/src/host/app/viewer.cpp`: the include of `devconsole/devconsole.h`; the console made first in `main` (it takes the +commands out of `argv`); `attach` once the level is loaded; `runStartup` twice in the offscreen path (after the spawn with `--play`, and before the frames); `wrap` around the viewer's handler for the live window (deleted, `platform::run` takes the viewer again); the viewer's `camera()` and `playing()` accessors (which can stay).

Checked on 2026-10-02: a copy with the folder, the CMake line and those calls deleted builds, and its play render is byte-identical to the viewer's before the console.

General hooks the console uses, which stay meaningful without it:

- `host/platform/app.h` and `sdl/app.mm`: `AppHandler::keyPress` (a key press, with the characters it gives, before `Input` sees it; false by default), `wantsTextInput`, `textInput` and `textComposition` (the platform's text input while the console's window is open: what's typed, and what an input method is composing), and `platform::quit()` (`quit`'s way out, as the window's close button);
- `host/render/renderer.h` and `metal/renderer.mm`: `Renderer::setOverlay` (the host's drawing over the finished frame, after FIRe's; none by default);
- `host/render`: `render::DebugSettings` and `Renderer::debugSettings()`, the switches the renderer reads every frame gathered in one struct (filled from the same environment variables in `device.mm`, the reads in the passes switched from cached members to its fields; the GPU profiler made when `profile` first turns on and kept); `Renderer::pick` (ZD_PICK's list on demand); `setCollision` and `setNavMesh` keep their world and build their meshes the first frame they're drawn (so they can be switched on later), and the two overlays now store the depth they test against, so a pick after them still reads it.

The engine (`engine/src/engine`), `core/`, the ABI and the gamecode aren't touched.

The console works on what the viewer hands it (`devconsole/viewer_link.h`: the renderer, the library, the scene and assets, the collision world, the loaded worlds, the play session and its test hooks) and reads the engine through its modules' public headers (an object's name, TIME's clock, the `.nav` modifiers it loads for `nav_show`). It includes no gamecode header: the gamecode's state comes through the tools' interface (`abi/tools.h`), as the headless mode's tables do.

## Later

- An in-process `map` (the scene, the renderer's uploads, the play session and the sound world made again), in place of the restart.
- `god` and `notarget`: a tools hook each, as `give_item`'s (Dev commands, above).
- Source's `bind` (keys to commands, kept in a config file) and saving the changed variables (`host_writeconfig`), so the config folder holds them without autoexec.cfg.
- noclip without the teleport: the DYN's own no-collision mode, if the engine gets one for the game's needs.

## Its log

The scrollback shows the console's output and the log: while the console lives, stdio's `stderr` is a stream of ours that writes every byte straight on to file descriptor 2 in the same call, as `stderr` did (unbuffered: the terminal's output is byte for byte what it was, and nothing is lost if the process dies), and keeps the complete lines for the scrollback. It catches everything written to `stderr` through stdio in the process, the gamecode library's log included (its copy of `core/log` writes to the same `stderr`); writes that skip stdio (`os_log`) aren't seen. The console's own output goes to the terminal too.
