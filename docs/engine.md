# Engine

Native macOS reimplementation, in C++20 with Metal. It starts as a level viewer, but it's laid out like LyN so it can grow into the engine: the data modules mirror the original's modules, and the viewer is a thin app on top.

## Build and run

```bash
cmake -S engine -B engine/build -G Ninja
ninja -C engine/build
engine/build/zd_viewer --map "/SafeHouse_Room/MAP_Topo/"
```

Run it from the repo root: by default it reads the game from `references/app_339230/depot_339231/Data` and the world list from `references/ZOMBI-Manager-main/Wor Descriptors.txt` (override with `--data` / `--worlog`). Worlds can also be given as keys: `zd_viewer ADD0ED19`.

Controls: drag to look, WASD to move, Q/E down/up, Shift to go faster, scroll to change speed, Enter to play (below), Esc to quit. F switches on a torch, and holding F switches the high beam, like the game. The torch is a temporary viewing aid, not engine behaviour: it uses the player's torch lights from the data ([formats/lighting.md](formats/lighting.md)), held at the camera, scaled by the world light factor like the game's (flag 8), without a shadow. Like the game's (render mask `0xC000`), it's in the forward list too, so water and glass see it. It lives in `Renderer::setTorch` and the viewer's `updateTorch`, so it's easy to remove once there's a real player. `ZD_TORCH=1` (or `2` for the high beam) turns it on for `--screenshot`. The window title shows the camera the way `--camera` takes it, so a view can be reproduced.

**Play mode** (`--play`, or Enter while flying): the player, the gamecode's controller reimplemented in `src/rabbids` ([player.md](player.md), What the engine implements). It spawns at `Player_Start_LD` when a loaded world has it (the Safe House: `--wog M01M02_SafeHouseRoomSASS`), otherwise with its eye at the camera, and the view is its camera: the `CamProp1` eye, 60° vertical, the running zoom. The player walks on the level's collision objects through its DYN (walls, floors, gravity, steps up to 0.3 m; [formats/physics.md](formats/physics.md)); `zd_player` does the same without a window (`--no-collision` to leave them out). The controls are the game's PC defaults, read through `Mng_Player`'s key table: W/A/S/D to move, hold Left Shift to run, the mouse to look (captured and hidden; `ZD_NO_MOUSE_CAPTURE=1` looks by dragging instead), F the torch (the temporary one above). Esc releases the mouse and goes back to flying from the eye; Enter resumes the player where it was; Esc while flying quits. The frame runs the controller, the puppet's steering and IK, `Dyn::apply` (the collision world is null until the physics lands, so there's no collision or gravity yet: deviations.md T2) and the camera, with TIME's dt (1/60 on the first frame, at most 0.1666661 s). The window title shows the speed, stamina, feet, pitch and field of view.

