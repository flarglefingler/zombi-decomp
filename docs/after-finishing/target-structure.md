# The target structure: where every file, name and print goes

Written 2026-11-15 as the design step between [cleanup-plan.md](cleanup-plan.md) (the audit and the first waves, 0 to 1b done) and wave 2. The user's brief: the code was lazily grouped (too many small files that could be merged, odd names, code that reads too literally), and they want an organised codebase with some familiarity, not age for the sake of matching. This document is the decision and the map; **no source file was changed** when it was written. (Status 2026-11-16: waves 2c and 2d are done, the `move` rows are applied and the tree has the folders, file names and namespaces of this document; the `merge-into` and `split` rows wait for waves 4 and 5: [cleanup-plan.md](cleanup-plan.md), section 12. The same day the map was reviewed (section 16): 908 files instead of 1,155, a granularity rule, about 45 classes moved to the family they belong to; the numbers in sections 1, 2, 5, 7 and 8 are those of the map before the review, section 16 and the CSV are current.) What is committed with it:

| file | what |
|---|---|
| this file | the target tree, the naming rules, the module table, the gamecode regrouping, the behaviours analysis, the debug-print inventory, the logging layer, the wave plan v2 |
| [target-structure.csv](target-structure.csv) | the machine-readable map: one row per source file of `engine/src` (1,944 files, 1,946 rows: two files are split in two), columns `old_path, new_path, action, merge_group, new_namespace, notes` |
| `tools/cleanup_target_map.py` | the generator and checker of that CSV (rules below); `csv`, `check`, `counts`, `areas`, `tree`, `modules`, `behaviours`, `small` subcommands |
| `docs/names.csv` | 90 new rows with status `proposed` (the invented names, the module folders, the namespaces): `tools/cleanup_names.py validate` is clean |

Contents: 1 the numbers and the decisions, 2 top-level names and the tree, 3 the conventions (namespaces, file names, READMEs, the case-only trap), 4 the LyN modules, 5 the gamecode regrouping, 6 the invented names, 7 the merge rules and the map, 8 the behaviours analysis, 9 the debug-print inventory, 10 the logging layer, 11 the Host layer, 12 the wave plan v2, 13 spot-checks and decisions for the user, 14 what the Wii U demo says, 15 reproducing.

## 1. The headline numbers and the decisions

| area | files before | files after | change | lines |
|---|---|---|---|---|
| `abi/` to `Abi/` | 25 | 25 | 0 | 3,747 |
| `gear/` to `Gear/` | 16 | 16 | 0 | 1,008 |
| `lyn/` to `LyN/` | 909 | 628 | -31% | 112,955 |
| `rabbids/` to `Rabbids/` | 827 | 385 | -53% | 133,625 |
| `host/` to `Host/` | 167 | 101 | -40% | 43,708 |
| **all** | **1,944** | **1,155** | **-41%** | 295,043 |

