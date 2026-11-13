# The developer console against the game's own developer tools

The developer console ([devconsole.md](devconsole.md)) is ours: the retail ZOMBI has no console. The game does hold developer tools of its own ([debug_features.md](debug_features.md)): the pause menu with its Debug and Cheat pages (`rabbids::BasicGlobal`), the Universe's cheat and display flags, the top menu's MAP LAUNCHER, the engine text displays (the enemy counts, the mission tree) and the exe's command-line switches. The plan is that these replace the console, which is then removed. This is the audit that plan stands on: every command, variable and feature of the console, the game tool that answers it, and what to do with it. Nothing of the console was changed or removed for this document.

Classes: **(a)** the game's own equivalent is implemented now (behind `ZD_DEBUG`); **(b)** the game has the tool but we haven't built it (or it is dormant in retail: the catalogue says which); **(c)** the game has nothing like it: ours alone, invented for the port's work. Recommendations: *replace* (retire the console's command once the game tool is the way in), *keep as a tool* (move it out of the window into the headless / offline tools, or keep it behind the console's removal as a separate dev flag), *drop* (nothing needs it), *build* (the game tool should be built to take over).

The game's tools are menus drawn with a text printer over the frame, opened by F10 (or `]`) in play: they can show and change the Universe's flags and trigger a few actions; they have no text input, no variables, no log and no per-frame readouts beyond the enemy counts. So the console's inspection and rendering features have no replacement in them, and the recommendation for those is the tools (`--screenshot`, `--headless` rows, `zd_*` programs and the offscreen env variables) rather than another in-window feature.

## 1. The console itself

| Console | Class | Game's equivalent | Recommendation |
|---|---|---|---|
| The window (backtick, scrollback, input line, history, Tab completion, paste) | (c) | none; the game's pages take a pad's D-pad and A / B only | drop with the console |
| `help`, `find`, `cvarlist`, `echo`, `clear` | (c) | none | drop with the console |
| `exec <file>`, `autoexec.cfg`, `+command` launch arguments, `wait` | (c) | none; the exe's own command line (`/forcedtframes`, `/maxdtframes`, `/RagdollMaxCount`, `/Region:`, `/wog`) is the nearest and is `ZD_EXE_FLAGS` / `ZD_REGION` / `--wog` | replace with the environment variables and the tools' options; scripted checks use `--input` |
| `toggle`, `reset` (variables) | (c) | the pages' confirm toggles a flag (Debug > Display, Cheat); no reset | drop with the console |
| `quit`, `exit` | (a) | the in-game pause menu's QUIT and the window's close button (not a developer tool) | drop |

## 2. Commands

| Console | Class | Game's equivalent | Recommendation |
|---|---|---|---|
| `map <state>` | (a) for the campaign's 26 states, (c) for the other 643 | the top menu's **MAP LAUNCHER** (`ZD_DEBUG=launcher`: the Universe's `m_missionList`, 26 `{wogKey, name}`); the exe's `/wog<hex>` switch loads any level state from the command line (`--wog`) | replace with MAP LAUNCHER for the campaign; keep `--wog` for the rest (the test kits, the binarizer's lists, `09_Test_Menu_CINE`...) |
| `maps [text]` | (c) | MAP LAUNCHER shows the 26 names; nothing lists the 669 | keep as a tool (`--list-wogs`) |
| `restart` | (a) | the pause menu's **Restart** (`GF+0xD9`, `WOR_Reinit`) and Debug > General > **Re-init Map** | replace |
| `getpos` | (c) | none | keep as a tool (the headless rows print the player's feet; `--every`) |
| `setpos <x y z> [yaw [pitch]]` | (b) | the **Fly** cheat's selector (`0x100EC380`, `0x100EC5C0`) teleports the player to an object in the Cheat menu's list (`+0x64`) and draws three lines of text naming its neighbours; nothing fills the list in retail, so it can't be used, and a coordinate typed in has no counterpart | keep as a tool (`--play-start`, `--play-teleport`); build the selector only if a list source is found (debug_features.md 9, Fly) |
| `noclip [0\|1]` | (b), now partly (a) | **Fly** with `m_CheatMode_Fly` on: holding LB and RB (the pad; action 1) makes the puppet's steering "unbound": 3D, no DYN, no collision, no gravity, no ground snap (`0x100EC380` -> `0x10072530`). Our console's noclip moves along the view with Space / Ctrl for up and down and teleports the player every frame (the DYN stopped) | replace once Fly's vertical axis is settled (what it moves the player along is the move stick's, horizontal: a free fly with an up and down axis is ours); until then keep, labelled as ours |
| `god` (not built) | (a) | the Cheat page's **God Mode** (`m_CheatMode_God`, `ZD_CHEATS=god`): health never below its value, no lethal grabs, no fall damage | replace: the console never got it; don't build one |
| `notarget` (not built) | (b) | the Cheat page's **Invisible** (`m_CheatMode_Invisible`): a flag nothing reads in the DLL (the cut feature's switch), so zombies keep seeing the player | keep as a tool if wanted; the game's has no effect to mirror |
| `give <weapon entity>[,clip,reserve]` | (c) | none; the Cheat page's **Unlimited Ammo** (a: `ZD_CHEATS=ammo`), **Switch Weapons** (flag only, no reader) and **Force Perk Weapon** (flag only) don't hand out a weapon | keep as a tool (`--give`, `--play-give`) |
| `give_item <type> [count]` | (c) | none (the scripts' `Exec_InventoryAddItem` is the game's way in) | keep as a tool (`--give`) |
| `timescale <x>` | (c) | none; the exe's `/forcedtframes:n` makes every frame n/60 s and `/maxdtframes:n` caps it (a: `ZD_EXE_FLAGS`); `TIME_SetForceDT` is a stub | drop; `ZD_EXE_FLAGS` (`/forcedtframes`, `/maxdtframes`) covers the game's two, and the offline runs' own frame times (`--front-end-play-dt`) the checks |
| `zombie_omniscient <name>` | (c) | none | keep as a tool (`--play-omniscient`, `--omniscient`) |
| `zombie_list [name]` | (c); partly (a) | Debug > Display > **Display Enemy Count** (`m_DebugMode_EnemyCount`, `0x10292D70`): "Enemies alive=%d dead=%d cadaver=%d//%d (non-cheap=%d//%d)" and "Ragdolls=%d//%d". It gives counts, not a list | keep as a tool (`--zombie` rows); the game's counts replace the overlay's zombie count |
| `nav_path` | (c) | none (`DBG_*` navigation natives are stubs in retail) | keep as a tool (`zd_nav --path`) |
| `pick [x y]`, `probe <x y z>` | (c) | none | keep as tools (`ZD_PICK`, `ZD_PROBE` offscreen) |
| `screenshot [file]` | (c) | none (`PHOTO_Dump` and `/TextureCapture` are stubs / flags with no reader) | keep as a tool (`--screenshot`) |

## 3. The renderer and engine variables

Each is a switch of our renderer or loader. The game has no equivalent, because its developers' rendering tools lived in the editor and the exe's `DBG_Render*` natives are stubs in the retail build ([debug_features.md](debug_features.md) 1). The exe's command-line switches that do touch rendering are listed with the one they are closest to.

| Console variable | Class | Nearest game feature | Recommendation |
|---|---|---|---|
| `debug_view`, `section_z`, `tonemap`, `no_bloom`, `no_sfx`, `no_particles`, `no_refraction`, `no_light_cull`, `no_frustum_cull`, `no_occluders`, `smog_scale`, `fog`, `force_refraction`, `no_shafts`, `log_view`, `log_sectors`, `log_items`, `profile` | (c) | none (`/GPUProfiler`, `/CPUProfiler`, `/fpsmem`, `/CheckMemory`: switches with no reader in the exe) | keep as the offscreen environment variables (`ZD_DEBUG_VIEW`, ...); they are the render checks' tools |
| `no_sectors` | (b) | `/nosectorender` (world config `+0x22D5`: the sectors not rendered), `/nosectoapply` (`+0x22D6`) | keep as the variable; build the two exe switches if wanted |
| `col_show`, `nav_show`, `nav_layer`, `nav_depth` | (c) | none; the DLL's per-class debug draws (`m_SphereCast_Debug`, `m_DisplayRoamingRadius`, ...: every one 0 in the data) go through the printer or the stub `DBG_Render*` natives and draw nothing | keep as tools |
| `no_shadows`, `first_layer`, `srgb_color_maps`, `no_env_capture`, `restore_lens_dirt`, `lens_dirt_strength`, `pc_vignette`, `pc_normals`, `hide`, `show_hidden` | (c) | `/skipmips`, `/render:forward\|deferred\|lightprepass` and `/res`, `/msaa` are the exe's quality switches; ours are look-and-comparison switches | keep as variables |
| `no_sound`, `snd_log` | (c) | `/nosound`, `/soundnoengine`, `/soundstub`, `/soundnodata` (the exe sets bits in `0x5C1C50`); `--no-sound` stands for `/nosound` | keep (`--no-sound` is the game's switch) |
| `dyn_brute`, `fire_trace`, `scr_trace`, `scr_trace_rule`, `eve_trace`, `fire_localize_trace`, `no_mouse_capture` | (c) | none | keep as tools |

## 4. The overlays

| Console | Class | Nearest game feature | Recommendation |
|---|---|---|---|
| `dev_overlay` groups `build`, `info`, `scene`, `profiler`, `logs` | (c) | none; the start screen's state `0x1019F440` prints "Ver. %s" with the printer (known-bugs #130: the PC boot skips it) | keep until the console goes; the build stamp could return as that "Ver." line |
| `dev_overlay zombinfo`, `dev_entity_*` | (c) | Debug > Display's toggles (HUD, DRC Viewport, 3Cs Look-at HUD, Pad Motion info HUD, Mapping, Weapons XP, DRC Touch, Score updates) are the game's overlays, but nothing reads their flags on PC but **Enemy Count** (and Feedback, the AI director's, not built) | keep as a tool; the game's per-class debug draws (`m_Debug*` fields) draw nothing in retail |
| the player / world readout (feet, yaw, behaviour, health, stamina, weapon, game time) | (c) | none | keep as a tool (the headless rows) |
| the zombie counts | (a) | Display Enemy Count | replace |
| the mission list | (a) | `m_displayTree` on the Mission manager (`ZD_DEBUG_DISPLAYS=missiontree`: the engine's text lines). Not in the Debug pages | already the game's |

## 5. What the game has that the console doesn't

These are the game's tools implemented behind `ZD_DEBUG` ([debug_features.md](debug_features.md)): the pause menu (Resume, Options, Debug, Cheat, Restart), the Debug pages (General, Difficulty, Display, Tracking, Ai Director), the Cheat page (God, Buddha, Invisible, Fly, Speed, Unlimited Ammo / Adrenalin / Stamina, Switch Weapons, Fever meter, Weapon XP and DRC upgrade levels, Force Perk), the MAP LAUNCHER, `ZD_REGION` (the Japanese version's gore) and the exe's frame-time and ragdoll switches. They have no console command: the ones with an effect are God, Buddha, Unlimited Ammo and Stamina, Fly (the unbound steering), Kill All Bunnies, Force Game Over, Re-init Map, Activate RTS, Restart and the two counts.

Game tools that exist and are not built (class (b) in the sense of "a game tool with no counterpart in ours yet"): the Tracking page's **Curves** and **Statistics** graphs (a play-test analytics tracker, `0x1028B6B0`..`0x1028CCC0`), the Ai Director page's values (the director isn't mirrored), the pause menu's state `0xD` (not reachable), the **Fly selector**'s list, the mission-complete **Unlock all** and **Start AutoTest** rows (both "unavailable" in the DLL), `CAM_DebugEntityCamera`, and the exe's `/nouniverse`, `/skipmips`, `/LimitFrame`, `/shareableSaveGame`, `/forceaitarget`, `/cfg-*`, `/shaderlog`, `/showTPInputs`.

## 6. Summary for the replacement

1. **Replace outright** (the game's tool does the same): `restart`, `map` for the 26 campaign states, `god` (never built), the zombie counts, `quit`.
2. **Move out of the window into the tools** (nothing in the game answers them): `getpos`, `setpos`, `give`, `give_item`, `timescale`, `zombie_omniscient`, `zombie_list`, `nav_path`, `pick`, `probe`, `screenshot`, `maps`, the rendering variables and overlays. They all have a command-line or environment form already (`--play-start`, `--give`, `--screenshot`, `ZD_*`); what is missing is a way to apply them to a running window, which the game's own tools never had either.
3. **Decide after Fly**: `noclip`. The game's Fly is the unbound steering while LB and RB are held; a keyboard route to it, and an up and down axis, are ours to choose ([debug_features.md](debug_features.md), Fly).
4. **Drop with the console**: the window, scrollback, history, completion, `help`, `find`, `cvarlist`, `echo`, `clear`, `exec`, `wait`, `toggle`, `reset`, autoexec and the +commands.
5. **Build** if the console is to go without losing anything: nothing is lost that the game had. What the console has that no game tool has (the live render switches, the labels, the pick and probe) would need to stay as host tools, so the console's removal is a decision about those, not about the game's features.