Offline, `--play` with `--screenshot` spawns the player, plays a scripted input at 60 frames per second with the game clocks running, and renders the view at the end; `--play-shots N` writes every Nth frame instead (`out_000.png` is the spawn). The script is `--play-input <file or text>` (or `ZD_PLAY_INPUT`): one step per line or `;`, `frames [keys] [mouseX,mouseY]`, keys joined with `+` (letters, digits, `LShift`, `Space`, `Enter`, arrows, `LMB`/`RMB`), the mouse in counts per frame (x right, y down): `zd_viewer --wog M01M02_SafeHouseRoomSASS --play --play-input "60 W; 30 . -40,0; 45 W+LShift" --screenshot out.png`. `ZD_PLAY_LOG=1` logs the player every frame. `zd_player <Data> --wog <state> --input <script> [--every N] [--fps 60]` runs the same without rendering and prints a table (behaviour, gait, the DYN's speed, feet, eye, yaw, pitch, stamina, field of view, roll), for checking the controller's numbers.

`--list-wogs [text]` lists the level states (all 669, or those whose name contains the text) with how many worlds each loads; [levels.md](levels.md) explains the names and lists each area's `Topo` group, the cleanest way to look at one area. `--wog <level state>` loads the worlds the game loads for a level state (a `.wog` world group, by name or key; see [formats/world.md](formats/world.md)), for example `--wog M02_SupermarketEXTtoSupermarketSAS1`. It's more faithful than `--map`, which loads an area's `MAP_Topo` folder: that misses the shared Common and mission worlds and can mix day and night. Prefab group members are loaded either way.

`--screenshot out.png [--size 1600x900] [--camera x,y,z,yawDeg,pitchDeg] [--fov degrees] [--frames N] [--time seconds]` renders offscreen and exits (`--path "x,y,z,yaw,pitch;x,y,z,yaw,pitch" --frames N` instead moves the camera between the two poses over N frames, submitted back to back like the live window, and writes out_000.png… for problems that only show in motion; `ZD_PATH_SYNC=1` waits after each frame; the game clocks advance 1/60 s between frames like the live window, `ZD_PATH_FROZEN=1` holds them) (`--fov` sets the vertical field of view, default 60°, to match a retail capture: about 48.8° for a 2000×953 one); `--frames` renders N frames from the same camera first, for effects that build up over frames (flare easing, feedback). Before that, the game clocks and the particles run `--time` seconds of game time (default 10) in 1/30 s steps, so animated materials and ambient effects are running and the result is deterministic.

Catching a problem in the live window: press P and the viewer saves the next 30 frames exactly as displayed (`out/capture/<date-time>/live_NNN.png`) with `cameras.txt`: the window size and field of view, then per frame the camera at full precision (as `--camera` takes it), the frame's dt and the game clock. `--replay out/capture/<...>/cameras.txt` renders the same frames offscreen (at that size, from the same cameras, with the same frame times, the clocks started where the first frame had them) into `replay_NNN.png` next to it, so the two sets can be compared pixel for pixel; `ZD_CAPTURE=seconds` starts a capture on its own after that long. The image is a function of the camera: a flicker that shows in a still window but not in the replay points at state kept between frames, one that shows in both at a camera that barely moves points at precision (see Renderer, Transforms and depth).

Sound: while flying, the camera is the listener. You hear the room ambience of the sound field under the camera, cross-faded through doors, and the emitters that start on their own, with the original's 3D attenuation (see [formats/sound.md](formats/sound.md)). The window title adds the current areas ("Hall · mix Hall", or "Living 60% Toilets" inside a door). `--screenshot` never starts sound; `ZD_NO_SOUND=1` turns it off. The wave archives are read from the same `--data` directory (`SndStream_Common_*.lin.bfz`, `SoundHeaders.bin`).

Debug environment variables: `ZD_DEBUG_VIEW=1` precomputed lighting only, `2` live lights only, `3` albedo, `4` normals, `7` the lens flare buffer (× 4), `9` the smog thickness, `10` the refraction perturbation texture (when the effect runs), `8` how many lights reach each 16×16 tile (green up to 8, yellow to 16, red beyond; the forward draws still draw over it); `ZD_SECTION_Z=61` drops geometry above that height (look down into rooms); `ZD_HIDE=text[,text...]` hides the objects whose name contains one of the texts, and their children (look through a closed door); `ZD_NO_SHADOWS=1`; `ZD_LIST_LODS=1` lists the LOD sets' instances and the levels drawn; `ZD_LIST_SHADOW_CASTERS=1` lists, per shadowed spot, the forward and SplashRabbids casters in its frustum; `ZD_NO_ENV_CAPTURE=1` leaves the environment lights without a cubemap undrawn, and `ZD_ENV_DUMP=prefix` (with `--screenshot`) writes their captured cubes to `<prefix><light>.png`. `ZD_LIST_LIGHTS=1 zd_scene ...` prints every live light, `ZD_LIST_DECALS=1` every decal (or `ZD_LIST_DECALS=<text>` also the draws whose material name contains it), and `ZD_PROBE=x,y,z` the instances around a point with their materials. `ZD_PICK=x,y` (with `--screenshot`) lists every draw visible at that pixel after the last frame: the nearest opaque surface, the transparent draws in front of it (and those covering it whose depth may not match, e.g. vertex-displaced SplashRabbids), and the particle quads over it, with object, material and pass; `ZD_NO_BLOOM=1` skips bloom; `ZD_TONEMAP=1` adds the old Reinhard tone map; `ZD_SRGB_COLOR_MAPS=1` also sRGB-decodes the colour maps (on PC only lightmaps are decoded; lighting.md, Gamma); `zd_dump <Data> --reflx <file> <class> <field>…` prints reflection fields (the instance's value over its class's defaults; `a/b` for struct fields, `a[i]/b` for array elements; [formats/reflection.md](formats/reflection.md)), and `zd_dump <Data> --dyn <file>…` a character controller's shapes. `ZD_FIND=text` (zd_scene) lists instances by name, and logs how each matching object was placed in the sectors (control flags, secto mask, exceptions, what was queried and the result); `ZD_DUMP_VERTS=text` (zd_scene) prints the world-space triangles of the instances whose object name contains the text (to measure a decal's offset from its wall); `ZD_LOG_VIEW=1` logs the combined settings each frame (which priority won each group, and the volumes' coverage); `ZD_LIST_FLARES=1` (zd_scene) lists the lens flares and their elements. `ZD_LIST_SFX=1` (zd_scene; or `=text` to filter by object or material name) lists the draws with SplashRabbids or Refraction layers or several layers, with each layer's parameters; `ZD_FIRST_LAYER=1` draws only each material's first active layer; `ZD_NO_SFX=1` skips the forward SplashRabbids draws, `ZD_NO_PARTICLES=1` the particles and `ZD_NO_REFRACTION=1` the refraction post effect, while `ZD_FORCE_REFRACTION=<flags>` switches refraction on wherever the camera is (with those `+0x16C` flags, e.g. 2; to look at the Palace fire room's heat haze, which retail only shows when a script applies `BuckinghamInterior`); `ZD_LIST_PARTICLES=1` (zd_viewer, with `--screenshot`) lists every running emitter. `ZD_SND_LIST=1` (zd_viewer) prints the level's emitters and sound fields; `ZD_SND_LOG=1` logs every sound that starts. Collision: `ZD_SHOW_COLLISION=1` (zd_viewer) draws the collision objects over every frame, depth-tested against the scene (`2`: through everything): a translucent fill and a wireframe, green where a face is ground for the player (|up · n| ≥ cos 47°), orange where it's a wall, blue on a COB the player crosses, grey on an inactive object; without it nothing is built and the frame is unchanged. `ZD_DYN_BRUTE=1` makes the DYN test every triangle instead of walking the octree (the same contacts; only the order of tied triangles differs). Sectors: `ZD_NO_SECTORS=1` and `ZD_LOG_SECTORS=1` (Renderer, Sectors); `ZD_SECTORS=1` (zd_scene) prints the loaded sectors with their boxes, visible lists and portals, how many instances each holds and the objects placed outside every sector (those left only in their exceptions' sectors by name), `ZD_SECTOR_CAMERA=x,y,z,yawDeg,pitchDeg[,fovDeg[,aspect]]` (zd_scene) what a view from there reaches and keeps, and `ZD_FIND` lists each instance's sectors.

`zd_sound <Data dir> [--wog <state>] [world keys] [--list] [--render out.wav --seconds N --camera x,y,z[,yaw] | --path x,y,z;x,y,z]` checks the sound module without an audio device: the bus tree, emitters and fields, and an offline render of what a listener hears (write it outside the repo); `--wave <key> out.wav` decodes one wave. `zd_sound <Data dir> --kit <kit or bank, key or name> [--items] [--item N] [--switch Material=Carpet]… [--global 11=5]… [--iparam 5=0.5]… [--every S] [--stop-at S] [--render out.wav --seconds N]` plays a bank item the way the gamecode does (`SND_Play` through an instance list), with switch variables and parameters set first, and prints each voice's set, wave, bus, level and pitch and each snapshot's bus offsets as it plays; `--vars` lists the switch variables. For example `--kit 8B00FDA5 --item 0 --switch Material=Concrete --global 11=5` is a walking step on concrete at 5 m/s ([formats/sound.md](formats/sound.md), The engine's implementation).

`zd_physics <Data dir> [--wog <state>] [world keys] [--list] [--dump text] [--pos x,y,z] [--speed vx,vy[,vz]] [--frames N] [--dt a/b] [--cross hex] [--dyn file] [--quiet]` checks collision without a window: `--list` prints every collision object (mesh, triangles, octree nodes, crossable mask, material lists, flags, world box), `--dump text` the world triangles of those whose object name contains the text, and `--pos` / `--speed` / `--frames` run the player's DYN (`Puppet_HM_First($38D)_0.dyn`) from those feet with that wanted velocity, feeding it every frame what `rabbids::Steering` does ([formats/physics.md](formats/physics.md), The player's parameters), and print per frame the position, speed, flags, collision passes and the kept reports (ground or wall, shape, COB and triangle, normal, point, distance, contact kind). `--cross` replaces the player's crossable mask (`80000001` is an NPC's). The results for the Safe House are in [formats/physics.md](formats/physics.md), Verified in the engine.