(1,944 counts every tracked file under `engine/src`, including 9 `.cmake` and `.in` files that only move; the plan's 1,935 counts C++ sources.) The gamecode loses the most because its fragmentation was real: the median gamecode file goes from 89 lines to 246, and the files under 60 lines from 271 to 25. The engine loses less on purpose: its small files mirror the original's own functions (MOTION's collision routines are one function per pair), so they are merged into families (all sphere pairs in one file) but not dissolved. `rabbids/behaviours` goes from 143 files to 38 (section 8). After the merge no file is over 1,500 lines except four single files that were already that large and stay whole until their folder's wave decides (the SLib system 2,479, the world's object list 1,900, the Metal renderer 1,794, the tools export 1,649).

**What I decided** (the user may veto any of it; section 13 lists the likely ones):

1. Top level `Abi/ Gear/ LyN/ Rabbids/ Host/`, PascalCase folders everywhere (the user's own src/LyN/K3D, src/Rabbids/Behaviours).
2. LyN's modules take **full words** where the tag abbreviates a plain word (`Actions`, `World`, `Dynamics`, `Math`, `Sound`...) and keep the tag where it is a name (`K3D`, `FIRe`, `Bink`, `Pilot`); each module has a README that says the tag and what the original calls it. 39 modules, table in section 4.
3. Namespaces mirror folders in PascalCase for the engine (`LyN::World`), one flat `Rabbids` namespace for the gamecode, and the boundary (`Abi`) keeps the exe's own spellings (`ai::`, `FIRe::`, `reflx::`...).
4. The gamecode's 23 folders become 18 families by what they do (section 5): Behaviours, Entity, Puppet, Player, Zombies, Weapons, Gameplay, Triggers, Managers, UserInterface (Hud, GamePad, Inventory, Dialogue, Menus), Flow, Save, Audio, Camera, Effects, plus Library, Math, Reflection.
5. Files are named after the class they hold (registered class names keep their exact spelling), merged families after the family; a file name that two LyN modules would share gets its module's word in front.
6. `zd_` goes (provenance to `docs/names.csv` and the header comment); invented names for format-ish systems (section 6).
7. Debug prints: delete what is port-era noise, keep real diagnostics, and put the output the check scripts read behind one layer; add coded `[Tag]SEV####` lines through a thin `logCoded` where the exe has one (19 lines, all located in section 10) and in a reserved 9xxx range for our own warnings.
8. Waves 2 to 7 run one after another (section 12).

## 2. The top level and the tree

`engine/src` keeps its five parts, now PascalCase: **`Abi/`** (the boundary between the exe's engine and the gamecode library: the AI function table and the interfaces; header-only), **`Gear/`** (LyN's base library, linked into both binaries), **`LyN/`** (ZOMBI.exe's engine, one folder per LyN module), **`Rabbids/`** (Rabbids.win32.f.dll, the gamecode) and **`Host/`** (what stands in for the exe's Windows and Direct3D layer, and our programs). Reasons: these are the original's own parts and names (`LyN` in the exe's paths, `Gear` in `extern/gear`, `Rabbids` the DLL), and `Abi` and `Host` are the two names we had to invent. I considered `Boundary` for `Abi` (the original's folder is `AInative`, so `AiNative` would be the faithful word) and kept `Abi`: it is the word every developer reads correctly, and the README says "the AINative interface". The real LyN tree is `LyN/Contrib/<Module>/Sources/<Area>/<TAG>_<Name>.cpp` with `Extern/` beside it (`Extern/Gear`, `Extern/EDGE`), so `Gear` at the top beside `LyN` matches `Extern/Gear`'s role without pretending to be inside it.

The tree to three levels (the number is the file count after the merge; a folder under a module that is not shown has fewer than three files):

```
engine/src/
  Abi/                       25   the AI function table, the interfaces the gamecode gets, the handles
  Gear/                      16   Core/ (Types, Bytes, InlineVec...)  Logging/ (Log, Fatal, DebugSwitches...)  Math/ (Math, Random, CrtRand)
  LyN/                      628   one folder per LyN module (section 4)
    Actions/ AiNative/ Animation/ BigFile/ Bink/ BootEnvironment/ Camera/ CollisionObject/ CRuntime/ Dynamics/
    EdgeAnimation/ Events/ FIRe/ Input/ K3D/ Math/ Motion/ MotionLibrary/ Navigation/ NavigationModifier/
    NodeNetwork/ Objects/ Particles/ Physics/ Pilot/ Reflection/ RenderParams/ Resource/ SaveGame/ Script/
    Skeleton/ Sound/ Strings/ Tables/ Texts/ Time/ UserManager/ World/ Zones/
      K3D/        GpuSprite/ MaterialAnimation/ Occluder/ Visual/ + 22 files
      MotionLibrary/  Ccd/ Collision/ Joints/ Queries/ Shapes/ Solver/ + 8 files
      Sound/      SLib/ Snf/ Snk/ Snl/ + files          FIRe/  ActionScript/ DisplayList/ Swf/ Tessellation/ + files
      Events/     Tracks/ + files                       Actions/  Tree/ + files
  Rabbids/                  385   the gamecode (section 5)
    Audio/ (Music Sondra Sound)  Behaviours/ (Player Zombies)  Camera/  Effects/  Entity/  Flow/ (GameFlow Loading Missions)
    Gameplay/ (Doors Hazards Interactive Loot MiniMap MountedWeapon Mover Props Raven Scanner Traversal)
    Library/  Managers/  Math/  Player/ (HumanPuppetFPS HumanPuppetThird PlayableActor PlayerController PlayerManager)
    Puppet/  Reflection/  Save/ (Records SaveManager)  Triggers/
    UserInterface/ (Dialogue GamePad Hud Inventory Menus)  Weapons/ (AimingHelp Projectiles Weapon_Entity)  Bunnies/ (BunnyActor BunnyController BunnyPuppet Horde Spawning)
  Host/                     101
    App/ DebugFeatures/ Overlay/ Platform/ (MacOS Sdl) Render/ (Metal) Tools/ (Bink Dump Fire Nav Physics Play Scene Scr Sound)
```

`docs/engine.md` Layout keeps the system grouping (physics, graphics, sound...) as a table, as wave 1 left it; wave 7 turns it into docs/architecture.md.

## 3. The conventions

### 3.1 Namespaces

| part | rule | example |
|---|---|---|
| engine | `LyN::` plus the module folder's name | `LyN::World`, `LyN::K3D`, `LyN::FIRe::ActionScript` |
| gamecode | one flat `Rabbids` | `Rabbids::PlayableActor` |
| registered namespaces of the DLL | stay as spelled (`sharedLib`, `rabbids_save`) | `sharedLib::SoftCol` |
| boundary | the exe's own namespaces, byte for byte | `ai::Model`, `FIRe::FIRe_Interface`, `reflx::ClassRegistratorInterface`, `physics::Interface`, `TeXTs::DialogSDK` |
| helpers | `Detail` inside the owner | `Rabbids::Detail` |
| gear | `Gear` | `Gear::Vec3` (was `core::Vec3`) |
| host | `Host::<Area>` | `Host::Tools` |

Why the gamecode stays flat although the user asked for folders to mirror namespaces: the DLL itself is flat (`rabbids::PlayableActor` is the name its registry holds and the name Ghidra and `docs/` use), the gamecode's folders include each other in one 53-folder cycle (so a sub-namespace per folder would need a qualifier or a using in nearly every file), and a folder is a navigation aid while a namespace is a promise about dependencies the code does not keep. The engine's modules, by contrast, are real units with a module-relative include rule, so `LyN::World` is honest. **One trap**: inside `LyN`, a name `FIRe::` finds `LyN::FIRe` first and hides the boundary's `::FIRe::FIRe_Interface`; the abi's uses are written `::FIRe::` (the only collision: `TeXTs` against `Texts` differ in case and are fine). The namespaces of the exe's own services that the abi declares (`ai`, `navigation`, `physics`, `savegame`, `bootEnvironment`, `reflx`, `slib`, `snf`, `snk`, `snl`, `loading`, `io`) are shared by the abi's interface and the engine's implementation today; the engine's half moves into `LyN::<Module>` and the abi's half stays, so these are moves of types, not renames of namespaces (the `docs/names.csv` rows skip them).

### 3.2 File names: class names, not K3D_VideoRenderer.cpp

LyN's own files are `<TAG>_<name>.cpp` (K3D_VideoRenderer.cpp, ACT_node_action.cpp) because C had no namespaces: the prefix does the job a folder and a namespace do for us. Here the folder carries the tag (LyN/K3D/VideoRenderer.cpp reads as `K3D_VideoRenderer`), the include path is module-relative ("K3D/Material.h" style), and a file named after its class is what every C++ reader and tool expects. So: **class names**, PascalCase; a file with several classes is named after the family (`HitBehaviours`, `CollideSphere`); a registered class keeps its exact spelling even with underscores (`Weapon_Entity`, `AI_Spawner_Template`, `APPAim`, `DRCManager`), so `grep` and Ghidra find it. The one place LyN's prefix idea earns its keep is a name that two modules would share: Modifier.h exists in sixteen modules and Natives.h in thirteen, and an editor's tab or a stack trace would not say which. The generator therefore puts the module's word in front of any LyN file name that is not unique (ActionModifier.h, SoundNatives.h, SnlModifier.h); the map has the result.

### 3.3 The folder README

Every module and every top gamecode family has a `README.md` of this shape (6 to 20 lines; wave 7 collects them into docs/architecture.md):

```
# <Folder>: <one line of what it is>

Original: <what the exe, the DLL, JD4 or the Wii U builds call it: tag, class names, file prefix, source path>.
LyN tag: <tag as LyN spells it, e.g. WORld>      Namespace: <LyN::World>      Folder before: <lyn/wor>
Holds: <the five to ten things in it, one phrase each, naming the files>
Reads: <the file formats it reads: extension and tag>      Natives: <the AI-table prefix it implements, e.g. WOR_*>
Docs: <docs/formats/world.md ...>      Open: <the OT-xxxx items, [I] marks that live here>
Not here: <what a reader might look for here and where it is>
```

The README is the place for the abbreviation story the user raised: the folder is `World`, the README says "LyN tag WOR (the log tag is spelled `WORld`)".

### 3.4 The case-only trap (a note for wave 2)

macOS file systems are case-insensitive, and `tools/cleanup_move.py` (like `cleanup_names.py validate`) refuses a rename whose old and new paths differ only in case: `lyn` to `LyN`, `abi` to `Abi`, `gear`, `rabbids`, `host`, and in the module level `lyn/k3d` to `K3D`, `fire` to `FIRe`, `bink`, `pilot`, `time`, `physics`, `navigation`; in the gamecode `behaviours` to `Behaviours`, `camera`, `entity`, `player`, `puppet`, `managers`, `weapons`. In the CSV 122 file rows are case-only for the same reason (a one-word file such as `abi/handles.h` to Abi/Handles.h), and their `notes` say so. The procedure, written for wave 2c:

1. Case-only renames go **through a temporary name in the same commit**: `git mv engine/src/lyn engine/src/lyn.tmp`, then `git mv engine/src/lyn.tmp engine/src/LyN` (git records one rename; the file system never sees two names that differ by case). Do the five top folders first, then the module and family folders, then the files, each level in its own commit so `git diff -M` stays a list of pure renames.
2. `cleanup_move.py` needs a `--via-temp` option (a case-only row is moved in two `git mv`s with the temp name `<name>.zdtmp`); until it has one, wave 2c does these by hand with the includes and CMake rewritten by the tool's text pass. The validator's refusal stays for every other case.
3. The CMake source lists, the include roots (`src`, src/LyN, src/Host), `tools/regress.sh`'s boundary regex, `tools/abi_table.py`'s output path and `ZD_GAMECODE_INCLUDE`'s link names are case-sensitive on any other machine and on CI: they are updated in the same commit (wave 1's notes list where they are).
4. Never rename a folder to a name that only differs in case from a *sibling* (`Math` in `LyN` and in `Rabbids` are different parents, fine; `lyn/mot` and `lyn/motion` become `MotionLibrary` and `Motion`, which differ in spelling).

## 4. The LyN modules

The table is generated (`tools/cleanup_target_map.py modules`). **LyN tag** is the module's tag as the exe, JD4 or the logs spell it; **what the original calls it** cites the evidence: `JD4` is the Just Dance 4 ELF (names and structure only), `PS4` the eboot and prx, `Wii U` the Wii U builds. The evidence is the reason a name was chosen; where there is none the name is ours and says so.

| old folder | new folder | new namespace | LyN tag | what the original calls it | notes |
|---|---|---|---|---|---|
| `lyn/act` | `LyN/Actions` | `LyN::Actions` | ACT | `ACT_*` (JD4: 314 functions, ACT_node_action.cpp); engine object type `ViD_ENGTYPE_ACTions` | action kits (.ack), actions (.act), the action tree, the ACT natives |
| `lyn/ai` | `LyN/AiNative` | `LyN::AiNative` | AI | `ai::Engine`, `reflx::ClassRegistrator`; engine object type `ViD_ENGTYPE_AINATIVE`; the PC build's folder `AInative\bin\dll\` | loads the gamecode library and gives it the function table; the AI modifier |
| `lyn/ani` | `LyN/Animation` | `LyN::Animation` | ANI | `ANI_*` (JD4); component class 14 | the animation component (.ani) without an action kit |
| `lyn/big` | `LyN/BigFile` | `LyN::BigFile` | BIG | `big::` (PC exe); log tag `[BIGfile]` (JD4); BIG_read_buffer.cpp (JD4) | .bfz archives, key library, LZO, chunk cache |
| `lyn/bink` | `LyN/Bink` | `LyN::Bink` | Bink | RAD Bink; `bink::BinkPlayer` (PS4/PC exe), log tag `[Bink]` | kept: a product name |
| `lyn/boot_environment` | `LyN/BootEnvironment` | `LyN::BootEnvironment` | bootEnvironment | `bootEnvironment::Implementation` (PS4 eboot, PC exe) | boot splash and hand-off |
| `lyn/cam` | `LyN/Camera` | `LyN::Camera` | CAM | `CAM_*` (JD4) | viewports, the view and field of view the gamecode sets |
| `lyn/cob` | `LyN/CollisionObject` | `LyN::CollisionObject` | COB | `COB_*` (JD4: COB_NavWall.cpp), `GMAT` | collision objects (.coi), collision meshes, game materials, the COB world |
| `lyn/crt` | `LyN/CRuntime` | `LyN::CRuntime` | CRT (MSVCR110) | the exe's import of `msvcr110.dll` (`abi/msvcr110.h`) | libm and qsort as the VS2012 CRT does them |
| `lyn/dyn` | `LyN/Dynamics` | `LyN::Dynamics` | DYN | `DYN_*` (JD4: 142 functions) | the character controller (.dyn) |
| `lyn/edgeanim` | `LyN/EdgeAnimation` | `LyN::EdgeAnimation` | Edge | JD4 `edgeanim*` files; Sony's Edge Animation (a product name) | track lists (.trl) and the Edge runtime |
| `lyn/eve` | `LyN/Events` | `LyN::Events` | EVE | `EVE_*` (JD4); log tag `[EVE]`; `ViD_ENGTYPE_EVEnts` | event track lists (.tre), the transport, the track classes |
| `lyn/fire` | `LyN/FIRe` | `LyN::FIRe` | FIRe | `FIRe::FIRe_Interface` (PC exe, Wii U vtable `FIRe::FIRe_Interface`) | kept: the exe's own name of its Flash player |
| `lyn/io` | `LyN/Input` | `LyN::Input` | IO | `IO_*` (JD4: 621 functions) | only the input half of LyN's IO exists here (the file natives live in `LyN/BigFile`) |
| `lyn/k3d` | `LyN/K3D` | `LyN::K3D` | K3D | `K3D_*` (JD4: 214 files); `LyN\Contrib\K3D\Sources\` (PS4 and Wii U paths) | kept: a product name |
| `lyn/lyn` | `LyN/UserManager` | `LyN::UserManager` | LyN | `LyNUserManagerInterface` / `LyNUserManagerImplementation` | the folder `lyn/lyn` was a name clash with the top folder |
| `lyn/mot` | `LyN/MotionLibrary` | `LyN::MotionLibrary` | mot | the exe's `Motion` module (Wii U vtables `Motion::*`, `Motion::Module`) | the physics library: bodies, shapes, narrowphase, solver |
| `lyn/motion` | `LyN/Motion` | `LyN::Motion` | MOTION | `MOTION_*` natives (108 in the table), `.mtn` files | LyN's layer over the library: managers, `.mtn`, modifier |
| `lyn/mth` | `LyN/Math` | `LyN::Math` | MTH | `MTH_*` (JD4: 484 functions); `mth::RandomSeedInterface` | the exe's transform-block and vector helpers |
| `lyn/nav` | `LyN/NavigationModifier` | `LyN::NavigationModifier` | NAV / NMOB | `ViD_ENGTYPE_NAVigation`, `NavmeshMOB`; class 0x50 / 0x51 | the world modifier that carries a `.nav` into Pilot |
| `lyn/navigation` | `LyN/Navigation` | `LyN::Navigation` | navigation | `navigation::Implementation`, `EditorImplementation`, `Interface` (PC, PS4, Wii U) | kept: the exe's namespace |
| `lyn/net` | `LyN/NodeNetwork` | `LyN::NodeNetwork` | NET | `NET_*` natives (node graph: `NET_NearestNodeOfPos`) | NET here is a node graph (ladder networks), not a network connection |
| `lyn/obj` | `LyN/Objects` | `LyN::Objects` | OBJ / MDF | `OBJ_*` (JD4: 263), `MDF_*`; `OBJ_Interface` (Wii U vtable) | game objects and modifiers (components) |
| `lyn/physics` | `LyN/Physics` | `LyN::Physics` | physics | `physics::Interface` and the `physics::` query classes (Wii U vtables) | kept: the exe's namespace |
| `lyn/pilot` | `LyN/Pilot` | `LyN::Pilot` | Pilot | `Pilot::INavMesh` etc. (Wii U vtables); middleware name | kept: a product name |
| `lyn/rdp` | `LyN/RenderParams` | `LyN::RenderParams` | RDP | `ViD_ENGTYPE_RenDerParams`, `K3D_RenderParamsManager` | render-parameter blocks (.rdp) |
| `lyn/reflx` | `LyN/Reflection` | `LyN::Reflection` | reflx | `reflx::ClassRegistrator`, `reflx::Introspector` (exe) | the engine's reflection services |
| `lyn/res` | `LyN/Resource` | `LyN::Resource` | res | no direct name (file header / serializer) | resource container reader |
| `lyn/savegame` | `LyN/SaveGame` | `LyN::SaveGame` | SAV | `savegame::SaveImplementation`, `SM_*` states; Wii U path Contrib/Ambre/Sources/SAVeslot2/SAV_SaveImplementation.cpp | belongs to LyN's `Ambre` contrib (save slots `SAVeslot2`, file prefix `SAV_`) |
| `lyn/scr` | `LyN/Script` | `LyN::Script` | SCR | `SCR_*` (JD4: 652); log tag `[Script]`; `SCR_AIDll_Model` | the script evaluator and natives |
| `lyn/skl` | `LyN/Skeleton` | `LyN::Skeleton` | SKL | `SKL_*` (JD4); `ViD_ENGTYPE_SKeLeton` | skeletons (.skn) and the skeleton modifier |
| `lyn/snd` | `LyN/Sound` | `LyN::Sound` | SND / SLib | `SND_*` natives, `SLib_*` (JD4: 137 files), `slib::` | sub-folders keep the exe's names (`SLib`, `Snf`, `Snk`, `Snl`) |
| `lyn/str` | `LyN/Strings` | `LyN::Strings` | STR | `STR_*` natives (display groups, `STR_Display_W`) | LyN's numbered-text store, separate from FIRe |
| `lyn/tbl` | `LyN/Tables` | `LyN::Tables` | TBL | `TBL_*` (15 natives), log tag `[TBL]` | object groups (.grp), shapes (.shp), the outfit modifier |
| `lyn/time` | `LyN/Time` | `LyN::Time` | TIME | `TIME_GetDT`, `TIME_Get` | the frame clock |
| `lyn/txt` | `LyN/Texts` | `LyN::Texts` | TXT | `TeXTs::DialogSDK` (exe), `ViD_ENGTYPE_TeXTs`, `TXT_*` | texts and dialogue files (.txd, .oli) |
| `lyn/vfx` | `LyN/Particles` | `LyN::Particles` | PAR | `PAR_*` (JD4: 12 files), `K3D_PARticule` | particle systems (.par) and emitters (.pam); `vfx` was our word |
| `lyn/wor` | `LyN/World` | `LyN::World` | WOR | `WOR_*` (JD4), `WORld` log tag, `worldquery::` | worlds, loading, object pass, callbacks |
| `lyn/zde` | `LyN/Zones` | `LyN::Zones` | ZDE | `ZDE_*` (JD4: 82 symbols), log tag `[ZON]` | zones (.zde): sphere/box volumes and their queries |

Notes on the table:

- **`savegame` is `SaveGame`, the exe's `SAV` / `SaveImplementation`.** The Wii U build's own source path is `d:/Perforce/LyN/Contrib/Ambre/Sources/SAVeslot2/SAV_SaveImplementation.cpp`: our save module is the original's `SAV` (file prefix `SAV_`, "SAVeslot2", the second save-slot system) and it lives in LyN's **Ambre** contrib, which also holds the online RenDezVous services (`AccountLookup`, `FriendSynchro`, `Leaderboard`, `MessageStore`, `ServerNotification`, `UserContentStore`, `UserStorageExtension`; the Wii U build lists their `<Service>ProtocolDDL.h`). We have no RenDezVous (the PC build's online code is out of scope), so `SaveGame` stays small; its class `Files` becomes the exe's `SaveImplementation` (rows in `docs/names.csv`), its methods `save`, `load`, `enumerate`, `remove`, `commit`, and the `SM_*` states named in the header comment.
- **The real casing of LyN's contrib modules is `K3D`, `ViD`, `Ambre`** (PS4 and Wii U strings: `Contrib\K3D\Sources\Rendering2D\VIdeoPlayer\K3D_VideoRenderer.cpp`, `Contrib\ViD\Sources\Common\VIdeoPlayer\VIP_VideoPlayerImpl.cpp`, with the typo `VIdeoPlayer` copied between them). `ViD` is the world/object data side (`ViD_ENGTYPE_*`, `ViD::b_RayCast`): it has no folder of its own in our tree because its parts are spread over `World`, `Objects` and `Script`; the README of `World` says so.
- **Two modules cannot take the plain word.** `Motion` and `MotionLibrary`: `mot` is the physics library inside the exe (`Motion::Module`, the `mot_*` functions) and `motion` is LyN's layer over it (the `MOTION_*` natives, `.mtn` files); `Physics` is the `physics::Interface` the gamecode queries. `Navigation` (the exe's `navigation::Implementation`), `NavigationModifier` (the NAV world modifier that loads a `.nav`) and `Pilot` (the middleware) are three things. `Input` is the half of LyN's IO we have (the natives `IO_FileGetF` and friends live in the file code); `NodeNetwork` is `NET`: a node graph (the ladders' networks), not a network connection.
- **`CRuntime`** is the exe's import of `msvcr110.dll` (libm and `qsort` as the VS2012 CRT does them: deviation 9); `AiNative` is the folder the PC build ships the DLL in (`AInative/bin/dll`) and the engine object type `ViD_ENGTYPE_AINATIVE`.
- **Sub-folders keep the exe's names where there are any**: `SLib` (JD4's `SLib_*`, 137 files), `Snf`, `Snk`, `Snl` (the three sound interfaces; their expansions are not in the evidence, [I] fields/kits/music), `ActionScript` and `Swf` in `FIRe`, `Occluder`, `GpuSprite`, `MaterialAnimation` in `K3D`.
- Every module folder gets the README of 3.3; the engine ones are written in wave 5 with the module's merge, the gamecode ones in wave 4.

## 5. The gamecode, regrouped

Today's 23 folders mixed things the game keeps apart: `puppet/` held a controller (`Steering`), a collision zone (`SoftCol`) and an action lookup (`GenericActionMap`) beside `Puppet`; `bunny/` held an actor, a controller, a puppet, a spawner, a horde and a navigation helper; `drc/`, `gpe/` and `managers/` had 35, 55 and 69 files at their root; `entity/` held the actors' base while `player/` held the player's. The regrouping is by what a reader is looking for, with one folder per family and a class folder wherever one class owns several files. Old folder to new, in order of the old list:

| old folder | new | why |
|---|---|---|
| `behaviours` (143 files) | `Behaviours/` with `Player/` and `Zombies/` (38) | by family, section 8 |
| `bunny` (60) | `Bunnies/` with `BunnyActor/ BunnyController/ BunnyPuppet/ Horde/ Spawning/` (23) | "bunny" is the DLL's word for the enemies (the DLL's own folder was `bunny`; the classes are `BunnyActor`, `BunnyController`, `BunnyPuppet`), so the folder is `Bunnies` (renamed from `Zombies` after wave 4.2, 2026-11-17); the tuning, behaviours and docs keep saying zombie (`ZombieBehaviourTable`, `ZombiTunning`, `Rabbids/Behaviours/Zombies/`), the README explains |
| `camera` (12) | `Camera/` (4) | the `CAM_*` classes |
| `dialog` (6) | `UserInterface/Dialogue/` (4) | what the player reads |
| `drc` (87) | `UserInterface/GamePad/` (46 with the manager) | DRC is the Wii U GamePad's codename; the apps keep their `APP*` names; the manager moves in (it is the GamePad's) |
| `entity` (15) | `Entity/` (9) | `Entity`, `Actor`, `ActorDetector` |
| `flow` (64) | `Flow/` (GameFlow, Loading, Cheats...), `UserInterface/Menus/` (the main and developer menus), `Save/SaveManager/` | the folder mixed game flow, menus and saves |
| `gpe` (100) | `Gameplay/` with `Doors Hazards Interactive Loot MiniMap MountedWeapon Mover Props Raven Scanner Traversal` (49) | GPE = GamePlay Elements: the word is `Gameplay`, grouped by what the elements do |
| `hud` (27) | `UserInterface/Hud/` (14) | |
| `inventory` (2) | `UserInterface/Inventory/` (2) | |
| `managers` (78) | `Managers/` (32), `Weapons/AimingHelp/` (the aiming helpers), `UserInterface/GamePad/DrcManager/` | the three managers that belong to a family go there; the rest stay |
| `missions` (5) | `Flow/Missions/` (4) | |
| `music` (4) | `Audio/Music/` (4) | |
| `player` (57) | `Player/` with `PlayableActor/ PlayerController/ PlayerManager/ HumanPuppetFPS/ HumanPuppetThird/ PadRumble` (25) | the player's own classes |
| `projectiles` (20) | `Weapons/Projectiles/` (12) | projectiles and their effects belong to weapons |
| `puppet` (16) | `Puppet/` (14) | `Puppet`, `HumanPuppet`, `Steering`, `SoftCol`, `ActionMaps` (generic and hit) |
| `reflx` (2) | `Reflection/` (2) | |
| `save` (6) | `Save/Records/` (4) | beside `SaveManager` |
| `scripts` (37) | `Triggers/` (13) | the folder holds triggers (`Trigger`, `TriggerExec`, `TriggerTest`, `ActivatorEvent`, `SequencerLD`), not scripts (scripts are `LyN/Script`) |
| `sondra` (3) | `Audio/Sondra/` (2) | |
| `sound` (11) | `Audio/Sound/` (4) | |
| `vfx` (24) | `Effects/` (13) | `LyN/Particles` is the engine's particle code; this is the gamecode's effects on characters |
| `weapons` (26) | `Weapons/` with `Weapon_Entity/` (29 with projectiles and aiming) | |
| root files (22) | `Library/` (the DLL's entry, interfaces, class registration, state machine, small helpers), `Math/` (matrix, vector, curves, inverse kinematics), `Weapons/DamageInfo` (the paf), `Effects/` (the material-animation group) | the root held the plumbing and the helpers that belong nowhere else |

The result has 18 top-level families and no bucket (`Library` is the DLL's entry and registration plumbing, named after the DLL's `library` source). `UserInterface` is the one umbrella (Hud, GamePad, Inventory, Dialogue, Menus): it groups five things the player sees; its README lists them. A reader looking for "where does the zombie's grab live" finds `Zombies/` (the actor) and `Behaviours/Zombies/ZombieGrabs` (the behaviour), and the README of each says so.

Files in the largest classes, after the regrouping (the class folder holds the class and its topic files; topic files that were 30 to 150 lines are folded into five to seven files by topic):

- `Player/PlayableActor/`: 23 files to 6 (the class, its health and feedback, weapons and inventory, puppets and landing, senses: interaction, exploring, torch, HUD). The 1,238-line header is split in two in wave 4 (interface and state records).
- `Zombies/BunnyActor/`: 19 files to 4 (the class, damage, specials, links and loot).
- `UserInterface/GamePad/AppInventory/`: 13 files to 5.
- Bunnies/BunnyController/BunnyControllerStates.cpp (1,200 lines): stays whole in the map and is split by state in wave 4 (a state table).

## 6. The invented names

The rule (D1): a name that comes from the game keeps it; a name we invented for something the game does not name gets a plain word, the original's extension or tag goes in the header comment and `docs/names.csv`. A **proposed** row is in `docs/names.csv` for each name that has a symbol or file; the rest are folders and namespaces (section 4).

| current | what it is | new | reason / evidence |
|---|---|---|---|
| paf (`rabbids/paf.*`, `zd_Paf`, `zd_PafBodyPart`) | the gamecode's damage message sent to a modifier's listeners | `DamageInfo`, `DamageInfoBodyPart`; file `Weapons/DamageInfo` | the user's suggestion; `Paffable` / `Callback_Paf` stay as the registered names (`AI_Paffable` is a registered class: file `Gameplay/Hazards/Paffable`) |
| `.pam` (`lyn/vfx/pam.*`) | a particle emitter's definition | `ParticleEmitterDefinition` | JD4 has `PAR_*` for particles, nothing for `.pam` |
| `.par` (`lyn/vfx/par.*`) | a particle system's definition | `ParticleSystemDefinition` | same |
| `.trl` (`anim::TrackList`) | an Edge animation's track list, signals, speed | `AnimationTrackList` (in `EdgeAnimation`) | JD4 has `edgeanim*` files |
| `.tre` (`eve/track_list`) | the event track list: a cinematic's timeline | `EventTimeline` already is the class; file `Events/TrackList` keeps `TrackList` | EVE is LyN's tag |
| `.tdt` (`k3d::TextureData`) | a texture's pixel data (`.tex` is its description) | keep `TextureData` | already descriptive |
| `.txd`, `.oli` (`txt/text_file`) | dialogue text entries and their per-language lines | `DialogTexts` (file); classes `TextFile`, `Line` stay | `TeXTs` is the exe's namespace |
| `.mtn` (`motion/mtn/`) | a MOTION physics-setup file | folder `MotionSetup` | `Mtn` as a tag stays in the class names |
| `cina` (`eve/tracks/cina`) | a nested cinematic-camera track | `CinematicTrack` | |
| `res` | the resource container (header, data, reference table) | `ResourceContainer` (in `Resource`) | |
| `.zde` | zones | keep the tag; classes `Zone`, `ZoneModifier`, `World` | `ZDE_*` natives (21), log tag `[ZON]` |
| `SNF`, `SNK`, `SNL` | the sound interfaces of the exe (`snf::Interface`...) | keep `Snf`, `Snk`, `Snl` | the exe's own namespaces; [I] the expansions |
| `DRC` | the Wii U GamePad's codename | keep `DRC*` classes (registered); folder `GamePad` | the DLL's `DRCManager`, `DRCApplication` |
| `GPE` | gameplay elements | folder `Gameplay`; classes keep `GPE_*` where registered (`GPE_Raven`) | |
| `TBL` | object groups and shapes (the survivor's outfit) | folder `Tables`; classes `Group`, `Shape`, `ShapeTable` | `TBL_*` natives |
| `STR` | LyN's numbered text store | folder `Strings` | `STR_*` natives |
| `puppet/` pieces | `Steering` (a movement controller), `SoftCol`, `GenericActionMap`, `HitActionMap` | `Steering` and `GenericActionMap` stay, `SoftCol` stays (registered `sharedLib::SoftCol`), `HitActionMap` joins `ActionMaps` | explained in the `Puppet` README: what `SoftCol` is (the push-apart zone of characters) |
| `savegame::Files` | the save-slot implementation | `SaveImplementation` | the exe's `savegame::SaveImplementation` (PC, PS4); Ambre/SAV (Wii U path) |
| `zd_ProfileRecordsRegister`, `zd_WorldRecordsRegister` | the save records' registration tables | `registerProfileRecords`, `registerWorldRecords`; in wave 4 they become data tables | name by what they do |
| `s_XP_WeaponModifiers`, `zd_Oasis` | an experience table; the dialogue id service | `weaponUpgradeModifiers`, `DialogueIdService` [I] | the wave-4 owner reads the header first |
| `GenericActionMap`, `GetCountOfNames`... | | | no change |

## 7. The merge rules and the map

`tools/cleanup_target_map.py` is the specification; the CSV is its output. The rules, in the order they apply:

1. **Layers never merge**: a file's new path stays under its own top folder (`Abi`, `Gear`, `LyN`, `Rabbids`, `Host`); the engine/gamecode boundary is untouched, and a merge never crosses a module (LyN) or a family folder (gamecode) except the one merge of two old gamecode folders, `Puppet/ActionMaps` (`puppet`'s generic action map and `bunny`'s hit action map, one concept: an id to an action); folders that move into another family (the managers that join `Weapons` and `GamePad`, the main menu into `UserInterface`) are moves, not merges.
2. **A class keeps its header and source as a pair** (Foo.h, Foo.cpp); a merge puts the headers of its members into one header and the sources into one source, in the order the CSV's stems are listed (the order is stable: parent classes first, then the siblings in the table order).
3. **Merge groups**: tiny classes of one family into one family file (`HitBehaviours`, `CollideSphere`, `MovementAreas`); the topic files of a split class (`playable_actor_health`, `_blood`, `_hit_indicators`...) into five to seven topic files named for what they do; a registered class that is 100 lines or more with its own header stays its own file.
4. **Size band**: merged files are 150 to 1,500 lines; four single files are larger and stay whole (above). 25 gamecode files remain under 60 lines (each is a registered class of its own with no sibling to merge into, or a header that only declares).
5. **Names**: a file is named after its class (exact spelling for a registered class), a family file after its family, a `.mm` stays `.mm`, a non-C++ file (`.cmake`, `.in`) keeps its name and moves with its folder.
6. **The CSV columns**: `action` is `move` (1:1, only the path changes), `merge-into` (the file is one of several that become `new_path`; `merge_group` names the target), `split` (one file becomes several: 8 rows, namely the two huge class headers `PlayableActor` and `PlayerManager` (two rows each) and four files that split by command or by owner, the tool mains `player` and `sound`, the viewer and the Metal `RendererImpl.h`; the first row is the main part, the others and the plan are in `notes`) or `keep` (none: every path changes at least by case). `new_namespace` is the namespace of the new file (`LyN::<Module>`, `Rabbids`, `Gear`, `Host::<Area>`, or "the exe's own" for `Abi`).
7. **Verification per action**: `move` is checked by the object fingerprint (identical); `merge-into` is checked by the fingerprint at function level (the multiset of function hashes: section 12, tool work for wave 4) and the regress; `split` by the regress.

How the number reaches 1,155 (generated: `tools/cleanup_target_map.py areas`):

| old area | files before | files after | lines |
|---|---|---|---|
| `abi` | 25 | 25 | 3,747 |
| `gear` | 16 | 16 | 1,008 |
| `host/app` | 16 | 12 | 3,654 |
| `host/debugfeatures` | 3 | 3 | 131 |
| `host/overlay` | 9 | 9 | 727 |
| `host/platform` | 12 | 12 | 1,127 |
| `host/render` | 40 | 26 | 15,124 |
| `host/tools` | 87 | 39 | 22,945 |
| `lyn/act` | 28 | 28 | 3,279 |
| `lyn/ai` | 23 | 12 | 1,284 |
| `lyn/ani` | 2 | 2 | 228 |
| `lyn/big` | 8 | 8 | 1,007 |
| `lyn/bink` | 7 | 7 | 694 |
| `lyn/boot_environment` | 4 | 2 | 159 |
| `lyn/cam` | 8 | 4 | 522 |
| `lyn/cob` | 8 | 8 | 1,057 |
| `lyn/crt` | 4 | 4 | 371 |
| `lyn/dyn` | 6 | 6 | 1,644 |
| `lyn/edgeanim` | 10 | 9 | 977 |
| `lyn/eve` | 32 | 22 | 3,327 |
| `lyn/fire` | 147 | 121 | 18,263 |
| `lyn/io` | 6 | 6 | 451 |
| `lyn/k3d` | 83 | 48 | 14,112 |
| `lyn/lyn` | 2 | 2 | 111 |
| `lyn/mot` | 190 | 70 | 16,826 |
| `lyn/motion` | 44 | 22 | 6,080 |
| `lyn/mth` | 25 | 15 | 2,088 |
| `lyn/nav` | 10 | 6 | 576 |
| `lyn/navigation` | 6 | 6 | 515 |
| `lyn/net` | 4 | 2 | 154 |
| `lyn/obj` | 14 | 10 | 2,491 |
| `lyn/physics` | 4 | 4 | 909 |
| `lyn/pilot` | 33 | 25 | 4,153 |
| `lyn/rdp` | 2 | 2 | 313 |
| `lyn/reflx` | 4 | 4 | 389 |
| `lyn/res` | 2 | 2 | 138 |
| `lyn/savegame` | 3 | 2 | 319 |
| `lyn/scr` | 20 | 18 | 2,687 |
| `lyn/skl` | 6 | 6 | 825 |
| `lyn/snd` | 99 | 83 | 16,354 |
| `lyn/str` | 8 | 8 | 839 |
| `lyn/tbl` | 8 | 6 | 754 |
| `lyn/time` | 2 | 2 | 71 |
| `lyn/txt` | 6 | 6 | 519 |
| `lyn/vfx` | 12 | 12 | 2,775 |
| `lyn/wor` | 20 | 20 | 4,683 |
| `lyn/zde` | 9 | 8 | 1,011 |
| `rabbids/behaviours` | 143 | 38 | 12,569 |
| `rabbids/bunny` | 60 | 25 | 9,806 |
| `rabbids/camera` | 12 | 4 | 1,520 |
| `rabbids/class_registration.h` | 1 | 1 | 44 |
| `rabbids/curves.h` | 1 | 1 | 29 |
| `rabbids/dialog` | 6 | 4 | 769 |
| `rabbids/drc` | 87 | 43 | 19,890 |
| `rabbids/entity` | 15 | 9 | 3,178 |
| `rabbids/flow` | 64 | 33 | 11,471 |
| `rabbids/gpe` | 100 | 49 | 14,833 |
| `rabbids/hud` | 27 | 14 | 2,785 |
| `rabbids/InverseKinematics.h` | 1 | 1 | 100 |
| `rabbids/InverseKinematics.h` | 1 | 1 | 101 |
| `rabbids/interfaces.h` | 1 | 1 | 50 |
| `rabbids/inventory` | 2 | 2 | 618 |
| `rabbids/library.cpp` | 1 | 1 | 407 |
| `rabbids/local_time.cpp` | 1 | 1 | 24 |
| `rabbids/local_time.h` | 1 | 1 | 17 |
| `rabbids/managers` | 78 | 39 | 12,290 |
| `rabbids/mat_anim_group.cpp` | 1 | 1 | 60 |
| `rabbids/mat_anim_group.h` | 1 | 1 | 36 |
| `rabbids/matrix.h` | 1 | 1 | 558 |
| `rabbids/missions` | 5 | 4 | 1,363 |
| `rabbids/msvc_algorithm.h` | 1 | 1 | 212 |
| `rabbids/music` | 4 | 4 | 318 |
| `rabbids/paf.cpp` | 1 | 1 | 125 |
| `rabbids/paf.h` | 1 | 1 | 83 |
| `rabbids/player` | 57 | 25 | 14,795 |
| `rabbids/projectiles` | 20 | 12 | 2,701 |
| `rabbids/puppet` | 16 | 14 | 4,644 |
| `rabbids/random.h` | 1 | 1 | 42 |
| `rabbids/reflx` | 2 | 2 | 610 |
| `rabbids/save` | 6 | 4 | 1,142 |
| `rabbids/scripts` | 37 | 13 | 4,521 |
| `rabbids/sondra` | 3 | 2 | 785 |
| `rabbids/sound` | 11 | 4 | 808 |
| `rabbids/state_machine.cpp` | 1 | 1 | 159 |
| `rabbids/state_machine.h` | 1 | 1 | 104 |
| `rabbids/string_struct.cpp` | 1 | 1 | 50 |
| `rabbids/string_struct.h` | 1 | 1 | 39 |
| `rabbids/tools.cpp` | 1 | 1 | 1,649 |
| `rabbids/tuning.h` | 1 | 1 | 42 |
| `rabbids/vector.h` | 1 | 1 | 195 |
| `rabbids/vfx` | 24 | 11 | 3,272 |
| `rabbids/weapons` | 26 | 11 | 4,811 |
| all | 1944 | 1155 | 295,043 |

The 12 biggest merges, for orientation: `behaviours` 143 to 38, `drc` 87 to 43, `gpe` 100 to 49, `bunny` 60 to 25, `managers` 78 to 39, `player` 57 to 25, `scripts` 37 to 13, `weapons` 26 to 11, `mot` 190 to 70, `k3d` 83 to 48, `host/tools` 87 to 39, `host/render` 40 to 26.

## 8. The behaviours analysis

### 8.1 What is in `rabbids/behaviours`

143 files (62 under 40 lines), 12,569 lines, **80 behaviour classes** plus the manager's infrastructure. (The "about 500" in the brief is the DLL's registry: 456 top-level and 715 `::`-qualified class names in all; behaviours are not in it. Of those 80 none is a registered class name: the DLL has no string with `Behaviour` in it, because a behaviour is an object created by a **slot of an actor's behaviour table** (an id with a factory, a priority, channels and blocked channels), so the id and the vtable address are the original's identity, and the class names are ours.) So decision D6 does not constrain the behaviour class names, and each class's table slot, vtable and constructor addresses stay in its header comment and in the table below.

Structure, as the code has it:

```
Behaviour                          base: enter, update (running, done, failed, aborted), stop, exit; priority/channels/blocked from the slot
  BehaviourAction                  base: plays an action or a generic action on the puppet, asks again when resumed
    BehaviourHit                   base of the hit reactions   ->  HitLanding, HitSurface, PlayerHit (-> Explosion, Third), HitReaction (-> Down, Ragdoll, Explosion), BurnDeath
    BehaviourReload, Arms, ArmsAim, Fall
  BehaviourPairedAction            base of the paired animations   ->  PairedPlayer, PairedBunny
  BehaviourPlayAction              (zombies) -> GenericAction (-> WaitUpright), PlayGeneric, DelayedAction
  BehaviourPathMove                (zombies) the path follower  ->  Chase, PrepareAttack, MoveAndPlay (-> ScriptedMove)
  BehaviourEnvironmentGrab         (zombies) paired phases of the environment grabs  ->  CrouchGrab, LadderGrab
  BehaviourShoot -> MeleeAttack;  BehaviourInteraction -> Interaction35, ExtractVirucide
  everything else derives from Behaviour directly
BehaviourManager / BehaviourHandle / BehaviourTable / BehaviourSlot   the scheduler and the per-actor slot table (player 0x60 slots, zombies')
```

### 8.2 The families and the target files

| family | target file (folder `Behaviours/`) | classes | lines before (h + cpp) |
|---|---|---|---|
| core | Behaviour, BehaviourManager, BehaviourTable | the base, the scheduler, the slot tables | 55, 149 + 286, 53 + 148 |
| actions (shared) | ActionBehaviours | Action, PairedAction | 124 + 389 |
| hits (shared) | HitBehaviours | Hit, HitLanding, HitSurface | 109 + 216 |
| death (shared) | DeathBehaviours | Death, Decay | 66 + 278 |
| player movement | Player/PlayerLocomotion | Walk, Run, StandStill, ForcedMove (+End), UTurn, StaminaRefill, Arms, ArmsAim, FatalFall | 9 classes |
| player posture | Player/PlayerPosture | CrouchIn, Crouched, Slide, Sleep | 4 |
| ladder, vent, wardrobe, water | Player/PlayerTraversal | Ladder, Obstacle, DeepWater, Commode | 4 |
| player combat | Player/PlayerCombat | Aim, AimEnd, Shoot, ShootRelease, Refire, Reload, MeleeAttack, Push, MountedWeapon, WeaponSwitch, WeaponCurrent, WeaponClear, AfterRaise | 13 |
| interaction | Player/PlayerInteraction | Interaction (+35, ExtractVirucide), Backpack, Scanner, PlayerAction | 6 |
| grabs and finishers (player side) | Player/PlayerPaired | PairedPlayer, FinishHim | 2 |
| player damage | Player/PlayerHit | PlayerHit, PlayerHitExplosion, PlayerHitThird | 3 |
| zombie movement | Zombies/ZombiePathMove, ZombiePursuit | PathMove (with its links file), Chase, PrepareAttack, MoveAndPlay, ScriptedMove | 5 |
| zombie actions | Zombies/ZombieActions | PlayAction, GenericAction, PlayGeneric, DelayedAction, WaitUpright, Fall | 6 |
| zombie grabs | Zombies/ZombieGrabs | Grab, EnvironmentGrab (+CrouchGrab, LadderGrab), PairedBunny, FinishHimFreeze | 6 |
| zombie hit reactions | Zombies/ZombieHitReactions | HitReaction (+Down, Ragdoll, Explosion), Burn, BurnDeath | 6 |
| zombie specials | Zombies/ZombieSpecials | Punch, Spit, Scream, JammerTeleport | 4 |
| zombie table | Zombies/ZombieBehaviourTable | the zombies' slot registrations (0x10090620) | 1 |

Counts: **143 files before, 38 after** (headers 73 to 19, sources 70 to 19); the longest new file is `Player/PlayerTraversal` at about 1,050 sources lines; the player's table registration (`behaviour_table.cpp`, which includes every player behaviour header) stays in `BehaviourTable`. Cinematics, vents and crawl spaces have no behaviour class of their own: a cinematic is the event track list playing on the player (`LyN/Events`), the player's crawl is `CrouchIn`/`Crouched` and the commode, and a vent has no behaviour [I] (the family names in the brief that have no class are listed here so nobody looks for them).

**Flagged: must not be merged away as names.** Nothing in `Behaviours` is a registered class, but five things that the data and the docs address by number are kept findable: the table **slot ids** (`docs/player.md` Behaviours and `docs/gameplay/zombies.md` 4.3 cite them) stay in each class's header comment and in the family file's top comment table (id, vtable, constructor address, one line); the **vtable addresses** stay in the class comments (`tools/check_comment_preservation.py` keeps them); `BehaviourInteraction35` keeps its odd name until the exe's name for slot 0x35 is known; `BehaviourFinishHim` and `BehaviourFinishHimFreeze` stay two classes (the player's and the zombie's side of one move, different tables); and `BehaviourHit`'s subclasses stay in the shared file because both tables use them.

### 8.3 Every behaviour class

Generated by `tools/cleanup_target_map.py behaviours`. Slot and vtable come from each header's comment (`-` where the header shares one comment between several classes or does not state it); the "what it does" column is taken from the header comments and docs for most rows and from the class name for the rest, so treat a row as **[I]** until its owner reads the header in wave 4.

| class | base | slot | vtable | lines (h + cpp) | what it does | family file |
|---|---|---|---|---|---|---|
| Behaviour | - | - | - | 55 + 0 | the base: enter, update (running/done/failed/aborted), stop, exit; priority, channels, blocked channels | Behaviours/Behaviour |
| BehaviourAction | Behaviour | 7 | - | 42 + 64 | base of the behaviours that play an action or a generic action on the puppet | Behaviours/ActionBehaviours |
| BehaviourDeath | Behaviour | - | - | 47 + 224 | the death: ragdoll, rebirth hand-off, the death screen's timing | Behaviours/DeathBehaviours |
| BehaviourDecay | Behaviour | 3 | 0x1031A3BC | 19 + 54 | the corpse's decay after death | Behaviours/DeathBehaviours |
| BehaviourHit | BehaviourAction | - | 0x103464C0 | 57 + 138 | base of every hit reaction (the hit's action, its landing) | Behaviours/HitBehaviours |
| BehaviourHitLanding | BehaviourHit | 0xE | - | 20 + 41 | the landing after a knock-back | Behaviours/HitBehaviours |
| BehaviourHitSurface | BehaviourHit | 0xD | 0x10324374 | 32 + 37 | the reaction to the surface that was hit | Behaviours/HitBehaviours |
| BehaviourHandle | - | - | - | 149 + 286 | a started behaviour as the manager keeps it | Behaviours/BehaviourManager |
| BehaviourManager | - | - | - | 149 + 286 | enters, updates, stops behaviours by priority and channel; the per-actor scheduler | Behaviours/BehaviourManager |
| BehaviourPairedAction | Behaviour | 0x3D | 0x1031A318 | 82 + 325 | base of a paired animation between two actors (grab, finisher) | Behaviours/ActionBehaviours |
| BehaviourTable | - | - | - | 53 + 148 | an actor's slots: id, factory, priority, channels, blocked channels (player 0x60 slots, zombies') | Behaviours/BehaviourTable |
| BehaviourBurn | Behaviour | - | - | 34 + 79 | the zombie burning | Behaviours/Zombies/ZombieHitReactions |
| BehaviourBurnDeath | BehaviourHit | - | - | 34 + 79 | the burning zombie's death | Behaviours/Zombies/ZombieHitReactions |
| BehaviourChase | BehaviourPathMove | - | - | 28 + 70 | the zombie runs at its target | Behaviours/Zombies/ZombiePursuit |
| BehaviourDelayedAction | BehaviourPlayAction | 0x24 | 0x10324234 | 31 + 38 | a generic action played after a delay | Behaviours/Zombies/ZombieActions |
| BehaviourEnvironmentGrab | Behaviour | - | - | 63 + 376 | base of the grabs through the environment (paired phases) | Behaviours/Zombies/ZombieGrabs |
| BehaviourCrouchGrab | BehaviourEnvironmentGrab | - | - | 63 + 376 | a zombie grabs the player out of a crouch area | Behaviours/Zombies/ZombieGrabs |
| BehaviourLadderGrab | BehaviourEnvironmentGrab | - | - | 63 + 376 | a zombie grabs the player on a ladder | Behaviours/Zombies/ZombieGrabs |
| BehaviourFall | BehaviourAction | 0x15 | - | 16 + 34 | the zombie falling | Behaviours/Zombies/ZombieActions |
| BehaviourFinishHimFreeze | Behaviour | 0x59 | 0x10324200 | 32 + 46 | the zombie held still during the player's finisher | Behaviours/Zombies/ZombieGrabs |
| BehaviourGenericAction | BehaviourPlayAction | - | - | 46 + 60 | plays a generic action on the zombie's puppet | Behaviours/Zombies/ZombieActions |
| BehaviourGrab | Behaviour | - | - | 61 + 412 | the grab-bite on the player | Behaviours/Zombies/ZombieGrabs |
| BehaviourHitExplosion | BehaviourHitReaction | 0xF | 0x103244AC | 26 + 29 | the zombie's reaction to an explosion | Behaviours/Zombies/ZombieHitReactions |
| BehaviourHitReaction | BehaviourHit | 7 | 0x103464F4 | 68 + 384 | the zombie's hit reaction (standing, by hit kind) | Behaviours/Zombies/ZombieHitReactions |
| BehaviourHitReactionDown | BehaviourHitReaction | 8 | 0x103243A8 | 28 + 0 | the zombie knocked down | Behaviours/Zombies/ZombieHitReactions |
| BehaviourHitReactionRagdoll | BehaviourHitReaction | 9 | 0x103243DC | 42 + 63 | the zombie thrown into a ragdoll | Behaviours/Zombies/ZombieHitReactions |
| BehaviourMoveAndPlay | BehaviourPathMove | 0x17 | 0x103262C0 | 47 + 82 | path move that plays an action on arrival | Behaviours/Zombies/ZombiePursuit |
| BehaviourPairedBunny | BehaviourPairedAction | 0x3D | 0x10324268 | 28 + 35 | the zombie's side of a paired action | Behaviours/Zombies/ZombieGrabs |
| BehaviourPathMove | Behaviour | - | - | 121 + 677 | the zombies' path follower (steering, links, doors, 0x300 bytes) | Behaviours/Zombies/ZombiePathMove |
| BehaviourPlayAction | Behaviour | - | - | 47 + 61 | base: play one action | Behaviours/Zombies/ZombieActions |
| BehaviourPlayGeneric | BehaviourPlayAction | 0x3E | 0x103241CC | 27 + 0 | play one generic action | Behaviours/Zombies/ZombieActions |
| BehaviourPrepareAttack | BehaviourPathMove | - | - | 75 + 215 | walk to attack range and prepare | Behaviours/Zombies/ZombiePursuit |
| BehaviourPunch | Behaviour | 0x4E | 0x10326048 | 50 + 158 | the zombie's punch | Behaviours/Zombies/ZombieSpecials |
| BehaviourScream | Behaviour | 0x5A | 0x10326360 | 50 + 171 | the screamer's scream | Behaviours/Zombies/ZombieSpecials |
| BehaviourScriptedMove | BehaviourMoveAndPlay | 0x23 | 0x103263A4 | 37 + 82 | a move ordered by a script | Behaviours/Zombies/ZombiePursuit |
| BehaviourSpit | Behaviour | 0x55 | 0x103263E4 | 49 + 133 | the spitter's spit | Behaviours/Zombies/ZombieSpecials |
| BehaviourJammerTeleport | Behaviour | 0x50 | 0x103261EC | 50 + 201 | the radar jammer's teleport | Behaviours/Zombies/ZombieSpecials |
| BehaviourWaitUpright | BehaviourGenericAction | 0x31 | 0x1032430C | 22 + 25 | wait until the zombie stands again | Behaviours/Zombies/ZombieActions |
| BehaviourAfterRaise | Behaviour | 0x48 | 0x1031A96C | 22 + 50 | what follows raising a weapon | Behaviours/Player/PlayerCombat |
| BehaviourAim | Behaviour | 0x32 | 0x1031A9A0 | 35 + 153 | aiming (arms up, camera) | Behaviours/Player/PlayerCombat |
| BehaviourAimEnd | Behaviour | 0x33 | 0x1031A9D4 | 19 + 0 | lowering the aim | Behaviours/Player/PlayerCombat |
| BehaviourArms | BehaviourAction | 0x12 | 0x1031A424 | 20 + 34 | the arms' locomotion action layer | Behaviours/Player/PlayerLocomotion |
| BehaviourArmsAim | BehaviourAction | 0x13 | 0x1031A458 | 23 + 34 | the arms while aiming | Behaviours/Player/PlayerLocomotion |
| BehaviourBackpack | Behaviour | 0x43 | 0x1031A55C | 55 + 180 | opening the backpack | Behaviours/Player/PlayerInteraction |
| BehaviourCommode | Behaviour | - | - | 55 + 328 | hiding in a commode/wardrobe (enter, stay, leave) | Behaviours/Player/PlayerTraversal |
| BehaviourCrouchIn | Behaviour | 0x45 | 0x1031A694 | 27 + 153 | going into a crouch | Behaviours/Player/PlayerPosture |
| BehaviourCrouched | Behaviour | 0x46 | 0x1031A6C8 | 32 + 81 | staying crouched | Behaviours/Player/PlayerPosture |
| BehaviourDeepWater | Behaviour | 0x58 | 0x1031A730 | 40 + 125 | wading and swimming in deep water | Behaviours/Player/PlayerTraversal |
| BehaviourFatalFall | Behaviour | - | 0x1031A764 | 20 + 34 | the fall that kills | Behaviours/Player/PlayerLocomotion |
| BehaviourFinishHim | Behaviour | 0x53 | 0x1031AC84 | 48 + 261 | the finisher on a downed zombie | Behaviours/Player/PlayerPaired |
| BehaviourForcedMove | Behaviour | - | 0x1031A4F4 | 25 + 14 | a move forced by a script or a zone | Behaviours/Player/PlayerLocomotion |
| BehaviourForcedMoveEnd | Behaviour | - | 0x1031A528 | 25 + 14 | the end of a forced move | Behaviours/Player/PlayerLocomotion |
| BehaviourInteraction | Behaviour | - | - | 80 + 489 | using an interactive object (slot 0x34) | Behaviours/Player/PlayerInteraction |
| BehaviourInteraction35 | BehaviourInteraction | 0x35 | 0x1031ABAC | 80 + 489 | the same with another slot (0x35) | Behaviours/Player/PlayerInteraction |
| BehaviourExtractVirucide | BehaviourInteraction | - | 0x1031ACB8 | 80 + 489 | extracting the virucide from a body | Behaviours/Player/PlayerInteraction |
| BehaviourLadder | Behaviour | - | - | 49 + 375 | climbing a ladder | Behaviours/Player/PlayerTraversal |
| BehaviourMeleeAttack | BehaviourShoot | 0x3F | 0x1031AB40 | 29 + 72 | the melee swing (a Shoot specialisation) | Behaviours/Player/PlayerCombat |
| BehaviourMountedWeapon | Behaviour | - | 0x1031AA08 | 27 + 157 | using a mounted weapon | Behaviours/Player/PlayerCombat |
| BehaviourObstacle | Behaviour | 0x4B | 0x1031AC50 | 36 + 218 | vaulting a low obstacle | Behaviours/Player/PlayerTraversal |
| BehaviourPairedPlayer | BehaviourPairedAction | 0x3D | 0x1031ABE0 | 42 + 194 | the player's side of a paired action (being grabbed) | Behaviours/Player/PlayerPaired |
| BehaviourPlayerAction | Behaviour | 0x23 | 0x1031A89C | 25 + 40 | plays one action on the player | Behaviours/Player/PlayerInteraction |
| BehaviourPlayerHit | BehaviourHit | 8 | 0x1031A834 | 28 + 53 | the player's hit reaction, first person | Behaviours/Player/PlayerHit |
| BehaviourPlayerHitExplosion | BehaviourPlayerHit | 0x57 | 0x1031A868 | 32 + 73 | the player's explosion reaction | Behaviours/Player/PlayerHit |
| BehaviourPlayerHitThird | BehaviourPlayerHit | 7 | 0x1031A800 | 23 + 0 | the player's hit reaction, third person | Behaviours/Player/PlayerHit |
| BehaviourPush | Behaviour | 0x2B | 0x1031A7CC | 41 + 116 | the shove | Behaviours/Player/PlayerCombat |
| BehaviourRefire | Behaviour | 0x5F | 0x1031A278 | 23 + 28 | the delay before the next shot | Behaviours/Player/PlayerCombat |
| BehaviourReload | BehaviourAction | 0x22 | 0x1031A354 | 22 + 60 | the reload | Behaviours/Player/PlayerCombat |
| BehaviourRun | Behaviour | 0x2D | 0x1031A5F8 | 21 + 53 | running | Behaviours/Player/PlayerLocomotion |
| BehaviourScanner | Behaviour | 0x47 | 0x1031AA3C | 52 + 284 | using the scanner | Behaviours/Player/PlayerInteraction |
| BehaviourShoot | Behaviour | 0x20 | 0x1031A2AC | 48 + 150 | the shot | Behaviours/Player/PlayerCombat |
| BehaviourShootRelease | Behaviour | 0x21 | 0x1031A2E4 | 24 + 25 | releasing a continuous attack | Behaviours/Player/PlayerCombat |
| BehaviourSleep | Behaviour | 0x4A | 0x1031AAA4 | 45 + 106 | sleeping in a bed | Behaviours/Player/PlayerPosture |
| BehaviourSlide | Behaviour | 0x49 | 0x1031A6FC | 34 + 191 | sliding under an obstacle | Behaviours/Player/PlayerPosture |
| BehaviourStaminaRefill | Behaviour | 0x3C | 0x1031ACEC | 17 + 13 | stamina refilling | Behaviours/Player/PlayerLocomotion |
| BehaviourStandStill | Behaviour | 0x1B | 0x1031A590 | 17 + 31 | standing still | Behaviours/Player/PlayerLocomotion |
| BehaviourUTurn | Behaviour | 0x2F | 0x1031A660 | 43 + 137 | the quick turn | Behaviours/Player/PlayerLocomotion |
| BehaviourWalk | Behaviour | 0x18 | 0x1031A4C0 | 29 + 62 | walking | Behaviours/Player/PlayerLocomotion |
| BehaviourWeaponClear | Behaviour | 0x27 | 0x1031A904 | 15 + 25 | putting the weapon away | Behaviours/Player/PlayerCombat |
| BehaviourWeaponCurrent | Behaviour | 0x26 | 0x1031A8D0 | 27 + 28 | selecting the current weapon | Behaviours/Player/PlayerCombat |
| BehaviourWeaponSwitch | Behaviour | 0x25 | 0x1031A938 | 32 + 61 | switching weapons | Behaviours/Player/PlayerCombat |
80 classes

## 9. The debug-print inventory

Counted by `engine/src` scan (a line holding `printf`, `fprintf`, `std::cout`, `std::cerr`, `puts`, or a `LOG_*` call, outside comments; the scan scripts are in the notes of the commit): **1,611 lines**.

| area | lines | files | what they are |
|---|---|---|---|
| `host/tools` | 1,148 | 87 | the tools' own output: tables, censuses, `--option` printers |
| `host/app` | 109 | 12 | the viewer's and the launcher's messages, the benchmark printer |
| `host/render` | 75 | 40 | the renderer's log lines |
| `host/platform`, `host/overlay`, `host/debugfeatures` | 17 | | |
| `lyn/` | 200 | | see below |
| `rabbids/` | 48 | | |
| `gear/` | 15 | | the logger itself, the benchmark profile, the trace switches |

Worst files: `host/tools/player.cpp` 265, `Sound.cpp` 185, `dump.cpp` 99, `host/app/viewer.cpp` 86, `fire.cpp` 83, `bink.cpp` 73, `player_session.cpp` 68, `scene.cpp` 63, `MotionListing.cpp` 58; in production code `lyn/snd/world.cpp` 22, `lyn/k3d/visibility.cpp` 15, `lyn/k3d/scene.cpp` 12, `lyn/wor/objects.cpp` 10. Non-host production code holds **262** of the 1,611 (16%), by class of print:

| class | count | examples | decision |
|---|---|---|---|
| (b) load or runtime diagnostics, `LOG_WARN` / `LOG_ERROR` with the key and the exception | 114 | `world %08X (%s): %s`, `collision mesh %08X (%s): %s`, `rabbids::PlayerManager: no actor or camera model object` | keep; they are the real diagnostics; (d) convert to coded lines in the 9xxx range (section 10) |
| (b) traces behind a `ZD_*_TRACE` switch | 51 | `ZD_TRIGGER_TRACE`, `ZD_MOVER_TRACE`, `ZD_CCD_TRACE`, `ZD_INTEREST_TRACE`, `ZD_FIRE_TRACE` | keep, move to the diagnostics layer (wave 3) as one `trace(channel)` call; the `ZD_*` names are frozen (N12) |
| (c) "isn't implemented / mirrored / transcribed" warnings | 22 | `DYN flag 2 ... isn't implemented`, `zombie: brain state 0x%X isn't mirrored`, `edgeAnim: %s isn't implemented`, `sector %zu: hierarchy %u not supported` | delete: they are deviation chatter; each one has (or gets) a row in `docs/deviations.md`, which is where the fact belongs |
| `LOG_INFO` status | 28 | `world %08X %s: %zu objects`, `SCR take-in %08X`, `EVE sequencer %08X bypass` | keep the 8 that the check scripts read (output contract), put the rest under the trace channel |
| (c) debug leftovers on stderr | 21 | `ZD_DBGMB` in `lyn/act/modifier.cpp` (`MB %p %f ...`), `FIRe Localizer.getText` in `lyn/fire/player.cpp`, `checkpoint t=...` | delete; the ones guarded by a still-used switch go to the trace channel |
| other `printf` | 26 | the sector tree dump in `lyn/k3d/visibility.cpp`, `ZD_BENCH_CPU` in `gear/perf.h` | (a) tool output reached through production code: move behind the tool (wave 3's inspectors) |

**The `host` side (1,349 lines)** is mostly (a): the check scripts read it (`docs/after-finishing/output-contract.md`: 627 regexes over 98 scripts), so it is kept byte for byte and moved behind one `Diagnostics`/`ToolOutput` layer when wave 6 splits the tool mains by command. The port-era part of it is small and specific: the **how-to-play** lines (`Viewer.cpp:1031`, `play: W/A/S/D to move, hold Left Shift to run, mouse to look, F torch; Esc pauses, backslash flies, Enter drops the player at the camera`, and the status line's tail `\ flies · Esc pauses` at `Viewer.cpp:900`; neither is matched by a check script, I looked), the one **deviation note printed at run time** (`host/render/metal/view_settings.mm:114`, `vignette %s is blank; using %s instead (deviation, see docs/deviations.md)`: keep as a one-time info, it is a real fact about the data), and the viewer's 86 prints of which a handful are option echoes. These are (c) delete / (b) keep case by case in wave 3; the count per class for `host/` is not worth a table: 1,148 tools lines are (a).

**(d) Candidates for coded lines where the original has one**, all located (strings in `ZOMBI.exe`; code references found through Ghidra; section 10 lists them with text):

- `[SNF]ERR1006` at 0x7383D4 (`FUN_007383B0`) and 0x737E1D (`FUN_00737DB0`): ours `lyn/snd/world.cpp:798` skips such a field silently ("Global SNF is not enabled on WORLD (0x7383B0)").
- `[GRP]ERR5029` at 0x7E0FD4: a group modifier with a hole; ours is the group modifier of `lyn/obj/group/` (the null member in `docs/formats/world.md`).
- `[Loading]ERR0006` at 0xB88368 (`FUN_00B881F0`): a SwapRef file missing from the project: ours is the level state loader (`lyn/wor/loading.cpp`, the gamecode side `rabbids/flow/loading_manager.cpp`).
- `[Sound]ERR6000`, `6001`, `6002`, `6017` (XAudio2 start-up failures, 0x5C195D, 0x5C196B, 0x5C1964, 0x5C1972 in `FUN_005C1940`, and the same three in `FUN_005C14C0` and `FUN_005C1660`; 6017 also at 0x45BC6D in `FUN_0045B830`): Windows-only; the macOS audio start (`host/platform/macos/audio.cpp`) raises the same four situations through CoreAudio, a deviation to log.
- `[Sound]MSG1532` to `MSG1556` (twelve `SPY:` lines, one per sound native of `slib::ai`): ours `lyn/snd/slib/slib_ai.cpp`, today under `ZD_SND_LOG` in `lyn/snd/world.cpp`.

## 10. The logging layer: the tag/code pairs

The format ([lyn-log-codes.md](lyn-log-codes.md) section 1): `[Tag]SEV####: text` with `$k%08X` for a key; severities `MSG`, `WAR`, `ERR`, `FAT`; no asserts. A thin `logCoded(tag, severity, code, fmt, ...)` in `Gear/Logging` (beside `Log`, `LOG_INFO/WARN/ERROR` stay for non-coded text until wave 3 has converted the 114 sites). The 19 lines the PC exe holds, with where the exe fires each (a data reference to the string, found through Ghidra on 2026-11-15; the code address is the instruction that loads the string):

| tag | sev | code | text (verbatim) | exe string | fired from | our site |
|---|---|---|---|---|---|---|
| SNF | ERR | 1006 | `Global SNF is not enabled on WORLD !n` | 0xCA2BB4 | 0x7383D4, 0x737E1D | `LyN/Sound/Snf` (world.cpp:798 today) |
| Loading | ERR | 0006 | `SwapRef file $k%08X can't be found in project` | 0xD0F920 | 0xB88368 | `LyN/World` loading, `Rabbids/Flow/Loading` |
| GRP | ERR | 5029 | `GRP modifier $k%08X contains a hole.` | 0xCABE38 | 0x7E0FD4 | `LyN/Objects/Group` |
| Sound | ERR | 6000 | `XAudio2 Init() has failed. Check your DirectX version !` | 0xC8A220 | 0x5C195D | `Host/Platform` (analog) |
| Sound | ERR | 6001 | `XAudio2 failed to create mastering voice !` | 0xC8A1E4 | 0x5C196B | same |
| Sound | ERR | 6002 | `XAudio2 failed to get device details !` | 0xC8A1AC | 0x5C1964 | same |
| Sound | ERR | 6017 | `XAudio2 failed to find audio device !` | 0xC6242C | 0x45BC6D, 0x5C1972 | same |
| Sound | MSG | 1532 | `SPY:` SCR SND_Play. | 0xD21114 | 0xC330A7 (`FUN_00C33040`) | `LyN/Sound/SLib/SLibAi` (play) |
| Sound | MSG | 1535 | `SPY:` SCR SND_InstanceStop. | 0xD21138 | 0xC32D6E | same (stop) |
| Sound | MSG | 1536 | `SPY:` SCR SND_InstanceInsertActivate idx=%d on=%d. | 0xD211F8 | 0xC3269B | same |
| Sound | MSG | 1537 | `SPY:` SCR SND_InstanceParamSet idx=%d val=%.3f. | 0xD21240 | 0xC32BC5 | same |
| Sound | MSG | 1538 | `SPY:` SCR SND_InstanceOwnerSet $k%08X. | 0xD21318 | 0xC32B3F | same |
| Sound | MSG | 1539 | `SPY:` SCR SND_InstancePosSet (%.3f:%.3f:%.3f). | 0xD21350 | 0xC32C54 | same |
| Sound | MSG | 1540 | `SPY:` SCR SND_InstanceSightSet. | 0xD21280 | 0xC32CF8 | same |
| Sound | MSG | 1541 | `SPY:` SCR SND_InstanceBankingSet. | 0xD212B0 | 0xC32A68 | same |
| Sound | MSG | 1542 | `SPY:` SCR SND_InstanceHorizonSet. | 0xD212E4 | 0xC32AB8 | same |
| Sound | MSG | 1554 | `SPY:` SCR set seek time (%.3f). | 0xD211C4 | 0xC32CBA | same |
| Sound | MSG | 1555 | `SPY:` SCR SND_InstancePause. | 0xD21164 | 0xC3295E | same |
| Sound | MSG | 1556 | `SPY:` SCR SND_InstanceResume. | 0xD21194 | 0xC32A1E | same |

(The `SPY:` text is `SPY:` then a tab; the string address is the string's start after the pool's two stray bytes. The condition that enables the spy lines is not in the strings: **[I]** a debug switch of the sound library; ours keeps `ZD_SND_LOG`.) Rule from [lyn-log-codes.md](lyn-log-codes.md): a line is added only where our code mirrors the original's condition, never from a text alone; so the table above is the whole `[V]` set.

**Our own coded lines.** The 114 load and runtime warnings need tags and codes too, and the user asked for world loading as the first. They take the **9xxx range** (`[WORld]WAR9001`): the thousands digit 9 is unused by the original in every tag (the original's families are 0 to 6), so a 9xxx line is recognisably the port's and never collides with a code the original may add. Tags are spelled as the original spells them (`WORld`, `K3D`, `Sound`, `Script`, `ACT`, `EVE`, `ZON`, `BIGfile`, `TBL`, `Flexi`), with the module's count of call sites to convert:

| tag | module | sites | first codes |
|---|---|---|---|
| WORld | `LyN/World` (loading, objects) | 16 | `ERR9001` a level state that cannot be loaded without a swap; `WAR9002` a world's object that fails to load; `ERR9003` a missing archive key |
| K3D | `LyN/K3D` | 12 | `WAR9001` a scene item that fails (`%s %08X (%s): %s`); `WAR9002` a modifier; `WAR9003` a kit world |
| Sound | `LyN/Sound` | 13 | `WAR9001` a zone; `WAR9002` a sound component on an object; `WAR9003` a motion in the propagation world |
| Pilot | `LyN/Pilot` | 13 | `WAR9001` a navlink whose source or destination triangles are not found (the text is Pilot's own); `WAR9002` an edge mode not transcribed |
| Script | `LyN/Script` | 1 (+6 info) | `ERR9001` a script stopped at a word (`SCR %08X (%s) stopped at word %zu, opcode %08X: %s`) |
| AI | `LyN/AiNative` | 6 | `WAR9001` a class instance whose creation failed; `WAR9002` a class missing from the archives |
| COB | `LyN/CollisionObject` | 3 | `WAR9001` game materials; `WAR9002` a collision mesh; `WAR9003` a collision object |
| MOTION | `LyN/Motion` | 4 | `WAR9001` a mesh; `WAR9002` game materials; `WAR9003` a hit material |
| Rabbids | `Rabbids/Player`, `Reflection`, `Save` (the gamecode) | 15 | `ERR9001` `PlayerManager: no actor or camera model object`; `WAR9002` a reflection buffer; `WAR9003` a save error |

Rules for wave 3: one `logCoded` call per condition; a message's `%08X (%s)` pair becomes the `$k` form; the exception text stays at the end; nothing is a coded line unless it is an error or a warning (traces stay traces: no `INF`/`TRC` severity exists in the original and none is added). Printed text changes deliberately here (the check scripts that read a warning are re-pointed in the same commit, and the output contract is regenerated).

## 11. The Host layer

`Host/` is what stands in for the exe's Windows and Direct3D layer plus our programs; none of it is the original's, so naming is free and the layout is by job:

```
Host/
  App/            Main, Viewer (split into window, input, frame loop, status line in wave 6), Bench, DataFolder, MouseLog, the .app's plist and cmake
  Platform/       Platform.h (the interface: window, audio, folder picker, folders, frame pool); Sdl/SdlInput (SDL3's keyboard, pads, mouse diagnostics: portable); MacOS/ (the macOS side: window and Metal layer, CoreAudio, Cocoa picker, folders, benchmark measurements, plist and scripts); MacOS.cmake (wave 6a: the one per-OS build file)
  Render/         Renderer.h (the public interface), DebugCollision, FramePool; Metal/ one file per pass:
                    Renderer, RendererImpl.h (split by owning file, wave 6), Device, Resources, FrameBuffers, Lights, Shadows (with Sun), Forward,
                    PostProcessing (post-process, mask, LDR bloom, AO, effects), Particles (particles, trails, GPU sprites), Projectors,
                    UserInterface (FIRe, STR, video), Scene, ViewSettings, VisualItems, Debug, GpuProfiler, BenchSupport
  Overlay/        StatusOverlay, TextRenderer, BuildInfo   (ours alone; never in the engine's way)
  DebugFeatures/  the host's debug keys (check_debug_features.py)
  Tools/          one folder per executable of the build (the CMake targets zd_dump, zd_sound, zd_physics, zd_fire, zd_nav, zd_scr, zd_bink, zd_scene and the zd_play library):
                    Dump/ (Dump, GeometryChecks, WorldChecks)    Physics/ (Physics, Censuses, MotionChecks, MotionPairChecks, MotionCcd, RayChecks)
                    Fire/ (Fire, FireChecks)   Nav/ (Nav, NavChecks)   Sound/ (Sound, SoundChecks)   Scene/  Scr/  Bink/
                    Play/ (PlayerTool = the headless and play modes, PlayerSession, PlayerSessionLevel, InputScript, Checks, Listings)
```

Splits flagged in the CSV (`action` split): `Tools/Play/PlayerTool` (4,697 lines, `headlessMain` 3,772: one file per command behind a command table), `Tools/Sound/Sound` (2,411), `App/Viewer` (2,434, `viewerMain` 1,221), Render/Metal/RendererImpl.h (1,952 lines, 71 types: one header per owning `.mm`; RendererImpl.h keeps the shared core). The tool executables' names (`zd_dump`...) are build targets and stay until D1's separate step; the folder names above are the new ones.

## 12. The wave plan v2

This replaces sections 8 and 12's plan for the waves not yet done (waves 0, 1, 1b are done; their status in cleanup-plan.md stands). The order changed in three places: tool separation and logging merge into one wave (3) before the merges; wave 2 is four steps with the ABI first; merges (4, 5) come after names and diagnostics so that agents rewrite classes that are already clean. **Waves run one after another with one writer at a time**; within a wave the steps are separate commits, each passing its own gates; nothing is merged across a step that failed.

| wave | scope | steps | gates | sessions |
|---|---|---|---|---|
| **2** names and moves | no behaviour, no merge | **2a** the ABI slots: `tools/abi_table.py` first, then the 742 overrides and the slots they override in one commit on both sides (`cleanup_rename.py --overrides --path engine/src/abi`); **2b** every other symbol: `zd_` removal and the style rules, engine then gamecode by folder, the names register filled (D1, D2, D5); `cleanup_names.py` learns PascalCase namespaces (done for the validator in this change); **2c** folders and files: all `move` rows of the CSV (1:1 renames and the module folders) plus the five top folders through the case-only two-step (3.4), include and CMake rewrite, `.git-blame-ignore-revs`; **2d** namespaces: each module's `namespace x` becomes `LyN::<Module>`, the gamecode's `rabbids` becomes `Rabbids`, `core` becomes `Gear`, one module per commit, qualifiers fixed by the compiler; **CLAUDE.md and conventions.md updated in 2b** (the `zd_` rule, D1) | fingerprint `IDENTICAL` after every step (with `--like` and the map for 2c; names masked for 2a, 2b, 2d); census check equals the map; comment preservation; doc paths; `cleanup_output_contract.py check` no drift; regress texts subset after each step, the full regress at the end | 6 |
| **3** diagnostics | one layer; port-era noise out; coded lines in | **3a** `Gear/Logging`: the switch table (`DebugSwitches`, all 163 `ZD_*` names declared once, `--list-switches`), `logCoded`, the trace channel; **3b** tool code out of the production classes (inspectors, `abi/tools.h` to `Abi/Inspection`, `rabbids/tools.cpp` split, fixtures behind `TestSupport`); **3c** delete the (c) prints of section 9 (22 unimplemented notes, 21 stderr leftovers, the how-to-play line, the dead debug switches) and move the (b) traces onto the channel; **3d** the coded lines: the PC exe's 19 and the 9xxx warnings (section 10), `docs/deviations.md` gets the lines that replaced chatter | regress texts byte-identical **except** the lines 3c and 3d change on purpose, which are listed in the commit and in `deviations.md`, with the check scripts re-pointed in the same commit and `cleanup_output_contract.py generate` rerun; every `tools/check_*.py` passes; the `ZD_*` set unchanged | 4 |
| **4** the gamecode, merged and cleaned, folder by folder | the `merge-into` and `split` rows for `Rabbids/`, then the readability rewrite (local names, magic numbers, giant functions, the 603-line registration table to data) | each folder in its own commits: first the pure merge (no edit inside a function: `merge-into` as the CSV lists it), then the rewrite. Order: **4.1** `Behaviours` (the user's example, the biggest visible win, little shared state), `Entity`, `Puppet`; **4.2** `Zombies`; **4.3** `Player` (the hubs: `PlayableActor`, `PlayerManager`, `HumanPuppetFPS`); **4.4** `Weapons`, `Effects`, `Camera`; **4.5** `Gameplay`; **4.6** `Triggers`, `Managers`; **4.7** `Flow`, `Save`, `UserInterface/Menus`, `Dialogue`, `Hud`, `Inventory`; **4.8** `UserInterface/GamePad`; **4.9** `Audio`, `Library`, `Math`, `Reflection` | pure merge: the **function-level fingerprint** (a new mode of `cleanup_fingerprint.py`, `compare --by-function`: the multiset of name-masked function hashes; merged translation units may inline differently, so an unequal function is listed and judged, not failed) plus the folder's regress texts; rewrite: the full regress for gameplay folders, renders for visual ones, comment preservation, the spot-check list; every commit builds with no new warning | 14 to 18 |
| **5** the engine, merged and cleaned | the `merge-into` rows for `LyN/`, the Ghidra names in `OccluderNarrow`, the giants | **5a** `Math`, `Gear`, `Abi` headers; **5b** `MotionLibrary`, `Motion`, `Physics` (88 files under 40 lines: the collision routines into families); **5c** `K3D`; **5d** `FIRe` (the ActionScript builtins, the tessellator); **5e** `Sound`; **5f** the rest, small modules last (`World`, `Events`, `Actions`, `Pilot`, `Script`...); each module gets its README | as wave 4; for `MotionLibrary` the numbers (`zd_physics` checks) are the gate: they compare to the digit | 6 to 8 |
| **6** the host | `Host/Tools` by command, RendererImpl.h, `Viewer` | the splits of section 11; `ToolOutput` layer; the CMake lists regenerated from the folders | regress; the 226 scripts' commands unchanged; the tools build | 3 to 4 |
| **7** docs | docs/architecture.md from the READMEs, docs/glossary.md, the register complete, split big docs, CLAUDE.md and conventions.md final | the link checker over all docs; the names in docs equal the register | the checker | 3 |
| 9 (later) | shader layout (unchanged from the plan) | | renders identical | 1 |

Total: **36 to 44 sessions**, which is the plan's 40 to 50 with the logging wave folded in and wave 8 gone. Waves 2 and 3 are the ones that touch every file; the user's spot-check after each is below.

**Gates every step runs** (the plan's 7.3, unchanged): clean build with no new warning; the object fingerprint; `check_comment_preservation.py compare --docs`; `check_doc_paths.py --baseline`; `cleanup_names.py census-check`; the regress part the step can touch (never `--update`); the `ZD_*` and regress case name sets unchanged; the include-boundary check; `tools/format.sh --check`; `ZD_SAVE_DIR` and `ZD_CONFIG_DIR` set to scratch folders in the same command (the 2026-11-12 save incident).

**Spot-check list** (ten files the user reads after each wave; wave 1 and 1b's lists stay in cleanup-plan.md):

- After wave 2: Abi/AiModel.h (the slot names), Rabbids/Player/PlayableActor/PlayableActor.h (member names: `m_` against `name_`), `LyN/World/` (a listing), one natives file, `docs/names.csv` (20 rows by source), LyN/K3D/Material.h (namespace `LyN::K3D`), the case-only commit's `git show --stat -M`, `CLAUDE.md` and `conventions.md` section 4, one class header's comment (the "Original:" line), `engine/CMakeLists.txt` (the first 60 lines).
- After wave 3: Gear/Logging/Log.h and DebugSwitches.h, the switch table, one inspector, `LyN/Sound/Snf` around its coded line, `LyN/World` loading around `[Loading]ERR0006`, the diff of one re-pointed check script, `docs/deviations.md` (the lines that took over from chatter), `Host/Tools/Play/` (a listing), `docs/after-finishing/output-contract.md`'s diff, one trace site before and after.
- After each wave 4 folder: the folder's README, its biggest class header, its longest function, a merged file in full (is the order readable?), a table that became data, one function side by side, the folder's `git diff --stat`.
- After wave 5, 6, 7: the same shape, plus docs/architecture.md in full.

## 13. Decisions that need the user

Each has my pick; the user vetoes by saying which.

| # | decision | my pick | alternative / what a veto costs |
|---|---|---|---|
| D9 | the five top names `Abi Gear LyN Rabbids Host` | as written | `Boundary` for `Abi`, `Engine` for `LyN`: a rename of one folder in the CSV (cheap, before wave 2) |
| D10 | full-word module folders (39, section 4): the questionable ones are `Math`, `Strings`, `Tables`, `NodeNetwork`, `MotionLibrary` against `Motion`, `NavigationModifier`, `Particles`, `Zones`, `Input`, `CRuntime`, `AiNative` | as written, READMEs give the tags | keep any tag (`Mth`, `Str`): one row each in `MODULES`, cheap |
| D11 | namespaces: `LyN::<Module>` for the engine, flat `Rabbids` for the gamecode, the exe's spellings in `Abi` | as written (reasons in 3.1) | sub-namespaces for the gamecode mirror the folders, at the price of a qualifier or using in most files and the DLL's flat names no longer matching the code: I advise against |
| D12 | the 18 gamecode families, `UserInterface` as an umbrella, `Zombies` for `bunny`, `Gameplay` for `gpe`, `Triggers` for `scripts` | as written | any family can be renamed or split: one row group each |
| D13 | merge intensity: gamecode -53%, engine -31%, host -40%, with the engine's mirrored routines kept by family not dissolved | as written | a harder engine merge (say -50%) means dissolving the collision routine families: faster to read, harder to compare with the exe function by function |
| D14 | file names after classes (not `K3D_Name`), registered class names exact, shared names prefixed with the module word | as written (3.2) | Weapon_Entity.h with an underscore may offend: the file could be WeaponEntity.h while the class keeps its spelling; the cost is that `grep Weapon_Entity` stops finding the file |
| D15 | debug prints: delete the 22 "isn't implemented" warnings and the how-to-play line; coded lines at the 19 mirrored places and in the 9xxx range for our warnings | as written | keep the how-to-play line (it is a help line, not a bug); invent no coded lines (fewer than the user asked) |
| D16 | PS4/Wii U-derived names stay in `names.csv` sources `ps4-eboot`, `lyn-wiiu` only where the PC build has nothing; none of the new names needs them | as written | none |
| D17 | the behaviour merge hides 80 classes behind 16 family files; the registered-name rule does not apply to them (none is registered); slot ids and vtables stay in the file's top table | as written | one file per class stays possible for the 12 biggest (`Interaction`, `Grab`, `PathMove`...): they are already their own files in the map (the families only collect the small ones) |

## 14. What the Wii U demo says (names only)

The coordinator asked for a careful diff of the retail Wii U gamecode (`Rabbids_cafe_f.rpl`) against the demo's (`ZombiU [Demo] [0005000210112301]`), the engines (`LyN-Standalone_f.rpx`) and the PC DLL, in case an earlier build shows earlier names of systems. Done by decompressing the RPX sections (zlib) and reading identifier strings only; nothing is copied and no binary is kept. The method has a limit: a string gets one to three junk bytes glued in front when the pool packs it, so names are compared after stripping those, and a name that appears in both files with different junk is not a difference.

- **Class registry: identical in all three builds.** 715 `rabbids::`, `rabbids_save::`, `sharedLib::` names in the retail Wii U, the demo and the PC DLL, with no demo-only and no retail-only class (a first count of "711 against 700" came from the junk prefixes). The demo is **not** an earlier registry: it has no earlier names for puppet, PAF, GPE or DRC. So the registered classes of D6 are the same in every build we have.
- **Reflected fields: a handful differ.** Demo only: `m_ActivateZones`, `m_Effect_ShootImpulse`, `m_Missile_Speed`, `m_TopViewCamera`, plus two test names `m_j`, `m_n`; retail only: `m_Internals_OpeningMode`, `m_Key`, `m_RollingThunder_Missile_Object`, `m_ZDE_DelayBeforeActivation`. (`Atm_Rising_Trajectory`, `JrTm_Missile_Speed`, `ZQXm_Spawns_Player` and the like are `m_Rising_Trajectory`, `m_Missile_Speed`, `m_Spawns_Player` with junk in front.) The PC DLL has all the retail ones.
- **Demo-only structure strings**: two test structs (`MyFirstStructCfg`, `MySecondStructCfg`), `isInvertedYaxis`, `playerRefObject`: leftovers of the reflection test code, not systems.
- **Engine (RPX)**: the demo lacks `award::InitTask`, `presence::Manager`, `platform::WriteProfileTask`, `Quazal::TrackingMachineInfo`, `LensFlare`, `RenderTargetID_EnvLightCubeTexture` and a few `m_time`, `m_type` of the retail (the achievements/presence tasks and a render target were added after the demo); the demo has `EXPO_ModelsDataList` and the `K3D_material_*` names as plain strings (the retail has them with another packing).
- **What this gives the structure**: nothing to rename. It confirms that the engine/gamecode split, the registry and the vtable-named interfaces (`ai::`, `navigation::`, `slib::`, `snf::`, `snk::`, `snl::`, `FIRe::`, `TeXTs::`, the whole `Gear::` set: `Gear::GamePadInterface`, `Gear::InteractiveDevice`) are the same build to build, and the Wii U vtable names (217 in the retail RPX: `OBJ_Interface`, `SCR_AIDll_Model`, `K3D_RenderListPool`, `Motion::*`, `Pilot::INavMesh`, `anim::INode`...) are what the module READMEs cite for evidence.

## 15. Reproducing

```
python3 tools/cleanup_target_map.py lint                      # the map's rules (section 16.1), exit 1 on an error
python3 tools/cleanup_target_map.py report                    # files in and out, median and largest stem per family
python3 tools/cleanup_target_map.py verify files              # the tree is what the map says (pending relocations allowed)
python3 tools/cleanup_target_map.py moves relocate            # the first move of wave 4 and 5
python3 tools/cleanup_names.py validate                       # the names.csv rows
# before wave 2c only: `check`, `csv OUT.csv`, `counts`, `areas`, `tree 3`, `modules`, `behaviours`, `small LyN/ 100`
```

The generator read the tree as it was before wave 2 (lowercase folders); since wave 2c, and since the review of section 16, the committed CSV is the record. The print inventory is a scan of `engine/src` for `printf`/`fprintf`/`std::cout`/`std::cerr`/`puts` and `LOG_INFO`/`LOG_WARN`/`LOG_ERROR`, split by path and by the nearby `getenv`/`TRACE` text; the exe addresses of section 10 come from GhidraMCP (`list_strings`, `get_xrefs_to` with `program=ZOMBI.exe`) and are `[V]`.

## 16. Map review (2026-11-16)

The user reviewed the tree after waves 2c and 2d (folders, files and namespaces at the target) and found the plan itself wanting in three places: some merge targets still looked like `some_scripts_still_being_like_this`, many small files holding one small thing were not folded into anything, and some classes sat in the wrong family (`Sondra`, the live sniper ally, was under `Audio`). This section is the review's result. The CSV ([target-structure.csv](target-structure.csv)) was edited by a script that is not committed (the spec was a list of per-group decisions, all of them visible in the CSV); no source file was touched. What changed in the tools: `tools/cleanup_target_map.py` gained `lint`, `report` and `moves relocate`, and `verify` reads [target-structure-relocations.csv](target-structure-relocations.csv).

### 16.1 The granularity rule

One rule, checked by `tools/cleanup_target_map.py lint` (the numbers are lines of the files as they are today; the readability rewrite adds 15 to 20 percent, which is why the cap is 1,250 and not 1,500):

1. **A class of 400 lines or more is a file of its own**, whatever its neighbours are. A registered class below 150 lines may stay a file of its own only when it has no neighbour of the same job (`Weapon_Entity_Disposable`).
2. **A family of small things becomes two to six files named by sub-topic**, each of 150 to 900 lines (up to 1,200 for one class's core and its satellites). Small means a stem (a header and its source count once) under 300 lines. "Same job" means the same base class, the same registration or data table, the same owner, or the same section of the docs, never "same folder". A merge never piles a class hierarchy into one file: the base class and its families of subclasses are separate files (`ZombieHitReactions`, `ZombiePursuit`, `ZombieGrabs` hang off `BehaviourAction`, they are not one `ZombieBehaviours`).
3. **At most eight source stems per target** (a header and its source named differently count as two; `BunnyActor` is its header, its core and six satellites). A family of nine or more is cut by sub-topic.
4. **No target above 1,250 lines.** A file that is above it today is either split now into named parts (a row per part, action `split`: `Tools`, `Objects`, `SLibSystem`, `ParticleSystem`) or a documented giant with its reason in the row (the three Host files whose wave decides). The four Host mains that were already planned splits (`PlayerTool`, `Viewer`, `Sound`, `RendererImpl`) are documented giants until wave 6.
5. **No folder with one thing in it**, except a LyN module (a module is the exe's unit and has its README) and a gamecode family (`Reflection`, 2 files). One-class folders fold into their parent; a folder of 30 or more files gets sub-folders by topic.
6. **Names**: a target is PascalCase, named after its class or its topic; an underscore stays only in a class that the DLL registers (`Weapon_Entity`, `AI_Spawner_Template`, `BaseEnemy_Puppet`), and the lint checks that against the `kClassName` of the code. A topic file of a registered class takes the plain spelling (`WeaponEntityReload`, not `Weapon_Entity_Reload`). CMake modules are PascalCase too (`AppIcon.cmake`).
7. **A class lives in the family of what it is**, not of what it uses or of what the DLL's registry calls it: a manager lives with what it manages; a class that the DLL registers as an `AIMng` child is not a reason to keep it in `Managers`.

### 16.2 Classes that were in the wrong place

| class | was | now | why |
|---|---|---|---|
| `Sondra` | `Audio/Sondra` | `Gameplay/Sondra` | the live sniper ally of the Swamp and the Tower: an `ai::Model` with an action kit, an ordered list of interest points, an aim listener and a laser; nothing in it plays sound. A gameplay element like `GPE_Raven` and `AI_Mover`, which are also single classes in `Gameplay` |
| `PlayerZombieSpawner`, `Section_LD`, `ProhibitedPlayerZombie` | `Flow`, `Gameplay/Traversal`, `Gameplay/Props` | `Zombies/Spawning` | the first makes the dead survivor's zombie, the second switches the level's spawners and zombie places on and off, the third is the zone where the survivor does not come back as a zombie |
| `EnemyManager`, `InterestManager` + `InterestPoint`, `AIDirector` | `Managers` | `Zombies`, `Zombies/Horde` | the zombies alive and dead; the stimuli and places zombies are drawn to; the horde director |
| `CharactersCyclingManager`, `Shape_Manager`, the six `Enum*Manager` | `Managers` | `Puppet/Outfits` (new) | the characters' outfits: the cycling manager builds a zombie's or the survivor's look, the others are the lists it registers with |
| `ItemsDropManager`, `RessourcesManager`, `PickableObject`, `RessourceSpawner`, `HUB_CCTV` | `Managers`, `Gameplay/Props` | `Gameplay/Loot` | loot: what drops, what the resources manager places, what the scanner's CCTV hub lists |
| `EntityManager` | `Managers` | `Entity` | the entities' spawns |
| `ViewportManager` | `Managers` | `Camera` | the views manager the `CAM_*` classes are put in |
| `WeatherManager` | `Managers` | `Effects` | rain, wind and the material animation groups it drives |
| `TutorialManager` | `Managers` | `UserInterface/Hud` | the tutorial window on the TV's HUD |
| `LevelManager`, `OutgameManager`, `ScoreManager`, `CheckPoint` | `Managers`, `Gameplay/Props` | `Flow` | the level's player spawn (a `CheckPoint` is the object it points at), the outgame cameras, the score and death remark |
| `Inventory` | `UserInterface/Inventory` | `Player/Inventory` | the player's item store (`PlayerInventory.obj`'s AI), not a screen; the screen is `GamePad/AppInventory` |
| `GPE_TorchLight` | `Gameplay/Props` | `Player` | the third-person torch's light and flare (player.md): the survivor's accessory |
| `RadarJammer` | `Gameplay/Props/Lights` | `Gameplay/Hazards/Paffable` | a shootable thing derived from `AI_Paffable`; it is not a light |
| `GPE_Workbench`, `CCTV_Office`, `InteractiveBed` | `Gameplay/Props`, `Gameplay/Interactive` | `Gameplay/Interactive/SafeHouseStations` | the Safe House's furniture that opens a GamePad application |
| `Tuning` | `Library` | `Reflection` | it reads the reflected fields, which is the `Reflection` family's job |
| `StringStruct` | `Library` | `UserInterface/DialogManager` | a localised text named by a text modifier |
| `Tools` (1,648 lines) | `Library` | `Library/Tools/` (six files) | our inspection export (`Abi/Inspection.h`), not the DLL's: the folder says so, the README of `Library` too |
| `Rand` (the CRT's `rand` as the gamecode gets it) | `LyN/AiNative` | `LyN/CRuntime/Msvcr110.cpp` | it is `msvcr110`'s, the folder that already holds libm and qsort |
| the game's viewport in the window | `LyN/K3D` | `LyN/Camera/View.cpp` | the display object's rectangle, the `lynutils::DisplayInterface`'s neighbour |
| `PropagationWorld` | `LyN/Sound` | `LyN/Sound/SLib/System/Propagation.cpp` | the world's half of SLib's propagation |
| `Ccd/CcdPass`, `AssetCache` | `MotionLibrary/Ccd`, `K3D` | `MotionLibrary/Queries/Sweeps`, `K3D/Scene` | the conservative advance of the sweeps, the `Assets` class's cache |

What stays in `Managers`: the manager of managers (`AIManager`, with `AchievementManager` whose slot it holds), `GameManager`, and the game-material managers. Six files; the README says where every other `Mng_*` class went.

I checked every other LyN module against its README and the headers' class comments and found nothing else misplaced: the modules mirror the exe's own, and what looked odd (`Math/Wml`, `K3D/Curve`, `Physics/CapsuleCast`) is the exe's.

### 16.3 What was folded, split and renamed

**Under-consolidation (the user's clarification).** Stems under 150 lines went from 147 to 20 (the `.cpp` and `.mm` files under 150 from 168 to 32); of today's 1,091 `.cpp`/`.mm` files, 606 are under 150 lines. The folds, by the rule above, all visible in the CSV:

- *Rabbids*: the behaviours' base class and its tables (`Behaviour`); the three level managers (`LevelManager`); the universe and its globals (`Universe`); the paf family (`Paffable` with the zone and the jammer); the scanner's kinds (`ScannerPickableKinds`: type, result, objective marker); `Library` (entry, interfaces, registration), `MsvcRuntime` (local time, rand, the CRT's algorithms); the damage records (`DamageInfo`: paf, attack type, hits); the aiming helper and its manager; `Effect_Base` with `Effect_Zone` and `Effect_BulletImpact`; the controller's stuck and teleport states into `BunnyController`; the horde director into `AI_Horde`; `ZombiTunning` into `AI_Spawner_Template`; the music classes (`Music`); the Dialog with its manager; the two small GamePad apps (`DrcSmallApps`); the crosshair into `HudElement`; the records' readers into `Records`; the player manager's two lists (`PlayerManagerLists`).
- *LyN*: per module the natives merged into the modifier they serve (`DynamicsModifier`, `EventModifier`, `TableModifier`, `ZoneModifier`, `SkeletonModifier`...), the module's small value classes into one file (`Value`, `ActionScriptObject`, `Shapes`, `Float`...), the FIRe player's helpers, the SLib small files into topic files in three sub-folders, the Pilot A* parts into `AstarWithFanning`, and so on: 628 files become 416.
- *Host and base*: the CMake modules of `Host/App` into `App.cmake`, `Main`, `Platform`, `SdlInput`, `StatusOverlay`, the three base-library groups of `Gear` (`Types`, `Log`, `Random`), the sound interfaces of `Abi` into `SoundInterfaces`.

**Families that were folded into one file and are now several** (rule 3): `PlayerCombat` (13 sources) into `PlayerArms`, `PlayerShooting`, `PlayerWeapons`; `PlayerLocomotion` into `PlayerMovement` (the arms went to `PlayerArms`); `TriggerExec` (10) into `TriggerExec` and `TriggerExecDisplay`; `TriggerTest` (9) into `TriggerTest` and `TriggerTestGamePad`; `BunnyActorSpecials` (8) into itself and `BunnyActorLoot`; `AppMountedWeapon` (8) into itself and `AppMountedWeaponFire`; `CharacterVFX` (8) into `CharacterVFX`, `CharacterVfxHits`, `CharacterVfxSpecials`; `GameFlow` (7 and the death states) into `GameFlow`, `GameFlowFrontEnd` (now in `GameFlowSession`), `GameFlowDeath`; `MiniMap` (7) into `MiniMap` and `MiniMapPlaces`; `DRCManager` (7) into `DRCManager` and `DrcManagerApps`; `BuiltinClasses` (9) into `ArrayBuiltins`, `PrimitiveBuiltins`, `ObjectBuiltins`, `GlobalBuiltins`; `ContactQueries` (8) into `ContactQueries` and `ContactMeshQueries`. Merges above 1,250 lines were cut where two heavy sources each stood alone (`AppAimScanner` and `AppAimScannerHud`, `AppInventoryKeys` and `AppInventoryScreen`, the player actor's `Senses` into `Senses`, `FlashLight`, `Hud`).

**Glued things cut apart** (rule 2): `Gameplay/Props/Stations` held a checkpoint, a no-respawn zone, a resource spawner and a workbench (four files, four families); `Weapon_Entity_Hits` held a crosshair, the shot's rays and a registered class (`Weapon_Entity_Disposable`, now its own file); `WeaponData` held records and the upgrade tables; `CameraModifier` held the display interface; `RenderList` held the display viewport; `PlayerManagerMiniMap` held the cinematic list (now `PlayerManagerLists`, with the items seen); the old `Host/Tools/Play` listings file held the motion and the navigation listings (now `MotionListing` and `NavigationListing`).

**Folders**: new `Puppet/Outfits`, `SLib/Resources`, `SLib/System` (the third of three sub-folders that take `SLib`'s 32 files: `Mixer/` existed); folded into their parent: `Audio/Music`, `Audio/Sound`, `Audio/Sondra`, `Gameplay/Props`, `Gameplay/MiniMap`, `MountedWeapon`, `Mover`, `Raven`, `UserInterface/Inventory`, `UserInterface/Dialogue`, `Menus/Developer`, six one-app folders of `GamePad`, `Weapons/AimingHelp`, `Gear/Core`, `Sound/Snk`, `Sound/Snl`, `MotionLibrary/Ccd`, `NavigationModifier/Nmob`, `FIRe/ActionScript/Tween`, `Host/Platform` and the four one-tool folders of `Host/Tools`.

**snake_case leftovers.** Every `new_path` was checked: the 23 names with an underscore (46 files) are all registered classes (22 by `kClassName`; `BaseEnemy_Puppet` is registered abstract). What was wrong: `Weapon_Entity_Hits` and `Weapon_Entity_Reload` (topic files, now `WeaponEntityShots`, `WeaponEntityHolder`, `WeaponEntityReload`) and eight CMake modules (`AppIcon.cmake`...). The 1,023 files with an underscore in the tree today are the files that wait for their merge (and the registered classes); no target has one.

**Giants.** Planned splits with named parts (`split` rows): `Library/Tools` (1,648: `Tools`, `ToolsPlayer`, `ToolsZombies`, `ToolsObjects`, `ToolsInterface`, `ToolsFlow`), `World/Objects` (1,906: five parts), `SLib/System/SLibSystem` (2,479: four parts), `ParticleSystem` (1,267: three parts), the existing `PlayableActor`, `PlayerManager`, `PlayerTool`, `Viewer`, `Sound`, `RendererImpl` splits. Documented giants that stay whole: `Renderer.mm` (one 1,100-line frame function), `PlayerSession`, `Scr`. Single classes between 1,000 and 1,250 stay whole and are named in the worklist (`Door`, `Activation`, `MainMenuOptions`, `SoundWorld`, `BunnyControllerStates`).

### 16.4 The result

Files before the review (the map of 2026-11-15, 1,155 files) and after (908), per family; the last column is the stems under 150 lines before and after (`tools/cleanup_target_map.py report` prints the "after" columns for the committed CSV). A family's "files in" is the number of today's files that end up in it.



| top folder | files in | files out before | files out after | stems under 150 before to after | `.cpp`/`.mm` under 150 before to after |
|---|---|---|---|---|---|
| `Abi` | 25 | 25 | 19 | 22 to 13 | 0 to 0 |
| `Gear` | 16 | 16 | 9 | 10 to 2 | 3 to 2 |
| `LyN` | 909 | 628 | 416 | 88 to 3 | 127 to 16 |
| `Rabbids` | 827 | 385 | 375 | 14 to 1 | 27 to 10 |
| `Host` | 167 | 101 | 89 | 13 to 1 | 11 to 4 |
| all | 1,944 | 1,155 | 908 | 147 to 20 | 168 to 32 |

The gamecode loses little more than before (385 to 375) because its families were already coarse; what the review changed there is who owns what and the cut of the big merges (the rows moved, the count did not). The engine loses a further third (628 to 416). Per family or module, with the median and the largest stem (a header and its source together) after the review:

| family | files in | files out before the review | files out after | stems under 150 before to after | median stem (after) | largest stem (after) |
|---|---|---|---|---|---|---|
| `Abi` | 25 | 25 | 19 | 22 to 13 | 81 | 1130 (`Inspection`) |
| `Gear` | 16 | 16 | 9 | 10 to 2 | 169 | 242 (`DebugSwitches`) |
| `Host/App` | 16 | 12 | 8 | 2 to 0 | 697 | 2449 (`Viewer`) |
| `Host/DebugFeatures` | 3 | 3 | 3 | 1 to 1 | 122 | 122 (`DebugFeatures`) |
| `Host/Overlay` | 9 | 9 | 7 | 1 to 0 | 358 | 358 (`TextRenderer`) |
| `Host/Platform` | 12 | 12 | 6 | 7 to 0 | 444 | 455 (`App`) |
| `Host/Render` | 40 | 26 | 25 | 2 to 0 | 734 | 1953 (`RendererImpl`) |
| `Host/Tools` | 87 | 39 | 40 | 0 to 0 | 726 | 4724 (`PlayerTool`) |
| `LyN/Actions` | 28 | 28 | 18 | 4 to 0 | 362 | 487 (`NodeBlend`) |
| `LyN/AiNative` | 22 | 12 | 8 | 3 to 0 | 283 | 461 (`LibraryLoading`) |
| `LyN/Animation` | 2 | 2 | 2 | 0 to 0 | 232 | 232 (`AnimationModifier`) |
| `LyN/BigFile` | 8 | 8 | 6 | 1 to 0 | 332 | 421 (`Archive`) |
| `LyN/Bink` | 7 | 7 | 5 | 1 to 0 | 425 | 425 (`BinkPlayer`) |
| `LyN/BootEnvironment` | 4 | 2 | 2 | 0 to 0 | 160 | 160 (`BootEnvironment`) |
| `LyN/CRuntime` | 5 | 4 | 2 | 1 to 0 | 386 | 386 (`Msvcr110`) |
| `LyN/Camera` | 10 | 4 | 4 | 0 to 0 | 444 | 444 (`View`) |
| `LyN/CollisionObject` | 8 | 8 | 6 | 2 to 0 | 392 | 413 (`Reaper`) |
| `LyN/Dynamics` | 6 | 6 | 4 | 1 to 0 | 1215 | 1215 (`Dyn`) |
| `LyN/EdgeAnimation` | 10 | 9 | 4 | 3 to 0 | 534 | 534 (`EdgeAnimation`) |
| `LyN/Events` | 32 | 22 | 14 | 2 to 0 | 373 | 731 (`TrackList`) |
| `LyN/FIRe` | 147 | 121 | 66 | 20 to 0 | 453 | 1342 (`Activation`) |
| `LyN/Input` | 6 | 6 | 2 | 2 to 0 | 451 | 451 (`Input`) |
| `LyN/K3D` | 81 | 48 | 41 | 1 to 0 | 631 | 1498 (`Scene`) |
| `LyN/Math` | 25 | 15 | 10 | 3 to 0 | 469 | 528 (`Matrices`) |
| `LyN/Motion` | 44 | 22 | 19 | 0 to 0 | 543 | 1326 (`PhysicsBody`) |
| `LyN/MotionLibrary` | 190 | 70 | 59 | 6 to 0 | 532 | 1273 (`Solver`) |
| `LyN/Navigation` | 6 | 6 | 4 | 1 to 0 | 323 | 323 (`Implementation`) |
| `LyN/NavigationModifier` | 10 | 6 | 2 | 1 to 0 | 577 | 577 (`NavModifier`) |
| `LyN/NodeNetwork` | 4 | 2 | 2 | 0 to 0 | 154 | 154 (`NodeNetwork`) |
| `LyN/Objects` | 14 | 10 | 8 | 1 to 0 | 834 | 1031 (`ObjectNatives`) |
| `LyN/Particles` | 12 | 12 | 8 | 1 to 0 | 587 | 664 (`ParticleModifier`) |
| `LyN/Physics` | 4 | 4 | 2 | 1 to 0 | 913 | 913 (`Queries`) |
| `LyN/Pilot` | 33 | 25 | 14 | 3 to 0 | 574 | 956 (`AstarWithFanning`) |
| `LyN/Reflection` | 4 | 4 | 2 | 1 to 0 | 389 | 389 (`IdentifiableServices`) |
| `LyN/RenderParams` | 2 | 2 | 2 | 0 to 0 | 313 | 313 (`RenderParamsModifier`) |
| `LyN/Resource` | 2 | 2 | 2 | 1 to 1 | 138 | 138 (`ResourceContainer`) |
| `LyN/SaveGame` | 3 | 2 | 2 | 0 to 0 | 319 | 319 (`SaveImplementation`) |
| `LyN/Script` | 20 | 18 | 10 | 3 to 0 | 492 | 987 (`Evaluator`) |
| `LyN/Skeleton` | 6 | 6 | 4 | 1 to 0 | 470 | 470 (`SkeletonModifier`) |
| `LyN/Sound` | 99 | 83 | 52 | 16 to 0 | 472 | 1427 (`SoundWorld`) |
| `LyN/Strings` | 8 | 8 | 4 | 1 to 0 | 517 | 517 (`StringSystem`) |
| `LyN/Tables` | 8 | 6 | 2 | 2 to 0 | 757 | 757 (`TableModifier`) |
| `LyN/Texts` | 6 | 6 | 2 | 1 to 0 | 520 | 520 (`DialogSDK`) |
| `LyN/Time` | 2 | 2 | 2 | 1 to 1 | 71 | 71 (`Time`) |
| `LyN/UserManager` | 2 | 2 | 2 | 1 to 1 | 111 | 111 (`UserManager`) |
| `LyN/World` | 20 | 20 | 14 | 2 to 0 | 585 | 784 (`World`) |
| `LyN/Zones` | 9 | 8 | 4 | 0 to 0 | 561 | 561 (`ZoneModifier`) |
| `Rabbids/Audio` | 15 | 10 | 6 | 1 to 0 | 331 | 477 (`SoundPlayers`) |
| `Rabbids/Behaviours` | 143 | 38 | 40 | 2 to 0 | 545 | 1226 (`PlayerTraversal`) |
| `Rabbids/Camera` | 16 | 4 | 6 | 0 to 0 | 727 | 1145 (`CAM_PlayableActorCamera`) |
| `Rabbids/Effects` | 28 | 13 | 12 | 1 to 0 | 512 | 1009 (`CharacterVFX`) |
| `Rabbids/Entity` | 17 | 9 | 11 | 0 to 0 | 605 | 824 (`Actor`) |
| `Rabbids/Flow` | 47 | 22 | 20 | 0 to 0 | 433 | 973 (`MissionManager`) |
| `Rabbids/Gameplay` | 97 | 49 | 49 | 0 to 0 | 619 | 1619 (`Door`) |
| `Rabbids/Library` | 10 | 13 | 12 | 6 to 0 | 295 | 499 (`Library`) |
| `Rabbids/Managers` | 16 | 32 | 6 | 0 to 0 | 404 | 745 (`GameManager`) |
| `Rabbids/Math` | 5 | 4 | 3 | 1 to 0 | 224 | 558 (`Matrix`) |
| `Rabbids/Player` | 61 | 25 | 33 | 1 to 0 | 618 | 2072 (`PlayerManager`) |
| `Rabbids/Puppet` | 35 | 14 | 20 | 0 to 0 | 558 | 1281 (`Steering`) |
| `Rabbids/Reflection` | 3 | 2 | 2 | 0 to 0 | 652 | 652 (`Reflection`) |
| `Rabbids/Save` | 16 | 11 | 11 | 1 to 0 | 569 | 1054 (`SaveManager`) |
| `Rabbids/Triggers` | 37 | 13 | 15 | 0 to 0 | 425 | 712 (`TriggerTestObjects`) |
| `Rabbids/UserInterface` | 151 | 74 | 73 | 0 to 0 | 608 | 1640 (`AppInventory`) |
| `Rabbids/Weapons` | 55 | 29 | 27 | 1 to 1 | 519 | 1625 (`Weapon_Entity`) |
| `Rabbids/Bunnies` | 75 | 23 | 29 | 0 to 0 | 606 | 1902 (`BunnyActor`) |

What is left under 150 lines is on purpose: the exe's one-class modules (`Time`, `UserManager`, `Resource`, the `Abi` interfaces that are the exe's own small headers: 13 of them), the CMake and plist files, `DebugFeatures`, `Weapon_Entity_Disposable`.

**Navigation.** 134 folders (153 before), the deepest is `Rabbids/UserInterface/GamePad/AppInventory` (depth 4, files at depth 5); no folder has 30 or more files (it was four: `FIRe`, `FIRe/ActionScript`, `SLib`, `Managers`); the largest are `Host/Render/Metal` 23, `K3D` 22, `MotionLibrary/Collision` 22, `FIRe/ActionScript` 20, `GamePad` 20. Folders of one or two files: the 15 LyN modules that are one class of the exe (each has its README) and `Rabbids/Reflection`; before there were 30 such folders. The READMEs of the 62 folders whose list of files changed have their `Holds:` line rewritten from the CSV and, for the 25 that gain or lose a class, a line "Map review 2026-11-16".

### 16.5 How the next waves start

The files do not move in this commit (the review changed no source file): [target-structure-relocations.csv](target-structure-relocations.csv) lists the 261 files whose folder or name changed after wave 2c (`old_path,tree_path,step0_path`). Wave 4 and wave 5 begin with `python3 tools/cleanup_target_map.py moves relocate` (the pairs for `tools/cleanup_move.py --moves-file`), one commit of pure renames, then empty the relocations file. Until then `verify files` expects those files at their `tree_path` and passes (1,944 files, 0 differences, 261 pending). A merged file that was a `move` row in wave 2c (already named after its class) carries `file=NAME` in its notes, which is the name the tool expects it under. [merge-worklist.md](merge-worklist.md) has the groups, the batches and the risks per folder.

### 16.6 Open judgement calls

1. **Managers spread over their families** (16.2). The DLL keeps the `Mng_*` classes as `AIMng` children of one `AIManager`, so a reader of the DLL looks for "the managers" in one place. The review chose the reader of the game's behaviour (the zombies' manager is with the zombies). To undo: put those rows back into `Managers` in the CSV; the README of `Managers` lists the former members either way.
2. **`Gameplay` has loose files** (`Sondra`, `AI_Mover`, `GPE_Raven`, `MountedWeapon`, `MiniMapElements`) next to six folders: a one-class folder is folded (rule 5). If the user prefers a folder per class, they come back as folders of two files.
3. **The 13 small `Abi` headers stay separate**: they are the exe's own interfaces (one namespace each), and merging them hides which interface a gamecode file asks for. The sound ones are merged because they are one family.
4. **Invented family names** (about 150; the CSV has them): `Outfits`, `LightEffects`, `SafeHouseStations`, `LootSpawners`, `DrcSmallApps`, `ScannerPickableKinds`, `MsvcRuntime`, `PlayerArms`, `CinematicTracks`, `ParticleDefinitions`, `SLibSystemProbes`, `SoundInterfaces`, `SdlInput`... Each says a topic, none a bucket; the ones the user dislikes are one line each in the CSV.
5. **The cap is 1,250 lines before the rewrite.** `Door` (1,221), `Activation` (1,246), `MainMenuOptions` (1,233), `SoundWorld` (1,224) and `BunnyControllerStates` (1,200) stay whole; each splits cleanly (the options pages, the movie clip's stack, the kits) if the rewrite shows the file past 1,500.
6. **`Library/Tools`** (our export) stays inside the gamecode library because the library is what the host loads; the alternative is `Host/Tools`, which would need the gamecode's classes, and so breaks the boundary.
7. **The names register** (`docs/names.csv`) got three folder rows (`Outfits`, `SLib/Resources`, `SLib/System`) and no row per merged file: a merge is not a rename, and the new file names are in the CSV, which `lint` checks.
