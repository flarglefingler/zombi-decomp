# Architecture: where things live

The map from the game's own concepts (LyN's modules, the gamecode's classes) to the folders of this repository. If you have never seen the repo, read this first; if you meet a word you do not know, look it up in the [glossary](glossary.md). The rules for how code is organised are in [conventions.md](conventions.md); the build, the run options and the tools are in [engine.md](engine.md).

## 1. The idea in one picture

ZOMBI is two binaries that talk through one narrow boundary, and the original ran on Windows and Direct3D. We rebuild the same three pieces and put our own platform layer where Windows and Direct3D were.

```
ZOMBI.exe  (the engine, "LyN")            -->  engine/src/LyN/      40 modules, one folder each
Rabbids.win32.f.dll  (the gamecode)       -->  engine/src/Rabbids/  the game's classes, 18 families
the boundary between them                 -->  engine/src/Abi/      the AI function table + C++ interfaces
Windows + Direct3D + our own programs     -->  engine/src/Host/     platform, Metal renderer, tools, the app
LyN's base library, in both binaries      -->  engine/src/Gear/     types, math, logging, the random table
```

Everything lives under `engine/src`. The other top-level folders are `engine/shaders` (the shaders, all HLSL, laid out like the game's `Shaders/` folder; `Shaders.cmake` builds them at build time into the Metal libraries the renderer loads, and the overlay's text shader is one of them), `engine/assets` (the app icon), `data/` (small tables the tools and the build read, such as `data/abi_map.csv`), `tools/` (Python and shell scripts: the regression runner, the check scripts, the facelift's tooling) and `docs/` (the specification). No game files are in the repository.

**The rule that keeps it honest.** The gamecode (`Rabbids/`) is built as its own shared library, `librabbids.dylib`, loaded by the engine at start-up as the exe loads the DLL. It may include only `Abi/`, `Gear/`, `Rabbids/` and system headers, and it reaches the engine only through the AI function table and the interfaces declared in `Abi/`. `tools/regress.sh` fails if a file breaks this ([engine.md](engine.md), The gamecode library).

## 2. Folder by folder

| Folder | Original | Namespace | What it is |
|---|---|---|---|
| `engine/src/LyN/` | `ZOMBI.exe`'s LyN engine | `LyN::<Module>` | One PascalCase folder per LyN module. [Section 3.](#3-lyn-the-engine-one-folder-per-module) |
| `engine/src/Rabbids/` | `Rabbids.win32.f.dll` | one flat `Rabbids` | The gamecode: the `rabbids::` classes, grouped in families. [Section 4.](#4-rabbids-the-gamecode) |
| `engine/src/Abi/` | the exe's own interface namespaces | the exe's spellings (`ai::`, `physics::`, `FIRe::`...) | Header-only boundary. [Section 5.](#5-abi-the-boundary) |
| `engine/src/Host/` | none (ours): stands in for Windows and Direct3D | `Host::<Area>` | Platform, renderer, tools, the app. [Section 6.](#6-host-what-stands-in-for-windows-and-direct3d) |
| `engine/src/Gear/` | `Extern/Gear`, LyN's base library | `Gear` | Compiled into both binaries. [Section 7.](#7-gear-the-base-library) |

Every module and family folder has a `README.md` that says what the original calls it, its LyN tag, its namespace, what its files hold and where it is documented. Read the README before the code. Includes are module-relative (`#include "MotionLibrary/Body.h"`, `#include "Rabbids/Entity/Actor.h"`); the include roots are `src`, `src/LyN` and `src/Host` ([engine.md](engine.md), Layout).

## 3. LyN: the engine, one folder per module

LyN is Ubisoft's engine; its source tree is flat by module, and so is ours. Each module owns both the readers of its file formats and its run-time code. A module's tag (`ACT`, `DYN`, `WOR`...) is the prefix of the AI natives it implements (`ACT_*`, `DYN_*`), so the tag tells you which folder implements a native from the AI function table. The grouping below is only for reading; it is not a folder level.

**Base services**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/BigFile` | BIG | `.bfz` archives: the key library, the LZO decompressor, the shared chunk cache. Every other module reads its files through it. |
| `LyN/Resource` | res | The resource container reader (header, data, reference table) that every file format shares. |
| `LyN/Math` | MTH | Transform-block and vector helpers, curves, quaternions, in the exe's operation order. |
| `LyN/CRuntime` | CRT | The VS2012 C runtime's maths (`sinf`, `powf`, `qsort`, `rand`) as the exe uses them. |
| `LyN/Time` | TIME | The frame clock (`TIME_GetDT`, `TIME_Get`). |
| `LyN/Input` | IO | The input the game reads each frame, set by the platform or a scripted input. |
| `LyN/UserManager` | LyN | The user manager: the frame's listeners and their events. |
| `LyN/BootEnvironment` | bootEnvironment | The boot: logo videos, the launch image, the hand-off to the game. |
| `LyN/SaveGame` | SAV | The engine's save slots (the save manager of the game is `Rabbids/Save`). |
| `LyN/Strings` | STR | LyN's numbered text store (display groups, timed entries). |
| `LyN/Texts` | TXT | Text and dialogue files (`.txd`, `.oli`) and the `TeXTs::DialogSDK` interface. |
| `LyN/Reflection` | reflx | The engine's reflection services (the class registrator the gamecode registers with). |

**The gamecode's door into the engine**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/AiNative` | AI | The engine's side of the boundary: the AI modifier, the AI universe, `ai::Engine` (the function table and its callbacks) and the loading of the gamecode library. |

**Objects, worlds and scripts**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/Objects` | OBJ / MDF | Game objects and their modifiers (components): the `.obj` file, the hierarchy, the `OBJ_*` and `MDF_*` natives. |
| `LyN/World` | WOR | Worlds and world groups, the level state loader, the object pass and the render pass over the objects. |
| `LyN/Script` | SCR | The script bytecode evaluator and the native registry. |
| `LyN/Tables` | TBL | Object groups and shapes, and the modifier that wears them (the survivor's outfit). |
| `LyN/Zones` | ZDE | Zones (`.zde`) and their volume queries. |
| `LyN/Events` | EVE | Event track lists (`.tre`): the timeline of a cinematic, with its tracks and transport. |

**Animation**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/Actions` | ACT | Action kits and the action tree: what plays which animation, with blending and root motion. |
| `LyN/Animation` | ANI | The animation component (track lists looped on a skeleton without an action kit). |
| `LyN/EdgeAnimation` | Edge | Animation track lists (`.trl`) and Sony's Edge Animation runtime as the exe carries it. |
| `LyN/Skeleton` | SKL | Skeletons, bind poses and the skeleton modifier. |

**Physics and collision**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/CollisionObject` | COB | Collision objects and meshes (`.coi`) and the game materials. |
| `LyN/Dynamics` | DYN | The character controller: integration, swept collision, response. |
| `LyN/SweepAndPrune` | SnP | The broadphase of the collision objects and the characters: references, three sorted lists of endpoints, pairs. The DYN reads its reference's pairs. |
| `LyN/Motion` | MOTION | LyN's layer over the physics library: the `.mtn` files, collision groups, bodies, constraints and effectors at run time. [Section 8.](#8-the-physics-layers-motion-and-motionlibrary) |
| `LyN/MotionLibrary` | mot | The physics library itself, the exe's own `Motion::Module`: bodies, shapes, broadphase, narrowphase, solver, joints, queries. |
| `LyN/Physics` | physics | The `physics::Interface` the gamecode queries (rays, sweeps) over the library. |

**Navigation**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/Pilot` | Pilot | The Pilot navmesh middleware as the exe has it: navmesh, A\*, the funnel. |
| `LyN/Navigation` | navigation | LyN's navigation services over Pilot (the `navigation::Interface` the gamecode gets). |
| `LyN/NavigationModifier` | NAV / NMOB | The world modifier that carries a `.nav` file into Pilot. |
| `LyN/NodeNetwork` | NET | Node graphs (the ladders' networks). |

**Graphics, UI and video**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/K3D` | K3D | Scene assembly, visuals and meshes, materials and their animation, textures, lights, occluders, GPU sprites, texture projectors. The renderer in `Host/Render` draws what K3D assembles. |
| `LyN/Camera` | CAM | Viewports and the view the gamecode's camera sets; the 16:9 game viewport. |
| `LyN/RenderParams` | RDP | Render-parameter blocks (ambient, HDR, grading...) a world applies. |
| `LyN/Particles` | PAR | Particle systems (`.par`) and emitters (`.pam`), the CPU simulation. |
| `LyN/FIRe` | FIRe | The Flash player that draws the HUD, the menus and the GamePad screens (SWF, ActionScript, display list, tessellation). |
| `LyN/Bink` | Bink | The Bink video call layer: decoder, the `binkw32` calls the exe makes, the player. |

**Sound**

| Module | LyN tag | What it is |
|---|---|---|
| `LyN/Sound` | SND / SLib | The whole sound system: SLib (waves, sets, mixer, streaming), the sound kits and fields, the music, and the `SND_*` natives. Subfolders `SLib/` and `Snf/`; the kits (`Snk`) and the music (`Snl`) are `SnkKit*` and `SnlModifier*`. |

That is the full list of 40 module folders. `LyN/README.md` lists them too; each module's README names its original.

## 4. Rabbids: the gamecode

`Rabbids/` is `Rabbids.win32.f.dll`, the game proper: the player, the zombies, weapons, doors, the HUD, missions and saves. There is one flat namespace `Rabbids`; a class the DLL registers keeps its exact spelling (`AI_Spawner_Template`, `CAM_BaseCamera`, `Weapon_Entity`) because that spelling is a string in the game's data. A file is named after the class it holds, or after the family when it holds several small classes. The folders:

| Family | What it holds |
|---|---|
| `Rabbids/Player` | The player: `PlayableActor` and its controller, `HumanPuppetFPS` (the first-person arms) and `HumanPuppetThird`, the player manager, the inventory, the torch. |
| `Rabbids/Bunnies` | The enemies: the zombie actor, controller and puppet, the horde director, spawning, zombie navigation. "Bunny" is the DLL's word for a zombie: the class names are those of the Rabbids games the engine and gamecode were built from ([gameplay/zombies.md](gameplay/zombies.md)). |
| `Rabbids/Behaviours` | The behaviours: one table for the player (`Behaviours/Player`) and one for the zombies (`Behaviours/Zombies`), with the behaviour manager and the shared bases. |
| `Rabbids/Puppet` | Puppets (the animated bodies) and what steers them: action maps, ragdoll, steering, and the outfit managers (`Puppet/Outfits`). |
| `Rabbids/Entity` | `Entity`, `Actor`, `ActorDetector`, the base of actors, doors and weapons, and the entity manager. |
| `Rabbids/Weapons` | Weapons, projectiles, damage, aiming helpers, weapon upgrades. |
| `Rabbids/Gameplay` | GPE (gameplay elements): doors, hazards and destructibles, interactive objects and Safe House stations, loot and pickups, the scanner's objects, traversal areas (crouch, slide, obstacles: `MovementAreas`), the mounted weapon, Sondra. The ladders and vaults the player uses are behaviours: `Behaviours/Player/PlayerTraversal`. |
| `Rabbids/Flow` | The game flow: the main state machine, level loading, missions, the level manager, cheats. |
| `Rabbids/Triggers` | Triggers and their executors (`Trigger*`, `TriggerExec*`, `TriggerTest*`) and the sequencers the level scripts drive. |
| `Rabbids/Managers` | The AI manager (the manager of managers) and the game, material and shape managers. |
| `Rabbids/Camera` | The gamecode's `CAM_*` camera classes and the views manager. |
| `Rabbids/Effects` | Effects on characters (blood, dismemberment, burning), the SFX manager, light effects, weather. |
| `Rabbids/Audio` | The music manager and the sound players the gamecode uses. |
| `Rabbids/UserInterface` | What the player sees: the HUD, the GamePad's applications (inventory, scanner, notebook, minimap, CCTV...), the dialogue manager, the menus. |
| `Rabbids/Save` | The save manager and the save records (the engine's slots are `LyN/SaveGame`). |
| `Rabbids/Library` | The DLL's entry point, the class registration, the engine interfaces it keeps, the MSVC runtime pieces (the random generator). |
| `Rabbids/Math` | Matrix, vector, curve and inverse-kinematics helpers of the gamecode. |
| `Rabbids/Reflection` | The gamecode's reflection reader (`.reflx` over `.rflxi`) and `Tuning`, which reads reflected fields. |

Two more folders are ours and not in the DLL: `Rabbids/Inspection` (what the tools read of the gamecode's state, through the `rabbidsToolsGet` export in `Abi/Inspection.h`) and `Rabbids/TestSupport` (the fixtures the check scripts set). They are kept out of the game's classes so that production code carries no tool code ([conventions.md](conventions.md) section 8).

A tuning value is never a constant in our code when it is a field in the original: `Tuning` reads it from the reflection data with `readFloat`, `readInt`, `readUint`, `readBool`, `readVec3` or `readKey`, as the DLL does.

## 5. Abi: the boundary

`Abi/` is header-only and included by both sides. It holds:

- **The AI function table** (`Abi/AiFunctionTable.h`, generated by `tools/abi_table.py` from `data/abi_map.csv`): a struct whose members sit at the exe's own indices, with the game's names and signatures (`DYN_SpeedSet`, `SND_Play`, `OBJ_MDFGet`...). The gamecode calls `g_AIFunctionTable->DYN_SpeedSet(...)`; the engine implements each entry in the module that has its tag. The coverage of the table is measured by `python3 tools/abi_table.py --coverage`.
- **The C++ interfaces** the gamecode gets at start-up: `ai::EngineInterface`, `physics::Interface`, `reflx::ClassRegistratorInterface`, `LyNUserManagerInterface`, `slib::ai`, `snk::Interface`, `snf::Interface`, `navigation::Interface`, `TeXTs::DialogSDK`, `FIRe::FIRe_Interface`, and the types they share (`ai::Model`, the `OBJ`/`MDF` handles).
- The start of the library (`Abi/Library.h`) and the tools-only export (`Abi/Inspection.h`).

Each interface is declared here in the exe's own namespace spelling; the engine's implementation lives in the matching `LyN::<Module>` (`ai::Engine` is `LyN::AiNative::Engine`).

## 6. Host: what stands in for Windows and Direct3D

`Host/` is ours: the original had a Windows and Direct3D layer, and this is the part of the program that replaces it plus our own programs.

| Folder | What it is |
|---|---|
| `Host/App` | `ZOMBI.app`'s program: `Main.cpp` (the two modes, window and `--headless`), `Viewer.cpp` (the window), the Data folder lookup, the benchmark run. |
| `Host/Platform` | What the host needs from an operating system: `Platform.h` is the portable interface (the window and frame loop, the audio output, the folder picker, where the app's and the user's folders are). `Sdl/` is SDL3's keyboard, pad and mouse (portable); `MacOS/` is the macOS side (the window into a Metal layer, CoreAudio, the folder dialog, the bundle's folders, the `.app` plist, icon and data-clone scripts); `MacOS.cmake` is the one per-OS build file. A Windows or Linux port is a new folder of the same shape ([Platform/README.md](../engine/src/Host/Platform/README.md)). |
| `Host/Render` | The renderer: `Renderer.h` is the portable interface (GPU objects cross it as the opaque handles of `GpuHandle.h`, the frame's colour target as `Platform::FrameTarget`, the formats as `PixelFormat`; `Backend.*` says which GPU API a run uses, `ZD_RENDER_BACKEND`), `FrameSubmission.h` what the host hands it for a frame, `RenderThread.*` the exe's K3D_Render thread and its hand-over, `FireRecording.*` a FIRe player's draw recorded for the thread, `ShaderManifest.*` the start-up check of the built shader libraries against the manifest the build wrote, `DebugCollision.*` the collision debug draw; `Metal/` holds the original pass bodies and `Vulkan/Passes/` compiles them against the Vulkan command interface, one source file per pass (G-buffer, lights, shadows, forward, post effects, particles, UI, video); the renderer's plain C++ is in a folder per concern beside it (`Scene/`, `ViewSettings/`, `Lights/`, `Shadows/`, `Particles/`, `Resources/`, `Constants/`, `PostProcessing/`, `AmbientOcclusion/`: the draw lists, the settings, the lights, the shadow decisions, the particle geometry, the materials, and the builders of the frame's and the passes' constant blocks), read through `MetalForPlainCpp.h` until the GPU layer ([after-finishing/vulkan-backend.md](after-finishing/vulkan-backend.md), V3). The shaders are `engine/shaders`, built into `.metallib` files by the OS's chain (`Platform/MacOS/MetalShaders.cmake`: glslang, `zd_spirv_to_msl`, `metal`) and loaded by name by `Host/Render/Metal/Device.mm`. |
| `Host/Overlay` | The status overlay (`ZD_OVERLAY=1`) and its text renderer; ours alone, never in the engine's way. |
| `Host/DebugFeatures` | The retail game's own developer features (`ZD_DEBUG`): their keys and text in the window. |
| `Host/Console` | The developer console (`ZD_CONSOLE`, ours; off by default): a text line in the window and in `--headless` that runs the DLL's Cheat and Debug pages by name and the play options ([after-finishing/dev-console.md](after-finishing/dev-console.md)). |
| `Host/DataPack` | The data optimiser's library: a pack of the retail data with each file once, textures cut into mip tiers, lossless sound and zstd, rebuilt and verified byte for byte ([after-finishing/data-optimiser.md](after-finishing/data-optimiser.md)). Ours; not part of the game. |
| `Host/Network` | The co-op line's transport, session and discovery, ours ([after-finishing/coop.md](after-finishing/coop.md) 5.4): `Transport.h` (peers, three channels, statistics) with an ENet backend, an in-memory loopback transport and `SimulatedLink` (latency, jitter, loss and duplication from a seed and a tick counter); `Session` (host and join, the handshake with protocol version, build, data fingerprint and names, ids 0 to 3, refusals with reasons, leave, host-quits); `Discovery` (Bonjour in `MacOS/`, a fake for tests). It includes nothing of the engine or the gamecode; the gamecode reaches a session only through `Abi/Coop.h`. |
| `Host/Tools` | Our command-line tools, one folder per executable: `Dump/` (`zd_dump`), `Fire/` (`zd_fire`), `Physics/` (`zd_physics`), `Sound/` (`zd_sound`), `Pack/` (`zd_pack`, the data optimiser), `Net/` (`zd_net_test`, the co-op transport's tests), `SpirvToMsl/` (`zd_spirv_to_msl`, a step of the shader build), `Play/` (the player run through the engine and gamecode: `PlayerSession` and the headless mode `ZOMBI --headless`), and single-file tools (`Scene`, `Nav`, `Scr`, `Bink`). |

The executables are `ZOMBI` (the window and, with `--headless`, the headless mode) and the dev-only tools `zd_dump`, `zd_scene`, `zd_sound`, `zd_physics`, `zd_nav`, `zd_fire`, `zd_scr`, `zd_bink` and `zd_pack` (the data optimiser, which also builds on its own). The `zd_` target and tool names are frozen: scripts and docs call them by name ([engine.md](engine.md), Build and run).

## 7. Gear: the base library

`Gear/` is LyN's own base library (`Extern/Gear` in the exe's source paths), compiled into both the engine and the gamecode: basic types (`Types.h`), byte readers, math and the random table (`Gear/Math/`), the render thread's primitives (`Gear/Thread/`: `Event`, `RecursiveMutex`, `Thread`), the logging layer (`Gear/Logging/`: coded log lines, traces, the `ZD_*` switch table, the fatal handlers, the assert dispatcher, the sink list and the fatal box) and the CPU profile (`Perf.h`, `Gear/Core/PerfReport.cpp`). Hub headers here (`Types.h`, `Gear/Math/Math.h`, `Gear/Logging/Log.h`, `Gear/Math/Random.h`) are included everywhere; a change to them recompiles the project and is judged by the object-code fingerprint.

## 8. The physics layers: Motion and MotionLibrary

There are two folders with almost the same name, and they are different layers. The names are LyN's and the exe's own; do not merge or rename them.

```
the gamecode (Rabbids)
      |  MOTION_* natives, physics::Interface (rays, sweeps, contacts)
      v
LyN/Motion         LyN's MOTION layer: .mtn files, collision groups, the manager and its two worlds,
      |            body wrappers, constraints and effectors made from the data, contact reports
      v
LyN/MotionLibrary  the physics library: world, bodies, shapes (sphere, box, capsule, convex hull,
                   triangle mesh), broadphase, narrowphase, solver, joints, queries
```

`LyN/Physics` is the `physics::Interface` the gamecode queries; it sits beside `Motion` and answers rays and sweeps through `MotionLibrary/Queries`. `LyN/Dynamics` (DYN) and `LyN/CollisionObject` (COB) are separate: the character controller and the level's static collision. See [formats/motion.md](formats/motion.md) (the engine layer) and [formats/motion_library.md](formats/motion_library.md) (the library).

## 9. How a frame flows

From the window to the screen, in the order the code runs (`Host::Tools::PlayerSession::frame` is the function that mirrors the exe's frame; the addresses are in its comments):

1. **Host loop.** `Host::Platform::run` (`Host/Platform/MacOS/App.mm`) waits for the display, reads SDL's input and calls the app's `AppHandler::update(dt, input)`; the app is `Viewer` (`Host/App/Viewer.cpp`). Headless runs call the same frame function from `Host/Tools/Play/HeadlessRun.cpp` with a fixed dt and no window.
2. **Engine update.** `PlayerSession::frame` (`Host/Tools/Play/PlayerSession.cpp`) sets TIME's clock and the frame's `LyN::Input`, then runs the exe's object pass: `LyN::World::Objects::pass` walks the world's objects by apply rank and runs each object's modifiers (skeleton, DYN, action kit, AI...).
3. **Gamecode.** An AI modifier (`LyN/AiNative`) calls its gamecode instance's `update(dt)` through `ai::Model` (`Abi/AiModel.h`); that is where `Rabbids/` runs: the controllers read the input, the behaviours and puppets move the actors, managers tick. The gamecode calls back into the engine only through the AI function table and the interfaces.
4. **Physics and callbacks.** After the pass, `LyN/Motion` steps the physics worlds (`MotionLibrary`), the queued physics queries run, and the world's after-physics callbacks run (the actor follows its puppet).
5. **Render preparation.** The render pass over the objects' modifiers, the flush of their changes, the render parameters per view, the registered K3D items (particles) and the sound system's update; FIRe's players advance (the HUD).
6. **Draw.** `AppHandler::render` (handed the frame's `FrameTarget`) calls `Host::Render::Renderer::encode` (`Host/Render/Metal`), which draws what K3D assembled: G-buffer, lighting and shadows, forward layers, post chain, particles, then FIRe's HUD and the overlay, into the window's drawable.

That is the order with the draw in line (`ZD_RENDER_THREAD=0`, and the default of every headless run and regress case: the exe's own `+0x3D8` = 0 path). With `ZD_RENDER_THREAD=inline` or `1` (`1` is the window's default) the frame is the order of the exe's frame with its render thread on ([after-finishing/render-thread.md](after-finishing/render-thread.md)): `PlayerSession::frameRun` runs TIME's step (`frameStart`), then the hand-over of the last frame's data (`frameSubmit`: the STR count, the views' render parameters, the objects' changes, the K3D items' step, FIRe's advance; then the host's hook: `Viewer::feedRenderer` fills the renderer's pending submission and `Renderer::takeSubmission` takes it whole, copying what the draw reads of the game's live state), then the update (`frameUpdate`), then the wait for the draw (the hook `waitFinished`), then the tail (`frameEnd`). The draw (`Renderer::draw`) runs on `Host::Render::RenderThread`'s thread (`1`) or in line (`inline`, the oracle), one frame behind the update; the window's drawable, its pacing and the present are the render thread's too (`Host::Platform::drawFrame`).

Rendering runs in the order of the exe's own frame; the renders are compared pixel for pixel against baselines ([formats/render_order.md](formats/render_order.md)). The player's part of the frame is in [player.md](player.md), Objects and frame order.

## 10. Where things are logged

One layer, `Gear/Logging/`, and three kinds of output ([conventions.md](conventions.md) section 8):

- **Coded lines** (`Gear::logCoded`, `[Tag]SEV####: text`), LyN's own style for errors and warnings; the register of the original's lines is [after-finishing/lyn-log-codes.md](after-finishing/lyn-log-codes.md).
- **Plain log lines** (`LOG_INFO`, `LOG_WARN`, `LOG_ERROR`) for status and the host's own messages.
- **Traces** (`Gear::trace`), the developer text a `ZD_*_TRACE` switch turns on.

Every `ZD_*` environment variable is declared once in `Gear/Logging/DebugSwitchTable.cpp`; `ZOMBI --list-switches` prints them and [debug_switches.md](debug_switches.md) is generated from the table. The headless mode's per-frame tables are the check scripts' input and are part of the output contract ([after-finishing/output-contract.md](after-finishing/output-contract.md)). Wave 8 (LyN-style logging parity, designed in [after-finishing/wave8-logging-parity.md](after-finishing/wave8-logging-parity.md)) is done: 8a: `Gear/Logging/Assert.*` (the exe's assert dispatcher and `GEAR_ASSERT`), `Sink.*` (its sink list) and `FatalBox.*` (the box a windowed run shows for an uncaught exception), `Host/App/StartupError.*` (the boot's message boxes) and `Host::Platform::fatalBox` (one function per OS); 8b-1, the log layer: `Module.*` (the module registry and `ZD_LOG`'s levels), `LogSink.*` (every line is a record for a list of sinks, the console sink is stderr as ever), `LogFile.*` (the windowed game's log file in `Host::Platform::logDir()`, `ZD_LOG_FILE`) and the channels of `Trace.*` that took the ad hoc prints; 8b-2, the module of each plain log site (`LOG_INFO(Gear::Module::K3D, ...)`, by the file's folder); 8c, the exe's option parser (`Host/App/ExeOptions.*`, [formats/engine_options.md](formats/engine_options.md)) and the check of AIFunctionsMapping.txt; 8d, the shader manifest (`Host/Render/ShaderManifest.*`: there is no shader cache, the shaders are built at build time).

## 11. How to find where a game feature lives

1. **Start from the docs.** The feature's spec names its classes and addresses: [gameplay/](gameplay/) (zombies, firearms, melee, inventory, scanner, loot, score, weather...), [gameplay/flow.md](gameplay/flow.md) (campaign, saves, front end, scripts, streaming), [player.md](player.md), [levels.md](levels.md), [gpe/](gpe/) (doors, movers, commodes) and the file-format specs in [formats/](formats/).
2. **A class name is a file name.** `PlayableActor`, `BunnyActor`, `Weapon_Entity`, `Hud`: search for the class and you find its file, because files are named after the class they hold (a family file such as `ZombieActions.cpp` holds several small ones: grep the class). A name that has changed is in the register `docs/names.csv` with its old name and the reason.
3. **An AI native's prefix names the module.** `DYN_` is `LyN/Dynamics`, `ACT_` `LyN/Actions`, `SKL_` `LyN/Skeleton`, `OBJ_` and `MDF_` `LyN/Objects`, `WOR_` `LyN/World`, `SND_` `LyN/Sound`, `CAM_` `LyN/Camera`, `IO_` `LyN/Input`, `MTH_` `LyN/Math`, `SCR_` `LyN/Script`, `VIS_` and `MATANIM_` `LyN/K3D`, `PAR_` `LyN/Particles`, `ZDE_` `LyN/Zones`, `NET_` `LyN/NodeNetwork`, `STR_` `LyN/Strings`, `TBL_` `LyN/Tables`, `TIME_` `LyN/Time`, `EVE_` `LyN/Events`, `COB_` `LyN/CollisionObject`, `MOTION_` `LyN/Motion`. `data/abi_map.csv` lists every native with its index.
4. **A file extension names the module.** `.bfz` `BigFile`; `.obj` `Objects`; `.wor` and `.wog` `World`; `.ack` and `.act` `Actions`; `.trl` `EdgeAnimation`; `.skn` `Skeleton`; `.dyn` `Dynamics`; `.coi` `CollisionObject`; `.mtn` `Motion`; `.zde` `Zones`; `.nav` and `.nmo` `NavigationModifier`; `.geo`, `.lod`, `.mta`, `.lig` `K3D`; `.par` and `.pam` `Particles`; `.rdp` `RenderParams`; `.feu`, `.ffd`, `.fir` `FIRe`; `.txd` and `.oli` `Texts`; `.snk`, `.skm`, `.snf`, `.snl`, `.sld` `Sound`; `.eru`, `.mdl`, `.ins` `Script`; `.tre` `Events`; `.reflx` and `.rflxi` the gamecode's `Reflection`.
5. **An address in a comment is the original's.** `// 0x1027FB50` cites the function in `ZOMBI.exe` (addresses from `0x400000` up) or in the DLL (from `0x10000000`) that the code mirrors; the Ghidra names for them are in `tools/ghidra/`.
6. **Common features, by folder.**

| Feature | Where |
|---|---|
| Player movement, stamina, torch | `Rabbids/Player`, `LyN/Dynamics`, `LyN/Camera` |
| Zombies: senses, pursuit, attacks, hordes | `Rabbids/Bunnies`, `Rabbids/Behaviours/Zombies`, `LyN/NavigationModifier`, `LyN/Pilot` |
| Weapons, shooting, melee, damage | `Rabbids/Weapons`, `Rabbids/Behaviours/Player`, `LyN/Physics` |
| Gore, blood, dismemberment | `Rabbids/Effects`, `LyN/K3D` (texture projectors), `LyN/Particles` |
| Inventory, the GamePad, scanner, notebook, minimap | `Rabbids/UserInterface/GamePad`, `Rabbids/Gameplay/Scanner`, `LyN/FIRe` |
| HUD and menus | `Rabbids/UserInterface`, `LyN/FIRe`, `LyN/Strings`, `LyN/Texts` |
| Doors, ladders, vaults, loot, the Safe House | `Rabbids/Gameplay` |
| Missions, level loading, the campaign, cinematics | `Rabbids/Flow`, `Rabbids/Triggers`, `LyN/World`, `LyN/Events`, `LyN/Script` |
| Saves and continue | `Rabbids/Save`, `LyN/SaveGame` |
| Sound and music | `LyN/Sound`, `Rabbids/Audio` |
| Physics and ragdolls | `LyN/MotionLibrary`, `LyN/Motion`, `Rabbids/Puppet` |
| Rendering, lighting, post effects | `Host/Render/Metal`, `engine/shaders`, `LyN/K3D`, `LyN/RenderParams` |
| Video and the boot logos | `LyN/Bink`, `LyN/BootEnvironment` |
| The window, input devices, audio output | `Host/Platform` |
| Debug switches and developer tools | `Gear/Logging`, `Host/DebugFeatures`, `Host/Console`, `Host/Tools` |

If the feature is not in the table, grep the docs for its in-game name first; the specs cite the classes.

## 12. Where the rest of the repository fits

- `docs/`: the specification ([README.md](README.md) is its index; [roadmap.md](roadmap.md) is the plan and the working rules; [fidelity.md](fidelity.md) what "faithful" means; [deviations.md](deviations.md) every difference from the original; [known-bugs.md](known-bugs.md) the original's bugs we reproduce; [open-traces.md](open-traces.md) what is not traced yet; `names.csv` the names register). `docs/after-finishing/` holds plans for after the faithful game, including the facelift's own plan ([target-structure.md](after-finishing/target-structure.md), [cleanup-plan.md](after-finishing/cleanup-plan.md)).
- `tools/`: `regress.sh` (the regression runner), `check_*.py` (one check script per behaviour, named after its regress case), the format and doc checkers, and the facelift's tooling ([after-finishing/facelift-tools.md](after-finishing/facelift-tools.md)).
- `data/`: tables derived from the original that the tools and the build read (`abi_map.csv`, `dll_interfaces.csv`, `names_exe.csv`, `serializer_labels.csv`, `resource_types.json`). No game assets.