## Layout

| Directory | What | LyN equivalent |
|---|---|---|
| `src/core` | types, byte readers, math, logging | |
| `src/big` | `.bfz` archives, key library, LZO1X decompressor (our own) | BIG |
| `src/res` | resource container (header, data, reference table) and reader | file header / serializer |
| `src/obj` | game objects: transform, components, prefab groups, event zones | OBJ |
| `src/ai` | reflection data (`.reflx` over `.rflxi`), an object's gamecode instance (its `.ai` component: class name and values) | the gamecode's reflection, AI modifier |
| `src/mth` | the transform block's operations (`TrMatrix`: transform, invert) and the vector helpers physics uses, in the exe's operation order; Wild Magic 2's moving-sphere intersections as the exe has them (`wml.cpp`) | MTH, Wml |
| `src/cob` | collision objects: the `.coi`, the collision meshes (octree, face normals, per-triangle game materials, edge adjacency), game-material lists, the COB world, the mesh reaper | COB, GMAT |
| `src/dyn` | the character controller: the `.dyn`, the `DYN_*` natives, the apply pass (integration, swept collision, reports, response) | DYN |
| `src/skl` | skeletons (`.skn`): bones, bind poses | SKL |
| `src/rabbids` | the gamecode's classes, one file per class: `PlayerManager` (bindings, spawn, the player's frame), `PlayableActor` (the controller), `HumanPuppetFPS` (the first-person body, IK), `Steering`, `CAM_PlayableActorCamera`; the curve cache, the tuning reader, the scripted input for tests | `Rabbids.win32.f.dll`'s `rabbids::` |
| `src/snd` | sound: waves, sets, multi-players, banks, scene mixes and snapshots, switch variables, sound kits and fields; instances, parameters, mixer (with pitch), streaming; the gamecode's `SND_Play` path and instance lists | SLib, SND, SNK, SNF |
| `src/wor` | worlds: object lists, render settings (ambient, HDR) | WOR |
| `src/k3d` | visuals/meshes, materials, textures, lights and SH probes, lightmaps, asset cache, scene assembly | K3D, LIG |
| `src/vfx` | particle systems (`.par`), emitters (`.pam`), the CPU simulation and quad building | PAR |
| `src/render` | renderer interface; `metal/` backend, one `Renderer::Impl` split by subsystem (Renderer, Files) | K3D renderer |
| `src/platform` | window, input, main loop, audio output; `macos/` backend (AppKit, MetalKit, CoreAudio) | |
| `src/app` | the viewer | |
| `src/tools` | `zd_dump`, `zd_scene`: checks against the Python tools; `zd_sound`: sound without a device; `zd_player`: the player without a window; `zd_physics`: collision and the character controller without a window | |
| `shaders` | hand-written Metal shaders laid out like the game's `Shaders/` folder: each `.fx` is a `.metal` and each `.fxh` a `.h` of the same name and folder, with the game's entry-point names; what has no `.fx` counterpart is under `zd/`. Each file is its own library, `shaders/<dir>/<name>.metallib` next to the executables (see Shaders below) | `Shaders/*.fx` |

Rules:
- Everything below `render` and `platform` is plain C++ with no Apple frameworks.
- The gamecode's classes (`src/rabbids`) read every tuning value from the reflection data (`rabbids::Tuning` logs a field it can't find); the constants that are code in the DLL keep their addresses in comments.
- Loaders follow the original loaders field by field (addresses in comments), and names follow the original labels where known.
- Assets are loaded by key and cached (`k3d::Assets`). A key that fails is logged once and skipped, so one bad asset doesn't take the level down.

## Verified against the Python tools

- `zd_dump`: 312 files, including one of 155 MB, byte-identical to `tools/zombi/bfz.py`.
- `zd_scene ADD0ED19`: same counts as `tools/export_glb.py` (789 objects, 704 instances, 353 meshes, 129,711 triangles, 218 materials: 138 opaque / 49 mask / 31 blend).
- `zd_dump <Data> --check-materials`: all 3,945 `.mta` parse; the 3,795 whose layers are all of decoded classes read to their last layer and end exactly. `--check-vfx`: all 763 `.par` and 1,142 `.pam` read exactly. `--check-worlds`: all 486 `.wor` read to the end of their sector block; 11 have sectors (344 sectors, 340 portals), as the Python scan finds.

## Renderer

Deferred, like the original (formulas and sources: [formats/lighting.md](formats/lighting.md)):

1. Shadow maps for live shadow-casting spots, with the original's camera, bias and per-frame level and fade (256² to 1024², redrawn when a light changes level or turns, when a caster's LOD level changes, and every frame when SplashRabbids layers cast; [formats/lighting.md](formats/lighting.md), Spot shadow maps). The casters are the depth batches and the layers of the materials with the shadow flag, forward ones included, alpha-tested through their mask, and SplashRabbids layers with noise through their own shader. Lights an event track spins (the Ravens Flat disco lights) turn with their shadow camera and shaft every frame.
2. G-buffer (`rabbids/basic.metal`, after `rabbids/basic.fx`): albedo (× `f4_Diffuse1Multiplier`, × vertex and instance colour, rim; stored ÷ 2 like the original's `BIAS_ALBEDO`), world normal, precomputed lighting (lightmap, or SH from the probe cloud + ambient, × AO, + self-illumination), light params (specular intensity and power from the `_ENC` map, cubemap specular intensity). Then the CrackDirt decals (`crackDirt.fx`) blend into the albedo, normal and light params, masked by their vertex alpha.
3. Lighting (`lighting/deferredLight.metal`, after `lighting/deferredLight.fx`): `albedo × precomp` plus every live omni and spot light that reaches the pixel's tile (see below), diffuse and specular, with the original's attenuation, cone, normal attenuation and flag handling (specular-only, diffuse-only, lights that skip lightmapped pixels, subtractive lights), and the environment lights (box, spheric and infinite: cubemap reflections), up to ten a frame; a light without a cubemap gets one captured at run time the first frame it's listed (the scene drawn into a 128² cube from its position, [formats/lighting.md](formats/lighting.md), Environment lights).
4. Fog (when the settings switch it on), then the skies (`material/skyMat.metal`, after `material/skyMat.fx`: unlit, depth-tested without writing depth), then the forward pass, the game's transparency list (`0x4809E0`): alpha-blended BasicRabbids (`rabbids/basic.metal` `FW_ps_Main`: with their lighting flags, precomputed lighting plus per-vertex lights, specular, the normal map and the box environment cube maps; otherwise self-illumination and ambient only; fogged when the material allows it), SplashRabbids (`rabbids/SfxMat.metal`, after `rabbids/SfxMat.fx`: water, rain sheets, fog cards, glows, signs) and the particles (the same shader's `FW_vs_Main_Particle`), sorted back to front. A refracting SplashRabbids draw first copies the scene under itself into a copy target (depth-tested and depth-writing), then draws over the scene reading it; soft edges read the opaque scene's depth as it was before this pass. SplashRabbids with blend mode 0 draw in the G-buffer after the alpha-tested draws. Formats and shading: [formats/material.md](formats/material.md), [formats/vfx.md](formats/vfx.md).
5. Post (`postprocess/*.metal`), in the original's passes ([formats/postprocess.md](formats/postprocess.md)): the scene (no tone map, clamped to the PC's packed range); edge anti-aliasing (pass 0); the half- and quarter-size downscale; DOF at half size; bloom at quarter size (brightpass, 8 log-blur passes) and the lens flares into a half-size buffer (`lighting/lensFlare.fx`, with the lens dirt); the refraction perturbation texture, from the visible K3D_material_Refraction layers (`postprocess/refraction_3DPass.metal`); `postprocess_main.fx`'s effects (pass 1), refraction first; chromatic aberration as the last pass. Each effect runs only when the combined settings switch it on. The render settings come from the world modifiers applied at start and the render-parameter volumes, weighted by the camera's position in their boxes.

Settings that follow the camera (ambient, light factor, exposure, grading) come from the world, blended with the strongest render-parameter volume (`.rdp`) at the camera position.

Sectors ([formats/world.md](formats/world.md), Sectors; `k3d/visibility.cpp`): when the loaded worlds include an area's `*_SECTO` world, each view (the main one, and each face of an environment light's capture from its own position) starts in the sector around its camera and reaches further sectors through portals and visible lists, like `0x47D990`. Every item of an object (draws of every kind, skies included, lights, environment lights, shafts, particle systems, lens flares) shows only when one of its object's sectors was reached with it inside the volume it was reached through; the lights left out are kept out of the tiles, the forward list and the environment light list. A camera in no sector sees everything (`0x47E0A0`), and so does a scene without a sector world (a Topo group like `MBukPaBFS_TopoNIGHT`; the mission states load the sector worlds). A spot shadow map collects its casters the same way from the light, when it's drawn (`0x4B4150`; [formats/lighting.md](formats/lighting.md), Spot shadow maps). Not done: occluders and the items' own view distances. The volumes of particle systems and lens flares aren't traced: an object with nothing else is placed by its position, and they're tested with the batch's centre and the emitter's radius, or the flare's position. `ZD_NO_SECTORS=1` switches it off; `ZD_LOG_SECTORS=1` logs the camera's sectors, what it sees, the lights left out and the view's environment lights whenever they change; the window title shows the camera's sector and how many it sees.

Every active layer of a material draws, each as its own draw in its own pass. The engine clocks follow TIME (`0x469930`, dt clamped to 1/6 s): the global time, the UV modifiers' clock and each SplashRabbids material's clock advance in `Renderer::advance`; the particles run fixed 1/30 s steps (`vfx::ParticleWorld::update`).

The game draws one screen quad per light; the engine loops over the lights in one pass. The result is the same, but the original's structure (stencil volumes, per-light blend states) isn't mirrored.

Performance work that changes no pixels:
- Tiled light culling (`zd/lighting/lightCulling.metal`): between the G-buffer and the lighting, a compute pass gives each 16×16 tile a bitmask of the lights whose bounding sphere reaches it (the tile's four side planes and the depth range of its pixels). A light's sphere is its far radius, or the farthest corner of its outer box for a box environment light; a light adds exactly zero outside it. `ps_Main_Lighting2D` visits the set bits in order, so the sum is the same. `ZD_NO_LIGHT_CULL=1` switches it off.
- Frustum culling: BasicRabbids and CrackDirt draws whose bounding sphere is outside the view are skipped (G-buffer, decals, forward). SplashRabbids draws are never culled, because their vertex shader can move vertices off the mesh. `ZD_NO_FRUSTUM_CULL=1` switches it off.
- Lens flare elements whose alpha with the eased visibility is under 1/255 collapse in the vertex shader (the original skips them on the CPU), and the restored lens dirt (deviations.md #3) is blurred once per texture at load instead of per pixel.

`ZD_PROFILE=1` times every pass on the GPU (stage-boundary counters, `render/metal/gpu_profiler.mm`) and prints a table every 120 frames and at exit: each pass is charged the time from the previous pass's end, in this frame or the one before, to its own end, so the rows add up to the frame. "(x13)" means the pass ran 13 times a frame. For steady numbers, render offscreen with `--screenshot out.png --frames 240` while nothing else uses the GPU. At 2560×1542 on an M4 (September 2026) the Safe House office takes 5.1 ms, the Palace fire room 10.0 ms (mostly its heat-haze refraction copies and fire particles) and the Brick Lane lamp 5.4 ms.

The forward pass (transparency, `0x4809E0`):
- The transparent list is sorted (`0x4A9F40`, keys `0x4D10D0`): by the `.vii`'s ZList (the `.par`'s for particles), then back to front by the view depth of the bounding centre; a part's layers keep their order.
- A lit SplashRabbids or forward BasicRabbids draw gets up to 3 omni, 6 spot and 2 box environment lights (`0x4CF280`): the view's forward list in order, keeping those that share a bit with the draw's `.vii` light mask and whose bounding volume reaches the draw's bounding sphere, the first of each kind (no distance sort). The volumes are the original's (`0x506800`): an omni light's is a sphere of its far radius; a spot's is its cone (far radius, outer half-angle), tested as the box around the cone (`0xB797B0`, with the original's slip in `0xB79420`, known-bugs.md #15); the draw's sphere is the geometry's (`0xB66420`: the box centre and the farthest vertex). Open question: `0x4CF280` takes this sphere path (the draw volume's `vt+0x40` against the lights' `vt+0x48`) only when bit 0 of the volume's `+4` flags is set; otherwise it tests the draw's world box (`vt+0x38`; for a box volume `0xB70350`, the stored box through the item's matrix) against the lights' `vt+0x4C` (a sphere light: `0xB66C70`, the squared distance to the box, strictly under the radius squared). Which volume the render item holds at `+0x60` (objects are placed by the `.geo`'s stored box, [formats/world.md](formats/world.md)), and what sets that bit, isn't traced; the engine keeps the sphere path, on which the slip in `0xB79420` (known-bugs.md #15) was found. A sphere of the far radius around a spot also takes in lights pointing away: the Front Swamp crypt's water then filled its 6 spot slots with such lights when the camera turned towards the swamp, lost its own `LGT_trsp_beam($E0)_0` and went dark ("disappears at some angles"). The list is collected per view each frame (`0x4A93C0`): the lights with render mask `0x8000` that are visible, which means in a reached sector and inside the volume it was reached through (`0x47D820`, Sectors above). The engine keeps those whose bounding volume (or box) also reaches the view frustum, in scene order, with the torch first; the game adds them sector by sector in traversal order, each sector's items in its own list's order (`0x4A2230`), which isn't mirrored. Picking from every light in the level instead fills a draw's slots with lights far away. Colours are the deferred pass's (× the world light factor for flag-8 lights).
- Precomputed lighting: only dynamic objects (`mu8_DynamicState` 3 or more) take SH from the probe cloud (`0x529FF0`); static ones without a lightmap, every water surface among them, get the ambient term alone ([formats/lighting.md](formats/lighting.md)). With SH, the swamp water's surface was lit like a floor and hid what was under it.
- The forward depth test is the list's default for every draw (`0x4C96C0`): LESSEQUAL, no depth writes, except the refraction copies.
- The post chain (DOF, bloom depth fog) reads the G-buffer's depth, not the depth after the transparent draws (refraction copies write depth).
- The G-buffer's linear depth (soft edges, smog, fog) is `GBufferZRead`'s `fGetLinearZ`: `A / (z - B)` from the projection's constants (`ps_ZBufferParam.f4_NearFarParam`). The clip planes come from the settings' camera block every frame, like the original's (0.03 to 1500 m in the game, from the kit world `_kit_RDP`'s `Culling.rdp`; [formats/lighting.md](formats/lighting.md), Camera clip planes).

Transforms and depth:
- Each draw's positions go to clip space through its own model × view × projection matrix, combined on the CPU (in double, `Renderer::Impl::worldViewProj`), like the game's `VS_Object_param.m_matWorldViewProj` (`CommonReg.fxh` `GET_INSTANCE_POS*`); the vertex shaders never form world positions for the position output. Transforming to the world first and by the view-projection on the GPU (what the engine did until 2026-09-30) cancels coordinates hundreds of metres out in float: with the 0.03 m near plane the depth wandered about 1 mm per metre of distance (a centimetre at 13 m) as the camera turned, and decals a few millimetres off their walls (the Nursery's `Brick_crack` over the breakable wall) flickered on and off, worse further away. Smog volumes keep the world path, like `smog.fx` (`VS_ExtraMat.m_matViewProj`); the shadow maps push casters away from the light in world space (`shadowMap.fx`).
- Positions rebuilt from the depth (the deferred lights) use an inverse view-projection computed in double from the same matrix.
- The position outputs are `[[position, invariant]]` and the shaders are built with `-fpreserve-invariance`, the equivalent of the game's `ISOLATE`: an object's layers go through different shaders and pipelines (a refracting SplashRabbids copy that writes depth, then its other layers, some of them BasicRabbids) and test LESSEQUAL against it, so the same geometry must give the same depth bit for bit. Without it the Nursery's swamp puddles (`VFX_Swamp_Water`, three sheets 2 cm apart) switched on and off as the camera turned.
- Decals draw without a depth bias, like the PC build (`crackDirt.fx`'s `USE_DEPTHBIAS` is never defined; the exe's only depth-bias writes are the shadow maps').

Files (`src/render/metal/`): one `Renderer::Impl`, declared in `renderer_impl.h`, with its functions in a file per subsystem:
- `renderer_impl.h`: the `Impl` class (members and declarations), the structs that must match the shaders (`FrameUniforms`, `DrawUniforms`, `SfxUniforms`, ...), the constants and the small helpers the files share.
- `renderer.mm`: the public `Renderer` functions, `setScene` and `setParticles`, the engine clocks (`advance`), the frame (`encode`; `encodeScene`, which holds the G-buffer, deferred lighting, shaft, fog, smog and sky passes) and the offscreen renders (`renderToPng`, `renderSequenceToPngs`, `captureOutput`, `writePng`).
- `device.mm`: the constructor (the `ZD_*` options, every pipeline, the depth states and samplers), the shader libraries (`fn`), the pipeline helpers and the render targets.
- `resources.mm`: texture and mesh uploads, and the materials (`gpuMaterial`; the SplashRabbids, Refraction, SkyMat and CrackDirt layers; `updateSfx`).
- `scene.mm`: the draw lists (`addInstance`), LOD sets, sectors (`updateSectors`), the visibility test (`visible`) and the transforms (`worldViewProj`).
- `lights.mm`: the light list (`setLights`), the torch, tiled light culling, the forward light pick, the environment lights and their captures.
- `shadows.mm`: the spot shadow maps' levels, the spinning lights, and the maps with their casters (`renderShadowMaps`).
- `gbuffer.mm`: a scene item's draw (`drawItem`, with the BasicRabbids and CrackDirt constants), which the shadow maps and the forward pass use too.
- `forward.mm`: the transparency list (`encodeForward`), the SplashRabbids constants and bindings, a forward draw's lights.
- `particles.mm`: the particle quads and the mesh particles.
- `effects.mm`: the shaft mesh, the lens flares and the refraction perturbation pass (`encodeRefraction`).
- `postprocess.mm`: the downscale, DOF, bloom and the post chain (`encodePost`), and the noise texture.
- `view_settings.mm`: the render settings, the world modifiers and volumes combined per view (`settingsAt`).
- `debug.mm`: `ZD_PICK`, `ZD_SHOW_COLLISION` and `ZD_ENV_DUMP`; `gpu_profiler.mm`: `ZD_PROFILE`.

## Shaders

`engine/shaders/` is laid out like the game's `Shaders/` folder, so each file can be read next to the `.fx` it follows. The shaders are hand-written Metal; the game's HLSL is only a reference for structure, names and formulas. The rules:

- `<dir>/<name>.fx` is `<dir>/<name>.metal` and `<dir>/<name>.fxh` is `<dir>/<name>.h`: same folder, same name, same case. Code lives in the file whose `.fx` or `.fxh` holds its counterpart; comments give the game's function, technique and constant names and the exe addresses.
- Entry points keep the game's names (`GM_vs_Main`, `FW_ps_Main`, `ps_Main_ShaftBlur`, `PS_LogBlur`, ...). Where one game entry point becomes several Metal functions (a define the game compiles as a variant, or a split of ours), the name gets a suffix: `GM_ps_Main_AlphaTest` (`USE_ALPHATEST`), `FW_vs_Main_Particle`, `vs_Main_ShadowMapDB_Mask` (`USE_MASK`), `PS_Main_ChromaticAberration`.
- One library per file, as the game compiles each `.fx` on its own: the build turns `<dir>/<name>.metal` into `shaders/<dir>/<name>.metallib` next to the executables (`CMakeLists.txt`), so files can reuse names (`GM_ps_Main` is in both `rabbids/basic.metal` and `rabbids/SfxMat.metal`). The renderer loads each library once, on its first function (`fn("rabbids/basic", "GM_vs_Main")` in `render/metal/device.mm`), and a pipeline can take its stages from different files: every full-screen pass uses `core/utils.metal`'s `vs_Copy`, and the CrackDirt decals and `ZD_PICK` draw through `rabbids/basic.metal`'s `GM_vs_Main`.
- `zd/` holds what has no `.fx` counterpart, in the same folders, each file saying why it exists.
- The uniform structs gather the game's constant blocks for one draw or frame (`FrameUniforms`: `Trans_VS_Global`, `ps_GlobalLighting`, `PS_GlobalSmog3D`, the post-process registers, ...; `SfxUniforms`: `VS_MatConst`, `PS_MatConst`, ...); their fields name the blocks. `render/metal/renderer_impl.h` has the matching C++ structs.

```
engine/shaders/
  system/system.h                      system.fxh: LUM_VECTOR, the full-screen output (ComputePosUV2D)
  include/CommonReg.h                  CommonReg.fxh (with vsConst.fxh, psConst.fxh): frame and draw constants, lights, vertex layout
  include/forwardLightingCount.h       forwardLightingCount.fxh
  include/forwardLighting.h            forwardLighting.fxh: ComputeAccumulateLighting, ComputeEnvLighting
  include/ReadGBuffer.h                ReadGBuffer.fxh: BIAS_ALBEDO_FACTOR, GBuffer_ps_Output, GBufferZRead
  include/Shadows.h                    Shadows.fxh: f4_ComputeLightAmount, f_ShadowFilteringMediumDB, USE_SHADOW_MASK
  include/ShadowsHelper.h              ShadowsHelper.fxh: fFetchShadowMapLod
  core/utils.metal                     utils.fx: vs_Copy, ps_MulConst_Shaft
  core/fog.metal                       fog.fx: ps_Fog_Smog
  editor/picking_Rendering.metal       picking_Rendering.fx: PS_Picking (ZD_PICK)
  lighting/precompLighting.h           precompLighting.fxh: GetPrecompLightingAndShadow
  lighting/deferredLight.metal         deferredLight.fx: ps_Main_Lighting2D
  lighting/environmentLight.metal      environmentLight.fx: EnvFilterMainPS, EnvCopyMainPS
  lighting/lensFlare.h                 lensFlare.fxh: the element's constants
  lighting/lensFlare.metal             lensFlare.fx: VS_Main, PS_LensFlare_Render, VS_3D, PS_LensFlare_OcclQuery
  lighting/lightShaft.metal            lightShaft.fx: vs_Main_Shaft, ps_Main_Shaft, ps_Main_ShaftBlur
  lighting/shadowMap.metal             shadowMap.fx: vs_Main_ShadowMapDB, vs_Main_ShadowMapDB_Mask, ps_Main_ShadowMapDB_Mask
  material/crackDirt.metal             crackDirt.fx: ps_CrackDirt_GBufferMonoPass
  material/skyMat.metal                skyMat.fx: vs_SkyMatMain, ps_SkyMatMain
  postprocess/hdr.h                    hdr.fxh: MAX_RGB10A2_RANGE
  postprocess/hdr_Rendering.metal      hdr_Rendering.fx: ps_FinalRendering
  postprocess/postprocess.h            postprocess.fxh: the passes' constants
  postprocess/postprocess_bloom.metal  postprocess_bloom.fx: PS_BloomBrightpass
  postprocess/postprocess_downscale.metal  postprocess_downscale.fx: PS_Downscale2x2
  postprocess/postprocess_main.metal   postprocess_main.fx: PS_Main, PS_Main_ChromaticAberration, PS_DOF_*, PS_EdgeSmooth
  postprocess/postprocess_utils.metal  postprocess_utils.fx: PS_LogBlur
  postprocess/refraction_3DPass.metal  refraction_3DPass.fx: vs_Refraction, vs_Refraction_Particle, ps_Refraction
  rabbids/basic.h                      what basic.fx shares with the draws through its GM_vs_Main (the game's basic.fxh is empty)
  rabbids/basic.metal                  basic.fx: GM_vs_Main, GM_ps_Main, GM_ps_Main_AlphaTest, FW_vs_Main, FW_ps_Main
  rabbids/SfxMat.metal                 SfxMat.fx: FW_vs_Main, FW_vs_Main_Particle, FW_ps_Main, FW_ps_OnlyRefract,
                                         BackBufferCopy_ps_Main, GM_ps_Main, ZOnly_vs_Main, ZOnly_ps_Main
  rabbids/smog.h                       smog.fxh: ComputeInvFogAmount, ComputeInvSmogAmount, applySmog
  rabbids/smog.metal                   smog.fx: vs_3D, ps_3D, ps_2D
  zd/lighting/lightCulling.metal       cs_cull_lights: tiled light culling for ps_Main_Lighting2D
  zd/lighting/lensFlare.metal          cs_flare_visibility (the CPU's easing, 0xC13C60), cs_restore_lens_dirt (deviations.md #3)
  zd/lighting/environmentLight.metal   fs_env_pack: packs an environment capture's faces
  zd/debug/collision.metal             vs_Collision, ps_Collision: ZD_SHOW_COLLISION's overlay
```

Where ours isn't one to one with the game's:

| Game | Ours | Why |
|---|---|---|
| each `.fx`'s quad vertex shader (`vs_Main_Quad`, `VS_Main`, `vs_Fog_Quad`, `vs_2D`, `VS_LogBlur`, `EnvFilterMainVS`, ...) | `core/utils.metal` `vs_Copy` | one full-screen triangle; the pixel stages compute the offsets those vertex shaders pass |
| `deferredLight.fx` `ps_Main_OmniLighting2D`, `ps_Main_SpotLighting2D`, `ps_Main_BoxEnv`, `ps_Main_SphericEnv`, `ps_Main_InfiniEnv` | `ps_Main_Lighting2D` | every light in one full-screen pass (Renderer, above) |
| `SfxMat.fx` `GM_vs_Main`, `FW_vs_Main`, `BackBufferCopy_vs_Main` | `FW_vs_Main` (meshes), `FW_vs_Main_Particle` (particle quads) | the other two vertex shaders' outputs are a part of `FW_vs_Main`'s |
| `SfxMat.fx` tech_ZOnly, and `shadowMap.fx` tech_ShadowMapDB for forward SplashRabbids casters | `ZOnly_vs_Main` / `ZOnly_ps_Main` (mode 0 / 1) | the mask caster needs the layer's constants |
| `crackDirt.fx` `vs_GM_CrackDirt` | `rabbids/basic.metal` `GM_vs_Main` | it computes the decal's z fade too |
| `postprocess_main.fx` `PS_CopyAA`, `PS_EdgeDetect`, `PS_EdgeSmooth` | `PS_EdgeSmooth` | one pass instead of three with the stencil |
| `environmentLight.fx` `EnvCopyMainPS`, `EnvBlend2MainPS`, `EnvBlend3MainPS` | `EnvCopyMainPS` | one pass per face |
| `utils.fx` `ps_MulConst` with blend `0x10` (the shaft composite) | `ps_MulConst_Shaft` | the blend is done in the shader, reading the target |
| `picking_Rendering.fx` `PS_Picking` (an element colour, read back) | `PS_Picking` (a hit bit per draw) | lists every draw at the pixel, not only the nearest |
| `hdr_Rendering.fx` `ps_FinalRendering` | `ps_FinalRendering` | the PC never draws its tone map; ours clamps the scene to the packed range (tone map with `ZD_TONEMAP=1`) |
| `vsConst.fxh`, `psConst.fxh`, `samplerConst.fxh` | `include/CommonReg.h` | the frame and draw buffers each mix vertex and pixel blocks; texture slots are in the functions' arguments |
| `smog.fx`'s and `SfxMat.fx`'s `ComputeCos4` | a copy in each | as in the game |

## Physics

Character collision is the game's own COB + DYN pair ([formats/physics.md](formats/physics.md)):
- Scene assembly collects every object's collision components (role 20) before the render filters, since collision-only objects (`DEC_MAP_*`, `COL_*`) don't render (`k3d::Scene::collisionObjects`). `cob::buildWorld` loads their `.coi`, meshes and material lists into a `cob::World`.
- `dyn::Dyn::apply(dt, owner, &world)` is the apply pass (`0x7BEC80`) for one character: run it once per frame with the frame's dt (TIME's, clamped to 1/6 s by the caller), after the controller has set the DYN's values and before the camera. It moves the owner's matrix; the DYN keeps the owner's old transform itself (the world's old := current after the apply pass); `cut()` after placing the owner.
- The code follows the exe function by function, in single precision with the exe's operation order (no fused multiply-adds: the physics files are built with `-ffp-contract=off`), including the octree's walk order, which decides between tied triangles. The swept tests are Wild Magic 2's, with LyN's changes, in `mth/wml.cpp`. Two approximations are logged in [deviations.md](deviations.md) (#5 the candidate COBs, #6 expf and normal snapping); the original's bugs it keeps are [known-bugs.md](known-bugs.md) #23–26.
- Not done: box and ellipsoid shapes (no shipped `.dyn` has one), the local-frame flag 2, the contact's turn for shapes off the object's axis, lifts (parenting on a ground report with modifier flag `0x20000`), moving COBs (the pre-pass carry is there, but COBs don't move until scripts do), `DYN_UnColAdd`, the sweep-and-prune pairs and sector activity, ZDE zones and MOTION.

## Not done yet

Rendering, roughly in order of how much it changes the look:
- Smog volumes (3 worlds; the fog is done), and so `USE_SMOG` in forward materials.
- The rest of the particle system ([formats/vfx.md](formats/vfx.md#the-engine)): sub-emitters, mesh particles, trails, force fields (flies), world collision, scripted and gamecode-spawned effects (impacts, blood, explosions), the `.ssg` rain splashes (`K3D_material_GPUSprite`).
- Camera-attached effects: the rain cylinder (`VFX_Camera_Rain.obj`) and the drops on the lens (`VFX_Camera_Water_OnLens`), attached by gameplay.
- The sun, box lights; shafts of box lights.
- Forward BasicRabbids (puddles, glass) use only their precomputed lighting: no normal map, specular or cube map yet.
- Other material classes (BasicOpaque, PostProcessMask, Projector, SimpleSprite, VertexLitTransparency…), RNM lightmaps.
- The screen-space shadow pass for spots without flag `0x800000` (no live shadowed spot lacks it).
- Object event tracks other than a light's spin: their events run AI scripts.
- Post: remanence and zoom blur (script effects), a vignette blending between two textures, PostProcessMask objects (the scanner's highlights), timed cross-fades, letterboxing to 16:9 with the game's camera field of view.

Sound (details in [formats/sound.md](formats/sound.md)):
- Reverb and echo: the per-room scene mixes the sound fields' second layer selects, and the sets' aux sends.
- Filter (with occlusion), cone and pan inserts (panning is a simple equal-power stand-in), propagation through doors, categories and polyphony limits.
- The chain and sequence play modes are approximated; the door progression is a reconstruction of the exe's.

Needing the engine proper: skinned and animated models, scripts (they switch lights, modifiers and fades, and start most sounds: condition-driven and activated emitters, music, voice, actor and weapon sounds; they also set which sectors keep updating, `ViD_SectoUpdateApply`), occluders and streaming. (Sector visibility is done: Renderer, Sectors.) (LOD switching is done: [formats/visual.md](formats/visual.md), LOD set.)
