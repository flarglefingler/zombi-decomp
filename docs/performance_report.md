# Performance report: phase 1 (measure, find, plan)

2026-11-13. The game is beatable start to finish, and runs well at first, but a long session heats the machine until the frame rate drops. The machine is a fanless MacBook Air (Apple M4: 10 CPU cores, 10 GPU cores, 24 GB, a 2560 x 1664 display), which throttles under sustained CPU and GPU load, so less work per frame (fewer instructions, less GPU bandwidth, less RAM traffic) matters more than peak speed. A live overlay in a recent screenshot showed 41 fps, 24.4 ms a frame, at about 2000 x 1300 in the Church Catacombs / Circus.

This is phase 1: a benchmark harness, the measurements, the findings ranked, and the plan for phase 2. It changes the game's behaviour in one place only, proven identical (section 8). The rules are in [after-finishing/performance.md](after-finishing/performance.md); the method's commands are in section 11.

## 1. Summary

**What the numbers say.** Eight levels, a menu and a level change, at 2000 x 1300 (the maintainer's window), run offscreen through the live loop's own frames on this very machine (section 2):

- **Cool, the game is well inside a 16.7 ms frame.** The main thread takes **3.7 to 8.6 ms a frame** (43 to 85 million instructions) and the GPU **2.5 to 8 ms** by the command buffers' own timestamps (the per-pass profile, which slows the GPU, shows 6 to 12 ms): Safe House 5.0 ms CPU and 4.4 GPU, Front Gates horde 6.4 and 5.2, Circus 6.7 and 8.0, Palace 3.7 and 6.7. So the maintainer's **24.4 ms is 2.5 to 4 times these costs**: a throttled machine, a heavier moment or the window's own overhead, not the game's steady cost. At the display's native 2560 x 1664 (a fullscreen window: 64 % more pixels) the same Circus takes **17.9 ms on the main thread and 11.4 ms of GPU, 56 fps**, within 1.4 times of the maintainer's 41: the CPU and GPU share one memory and one heat budget, and the CPU's frame (same instructions, 1.9 instead of 3 per cycle) slows down behind a heavier GPU frame, so **both sides' work matters for the heat**.
- **Wall-clock milliseconds here are not a measure.** The same scene and instruction count took 6, 10 and 17 ms a frame in three runs, as the scheduler moved the thread between P and E cores and the machine's other work (a Ghidra session, builds) came and went. Every claim below is in instructions, cycles, shares of a profile or GPU timestamps.
- **Where the CPU goes**: no one function. The game's own logic (gamecode, AI, animation, physics) is 10 to 25 % of the main thread; **a fifth (16 to 25 %) is the hand-over of the game's state to the renderer**, and 13 to 25 % is inside Apple's Metal driver. The update and the renderer's encode run one after the other on one thread, about 55 : 45. The audio mixer's 0.3 to 1.6 ms per frame of sound is on the audio thread in the game; the streamer, loader and save threads take almost nothing.
- **Where the GPU goes**: the **spot shadow maps are up to 4.8 ms** (4 to 20 maps redrawn every frame; **with them off the Circus, Nursery and Tower lose 25 to 28 % of their GPU time and 25 to 31 % of their instructions**), the **deferred lights 1.1 to 3.6 ms**, then a dozen passes of 0.1 to 0.6 ms (the post chain, eight bloom blurs, the letterbox and gamma copies). The menu costs **7.8 ms of GPU**, more than the Safe House, for its animated 3D backdrop.
- **Memory**: the footprint is **1.9 to 3.0 GB** (Safe House 2.15 GB at 2000 x 1300: about 1.1 GB of heap and 0.9 GB of GPU resources). **About 0.5 GB of the heap is the textures' pixels, still held after they went to the GPU**, plus 110 to 135 MB of decompressed archive chunks and 50 MB of mesh copies. **Nothing leaks in a level** (17,700 frames: +17 MiB; the Circus's 11,800: +8 MiB, instructions flat) and **a level change keeps what the last level loaded**.
- **The defects with the largest shares** (main thread, from `sample`):

| Share | What | Fix |
|---|---|---|
| 4.5 to 12 % (28 % in the menu) | `resolveSettings`: every settings block resolved every frame, each scanning a whole blank texture | **fixed in this change: 7 to 17 % fewer instructions a frame (44 % in the menu), output identical** (section 8) |
| 7 to 10 % | `dynamic_cast` in eight sweeps of every object and modifier each frame; `placements` also builds a hash map of every object (about 1,000 allocations) | per-kind registries |
| 13 to 25 % | inside the Metal driver: 345 to 3,900 draws and 1,100 to 5,100 texture binds a frame, 35 to 52 % of the texture binds and 45 to 60 % of the pipeline sets re-setting what was already set | skip unchanged state |
| 2 to 6 % | 31 to 138 new `MTLBuffer`s a frame (skinned palettes, particle, trail and effect vertices, lights, FIRe) | one allocator per frame in flight |
| 5 to 15 % (audio thread) | the mixer's scalar 16-tap resampling | **done: 3.6 to 5.3 times faster, 10 to 19 % fewer instructions a frame where the benchmark runs it inline, bit exact; no allocation and no wait for the game thread in the callback** (section 15) |
| 4 to 6 % (11 % in the menu) | FIRe's timelines and display list | caching |
| 3 to 5 % | 4,700 to 6,900 `malloc`s a frame (2.8 to 4 MB) | scratch vectors kept |

- **The compiler is not where the gain is**: -O3 saves 2 to 4 % of the instructions and ThinLTO 3 to 5 %, byte-identical on 25 regression cases, at 30 to 37 s a link; `-mcpu=apple-m4` is not safe to ship (section 7).

**The biggest wins found**, in the order phase 2 should take them (section 9): (1) the hand-over, the driver's state churn and the per-frame allocations: 20 to 30 % of the CPU in small changes; (2) dropping the CPU copy of every uploaded texture and pruning the caches on a level change: 0.5 to 0.6 GB; (3) redrawing a shadow map only when something in it moved (the maps are 25 to 31 % of a lit level's instructions and 25 to 28 % of its GPU time: half of that is the estimate), output unchanged; (4) the GPU's bandwidth (tile-memory deferred lighting, the display path's copies); (5) the mixer; (6) the hitches (17 to 28 ms the first time a zombie's model shows) and the 2 to 8 s, 17 to 32 billion instruction start-up. A frame cap and a render scale would cut the heat most and are not faithful: they are opt-in enhancements (section 9).

**What could not be measured**: the live window itself (vsync, the compositor, the real thermal state over half an hour); section 10.

## 2. Method

### 2.1 The harness

`tools/perf_bench.py` runs fixed scenes through the live loop's frames, offscreen, with no window:

- `ZOMBI --front-end-play <script> --bench N` plays the script's input at 60 Hz through `Viewer::update` (the same function the window calls) and then `Viewer::render`, encoded and committed into a private offscreen target with **three frames in flight** (the window's `maximumDrawableCount`: the CPU waits for the frame three back, so a GPU-bound scene shows as `gpu wait`), no present. The first N frames are not measured.
- Measured per frame: the process's CPU time, **retired instructions and cycles** (`proc_pid_rusage`), the CPU phases (`ZD_CPU_PROFILE`'s slots, now also the state handed to the renderer and the particles), the audio mixer's time for the frame's samples, the wait for the GPU, the GPU's own time (the command buffers' timestamps), per-thread CPU, the main thread's malloc counts, memory (footprint, peak, resident, compressed; the GPU's allocated size; the renderer's caches), and, in a run of their own because they wrap Metal's calls, the draws, triangles, state sets, binds and buffer creations. `ZD_PROFILE=1` runs separately for the GPU's time per pass; `sample` for the CPU hot spots; `--alloc-sites` and `ZD_BENCH_LARGE=1` for who allocates and who holds the memory.
- Every result carries the conditions: load average, thermal and power state (`pmset`), the busiest other processes, the build's commit and flags.
- A run gets its own scratch save and config folders; nothing touches the maintainer's.

The scenes are the project's own recipes (regress.sh, the `check_*.py` scripts), played at 2000 x 1300 (the maintainer's window, a 16:9 viewport inside it, as the game draws):

| Scene | What | Warm-up + measured frames |
|---|---|---|
| `safehouse` | Safe House room, generator on, torch lit, walking and looking around | 120 + 900 |
| `horde` | Front Gates, the lockpick horde's waves running | 500 + 600 |
| `circus` | Church Circus arena, the first wave in the ring | 700 + 964 |
| `nursery` | Nursery, night, lights and swamp water | 120 + 900 |
| `palace` | Buckingham Palace interior, torch | 120 + 900 |
| `tower` | Tower of London outdoors, the helicopter level | 120 + 900 |
| `rain` | Front Gates in heavy rain (splashes, rain sheets, thunder: the heavy-effects scene) | 120 + 900 |
| `street` | Spitalfields gas station, the street at night | 120 + 900 |
| `menu` | The front end's main menu (FIRe movies, STR text) | 150 + 1032 |
| `door_load` | The Safe House subway door loads the airlock: a level change | 0 + 532 |
| `subway_stay` | The same start without the door, to see what the change adds and leaves | 0 + 532 |
| `soak_safehouse`, `soak_circus` | 17,700 and 12,600 frames (4.9 and 3.5 minutes of game time) for a trend: footprint, instructions, the clock | |

### 2.2 Reading the numbers

- **Instructions and cycles per frame are the metric.** The machine was never idle (another agent analyses in Ghidra for hours; load average 4 to 40), and a fanless Air moves a thread between 4.4 GHz P cores and slower E cores at will. The same instruction count showed 22, 24 and 36 million cycles a frame in three runs of one scene. Wall and CPU milliseconds are in the tables to show the machine, not the code.
- The offscreen loop leaves out the window (SDL's events, the pad poll, `nextDrawable`, the present and the compositor) and the status overlay (off). It runs the audio mixer on the main thread, at the frame's dt, where the game runs it on the audio thread: its time is reported on its own and kept out of the main thread's phases below.
- GPU times from `ZD_PROFILE` charge each pass the time from the previous pass's end to its own end (passes overlap), so a pass can absorb its neighbour's time; the sum (GPU busy) is exact. The profile's timestamps cost something, so the CPU numbers come from runs without it.
- The three compiler builds and the baseline were built from the same sources and run on the same scenes within minutes of each other.

## 3. Measurements

Baseline: RelWithDebInfo (`-O2 -g -DNDEBUG`, no LTO), Apple clang 21, arm64 with the default `-mcpu=apple-m1`, 2000 x 1300. Machine load during the runs: 3 to 12 (a Ghidra session and builds). The CPU and GPU numbers are from a run made when the load had fallen to 3 to 5 (`base2_quiet`); the instruction counts, which do not depend on the load, agree to 1 % with the earlier runs.

### 3.1 Per scene, per frame

| scene | main thread ms | CPU ms (all threads) | Minstr | Mcycles | GPU ms | draws | ktri | start-up s |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 5.0 | 5.5 | 62 | 22 | 4.4 | 1176 | 297 | 2.2 |
| horde | 6.4 | 6.9 | 85 | 28 | 5.2 | 664 | 362 | 2.4 |
| circus | 6.7 | 6.8 | 76 | 26 | 8.0 | 2353 | 1727 | 2.9 |
| nursery | 5.2 | 5.9 | 72 | 22 | 4.3 | 2980 | 869 | 3.2 |
| palace | 3.7 | 3.6 | 43 | 13 | 6.7 | 950 | 418 | 2.6 |
| tower | 8.6 | 9.7 | 79 | 25 | 6.6 | 3854 | 1034 | 2.4 |
| rain | 8.4 | 9.2 | 68 | 21 | 6.0 | 899 | 449 | 2.3 |
| street | 8.2 | 8.9 | 66 | 22 | 5.5 | 345 | 155 | 4.2 |
| menu | 6.8 | 2.5 | 13 | 5 | 7.8 | 68 | 5 | 0.3 |
| door_load (a level change) | 4.2 | 4.5 | 51 | 18 | 2.5 | 159 | 38 | 2.6 |

"Main thread ms" is the wall time of a frame's update, encode and audio mix on the main thread (the mixer is 0.3 to 1.6 ms of it); "GPU ms" is the command buffers' own start-to-end time, with no counters on. In most scenes the CPU never waited for the GPU; in the Circus (0.8 ms a frame), the Palace (0.5) and the menu (4.9) the GPU is the longer and the CPU waited in `nextDrawable`'s place. Cool, no scene is near 16.7 ms on either side at 2000 x 1300 (the CPU 22 to 52 % of a frame, the GPU 15 to 48 %); the **menu costs more GPU (7.8 ms) than the Safe House (4.4)**, for a screen with 68 draws.

### 3.2 The CPU's phases

| ms per frame | safehouse | horde | circus | nursery | palace | tower | rain | street |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| main thread, per frame | 4.97 | 6.43 | 6.73 | 5.22 | 3.67 | 8.63 | 8.43 | 8.20 |
| update | 2.95 | 3.68 | 2.60 | 2.71 | 1.69 | 3.66 | 4.27 | 4.86 |
| . object pass (AI, gamecode, animation) | 0.49 | 0.83 | 0.44 | 0.48 | 0.27 | 0.87 | 0.90 | 1.01 |
| . MOTION (physics) | 0.26 | 0.66 | 0.40 | 0.61 | 0.23 | 0.29 | 0.60 | 0.61 |
| . **state to renderer (the sweeps)** | 1.03 | 1.31 | 1.13 | 1.06 | 0.80 | 1.78 | 1.76 | 2.04 |
| . render update | 0.24 | 0.24 | 0.18 | 0.16 | 0.11 | 0.18 | 0.30 | 0.29 |
| . FIRe (HUD) update | 0.16 | 0.12 | 0.14 | 0.19 | 0.11 | 0.19 | 0.22 | 0.27 |
| . scene update (clocks, video) | 0.57 | 0.01 | 0.01 | 0.01 | 0.00 | 0.01 | 0.01 | 0.01 |
| render encode | 1.51 | 1.64 | 2.16 | 2.09 | 1.07 | 3.27 | 2.43 | 1.71 |
| . visual items | 0.46 | 0.55 | 0.26 | 0.19 | 0.11 | 0.49 | 0.59 | 0.55 |
| . shadow maps | 0.30 | 0.21 | 0.92 | 0.97 | 0.32 | 1.48 | 0.43 | 0.10 |
| . scene | 0.48 | 0.54 | 0.52 | 0.45 | 0.30 | 0.59 | 0.92 | 0.66 |
| . post | 0.08 | 0.08 | 0.09 | 0.08 | 0.09 | 0.13 | 0.14 | 0.14 |
| . FIRe | 0.04 | 0.07 | 0.07 | 0.04 | 0.06 | 0.09 | 0.09 | 0.11 |
| audio mixer (the audio thread in the game) | 0.43 | 1.00 | 0.98 | 0.32 | 0.35 | 1.58 | 1.59 | 1.49 |
| wait for the GPU | 0.00 | 0.00 | 0.84 | 0.00 | 0.49 | 0.00 | 0.00 | 0.00 |

The slots are `ZD_CPU_PROFILE`'s, plus two added for this report (the state handed to the renderer, and the particles); the sub-rows do not add to their parent because only some calls are scoped. **The update is 55 to 60 % of the main thread, and a fifth of the frame is the sweeps that copy the game's state into the renderer** (1.0 to 2.0 ms), not the game's logic (AI, gamecode, animation and physics: 0.5 to 1.6 ms). The encode is cheap per draw already: 345 to 3,900 draws in 1.1 to 3.3 ms, the shadow maps 0.1 to 1.5 ms of it. The Safe House's 0.57 ms of scene update is its CCTV monitors' Bink video, decoded on the main thread. The other threads are idle: the loader, streamer and save workers took 0.02 to 0.7 ms a frame together.

Frame times are even: the 99th percentile frame is 1.3 to 1.5 times the mean in the Safe House, horde, Circus, Nursery and Palace (p99 5 to 9 ms), 1.9 to 2.6 times in the Tower, rain and street, where something else on the machine ran during the run (p99 17 to 21 ms; 1 to 2 frames over 50 ms in 900).

### 3.3 The GPU's passes

| pass (ms per frame, x = passes a frame) | safehouse | horde | circus | nursery | palace | tower | rain | street | menu |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| shadow map | 1.48 (x5.0) | 1.34 (x4.0) | **4.83 (x19.9)** | **3.48 (x13.5)** | 1.54 (x6.0) | **3.85 (x15.0)** | 1.00 (x6.0) | 0.16 |  |
| forward | 0.40 (x3.7) | 1.18 (x2.6) | 0.59 (x6.5) | 0.66 (x2.3) | 0.03 (x1.1) | 0.53 (x1.4) | 0.60 (x6.3) | 0.13 (x1.3) | **4.20** |
| deferred lights | 2.44 | 1.10 | 3.60 | 1.91 | 2.82 | 3.01 | 1.61 | 1.21 | 0.10 |
| G-buffer | 1.22 | 0.77 | 0.04 | 0.04 | 0.04 | 0.06 | 0.41 | 1.33 |  |
| post: main | 0.52 | 0.51 | 0.53 | 0.57 | 0.49 | 0.59 | 0.40 | 0.46 | 0.50 |
| post: bloom | 0.47 (x9.0) | 0.54 (x9.0) | 0.20 (x9.0) | 0.23 (x9.0) | 0.21 (x9.0) | 0.22 (x9.0) | 0.19 (x9.0) | 0.19 (x9.0) | 0.23 (x9.0) |
| sky |  |  | 0.50 | 0.05 | 0.02 | 0.45 |  | 0.27 |  |
| post: AA | 0.38 | 0.42 | 0.48 | 0.36 | 0.37 | 0.40 | 0.26 | 0.31 | 0.28 |
| post: scene | 0.37 | 0.39 | 0.28 | 0.23 | 0.45 | 0.32 | 0.19 | 0.27 | 0.33 |
| forward: refraction copy | 0.38 (x2.7) | 0.32 (x1.6) | 0.34 (x5.5) | 0.29 (x1.3) | 0.03 | 0.15 | 0.29 (x5.3) | 0.04 |  |
| fog |  | 0.38 |  |  |  |  | 0.28 |  |  |
| light culling | 0.33 | 0.35 | 0.11 | 0.32 | 0.29 | 0.21 | 0.24 | 0.33 | 0.20 |
| display: gamma ramp | 0.27 | 0.31 | 0.26 | 0.27 | 0.22 | 0.28 | 0.18 | 0.21 | 0.12 |
| G-buffer depth | 0.24 | 0.18 | 0.03 | 0.05 | 0.13 | 0.08 | 0.12 | 0.25 |  |
| post: chromatic aberration | 0.22 | 0.23 | 0.19 | 0.20 | 0.17 | 0.20 | 0.14 | 0.16 | 0.15 |
| **busy (sum of the passes)** | **9.2** | **8.7** | **12.4** | **9.0** | **7.2** | **11.0** | **6.2** | **5.6** | **6.6** |
| command buffer (profile on) | 10.6 | 9.9 | 13.2 | 9.7 | 7.6 | 11.9 | 6.7 | 6.0 | 7.7 |

(The first six scenes were profiled in an earlier run of the same build, the last three in the final one.) In the passes' shares: the **spot shadow maps are 35 to 39 % of the GPU's time in the Circus, Nursery and Tower** and 16 % in the Safe House; the deferred lights 15 to 40 % (the Palace's 2.8 of 7.2 ms); the post chain's twelve small passes (main, bloom's nine blurs, AA, scene, chromatic aberration, downscale, the gamma ramp) together 2.2 to 3 ms, a quarter to a third of the GPU's busy time in every scene. The menu's **forward pass takes 4.2 ms** with 68 draws: the front end is a live 3D backdrop (the tentacles, nano-fibres, smoke, bubbles and camera rain, SplashRabbids and particles in the transparency list, at full size), and everything else in it is the post chain. The Circus has 61 render passes a frame, 20 of them shadow maps.

The per-pass table comes from `ZD_PROFILE=1`, whose stage timestamps stop the GPU overlapping its passes, so its busy time is often 1.5 to 2 times the command buffers' own (3.1's GPU column; not in the menu or the Palace: the two come from different runs and machine states); read the shares. At 60 Hz the cool GPU is busy 15 to 48 % of the frame.

### 3.4 What the encoders were given

| scene | draws | pipeline sets (same as before) | depth-stencil sets (same) | texture binds (same) | buffer binds (same) | bytes binds | render passes | new buffers (KiB) |
|---|--:|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 1176 | 473 (268) | 409 (389) | 3386 (1210) | 1202 (363) | 1858 | 38 | 138 (164) |
| horde | 664 | 372 (180) | 318 (293) | 2165 (1008) | 733 (262) | 1100 | 39 | 134 (490) |
| circus | 2353 | 370 (219) | 201 (158) | 4249 (1687) | 2509 (924) | 3241 | 61 | 41 (224) |
| nursery | 2980 | 337 (168) | 210 (182) | 3470 (1675) | 3078 (896) | 3786 | 46 | 40 (183) |
| palace | 950 | 169 (86) | 92 (70) | 1108 (486) | 1053 (438) | 1198 | 35 | 34 (402) |
| tower | 3854 | 449 (276) | 249 (217) | 5068 (2618) | 4068 (1701) | 4902 | 48 | 68 (172) |
| rain | 899 | 409 (196) | 350 (320) | 2784 (1347) | 1010 (370) | 1432 | 45 | 81 (427) |
| street | 345 | 286 (168) | 231 (212) | 1452 (664) | 367 (127) | 645 | 30 | 83 (315) |
| menu | 68 | 68 (33) | 52 (47) | 346 (254) | 53 (17) | 135 | 23 | 3 (248) |

(Per frame; "same as before" is a set of what that encoder already had in that slot, which a state cache would skip.) The triangle counts are 155 to 1,727 thousand a frame; the Circus's 1.7 million are mostly the shadow maps and the arena's geometry.

### 3.5 Memory

| scene | footprint MiB | peak MiB | GPU allocated MiB | game textures MiB (n) | render targets MiB | meshes MiB | materials |
|---|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 2149 | 2152 | 901 | 560 (1537) | 260 | 34 | 430 |
| horde | 2351 | 2362 | 1009 | 569 (2671) | 333 | 56 | 544 |
| circus | 2309 | 2384 | 1043 | 551 (1783) | 370 | 65 | 546 |
| nursery | 2394 | 2394 | 1076 | 641 (3023) | 333 | 56 | 676 |
| palace | 1889 | 1890 | 854 | 469 (2359) | 281 | 60 | 424 |
| tower | 2120 | 2120 | 928 | 503 (1191) | 333 | 47 | 449 |
| rain | 1965 | 1966 | 832 | 467 (1617) | 273 | 41 | 434 |
| street | 3046 | 3047 | 1347 | 916 (2751) | 293 | 92 | 758 |
| menu | 552 | 552 | 288 | 24 (38) | 228 | 0 | 48 |

The footprint (what Activity Monitor calls Memory) counts the GPU's allocations: unified memory. The Safe House's 2,149 MiB is about **1.1 GB of malloc'd heap** and **0.9 GB of GPU resources**: 560 MiB of block-compressed textures (1,537 of them, all with their mips), 260 MiB of render targets at 2000 x 1300 (a G-buffer of 29 bytes a pixel and eight half-float full-size targets), 34 MiB of meshes, 36 MiB of spot shadow maps (137 MiB in the Circus: one slice a shadowed light) and the rest in buffers.

Who holds the heap (`ZD_BENCH_LARGE`: every block of 64 KiB or more, by call stack, taken at the end of the run; the rest, under 64 KiB, is about 350 MB of small objects):

| held by | safehouse | circus |
|---|--:|--:|
| **texture pixels** (`k3d::parseTdt`, in `Assets`, kept after the upload) | **507 MiB** | **479 MiB** |
| decompressed archive chunks and read buffers (`big::Archive::chunkData`) | 111 MiB | 135 MiB |
| mesh vertex and index copies (`k3d::buildRenderMesh`) | 49 MiB | 55 MiB |
| sound waves (`snd::Streamer`) | 20 MiB | 47 MiB |
| collision meshes (`motion::loadMeshGeometry`) | 17 MiB | 27 MiB |
| archive indexes (531 archives) | 9 MiB | 12 MiB |

**Nothing leaks in a level.** The soaks: the Safe House walked for 17,700 frames (4.9 minutes of game time) went from 2,155 to 2,172 MiB (+17 MiB), 52.6 to 53.1 million instructions a frame, no trend; the Circus's waves for 11,800 frames from 2,307 to 2,315 MiB (+8), 71 to 74 million instructions a frame. A **level change keeps the old level's resources**: after the subway door's load the footprint fell only from 2,314 to 2,290 MiB while the new area needs about half the instructions a frame; every cache listed in F6 stays.

### 3.6 Allocations

The main thread makes **4,700 to 6,900 `malloc`s a frame and frees about as many: 2.8 to 4 MB a frame** (the Safe House 5,633 a frame, the horde 6,874). From the call stacks (900 frames):

| allocations a frame | where |
|---|---|
| 708 | `wor::Objects::placements`: an `unordered_map` node for every object, every frame |
| 346 + 242 | lists in `encodeScene` and `VisualModifier::renderUpdate` |
| 316 + 199 + 62 | the rest of `placements`' vectors |
| 298 | `collectVisualItems` |
| 189 (1 MB) | `MatAnimInstance::draw`: a `MatAnimDraw` copy with a `Layer` vector per visual per frame |
| 131 (112 KB) | `k3d::paletteBuild`: a bone palette vector per skinned part |
| 131 (53 KB) | `newBufferWithBytes`: the GPU's buffers (counted above) |
| 81 | `edge::Animation::remap` |
| 55 + 53 | `SectorSystem::boxQuery`/`keepHighest` while placing objects |

### 3.7 Start-up, level changes and hitches

- **Start-up**: 0.3 s to the menu; 2.2 to 4.2 s to a level on a quiet P core (4 to 8 s when the machine was busy), **17 to 32 billion instructions** before the first frame, 1.2 to 2.3 GB of footprint by then. The archives are opened, read and LZO-decoded a 6-chunk cache at a time, with an `open`, a `pread` and a `close` per chunk.
- **A level change** in the offscreen loop (synchronous, one frame): 380 to 880 ms (`update`), 21 billion instructions for the subway door's airlock. The live window slices the same work on a worker into 5 ms frames (T80), which this harness does not cover.
- **First-use hitches**: each new zombie model or weapon shown for the first time costs one frame of **17 to 28 ms** in `collectVisualItems` (mesh, material and texture made on first sight: the `ZD_CPU_PROFILE visual ...` lines: 8 in the horde's 600 frames, 8 in the Circus's); a few FIRe pipelines are made on first use (0.1 to 0.6 ms each, up to 14 ms). In the quiet run the frames over 50 ms were 0 to 2 in 900.

### 3.8 At the display's native size

A fullscreen window on this Air is 2560 x 1664 pixels (a 2560 x 1440 view with bars). The same scenes there, on the build with the vignette fix (7 to 17 % fewer instructions than the baseline):

| scene | main thread ms | GPU ms | GPU at 2000 x 1300 | Minstr | Mcycles | instructions per cycle |
|---|--:|--:|--:|--:|--:|--:|
| circus | 17.9 | 11.4 | 8.0 | 71 | 38 | 1.9 |
| tower | 14.5 | 11.5 | 6.6 | 67 | 30 | 2.2 |
| safehouse | 12.4 | 8.2 | 4.4 | 57 | 25 | 2.3 |
| nursery | 11.7 | 10.2 | 4.3 | 66 | 23 | 2.9 |
| menu | 10.3 | 11.8 | 7.8 | 7 | 5 | 1.5 |

The GPU grows 1.4 to 2.4 times for 1.64 times the pixels, and the CPU, for the same instructions, took **more cycles**: 1.9 to 2.3 instructions per cycle in three of the scenes where the 2000 x 1300 runs had 2.8 to 3.2. The CPU and GPU share one memory and one power and heat budget, so a frame that moves more pixels plausibly slows the CPU's cache misses and its clock (not isolated here: it may also be the scheduler or the machine's warmth after an hour of runs). At this size the Circus's frame is 17.9 ms on the main thread (56 fps, with 11.4 ms of GPU behind it), which is within 1.4 times of the maintainer's 24.4 ms. The per-pass shares at this size (`ZD_PROFILE`, Circus / Nursery, ms): shadow maps 3.4 / 2.2, deferred lights 3.2 / 1.8, the rest under 0.7 each, busy 10.6 / 7.9. **The CPU's frame, not only the GPU's, is what the maintainer's heat and 41 fps are made of**, and it is made worse by the GPU's traffic; so the CPU findings (F1 to F4) and the GPU's (F7, F8) both matter.

## 4. Where the CPU goes: the main thread's profile

`sample` on the running benchmark, 12 s (about 6,000 to 7,500 samples of the main thread) per scene, symbolised with the build's `-g`. The top 25 functions by self time and by inclusive time for each scene are in [performance_profiles.md](performance_profiles.md). The inclusive shares of the code that matters, from the same samples (the audio mixer is on the main thread here and on the audio thread in the game; `Viewer::update` and the encode do not add to 100 % because the mixer and the harness's frame bookkeeping are the rest):

| inclusive share of the main thread | safehouse | horde | circus | nursery | palace | tower | rain | street | menu |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| `Viewer::update` (the game and the hand-over) | 53.0 % | 62.2 % | 47.1 % | 50.0 % | 53.1 % | 43.0 % | 57.8 % | 59.9 % | 42.4 % |
| the renderer's encode | 33.9 % | 25.7 % | 37.0 % | 40.1 % | 35.1 % | 39.7 % | 28.1 % | 23.0 % | 36.4 % |
| audio mixer | 10.3 % | 9.1 % | 12.2 % | 6.9 % | 9.1 % | 15.0 % | 11.9 % | 14.6 % | 5.3 % |
| inside Apple's Metal driver (`AGX*`) | 20.4 % | 13.3 % | 17.1 % | 18.9 % | 16.7 % | 19.9 % | 13.8 % | 12.7 % | 24.9 % |
| `dynamic_cast` | 9.8 % | 10.4 % | 9.9 % | 10.1 % | 10.4 % | 7.4 % | 10.2 % | 8.0 % | 1.6 % |
| `resolveSettings` (F2: fixed in section 8) | 7.5 % | 4.5 % | 5.5 % | 6.0 % | 9.1 % | 12.1 % | 5.7 % | 11.0 % | **28.4 %** |
| `Objects::placements` | 3.2 % | 3.2 % | 3.4 % | 3.5 % | 3.5 % | 2.4 % | 3.5 % | 2.7 % | 0.9 % |
| `Objects::visualItems` | 3.9 % | 3.6 % | 1.8 % | 0.9 % | 1.9 % | 0.8 % | 2.7 % | 2.6 % | 0.0 % |
| `Objects::renderUpdate` | 4.4 % | 3.6 % | 1.5 % | 1.7 % | 1.6 % | 2.7 % | 4.0 % | 3.5 % | 0.1 % |
| `Objects::pass` (gamecode, AI, animation) | 9.5 % | 14.2 % | 6.7 % | 10.9 % | 10.6 % | 6.1 % | 11.0 % | 10.0 % | 3.4 % |
| MOTION physics | 3.9 % | 9.9 % | 8.5 % | 11.0 % | 5.7 % | 4.8 % | 7.3 % | 7.6 % | 0.1 % |
| animation (`act::Modifier::apply`) | 1.3 % | 4.3 % | 0.9 % | 2.4 % | 1.9 % | 1.5 % | 2.3 % | 2.5 % | 0.0 % |
| FIRe (`fire::`) | 5.2 % | 5.9 % | 4.0 % | 3.6 % | 5.7 % | 3.7 % | 6.0 % | 6.0 % | 11.4 % |
| the HUD's encode (`FirePass`) | 1.3 % | 1.4 % | 1.3 % | 0.7 % | 1.8 % | 1.3 % | 1.1 % | 2.0 % | 4.9 % |
| `SectorView::accepts` (visibility tests) | 4.1 % | 4.4 % | 8.6 % | 11.0 % | 7.6 % | 9.1 % | 4.1 % | 2.6 % | 0.0 % |
| `renderShadowMaps` (CPU) | 7.4 % | 3.3 % | 16.4 % | 17.8 % | 9.2 % | 18.4 % | 5.7 % | 1.4 % | 0.0 % |
| `drawItem` (every draw's constants and binds) | 8.1 % | 3.3 % | 11.6 % | 12.7 % | 6.3 % | 13.5 % | 4.5 % | 3.3 % | 0.0 % |
| `collectVisualItems` | 10.2 % | 7.9 % | 3.7 % | 3.3 % | 3.9 % | 4.7 % | 6.8 % | 6.9 % | 0.0 % |
| `newBufferWithBytes` (a new GPU buffer) | 5.1 % | 4.5 % | 2.0 % | 2.1 % | 3.7 % | 3.1 % | 3.9 % | 3.8 % | 6.3 % |
| particles (`vfx::`) | 0.6 % | 2.5 % | 1.8 % | 1.6 % | 4.4 % | 1.3 % | 4.2 % | 2.6 % | 8.7 % |
| `getenv` | 0.0 % | 0.0 % | 0.1 % | 0.1 % | 0.1 % | 0.1 % | 0.0 % | 0.1 % | 0.4 % |

What this says:

- **Nothing dominates, and the game's own logic is small.** The gamecode, AI and animation are 6 to 14 %, the physics 4 to 11 %. A fifth to a quarter of the thread is the *hand-over*: copying the game's state into the renderer's lists and constants (`dynamic_cast` 7 to 10 %, `placements`, `visualItems`, `renderUpdate`, `collectVisualItems`, `resolveSettings`, new buffers).
- **The shadow maps cost the CPU as much as the GPU**: `renderShadowMaps` is 16 to 18 % of the thread in the Circus, Nursery and Tower, and the visibility tests that decide each map's casters (`SectorView::accepts`, 8 to 11 %) are mostly its. Drawing fewer maps (F7) saves both.
- **A fifth of the thread is inside Metal's driver** (13 to 25 %): 345 to 3,900 draws, 1,100 to 5,100 texture binds and up to 4,100 buffer binds a frame, 35 to 52 % of the texture binds and 45 to 60 % of the pipeline sets re-setting what was already set (3.4).
- **`resolveSettings` is a defect, not a cost of the design**: it re-scanned the whole blank vignette texture for every settings block every frame; 28 % of the menu's thread, 4 to 12 % elsewhere. Fixed (section 8).
- The mixer is 5 to 15 % of this thread; in the game it is on the audio thread, which it does not slow.
- FIRe is 4 to 6 % in play (the HUD) and 11 % in the menu, most of it the ActionScript timelines' own scan (`TimelineScripts::runFrame`, 2.5 to 4.4 %), not the drawing; particles 1 to 4 % (9 % in the menu), stepped for every system whether seen or not, as the exe's frame function does (`0x538480`), which a faithful port keeps.
- The `getenv` calls in the per-frame paths are free (0.0 to 0.4 %): not worth touching.
- The samples were taken with the benchmark's `malloc` counting on (about 1 % of the thread, the `app::bench::hook` entries); the frame counters were off.

## 5. The live loop: what limits the frame rate

Read from `Platform/MacOS/App.mm` and `App/Viewer.cpp` (the window itself could not be run, section 10):

- **Pacing**: one `CAMetalLayer` (BGRA8, sRGB colour space, `framebufferOnly = NO` for the P capture) with `displaySyncEnabled = YES` and `maximumDrawableCount = 3`. A frame starts with `nextDrawable`, which blocks until one of the three drawables is free; that wait, and the display's 60 Hz (the Air's panel is not ProMotion), are the only limiter. No frame limiter, no sleep, no spin loop anywhere (`SDL_WaitEventTimeout` only while the window is hidden or minimised).
- **Cadence**: one `update` and one `render` a frame, the update's dt the time since the last frame (the game clamps it at 1/6 s, `TIME` `0x469930`). No fixed step, no second update, no sub-stepping: MOTION steps once with that dt.
- **Overlap**: the CPU encodes frame N + 1 while the GPU draws frame N, up to three deep. On the CPU, **the update and the encode run one after the other on the main thread**; there is no render thread. (2026-11-30: that was the whole of the host's frame then; the window now draws on a render thread by default, the encode overlapping the next update, and `ZD_RENDER_THREAD=0` is the order described here: [after-finishing/render-thread.md](after-finishing/render-thread.md) 10.) The other threads are the CoreAudio callback (mixing), the sound streamer (wakes every 5 ms for ever), the level loader's prepare worker (`std::async`), the save jobs, and Metal's own. So the frame time is `max(CPU frame, GPU frame)` while both keep up, and when the GPU is the longer, the CPU waits in `nextDrawable` and idles: on a throttled GPU that is the 24 ms.
- **Where the two sit**, cool, at 2000 x 1300: the CPU frame (main thread on a P core) is 4 to 9 ms and the GPU's 2.5 to 8 ms (section 3), each 15 to 50 % of a 16.7 ms frame, and at the native size 12 to 18 ms and 8 to 12 ms (3.8), so at the display's size neither idles for long and both draw power continuously: that is the "maximizes all of my PC". A fanless chip holds boost clocks for a while and then drops both; every pixel and instruction saved delays that.
- Per-frame work that is the same frame after frame (from the profiles; each is a finding in section 6): the sweeps over every object that rebuild lists unchanged; the settings blocks resolved again; the shadow maps redrawn for lights nothing moved near; FIRe's display list re-walked; 40 to 140 GPU buffers made and thrown away; state set again to what it already was.
- What does **not** repeat: the pipelines are all made at start (FIRe's are made on first use: the hitches in 6, F13), the scene's mesh and material caches are filled before a level swap, the cubemaps are captured once.

## 6. Findings, ranked

Cost is measured (sections 3 and 4) unless marked [E] (estimated). Gain is in main-thread CPU, GPU time or RAM as named. Risk is to the faithful output: **none** means the change cannot alter a pixel or a number by construction. Size: S a day or less, M a few days, L a week or more.

| # | Finding | Measured cost | Where | Fix | Est. gain | Risk | Size |
|---|---|---|---|---|---|---|---|
| F1 | Eight sweeps over every object and modifier each frame, with `dynamic_cast` per modifier; `placements()` builds an `unordered_map` of all objects every frame | the "state to renderer" phase (the sweeps and their lists handed to the renderer) 0.8 to 2.0 ms a frame, 16 to 25 % of the main thread; `__dynamic_cast` and `type_info::operator==` 6 to 16 % of the samples; `placements` about 1,000 allocations a frame | `World/Objects.cpp`: `placements` (826), `visualItems` (1477), `particleItems` (1501), `trailItems`, `effectItems`, `eventVideoFrames` (1532), `renderUpdate` (1556), `lightItems` (1580) | per-kind lists kept when a modifier registers (the exe's own K3D item lists, `0x538420`), in the same order; `placements` updated for the objects that moved | 8 to 15 % of the CPU (1 to 2 ms) | none (the lists are the same vectors; compare them in a debug build) | M |
| F2 | `setRenderParams` resolves every settings block every frame, and `isBlank` scans the whole blank `LGT_vignette` for each | `resolveSettings` 4.5 to 12 % of the main thread (28 % in the menu) | `ViewSettings.cpp`, `Renderer.mm:1883` | **done**: the scan once per texture (section 8). Next: re-resolve a block only when its settings changed | 5 %, then 1 to 2 % | none | S |
| F3 | A new `MTLBuffer` per skinned part per frame (the bone palette), per particle, trail, effect and sprite stream, per light list, per FIRe display | 138 buffers, 164 KiB a frame (Safe House); horde 134 and 490 KiB; `newBufferWithBytes` 4 to 5 % of the main thread | `VisualItems.mm:274`, `Particles.mm:307`, `Particles.mm`, `Particles.mm`, `Lights.mm`, `UserInterface.mm:458` | one ring of three shared buffers (one per frame in flight), sub-allocated by offset; palettes bound at an offset | 3 to 5 % of the CPU | none | M |
| F4 | The driver's share: sets of state that change nothing, and a bind per texture | 20 % of the main thread inside `AGX*` (Safe House); 1,176 draws, 3,386 texture binds, 473 pipeline sets a frame, and 45 to 60 % of the pipeline sets, 90 % of the depth-stencil sets, 35 to 52 % of the texture binds and 30 to 40 % of the buffer binds set what the encoder already had (counts run) | `FrameBuffers.mm`, `Forward.mm`, `Shadows.mm`: `setRenderPipelineState` per draw, `setFragmentTexture` per draw | a small state cache per encoder (skip a set equal to the last); bind a material's textures once per material | 5 to 10 % of the CPU | none | S to M |
| F5 | Texture pixels kept after the upload (**done, section 13**) | **480 to 510 MB** of the heap (the `parseTdt` blocks in `k3d::Assets`), a quarter of the footprint | `K3D/Scene.h` `Assets::textures_`, `Resources.mm` `uploadTexture` | free the levels' pixels once the texture is on the GPU (the renderer reads them only to upload and to test the vignette); load again from the archive for the rare second upload (`rawTexture`) | **0.5 GB** of RAM; faster level change | none (a reload makes the same bytes) | M |
| F6 | Caches that never shrink (**done, section 13**): the renderer's `textures`, `rawTextures`, `meshes`, `materials`, `sfxMaterials` (updated every frame), `Assets`' every map, the archives' decoded chunks (6 per archive), the resident PCM | chunk cache 110 to 135 MB; meshes 50 MB (CPU) and the GPU's; the level change kept all of it: after the subway door's load the footprint fell 24 MB of 2.3 GB | `Renderer.mm` `setScene`, `Resources.mm`, `BigFile/Archive.cpp`, `Sound/SLib/SLibStream.cpp` | drop what the new level state does not name; one chunk cache shared, sized in bytes | 150 to 300 MB, and no growth across levels | none | M |
| F7 | Spot shadow maps redrawn every frame (**first step done, section 14**) | **up to 4.8 ms of GPU** (4 to 20 maps a frame; 39 % of the Circus's and the Nursery's profiled GPU time, 35 % of the Tower's); with the maps off (`ZD_NO_SHADOWS=1`, output changed, a measurement only) the instructions fall **25 to 31 %** (Circus 70.6 to 52.9 million, Nursery 66.1 to 46.3, Tower 67.3 to 46.5; Safe House 9 %) and the GPU's busy time 25 to 28 % (Circus 8.2 to 6.0 ms, Nursery 6.0 to 4.5, Tower 6.9 to 5.0; Safe House 2 %) | `Renderer.mm:742` (any moving caster redraws every map), `Shadows.mm` | redraw a map when its signature changed or a moving caster's sphere reaches its frustum and its sectors; a conservative test cannot change the map | half of the ceiling [E]: 12 to 15 % of the CPU and of the GPU in the lit levels | none if the test is conservative (the map is the same bytes) | M |
| F8 | Deferred lighting at the full drawable (**not done, blocked: section 16.2**) | 1.1 to 3.6 ms of GPU (15 to 30 %) after the tile culling | `lighting/deferredLight.hlsl` | read the G-buffer from tile memory in one render pass (programmable blending) instead of storing 29 bytes a pixel and reading them back; fewer lights per tile | 10 to 20 % of the GPU, and its bandwidth [E] | low (the same shader maths) | L |
| F9 | The display path (**viewport folded into the ramp's pass, done: section 16.1**) | `display: viewport` 0.12 to 0.21 ms and `gamma ramp` 0.22 to 0.31 ms (2 to 5 % of the GPU) | `Renderer.mm` `encode` (the letterbox target, the gamma target) | draw the viewport into the drawable with a viewport and scissor; fold the ramp into the last post pass | 2 to 4 % of the GPU | low (the ramp must keep its 8-bit step) | S to M |
| F10 | The audio mixer (**done, section 15**) | 1.1 to 2.5 ms per 16.7 ms of sound (6 to 15 % of a core); 10 % of the Safe House's main-thread samples where the bench runs it inline | `Sound/SLib/Mixer/SLibMixer.cpp` | block processing in place of a `std::fill`, `std::copy` and a branch per sample, the filters' states in registers, the 16 taps vectorised, silent voices skipped: all in the arithmetic order of today, so bit exact. (A no-resample path for a step of exactly 1 is not exact: the kernel's row 0 is the identity only to about 1e-17, not to the bit, so it would change the output's last bits; the sound cases would have to accept that.) | 2 to 4 x the mixer | none for the bit-exact steps | S to M |
| F11 | FIRe, the HUD (**retained vertices: measured no gain, section 16.3**) | 3 to 6 % of the main thread in play, 11 % in the menu: `TimelineScripts::runFrame` alone 2.5 to 4.4 % in its own code (the timelines of every clip, every frame), the encode 1.3 to 1.4 % (4.9 % in the menu); a render pass per player with a stencil clear | `ui/fire/as` (`TimelineScripts`), `UserInterface.mm` | find why `runFrame` scans so much (clips with no frame script to run, an index of the ones that have); keep a movie's tessellated vertices until its clip changes; one render pass for all players | 2 to 4 % of the CPU (6 to 8 % in the menu) | none | M |
| F12 | Per-frame allocations | 4,700 to 6,900 a frame, 2.8 to 4 MB, on the main thread | `MatAnimInstance::draw` (a `MatAnimDraw` copy per visual per frame: 190 allocations and 1 MB a frame), `paletteBuild`, `act::Modifier::apply` (`JointPose` vectors), `edge::Animation::evaluate`, `encodeScene`'s lists | scratch vectors kept between frames; reserve once | 2 to 4 % of the CPU | none | S |
| F13 | First-use hitches (**partly done, sections 13, 14 and 15**) | 17 to 28 ms for each new visual's mesh and material (a zombie's first appearance; 8 in the horde's 600 frames); FIRe pipelines made on first use; 0 to 2 frames over 50 ms per 900 when the machine was quiet, 2 to 6 when it was busy | `VisualItems.mm:110` (the `ZD_CPU_PROFILE visual` lines), `UserInterface.mm:329` | prepare the level's zombie kits' visuals and FIRe's pipelines while loading (the loader already prepares meshes, materials and lightmaps) | the 20 to 100 ms spikes gone | none | M |
| F14 | Start-up and level change (**done, section 13**) | 2.7 s on a quiet P core, 4 to 8 s loaded, 17 to 32 billion instructions before the first frame; a synchronous change is one frame of 380 to 880 ms (the live window's worker slices it) | `BigFile/Archive.cpp` (open, `pread`, close and an LZO decode per chunk, then a copy into the caller's vector), `k3d::parseTdt` copies | keep the archive files open, decode on worker threads, read straight into the destination | 30 to 50 % of the load [E] | none | M |
| F15 | The compiler (**options `ZD_LTO` and `ZD_O3`, off by default, 52 of 52 identical, 3 to 9 % fewer instructions: section 16.4**) | -O3 2 to 4 % fewer instructions; ThinLTO 3 to 5 % | section 7 | LTO for release builds only | 3 to 5 % | none (identical on 25 cases) | S |
| F16 | Threads' priority (**done, sections 13 and 15**) | the loader, streamer and save workers inherit the main thread's quality of service; the streamer wakes 200 times a second whatever it does | `Sound/SLib/SLibStream.cpp:187`, `PlayerSessionLevel.cpp:39`, `SaveGame/SaveImplementation.cpp:168` | `QOS_CLASS_UTILITY` for them (E cores), the streamer on a condition without the 5 ms poll | a little power | none | S |
| F17 | The log | a line to stderr for each settings block every frame (gone with F2); stderr went through the removed console's unbuffered capture (a `write` per piece) | `ViewSettings.cpp:172`, the removed developer console's log capture | **done** with F2 | small | none | S |
| F18 | The window's display path (**`framebufferOnly` done, the colour-space tag left: section 16.1**) | `framebufferOnly = NO` (for the P capture) and an sRGB colour space tag on a P3 display ask the compositor for a conversion and keep the layer out of direct scan-out | `Platform/MacOS/App.mm` `setUpLayer` | `framebufferOnly = YES` except for the capture frame; tag the layer with the display's colour space only if the output can stay bit-identical | unmeasured (the window) [E] | low | S |

**Status**: F2 done (section 8); F3, F4 and the encode half of F11 done by P2-B (section 12), with its leftovers (the G-buffer pass's own sets, `bindSfx`, the lens flares, the last new buffers: no redundant set and no buffer made in a steady frame is left), FIRe's pipeline prewarm (F13) and the shadow maps' redraw rule (F7, the first step of P2-D) in section 14.

**Phase 2 status (2026-11-30)**: P2-D's display path (F9, F18), P2-G (the options) and the render thread's measurement are in section 16; F8 is blocked on the passes' order (16.2) and P2-F measured no gain (16.3).

**Metal practices already followed**: the PC's block-compressed textures (DXT1/3/5, BC4/5) go to the GPU as native `MTLPixelFormatBC*` with their mips (Apple silicon samples BC); every pipeline but FIRe's is made once, at start; the G-buffer and post targets are private; no `waitUntilCompleted` in the live loop (only the pick and the capture); three frames in flight; the light culling is tiled; frustum culling and sector visibility are in; there is no texture staging buffer (the pixels go in by `replaceRegion`).

**Not followed, no measured gain yet** (to try inside P2-B and P2-D, each behind the identical-output check): argument buffers and indirect command buffers (the CPU cost of binds is 13 to 25 % of the thread, F4, but the draw order is the original's depth sort and cannot be regrouped); heaps and residency sets (the driver's per-command-buffer resource list, `MTLResourceListAddResource`, shows at about 1 % self); the game's textures as shared storage with no `optimizeContentsForGPUAccess` (a GPU-side layout choice: measure the G-buffer's pass before and after); anisotropic filtering at 8x on every main sampler (`Device.mm:700`, an opt-in quality option if anything, not a faithful change).

**Faithful by design, not findings**: all particle systems step every 1/30 s whether seen or not, as the exe's frame function (`0x538480`) does, and the shadow maps redraw "as the original always does" (the F7 change keeps the result, not the work); the transparency list's order and the G-buffer's front-to-back sort are the exe's.

### 6.1 Notes on the largest findings

**F1, the hand-over.** Every frame `Viewer::update` asks the objects for what the renderer must draw: `lightItems`, `visualItems`, the view masks, `particleItems`, `trailItems`, `effectItems`, `spritePacks`, `eventVideoFrames`, `textureProjectors`, `renderParams`, `placements`. Each of the ones in `World/Objects.cpp` walks `objects_` and every modifier of every object (1,362 objects in the Safe House) and tries `dynamic_cast` to the one class it wants; `placements` tries four classes per modifier and `renderUpdate` three. Libc++'s `dynamic_cast` across a multiple-inheritance modifier hierarchy is the slow path (`search_above_dst`, `dyn_cast_slow`, `type_info::operator==`): 7 to 10 % of the thread on its own. The exe does not do this: its K3D items register with the render list when they are made (`0x538420`, the "render update of the registered K3D items" in `PlayerSession.cpp`). The fix is the same shape: a modifier adds itself to a per-kind list when it registers (it already has a `registered()` flag for particles, trails and effects), the sweeps walk that list in the same order, `placements()` keeps its parent index instead of rebuilding a hash map of every object each frame. The lists' contents and order are the same, so the renderer's inputs are bit-identical; a debug build can compare each list with the old sweep's every frame in the eight scenes.

**F5 and F6, the retained pixels.** `k3d::Assets::texture` caches the parsed `.tex` and its `.tdt` pixel levels for ever (`parseTdt`: 480 to 510 MB held in the Safe House and Circus, about 1,500 to 3,000 textures). The renderer reads them in `uploadTexture` (once per texture and colour space), in `isBlank` (the vignette, now once) and FIRe's ramps; nothing else outside the format module touches `levels[].pixels`. Free the levels once the GPU texture exists, keep the descriptor and the format, and let `Assets::texture` read the file again for the rare second upload (`rawTexture`: the HUD's and the lens dirt's textures). The same pass should let go of the other caches when the level state changes: the renderer's `textures`, `rawTextures`, `meshes`, `skinnedMeshes`, `materials` and `sfxMaterials` (which `Renderer::advance` also updates every frame, whether the level shows them or not), `Assets`' maps, the archives' chunk caches (6 decompressed chunks per archive: 110 to 135 MB held), and `Streamer::resident_`'s decoded waves. A level change in the soak left 2.29 GB resident for an airlock that needs half the frame work of the room it left.

**F7, the shadow maps.** `encodeView` redraws every spot map every frame when any moving caster exists (`!shadowSfx.empty() || !itemShadowSolid.empty() || !itemShadowMasked.empty() || ...`, `Renderer.mm:742`), with the comment "as the original always does": the *result* is the original's, the work is not required. In every play scene `itemShadowSolid` holds the survivor's body and the zombies, so the Safe House redraws 5 maps a frame, the Circus 20, the Tower 15, each with the sector test of every caster (`SectorView::accepts`, 8 to 11 % of the thread) and every draw's constants. A map is a function of its camera and of the casters drawn into it; a moving caster that the map's own visibility test (`sectorVisible`, the predicate the draw already uses) rejects cannot change it, and one that is rejected now and was at the last draw leaves it as it was. So: redraw when the static signature changed (as today), or when a moving caster passes the test now or did at the last draw; skip otherwise. The maps' bytes stay identical (`ZD_SHADOW_DUMP` compares them), so nothing downstream moves. The ceiling was measured by switching the maps off (`ZD_NO_SHADOWS=1`, which changes the picture: a measurement, not a candidate): in the Circus, Nursery and Tower **the instructions a frame fall 25 to 31 % and the GPU's busy time 25 to 28 %**. How much of that the test removes depends on how many lights a zombie or the survivor is near, which this report did not measure; half is the estimate in the table.

**F8, tile memory.** The deferred pass stores 29 bytes a pixel in the G-buffer (albedo RGBA8, normal and precomputed lighting RGBA16F, light parameters RGBA8, depth 32, stencil 8), then the lighting pass reads them all back: 130 MB a frame at 2000 x 1125, of which none is needed again afterwards. Apple GPUs can read the attachments in the same render pass from tile memory (programmable blending, `[[color(n)]]` and a depth attachment's value written to a colour attachment), which removes that round trip and the pass boundary; the shaders' maths stays the same. It is the biggest GPU change on the list and the riskiest to get identical, which is why it is last in P2-D.

**F10, the mixer.** One voice, one output sample: a 16-tap windowed-sinc interpolated from a 129-row table (`rows[p]`, `rows[p+1]`, a lerp per tap), then the two state-variable filters, the gains, the reverb and echo sends, with a `std::fill`, a `std::copy` and several vector index computations per sample. With dozens of voices playing in a horde that is the 1 to 2.5 ms. Hoisting the per-voice invariants out of the per-sample loop and processing a block of samples at a time keeps every sum in the same order.

**F11 and F9.** FIRe runs its ActionScript timelines (`TimelineScripts::runFrame`: 2.5 to 4.4 % of the thread in its own code, the largest FIRe cost), re-walks its display list and builds each shape's triangles again every frame, then encodes a render pass per player with a stencil clear; the letterbox target and the gamma ramp are two full-size passes after the post chain, 0.4 ms of the GPU between them, and the ramp needs the 8-bit quantisation the exe's hardware ramp applies.


## 7. Compiler and build experiments

Four builds of the same sources, each changing one thing from the baseline (`-O2 -g -DNDEBUG`, RelWithDebInfo): `-O3`; `-O2 -flto=thin` (ThinLTO, at compile and link); `-O2 -mcpu=apple-m4`. The same scenes, **instructions per frame** (millions; the cycle counts of these runs moved 10 % between two runs of one binary, so they cannot show a 3 % change):

| scene | -O2 | -O2 again | -O3 | ThinLTO | -mcpu=apple-m4 |
|---|--:|--:|--:|--:|--:|
| safehouse | 62.4 | 62.9 (+0.7 %) | 61.4 (-1.6 %) | 60.8 (-2.5 %) | 62.3 (+0.2 %) |
| horde | 85.7 | 85.9 (+0.2 %) | 82.6 (-3.6 %) | 81.1 (-5.3 %) | 85.3 (-0.1 %) |
| rain | 68.4 | 68.8 (+0.6 %) | 66.1 (-3.4 %) | 65.4 (-4.3 %) | 68.3 (0.0 %) |
| palace | 42.5 | 42.8 (+0.7 %) | 41.5 (-2.3 %) | 40.5 (-4.7 %) | 42.5 (0.0 %) |

(-O2 runs differ from one another by 0.2 to 0.7 %: that is the noise of the instruction counter. The apple-m4 column is against an -O2 run of the same day, with the final instrumentation: 62.2, 85.4, 68.3 and 42.5.)

**Output.** `tools/perf_identical.py` runs 25 of regress.sh's cases on two builds and compares them byte for byte: 14 bit-exact goldens against the exe's own arithmetic (MOTION's tri-box, pairs, ray, CCD and reaper checks, the sound RNG and kits, FIRe's tessellation, ramp, number and matrix tests, the render sort, the occluders, the nav edges), six headless gameplay runs (walking, sprinting, the torch, a vault, pad aiming, the wire sparks, 46 to 188 lines each) and five renders (the Safe House, the Nursery's decals, heavy rain, the Tower's helicopter flare, the thunder strike). **-O3 and ThinLTO: 25 of 25 identical.** -mcpu=apple-m4: 25 of 25 identical too. Floating point stays safe on these two for stated reasons, not only by the test: there is no `-ffast-math`, so the vectoriser does not reassociate a float sum; the per-file `-ffp-contract=off` of the bit-exact files is kept, because clang decides a fused multiply-add where the front end emits it, and inlining under LTO keeps an unfused operation unfused.

| | -O2 | -O3 | ThinLTO |
|---|--:|--:|--:|
| `ZOMBI` executable | 9.02 MB | 9.22 MB (+2 %) | 8.67 MB (-4 %) |
| `librabbids.dylib` (the gamecode) | 4.34 MB | 4.47 MB | 4.48 MB |
| `libzd_engine.a` | 306 MB | 307 MB | 401 MB (bitcode) |
| objects, summed step times (a shared machine) | 2,172 s | 2,075 s | 1,623 s |
| a link of `ZOMBI`, `librabbids` and each of the 8 tools | under 1 s | under 1 s | **31 to 37 s** |

**Verdicts.**

- **-O3**: free in output, 2 to 4 % fewer instructions, no clear cycle gain, the same build time, 2 % larger. Harmless; take it with LTO or not at all.
- **ThinLTO**: free in output, 3 to 5 % fewer instructions, 4 % smaller executable. Each link takes 30 to 37 s (ten binaries, in parallel), so an edit-and-run loop gets slower: **release and CI builds only**, as an option (`ZD_LTO`), not the default.
- **`-mcpu=apple-m4`**: clang's default for arm64 macOS is already `apple-m1` (`-target-cpu apple-m1`), the safe baseline for every Apple silicon Mac. `apple-m4` assumes the newer ARM extensions (BF16, I8MM and more: ARMv8.7) that an M1 lacks, so a binary built for it may trap on an M1 or M2, and it buys nothing here: its instruction counts equal the baseline's to 0.2 % (the target changes the scheduler's model, not the work), cycles within the noise. **Never for a distributed build**; at most for the maintainer's own.
- **Not applicable**: `-fno-plt` (Mach-O has stubs, no PLT); `-fvisibility=hidden` (already on for the gamecode dylib, no code change in static libraries); stripping `-g` (no run-time effect, the debug info stays in the object files and the executable holds a map; it only shrinks the file); unity builds and precompiled headers (build time only, not measured); `-fno-exceptions` (the loaders throw `core::LoadError`); `-fno-rtti` (the sweeps in F1 use `dynamic_cast`; most go away with F1, not all). `-ffast-math` never.

Total: the compiler is worth 3 to 5 % at the price of the link time; the findings in section 6 are worth ten times that.

## 8. Changes made: the zero-risk ones

One, in its own commit, proven identical: **`ViewSettings.cpp`, `Renderer::Impl::resolveSettings`**. For every settings block with a vignette texture, every frame, the renderer scanned the whole level 0 of the texture (`isBlank`; `LGT_vignette` is blank, every DXT5 block zero, so the scan never stopped early) and logged a line; `setRenderParams` does this for every block of every settings source, every frame. Now the answer is kept per texture key the first time (a pure function of immutable data) and the note is logged once. It also reads `options.restoreVignette` before it scans, which is cheaper still when the option is off.

- Why it cannot change the output: `isBlank` has no side effects and its input (a texture's decoded pixels) never changes; the cached value is the one the scan returned; the branch taken is the same; only the log's repeats are gone.
- Evidence, instructions per frame (millions), the baseline build against the fixed one, 900 frames each (two runs of the fixed build agree to 0.1 %):

| scene | before | after | change |
|---|--:|--:|--:|
| safehouse | 62.2 | 56.5 | -9.2 % |
| horde | 85.4 | 79.6 | -6.8 % |
| circus | 76.2 | 70.6 | -7.4 % |
| rain | 68.3 | 62.6 | -8.4 % |
| palace | 42.5 | 36.8 | -13.4 % |
| nursery | 71.7 | 66.0 | -7.9 % |
| tower | 78.7 | 67.3 | -14.5 % |
| street | 66.3 | 54.8 | -17.3 % |
| menu | 12.9 | 7.2 | **-44.1 %** |

- Evidence, output: `tools/perf_identical.py --a <baseline build> --b <fixed build>`, the 25 cases (14 bit-exact goldens, six headless gameplay runs, five renders): **25 of 25 identical**, every render pixel for pixel. The change is host-side and only reads a texture's pixels; regress.sh's full suite was not run (the lead runs it).

Not changed, though noticed: `getenv` calls in per-frame paths (`FirePass::encode`, `pickForwardLights`) measured at 0.0 to 0.1 % of the thread, and several were the removed console's live switches, so they stay.


### 8.1 Phase 2, P2-A done (2026-11-13): the objects' lists and the renderer's inputs (F1, F12, F2's change check)

What changed (no pixel, no number: the lists and the order are the original sweeps', checked every frame):

- **Per-kind modifier lists** (`World/ObjectLists.h`): the world keeps, per kind (visual, particle system, trail, effect, event with video tracks, light, render update, and per level object its lights, lens flares, render-parameter block, skeleton and visuals), a list of the modifiers in the order the sweeps gave (objects in the world's order, each one's modifiers in its list's order). A modifier's kinds are worked out from its class once (`obj::Modifier::kinds`), the lists are rebuilt only when an object or a modifier came or went (`Objects::modifiersChanged`, `GameObject::modifierInsert`, the flush's erase), and each sweep still tests the live predicate it asked before (`registered()`, `itemShown()`, the destroyed flag) as it reaches an entry. The eight `dynamic_cast` sweeps (`placements`, `visualItems`, `particleItems`, `trailItems`, `effectItems`, `eventVideoFrames`, `renderUpdate`, `lightItems`) walk those lists; `renderUpdate` now visits only the four classes that override `renderUpdate` (visual, particle system, trail, shape sprite generator) where it called a virtual on every modifier.
- **`placements()`** keeps its list between calls (every entry reset in full, its vectors' storage kept), finds a hierarchy father through the level's key index instead of a hash map of every object, caches a hierarchy child's world matrix per call in a slot (no `unordered_map` / `unordered_set` of the old function), and keeps a child's sectors while its matrix is the same bytes (the exe's own `0x63E1E0` is a function of the matrix; the cache is emptied when the sectors or the placed objects are set again).
- **The lists handed to the renderer are the world's own vectors** (`const&`, valid until the next call; `PlayerSession` and `Viewer` take them by reference), the visual items are made into storage that keeps its palette and material-animation vectors (`VisualModifier::itemInto`, `MatAnimInstance::drawInto`), and the window's view asks for its own items (`Objects::visualItems(required, excluded)`, the viewport test of `0x47D820`) so the items it rejects are not built. Event modifiers without video tracks give no frames and are not asked.
- **F12 in the animation job**: `act::Modifier::apply`'s job result, `edge::evaluate`'s command list and pose stack (a pose keeps its vectors; a pop lowers the depth) and `edge::Animation::evaluate`'s channel map are kept between calls.
- **F2's change check**: `Renderer::setRenderParams` resolves a settings block again only when its settings are not the bytes they were at the last resolve (`resolveSettings` is a function of them; the cache is emptied with the sources in `setViewSettings`). The keys it handles in a call use a reused vector instead of an `unordered_set`.
- **`ZD_CHECK_OBJECT_LISTS=1`** compares every sweep with the original `dynamic_cast` sweep (kept as the reference in `World/ObjectLists.cpp`) each time it runs and aborts at a difference ([engine](engine.md), the benchmark paragraph). It ran on the eight scenes of this report (10,000 to 17,000 sweeps each, the Safe House, the horde's waves with zombies made and destroyed, the Circus, ...): no difference.

Evidence, `tools/perf_bench.py`, 2000 x 1300, the same scenes and frame counts as section 3, the build before (`993d367f`) against the build after, instructions and main-thread `malloc`s a frame (the machine was loaded, 8 to 11, in both runs; wall and CPU milliseconds are not comparable and are left out; the GPU's work is not touched by this change):

| scene | Minstr before | after | change | allocs a frame before | after |
|---|--:|--:|--:|--:|--:|
| safehouse | 56.58 | 45.60 | -19.4 % | 5,631 | 3,385 |
| horde | 79.67 | 63.93 | -19.8 % | 6,895 | 3,753 |
| circus | 70.86 | 57.63 | -18.7 % | 5,282 | 2,915 |
| nursery | 66.50 | 53.09 | -20.2 % | 4,697 | 2,344 |
| palace | 37.29 | 28.45 | -23.7 % | 3,133 | 1,700 |
| tower | 68.19 | 57.39 | -15.8 % | 5,335 | 3,316 |
| rain | 63.22 | 50.91 | -19.5 % | 6,388 | 3,951 |
| street | 55.30 | 43.80 | -20.8 % | 4,985 | 2,926 |

The "state to renderer" phase fell from 1.2 to 4.1 ms to 0.6 to 1.4 ms a frame (wall time on a loaded machine; the instruction counts above are the measure). Output: `tools/perf_identical.py` against the build before, 13 of 13 cases that use `ZOMBI` and `zd_sound` identical (headless gameplay, the sound goldens, five renders); the tool goldens (`zd_physics`, `zd_scene`, `zd_fire`, `zd_nav`) and the rest of the suite are covered by `tools/regress.sh --texts` and `--renders` against the stored baselines (after merging main with P2-B's renderer changes: `--renders` 248 of 248 identical (0 pixels differ), `--texts` 612 of 613 identical; the one difference, `circus_campaign`, is a Python assertion ("Boris gate line did not play") that fails the same way in the stored baseline, only the traceback's path differs). Merged with P2-B the instructions a frame are 19 to 27 % below the build before both (circus 56.74, horde 59.34, nursery 52.29, palace 27.42, rain 48.04, safehouse 42.05, street 41.50, tower 55.28 million).

Still allocating in what P2-A owns (not done then, done in 8.2): `VisualModifier::renderUpdate`'s `done` list, `obj::Modifier::callbacksRun` and `Objects::place` in the flush (`SectorSystem::boxQuery`). `pcPlayerVisuals`'s filter is now in the world (the viewer's helper is one call).

### 8.2 P2-A, the leftovers (2026-11-13): the last small allocations of the object pass

Output unchanged by construction and by test (below); the base is `43d05abc` (P2-A, P2-B and P2-C merged), 2000 x 1300, the same eight scenes and frame counts as section 3.

What changed (each keeps the order of the calls, of the results and of every floating-point operation):

- **`VisualModifier::renderUpdate`'s `done` list** (the material-animation instances already updated for a visual's parts) is on the stack (`core::InlineVec`, `Gear/Types.h`: 16 entries, the heap past them). 67 to 242 allocations a frame in the scenes.
- **`obj::Modifier::callbacksRun`** no longer copies the callbacks (a vector copy per call): the entries of the id it runs are taken on the stack (8 entries, the heap past them) before the first one runs, which is what the copy was for (a callback may remove its own registration or add one), and run in the same order. 94 to 258 a frame.
- **The sector queries** (`SectorSystem::boxQuery`, `pointQuery`, `keepHighest`, `applyQuery`, `objectSectors`: `Objects::place` in the flush, `sectorUpdateApply` for each actor, the view's start sectors): the hits, the visited flags and the found sectors are on the stack (`Hits` of 32, `Visited` of 256 bytes, `Found` of 16), the query's caps (twice `max`, `max` at most 10) make the heap unreachable. `traverse` keeps its start sectors the same way. 76 to 267 a frame.
- **Found with `--bench-alloc-sites`, in the same files** (the first list of the next section, items now gone):
  - `Objects::pass`'s 256 per-rank lists (`std::vector<std::vector<Listed>> lists(256)`, rebuilt every pass, 47 to 50 allocations and 40 to 80 KiB a frame) are kept between passes (`Objects::passLists_`, taken out for the pass so that a pass reached from inside it finds none and makes its own).
  - The material-animation sets (`MATANIM_SetFloat`, `SetFloat4`, `SetInt`: 40 a frame in the Safe House from `SynchronizedBlink`, 295 in the rain from `WeatherManager`) posted a `std::function` holding the instance, the level, the parameter and the value, which does not fit the small buffer. They are typed messages of `MatAnimCommands` now (`postSetFloat`, `postSetFloat4`, `postSetInt`; the shape sprite generator's rate and switch use `postWords`), run in the same order from the same list; the list that ran is kept, emptied, as the next frame's (it was a fresh vector each frame).
  - `vfx::quadsBuild` made a list of the particles of each emitter (32 to 95 a frame) and grew the vertices by doubling: one list kept between calls, the vertices reserved once.
  - `ShapeSpriteGen::update` made its points, cameras and look-ahead points lists on every call (41 a frame in the rain): kept between calls.
  - `SectorSystem::traversePortal` copied and clipped the portal's polygon into a new vector for each plane (35 to 280 a frame): two lists kept between portals (the polygon is used up before the sector behind the portal is entered), the clip planes of the new volume reserved.
  - `gatherOccluders`' flat plane array (14 to 45 a frame, rain and tower) is on the stack.
- **`ZD_BENCH_SITE_ADDRESSES=1`** (`Host/Platform/MacOS/BenchStats.cpp`, [engine](engine.md)): `--bench-alloc-sites` shows a function without an exported name as the exported symbol before it (the 256 lists were `headlessMain`); with the variable each frame carries its offset in the image, and `nm -n` on the binary (offset + 0x100000000) names the function.

Allocations and instructions a frame, `tools/perf_bench.py` (`--no-gpu --no-counts`, one run of each; the machine was loaded, 10 to 30, so the counts, not the milliseconds, are the measure; instructions vary by about 0.5 % between two runs of one build), the base build against this one:

| scene | main-thread allocations before | after | KiB before | after | Minstr before | after | change |
|---|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 3,009 | 2,049 | 877 | 767 | 41.57 | 40.72 | -2.0 % |
| horde | 3,392 | 2,432 | 1,722 | 1,263 | 59.08 | 57.82 | -2.1 % |
| circus | 2,824 | 1,892 | 953 | 784 | 56.09 | 55.03 | -1.9 % |
| nursery | 2,248 | 1,468 | 793 | 569 | 52.08 | 51.28 | -1.5 % |
| palace | 1,623 | 1,063 | 1,237 | 950 | 27.43 | 26.62 | -2.9 % |
| tower | 3,127 | 2,065 | 1,021 | 870 | 54.42 | 53.35 | -2.0 % |
| rain | 3,746 | 2,402 | 1,786 | 1,274 | 47.57 | 46.28 | -2.7 % |
| street | 2,711 | 1,946 | 1,257 | 931 | 40.65 | 39.88 | -1.9 % |

(31 to 36 % fewer allocations; the instruction gain is small: the cost was the allocator's calls, which are a few hundred instructions each, not the work.) The sites above are gone from `--bench-alloc-sites` in all eight scenes.

**Proof.**

- `ZD_CHECK_OBJECT_LISTS=1` (P2-A's comparison of the per-kind lists with the original `dynamic_cast` sweeps, [engine](engine.md)) through `tools/perf_bench.py` on this tree in the eight scenes: every run ends with the line "N sweeps compared with the original sweeps, no difference" (safehouse 10,275 sweeps, horde 11,057, circus 16,727, nursery 10,259, palace 10,239, tower 10,253, rain 10,255, street 10,259) and exit status 0.
- `tools/perf_identical.py` against a build of the base commit, 47 cases (the default 25: the bit-exact goldens, headless gameplay, five renders; plus `world_loader`, `movers`, `door_rebirth`, `zone_pairs`, `horde_trigger`, `horde_m03`, `weather_phase`, `weather_loading`, `particle_follow`, `zombie_matanim`, `arms_matanim`, `lockpick`, `flow_session`, `flow_area_subway`, `streaming_safehouse_m02`, `object_scale`, `occluders`, `sequencer_bypass`, `scr_worlds`, `world_natives`, `lights_initial`, `door_hack_blink`, `sound_zone_activator`): **47 of 47 identical**.
- `tools/regress.sh --renders -j 2` against the stored baselines (no `--update`): PASS, 248 renders: 246 with 0 pixels differing, `gs_park` (1 pixel, max 3) and `gs_park_ao_lyngame` (13 pixels, max 7) within the script's tolerance; both vary from run to run in the base build as well (the same case twice in the base build, and in this build, gives different images: `tools/perf_identical.py`, the known run-to-run difference). The text cases the change touches (the object pass, sectors, material animations, particles, the occluders): `--only` on `world_loader`, `door_` (25 cases: the doors, the bash, the lockpick and the sound propagation through them), `zone_`, `horde`, `weather`, `particle`, `movers`, `sequencer`, `scr_`, `flow_`, `streaming`, `lockpick`, `matanim`, `object_`, `occluders`, `lights_`, `campaign`, `loot_badge_door`, `save_stream`, `tower_helicopter`, `zombie_spawn`, `zombie_roam` and `zombie_contact` (69 text cases): 68 identical to the stored baselines; the other, `circus_campaign`, fails on its Python assertion in the stored baseline too and differs only in the traceback's file path (as in 8.1). The full 616-case `--texts` run was not made (hours on the development machine).

**Left, with the biggest first (allocations a frame, from `--bench-alloc-sites` after this change, the Safe House / horde / Circus / rain / street unless one scene is named):**

- *The renderer* (`Host/Render/Metal`, another agent's): `encodeScene`'s vectors of pointers and its `unordered_map<u64, ...>` nodes (346 + 244 / 144 + 107 / 130 + 87 / 213 + 158 / 176 + 103), `collectVisualItems`' `Drawn` list (298 / 149 / 173 / 346 / 178), `encodeForward`'s (33 + 28 / 32 + 25 / 27 + 21 / 80 + 49 / 20 + 14), `setRuntimeParticles` (the emitters' hash nodes of 24 to 70, with `emitterGpuMake`'s and `drawnLayers`' vectors: 3 x 14 to 70), `renderShadowMaps`' and `encodePost`'s Metal pass descriptors and `NSString` labels (8 to 21 per pass), `FrameBuffers::take`, `drawItem`'s `DrawItem` list (9). `updateShadowCasters` makes a `SectorView` and a `SectorCamera` for each shadow view on every call: `traverse`'s lists and `fromViewProj`'s planes (21 + 21 + 21 + 21 in the Circus, 42 + 46 in the Tower); keeping the views between frames would let `traverse` reuse their storage (it already clears and refills them).
- *MOTION and the physics interface* (`cob`, `dyn`, `mot`, `physics`: not in this task's folders): `cob::World::query` (the candidates' list in `dyn::Dyn::collideCandidates`: 25 to 55 in the zombie and street scenes), `mot::castRayWorld` / `castRayBodies` (25 to 60: every ray makes a candidates list and a hits list), `physics::Queries::queryParamsNew`, `rayNew`, `castRayWorld` (22 each from `rabbids::Puppet::waterRay` in the Safe House: a ray a frame for each puppet).
- *The gamecode*: `sharedLib::test::snfActivatorInArea` (two vectors of 39 each in the street and 30 in the Tower: the sound triggers' activator test), `rabbids::paramObjects` (8), `rabbids::EnemyManager::actorsWithin` (10 in the horde, from `ObstacleAvoidance`).
- *The sound world* (`snd`, not touched): `snd::System::applyGains` (8 to 33), `SoundWorld::localizerPlace` (20 in the rain), `micAngle` (10).
- *FIRe* (P2-F): `fire::drawPlayer`'s display lists (17 to 36, 10 to 24 KiB).
- `scr::Evaluator::run` (`localBytes_.assign` for each procedure run: 7 to 17), `bink::binkAdvance` (12, 22 KiB, in the Safe House), `k3d::buildRenderMesh`'s hash nodes (20 to 50 in the Tower and Safe House: the first use of meshes during the measured frames, not a steady state), `enterSector`'s occluder groups (11), `ParticleWorld::list` (1 each call). The per-frame `std::unordered_map<std::string, ...>` of `PlayerSession::frameRun` (7) is `ZD_CPU_PROFILE`'s own and only runs every 240 frames.

## 9. Phase 2: the work, as independent agent tasks

Each task names the files it owns so two agents do not edit the same ones, what it changes, how to prove it, and the regression to run ([roadmap.md](roadmap.md), How to work). Every task starts and ends with `tools/perf_bench.py` on its scenes (instructions per frame, GPU ms, footprint: the metrics of record) and `tools/perf_identical.py` on the cases it can affect, and records the conditions. None changes a pixel or a number: a task that finds it must change either one stops and reports.

| Task | Findings | Owns | Does | Prove | Regress |
|---|---|---|---|---|---|
| **P2-A Objects and the renderer's inputs** (game thread; **done 2026-11-13, 8.1**) | F1, F12, F2 (the change check) | `LyN/World/Objects.cpp`, the modifiers' registration (`LyN/K3D/`, `LyN/Particles/ParticleModifier.cpp`, `ParticleModifier.h`, `eve`), `K3D/MaterialAnimation`, `animation/act`, `edge` | per-kind registration lists in the order the sweeps give today; `placements()` updated for what moved; scratch vectors for the per-frame lists | in a debug build compare each new list with the old sweep's, every frame, in the eight scenes; `perf_bench` instructions: `-8` to `-15 %` | `--renders` and `--texts` |
| **P2-B Renderer CPU** | F3, F4, F11's encode half | `Host/Render/Metal/{gbuffer,forward,shadows,particles,trails,gpu_sprites,visual_items,fire}.mm` (not `Shadows.mm`'s redraw rule: P2-D) | a frame-in-flight linear buffer allocator; a per-encoder state cache; texture binds once per material; one FIRe pass | the counts run: new buffers per frame 0, redundant sets 0; `-5` to `-10 %` instructions | `--renders` |
| **P2-C Streaming and RAM** (**done 2026-11-13: 13, 15**) | F5, F6, F13, F14, F16 | `LyN/K3D/Scene.cpp`, `Scene.h` (`Assets`), `Resources.mm` (upload), `Renderer.mm` `setScene`, `LyN/BigFile/Archive.cpp`, `Archive.h`, `LyN/Sound/SLib/SLibStream.cpp`, `SLibStream.h`, `Host/Tools/Play/PlayerSessionLevel.cpp` | free the pixels after the upload (reload for `rawTexture`); drop the caches a level state no longer names; one chunk cache; keep archive files open and decode on workers; prewarm the level's visuals and FIRe pipelines; QoS | footprint after the first frame `-0.5 GB`; `subway_stay` against `door_load` shows the old level's resources go; the `ZD_CPU_PROFILE visual` hitches gone; load instructions `-30 %` | `--texts` (the loader and flow checks), `--renders` |
| **P2-D Renderer GPU** | F7, F9, F8, F18 | `Shadows.mm` (redraw), `Lights.mm`, `Shadows.mm`, `Renderer.mm` `encode` (display path), `lighting/*.hlsl`, `Platform/MacOS/App.mm` `setUpLayer` | a shadow map redraws only when its casters changed or a moving caster reaches it; the viewport and gamma folded; `framebufferOnly`; then, as the large step, deferred lighting from tile memory | GPU ms per frame in the lit scenes (`ZD_PROFILE`, the command buffers' own time); the maps' bytes identical (`ZD_SHADOW_DUMP`) | `--renders` |
| **P2-E Sound thread** (**done 2026-11-13: 15**) | F10, F16 | `LyN/Sound/SLib/Mixer/SLibMixer.cpp`, `SLibStream.cpp` | block processing, hoisted loop state and vector loops in today's arithmetic order; streamer without the poll | the mixer's ms per frame; the sound goldens and `sound_*` cases byte-identical | `--texts` (sound) |
| **P2-F FIRe** | F11 | `LyN/FIRe/*`, `UserInterface.mm` | retained vertices for unchanged clips | the FIRe goldens (`fire_*`) and the menu/HUD renders identical | `--renders`, `fire_*` |
| **P2-G Build** | F15 | `engine/CMakeLists.txt`, `tools/` | `ZD_LTO` (ThinLTO) and `-O3` as options for release builds, off for development; `perf_identical.py` as the gate | the 25 cases, plus `--renders` once | full once |

Order: **A, B and C in parallel** (they share no files), because they are the CPU and RAM and most of the maintainer's heat once the GPU's passes are lighter; **D next** (it needs B's changes to `drawItem` in; the shadow redraw rule alone can start at once), **E and F** after, **G last**, so it measures the finished code. A first pass of A and B alone is worth about a fifth of the CPU; with C the footprint falls to 1.5 GB; with D the GPU's busy time falls by an estimated 20 to 30 % in the lit levels.

Enhancements that would cut the heat more, and are not faithful, belong to the enhancements branch as opt-in options ([after-finishing/enhancements.md](after-finishing/enhancements.md)): a render scale and MetalFX upscaling, a frame cap (30 or 45 fps, in the menus and the pause), fewer or smaller shadow maps, anisotropy, dropping the top texture mip (about half the GPU memory), a thermal governor that lowers the scale when the GPU time rises.

## 10. What could not be measured

- **The live window.** The harness does not open one: no vsync, no `nextDrawable` wait, no present, no compositor (the sRGB tag and `framebufferOnly` may cost it a conversion: F18), no SDL event or pad poll, no Game Mode, no display link. The loop was read (section 5) and its encoded work measured; the window's own overhead and the real frame pacing were not.
- **Sustained thermal behaviour.** No `powermetrics` (it needs root) and no half-hour run: the soaks (3.5 to 4.9 minutes) show the instructions and the CPU time per frame steady, with no creep, and the GPU's side was not held for minutes. The native-size runs (3.8) put the Circus at 17.9 ms on the main thread and 11.4 ms of GPU, within 1.4 times of the maintainer's 24.4 ms; the rest (the compositor, a warm chip, the live window) the harness cannot reproduce.
- **The audio thread** as CoreAudio runs it: its callback sizes and its deadline margin on the maintainer's machine. The callback no longer shares a lock with the main thread for its block, allocates or frees (section 15), and `ZD_AUDIO_STATS=1` measures what it takes (the worst callback against its budget, the worst lock wait, the callbacks over half their time) where the game runs; this report could not open the window's audio device.
- **Worker-loaded levels.** The offscreen loop loads a level state in one frame; the window loads it on a worker in 5 ms slices (T80). The load's instructions are the same; the hitch profile of the slices is not.
- **Late-game load**: the horde and the Circus were measured at their first waves; a ten-minute fight with many corpses and decals is only approximated by the soaks.
- **GPU counters**: only timestamps; no ALU, bandwidth or occupancy (Instruments' Metal System Trace and GPU counters need an interactive session).
- Memory pressure from other applications: the first Safe House runs were made with 1 GB of the process compressed by the system.

Found on the way (not performance; the main checkout's build of 2026-11-12 22:55 does it too): `ZOMBI --data <Data> --wog M02_SupermarketSAS1 --play --front-end-play "100 ." --size 960x540 --screenshot x.png` ends in `EXC_BAD_ACCESS` at the first frame: `snd::System::setListener` is called with a `this` of 0xADD17233, an address that looks like a key, in `Viewer::update` after the level state's load (the same state loaded by a door, as `door_load` does, runs fine). Probably a sound world or system pointer that a `--wog` start of an airlock state leaves dangling; worth an open trace. Fixed afterwards: the viewer's constructor (`--play`) starts the session, whose first frames commit the state and replace the sound world before the viewer was told of the new one; it now reads the world's owner each time (`play_start_commit`, `tools/check_play_start_commit.py`).

## 11. Reproduce

```
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
tools/perf_bench.py                                   # every scene: CPU, draw counts, GPU passes
tools/perf_bench.py --scene safehouse --sample        # the hot spots (macOS sample)
tools/perf_bench.py --scene safehouse --large         # who holds the memory
tools/perf_bench.py --scene soak_circus --no-gpu --no-counts
tools/perf_bench.py --compare out/perf/a.json out/perf/b.json
tools/perf_identical.py --a engine/build --b engine/build-o3
```

`ZD_SAVE_DIR` and `ZD_CONFIG_DIR` go on the command line as the project's rules say; the harness gives the game scratch ones of its own either way. Results are in `out/perf/<label>.json` with the raw output in `out/perf/raw/`. Each build used is `cmake -S engine -B engine/build-x -G Ninja -DFETCHCONTENT_SOURCE_DIR_SDL3=<an existing sdl3-src>` plus the flags of section 7.


## 12. Phase 2 progress: P2-B, the renderer's encode side (F3, F4, the encode half of F11)

2026-11-13. Output unchanged by construction and by test; the same machine, 2000 x 1300, 900 frames a scene, baseline = the build of main at `993d367f`.

**What changed** (`engine/src/Host/Render/Metal`):

- **`Device.h` / `.mm`: a per-encoder state cache (F4).** `EncoderState::of(enc)` remembers the pipeline, depth-stencil state, cull mode, stencil reference, fragment textures and samplers and vertex buffers that the renderer's files set on the encoder, and skips a set of the value already there. A different encoder starts empty (the cache holds the encoder, so a new one cannot take an old one's address). `FrameBuffers.mm` (`drawItem`, `drawIndexed`, `setCull`), `Forward.mm` (the whole transparency pass, `bindSfx`), `Shadows.mm` (the spot maps), `Particles.mm`, `VisualItems.mm` (`drawVisualItem`, the G-buffer depth) and `UserInterface.mm` set through it. A material's textures are bound once per run of draws that share them: a part drawn after another of the same material binds nothing. **Correctness rests on who else sets state on the same encoders**: the audit is at the head of `Device.mm` (the G-buffer pass sets the pipeline, depth state and vertex slot 3 itself, which `drawItem` never touches; `Shadows.mm` sets sampler 0 and texture 0 itself, so `drawItem` remembers only the default sampler and the public `drawIndexed` forgets the textures and the skinning slots first; `PostEffects.mm`'s refraction pass sets textures before `drawIndexed`/`drawParticles`; `Projectors.mm` sets the pipeline, depth state, textures and skin slots inside the forward pass, which forgets them after the call). A new direct set on one of these encoders has to forget. `ZD_NO_STATE_CACHE=1` turns the cache off (every set goes through).
- **`FrameBuffers.h` / `.mm`: recycled per-frame buffers (F3).** The buffers a frame makes for itself (a skinned part's bone palette, the particle, trail, effect and GPU sprite vertices, FIRe's display list) come from a free list by capacity (a power of two from 256 bytes) and go back when the frame's command buffer has completed (`attach` in `encodeForward`, `renderShadowMaps`, `encodeGBufferDepth` and FIRe's flush; the free list's mutex because the completion handler runs on Metal's thread). A frame is `Impl::shFrameStamp`. Nothing is overwritten while the GPU can read it however many frames are in flight (the window and the benchmark keep three, `--path` sequences commit without waiting: the free list simply grows to the depth the host uses; a frame whose command buffer is never attached lets its buffers go and the command buffer keeps them alive, which is what every frame did before). The free list holds at most 96 MiB. It is whole buffers by size class, not one linear buffer with offsets: the palettes (`DrawItem::palette`, bound at offset 0 by `Renderer.mm`'s G-buffer path and by `Projectors.mm`) and the vertex streams (passed as `id<MTLBuffer>` through `Renderer.mm`) have no offset to carry, and those two files are not P2-B's.
- **One FIRe pass (F11, encode half).** `Impl::encodeFire` encodes its players' displays into one render pass where the stencil's clear at the start of a pass cannot be seen (a display whose first draws, up to its first stencil clear, use no stencil: such a display's draws go on in the open pass with its own scissor) and ends it with `FirePass::finish()`; an empty pass (a clear followed at once by another clear) is not made. The stencil is cleared exactly where a mask begins, as before. Not changed: FIRe's timelines (`TimelineScripts::runFrame`) and display list (P2-F).

**What the counters say** (per frame, `ZD_BENCH_COUNTERS`, before and after; "same" is a set that reached Metal with the value the encoder already had):

| scene | texture binds (same) | buffer binds (same) | sampler sets | pipeline sets (same) | depth-stencil sets (same) | new buffers (KiB) | render passes |
|---|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 3386 (1210) to 2195 (19) | 1202 (363) to 832 (2) | 691 to 46 | 473 (268) to 438 (232) | 409 (389) to 374 (354) | 138 (164) to 3.1 (32) | 38 to 37 |
| horde | 2165 (1008) to 1159 (3) | 733 (262) to 449 (1) | 442 to 44 | 372 (180) to 308 (116) | 318 (293) to 250 (226) | 134 (490) to 2.7 (34) | 39 to 37 |
| circus | 4249 (1687) to 2562 (0) | 2509 (924) to 1570 (0) | 901 to 87 | 370 (219) to 250 (100) | 201 (158) to 168 (126) | 41 (224) to 3.0 (43) | 61 to 59 |
| nursery | 3470 (1675) to 1801 (6) | 3078 (896) to 2176 (0) | 702 to 54 | 337 (168) to 282 (114) | 210 (182) to 176 (149) | 40 (183) to 3.0 (47) | 46 to 45 |
| palace | 1108 (486) to 622 (0) | 1053 (438) to 602 (0) | 253 to 35 | 169 (86) to 116 (34) | 92 (70) to 80 (59) | 34 (402) to 3.0 (46) | 35 to 33 |
| tower | 5068 (2618) to 2458 (8) | 4068 (1701) to 2353 (0) | 1047 to 51 | 449 (276) to 338 (166) | 249 (217) to 223 (191) | 68 (172) to 2.8 (38) | 48 to 46 |
| rain | 2784 (1347) to 1440 (2) | 1010 (370) to 628 (0) | 532 to 54 | 409 (196) to 324 (112) | 350 (320) to 253 (223) | 81 (427) to 3.0 (14) | 45 to 43 |
| street | 1452 (664) to 791 (4) | 367 (127) to 222 (0) | 306 to 31 | 286 (168) to 267 (149) | 231 (212) to 200 (181) | 83 (315) to 3.0 (27) | 30 to 28 |
| menu | 346 (254) to 92 (0) | 53 (17) to 19 (0) | 72 to 25 | 68 (33) to 36 (0) | 52 (47) to 5 (0) | 3.0 (248) to 1.0 (0) | 23 to 23 |

Every redundant texture and buffer bind is gone (0 to 19 left, all in the G-buffer pass's `bindSfx`, which sets its textures after `drawIndexed` has forgotten them, and one lens flare bind). **The redundant pipeline and depth-stencil sets that remain are all in the G-buffer pass's own loop in `Renderer.mm` (`encodeScene`: `[enc setDepthStencilState:...]` and `[enc setRenderPipelineState:...]` per draw entry, lines 956 to 1046 as of this commit), measured by labelling the redundant sets by pass: the G-buffer pass holds 100 % of them in the Safe House (232 pipeline and 354 depth-stencil sets a frame) and the Circus (100 and 126).** Every other pass (the shadow maps, the forward pass, FIRe, the G-buffer depth) has none left. The pass's loop is not P2-B's file; it goes through `EncoderState::of(enc).pipeline(...)` / `.depthStencil(...)` in a two-line change per set, which takes both columns to 0 (it is the one change to make in P2-D's pass over `Renderer.mm`). The buffers still made each frame are `Renderer.mm:979`'s `frameLights` (1), `Lights.mm:345`'s light bounds when they pass 4 KiB (1) and `Lights.mm:928`'s light buffer when the light count changes: they go through `frameBuffers.take(device, shFrameStamp, ...)` the same way. (Done since: section 14.)

**Instructions per frame** (millions, retired, main process; the counter's noise is 0.2 to 0.7 %; two builds of the same sources, run in the same hour):

| scene | before | after | change |
|---|--:|--:|--:|
| safehouse | 56.67 | 53.28 | -6.0 % |
| horde | 80.15 | 76.06 | -5.1 % |
| circus | 71.37 | 69.95 | -2.0 % |
| rain | 63.55 | 60.37 | -5.0 % |
| street | 55.29 | 52.47 | -5.1 % |
| menu | 7.31 | 6.97 | -4.6 % |
| palace | 37.20 | 35.75 | -3.9 % |
| tower | 67.79 | 65.58 | -3.3 % |
| nursery | 66.64 | 65.42 | -1.8 % |

The gain is 2 to 6 %, below the estimate (5 to 10 %): the Circus, Nursery and Tower, where the shadow maps' casters dominate the encode (`drawItem` builds a draw's constants, which Metal copies with `setVertexBytes`, for every caster in every map), gain least; the redundant binds were a smaller share of the instructions than of the driver's time. What the numbers do not show is the driver's share (`AGX*`, 13 to 25 % of the main thread): fewer calls into it (a third fewer texture binds, 5 to 8 times fewer sampler sets) are in the wall-clock, which the development machine's load does not let a number carry. The rest of the encode is the per-draw constants (`drawItem` is still 13 % of the Circus's main thread, half of it Metal's `drawIndexedPrimitives`), which changing would change the shaders' inputs.

**Output**: `tools/perf_identical.py` against the baseline build, the 25 cases: **25 of 25 identical** (14 goldens, six headless gameplay runs, five renders). `tools/regress.sh --renders -j 2` against the main checkout's baselines (not updated): **PASS, all 248 renders 0 pixels differing (max 0)**. A frame with `MTL_DEBUG_LAYER=1` runs through every pass of this change; the layer's only assertion is the STR text pass's `VS_STR` (a 56-byte argument bound to a 64-byte declaration), which the baseline build raises too.

## 13. Phase 2 progress: P2-C, streaming and RAM (F5, F6, F13, F14, F16)

### 13.1 P2-C: streaming and RAM (2026-11-13)

What changed (F5, F6, F13, F14, F16), each output byte for byte the same (13.3):

- **F5, the texture pixels** (`k3d::Assets`, `Resources.mm`). `Assets::texture()` still parses the `.tex` and its `.tdt` the first time, as before (the load order and the moment a texture is available are the same), but once the renderer has uploaded a texture it calls `releaseTexturePixels`: the cached entry becomes a copy with the description, the format, the face and mip counts and every level's size, and no pixels (`Texture::pixelsReleased`). Everything that only asks for the format or the address modes (`textureSampler`, the material set-ups, the lightmap constants) reads that copy; what needs the pixels (`uploadTexture`, the vignette's `isBlank`) asks `Assets::texturePixels`, which gives the cached object while it still has its pixels and otherwise reads the file again (same bytes, not kept). Counting the reads: a texture uploaded twice (colour and `rawTexture`) is read twice.
- **F6, the caches follow the level state.** Two parts. (a) `Assets`' maps are `k3d::AssetCache`s that remember the generation of each entry's last use; `Assets::beginGeneration()` starts one when a level state starts to load and `dropUnused()` lets go of the entries nothing asked for since that no other holder shares (`shared_ptr::use_count`). The engine's world's `Assets` (`objects_.assets()`) does this around the commit (`PlayerSessionLevel.cpp`); a LOD set lives in its `Mesh` now (`Mesh::lod`), so it goes with it. (b) The renderer's GPU caches (`Render/Metal/Resources.mm`): when a state's resources start to be prepared (the loader's prewarm, or `setScene` when nothing prepared them) every cached material, mesh and texture is a candidate; the prewarm and `setScene` strike off what the state asks for; 90 frames after the state is set, the candidates that no draw list or emitter holds by pointer are let go, and a texture goes when only its cache holds it (retain count 1: no material, light, flare or draw has its id). SplashRabbids materials stay (their clock runs from the moment they are made, `updateSfx`, and making one again would start it over) and so do `rawTextures` (the HUD, the lens dirt). `ZD_LOAD_PROFILE=1` prints what each sweep let go. A level state's `Streamer` resident waves that no voice holds and nothing opened again within 30 s of the reinit (`System::worldReinit`) are let go too (`Streamer::levelChanged`).
- **F14, the archives** (`LyN/BigFile`). One cache of decoded chunks for the whole process (`chunk_cache.*`, 48 MiB, the 96 latest chunks, a chunk decoded once even when two threads want it) in place of six chunks of each of 531 archives (110 to 135 MB held); the open archive files kept open (`open_files.*`, the 96 latest: 531 exceed the default descriptor limit) in place of an `open`, a `pread` and a `close` per chunk; a file over several chunks has them decoded side by side on two worker threads (`ChunkCache::request`). On the safe-house loads the cache makes 3,273 decodes of 2,280 chunks against the six-per-archive cache's 3,340 (a replay of the recorded access stream; the 64-chunk size made 3,446, which is why it is 96). And the LZO decoder (`Lzo.cpp`): the checked decoder is unchanged, and a fast path over it decodes the common instructions with one bounds check per run of them and block copies, handing anything unusual (an extended length, the end mark, the ends of the buffers, a distance the output hasn't reached) back to the checked decoder from the last instruction boundary. It runs the same chunks in 38 % fewer instructions (6.40 to 3.95 billion for 3.3 GB of output), and its output and its verdicts are the old decoder's: all 55,429 chunks of the 531 archives (28.9 GB) decode to the same bytes, and 31,672 damaged copies (changed bytes, cut inputs, short outputs) give the same length and the same bytes or the same refusal.
- **F13, the first-use hitches** (partly). `Scene::kitVisuals`, filled by `k3d::stateVisuals` (the visual instances of the objects in the state's zombie kit worlds and of the objects their managers' `.reflx` name: the heads and the accessories), is prepared by the prewarm in 5 ms slices (the viewer's boot scene and a synchronous commit prepare it in `setScene`): the skinned or rigid mesh, then the materials of its parts' list. In the Front Gates horde the 16 first-use frames of 2 to 23 ms (`ZD_CPU_PROFILE visual ...`) become 9 of 2 to 13 ms: the zombies' heads and accessories no longer hitch. **Not done**: the zombies' outfits (their `.tbl` and `.grp` files, 400 more visuals: +400 MiB and +4 billion load instructions when prepared) and the player's own puppet and gear (what the profile and the mission pick: the remaining nine) are not prepared; FIRe's pipelines (made on first use, 0.1 to 14 ms each) need a public prepare call on `FirePass` (`UserInterface.mm` is P2-B's), which this change leaves for them: `FirePass::pipeline` for each key of `u32(format) | bc4 << 2 | mask << 3 | blend << 4` over the four vertex formats, the blend modes the movies use and the mask on and off. (Done since: `FirePass::prepare`, called from the loader's prewarm, section 14.1.)
- **F16, the threads' quality of service** (`Gear/Types.h`). The sound streamer runs at the utility class (the efficiency cores), the loader's prepare worker and the chunk decoders at user-initiated: the player waits for those. The save workers (`SaveGame/SaveImplementation.cpp`) and the streamer's poll were left for P2-E (done in section 15.3).

### 13.2 P2-C: the numbers

Offscreen bench (`tools/perf_bench.py`, 2000 x 1300; the machine was loaded, 6 to 11, so milliseconds are not compared; instructions are), baseline build `993d367f` against this change:

| | before | after |
|---|--:|--:|
| start-up instructions, Safe House room / Front Gates horde / subway state | 18.2 / 20.5 / 22.1 billion | **12.7 / 14.1 / 14.9 billion (-30 to -33 %)** |
| footprint after the first frame, the same three | 1,496 / 1,411 / 1,665 MiB | **981 / 991 / 1,103 MiB (-421 to -563)** |
| footprint after 900 frames, Safe House room / horde | 2,150 / 2,352 MiB | **1,517 / 1,716 MiB (-633 / -636)** |
| `door_load` against `subway_stay`, footprint at the end | 2,307 against 2,317 (the old level stays: -10) | **1,183 against 1,690 (-507)**, GPU 598 against 1,177 MiB, the load's peak 2,436 to 1,755 |
| instructions per frame in play (Safe House, horde, `door_load`, `subway_stay`) | 53.5 / 76.1 / 45.4 / 56.2 | 53.1 / 75.4 / 43.1 / 54.9 |
| first-use frames in the horde (`ZD_CPU_PROFILE visual ...` lines) | 16 to 17 | 9 to 14 (it varies with when the zombies come) |

(Measured against `main` at the P2-B merge as the baseline, the build of this branch on top of it.)

A loop of level states (`--play-load`: the Safe House room, the Supermarket's airlock, and again, four times each, `ZD_BENCH_TICK` every 120 frames): the footprint settles at about 1,190 MiB (GPU 650) in the Safe House room and at 921 to 933 MiB (GPU 391) in the airlock, every cycle. It is not flat: 1,186, 1,189, 1,191.5, 1,194 MiB in the room and 921, 928, 930, 933 MiB in the airlock over the four cycles (about 2.3 MiB a cycle, 0.25 of it GPU memory): something small is kept per load, not found (found in section 15.1: the scenes of every commit, and the offscreen loop's missing autorelease pool). Before this change the room held on to the airlock's resources and the airlock to the room's (the two summed, about 2.3 GB).

What this does not remove: the CPU copies of the current level's meshes stay (`Assets` keeps what the new generation touched: about 50 MB), the SplashRabbids materials, the raw textures, the draw lists and the scenes the loader keeps (`PlayerSession::levelScenes_` holds every level's scene: they are pointed at by the objects, the sound world and the renderer, so they stay; the next task would be to drop their instance lists).

### 13.3 P2-C: the proof

- `tools/perf_identical.py` against the baseline build (25 cases: the 14 bit-exact goldens, six headless gameplay runs and five renders): **25 of 25 identical**.
- The LZO decoder: 55,429 chunks identical and 31,672 damaged inputs with the same verdict (a scratch test, not in the repository).
- `tools/regress.sh` against main's stored baselines (no `--update`), on a snapshot of this build: the text cases the loader, the archive reader, the streamer and the flow touch (`world_loader`, `streaming_*`, `flow_area_*`, `loading_*`, `load_no_page_flip`, `play_start_commit`, `weather_loading`, the campaign, credits and ending runs, `save_stream`, `tower_helicopter_stream`, `inventory_drop_area` and the 69 `sound_*` and 4 `audio` cases): all identical, except `circus_campaign`, whose `check_circus.py` fails with the same traceback in the baseline and differs only in the script's path (a failure that was already there). The whole text list is 613 cases and takes hours on this loaded machine, so it was not run to the end. The renders (`--renders -j 2`, 248 cases rendered): every case passes; three differ from the stored images by 3 to 83 pixels (`bat_blood_on_cam_turn`, `gs_park_ao`, `subway_zombie_putrefaction`), and the first and last are pixel for pixel the baseline build's own output when run side by side (`perf_identical`), `gs_park_ao` being the known run-to-run case (the baseline build differs from itself in two runs of three).

## 14. Phase 2 progress: P2-B's leftovers, FIRe's prewarm and P2-D's first step (2026-11-13)

Output unchanged, proved frame by frame (14.3). The same machine, 2000 x 1300, 900 frames a scene; the base is the build of main at `43d05abc` (P2-A merged), built in a directory of its own with only the `ZD_SHADOW_HASH` tool added.

### 14.1 What changed (`engine/src/Host/Render/Metal`)

- **The G-buffer pass goes through the state cache (the leftover of F4).** `encodeScene`'s pipeline, depth-stencil, stencil-reference, cull, sampler and vertex-slot sets (the lights in slot 3, the SplashRabbids path's skin slots) all go through `EncoderState::of(enc)`, and its SplashRabbids draws use `drawIndexedCached`, which does not forget the textures `bindSfx` has just bound: the 19 redundant texture binds are gone with that. The lens flares' pass (`PostEffects.mm`) is the cache's own too (pipeline, slot 3, sampler 0, the sprite and dirt textures). The audit at the head of `Device.mm` says so; the direct sets left on the G-buffer encoder are the viewport, the bytes slots (never cached) and the diffuse's own sampler (`drawItem`, which forgets sampler 0 after it).
- **No buffer made in a steady frame (the leftover of F3).** The frame's light list (`encodeView`) and the light culling's bounds past 4 KiB (`cullLights`) come from `frameBuffers.take(device, shFrameStamp, ...)`. `Impl::lightBuffer`, which three places rebuilt (`Lights.mm` twice, `Shadows.mm` whenever a spot's fade or a spinning light changed), is only the placeholder bound when a frame has no lights: its contents are never read (the deferred and forward shaders index the list with the frame's own counts and indices, none then), and a recycled buffer can't be held across frames, so it is a one-light buffer made once and the rebuilds are gone (with `placedOmniMoved`, which only they read, and the `changed` that `updateSpinningLights` returned for them).
- **FIRe's pipelines are made at load (F13).** `FirePass::prepare()` makes the next of the ten pipelines the movies draw with (vertex formats 1 and 3, the normal and the multiply blend, BC4 or not, and the masks' two); `Impl::prepareFirePipelines` calls it one a call from the loader's prewarm (`prepareSceneResources`, after the kit visuals; `setScene` finishes what is left), and `ZD_CPU_PROFILE`'s log line for a FIRe pipeline says whether it was `prepared` or `made at a draw`. In the menu and the eight play scenes none was made at a draw (the base build logged 23 pipeline creations over the same runs, each made as it was first drawn). A movie that drew with another blend mode would still make its pipeline when it draws. The hook is in `Renderer.mm`'s `prepareSceneResources` and `setScene`, not in `Resources.mm`: nothing outside `Host/Render/Metal` is edited.
- **The shadow maps' redraw rule (F7, P2-D's first step).** The exe redraws every spot map every frame. The engine did too while a run-time caster existed (the items' visuals: the survivor's body, the zombies; a SplashRabbids caster), and on any LOD change or moved level object. A map is a function of its camera and of the draws its kept casters make, so `updateShadowRedraws` (`Shadows.mm`) hashes, per map, what its draws would read: its slice, texture, view-projection, position, resolution and bias; each run-time caster the map keeps (`sectorVisible` against the map's own sectors, the draw's test) with its mesh, part, material, constants block, cull mode, depth range and bone palette bytes; and each SplashRabbids caster it keeps with the constants `ZOnly_vs_Main` reads (the camera's matrices and the lighting's left out) and the global clock when the caster's noise uses it. A map whose hash is the one it was last drawn with is not drawn again. The two global triggers became per map in `updateShadowCasters`: the LOD level shown of a kept caster joins the hash that already said which casters a map keeps, and a level object's placement stamps the draws it moves (`DrawItem::placedAt`), which only a map that keeps one redraws for (`updateLods` now runs before `updateShadowCasters`; nothing between them used its result). A map never drawn, a runtime light's (its job is made again every frame: the torch's), and everything the old rule redrew when no run-time caster existed (nothing, as before) are unchanged. `ZD_SHADOW_REDRAW_ALL=1` switches the rule off; `ZD_SHADOW_HASH=file` (new, `Debug.mm`) writes a hash of every map's texels after each frame's shadow pass, as the frame's command buffer completes.

### 14.2 The numbers

Per frame, `ZD_BENCH_COUNTERS`, before to after ("same" is a set that reached Metal with the value the encoder already had):

| scene | pipeline sets (same) | depth-stencil sets (same) | texture binds (same) | buffer binds (same) | new buffers | draws | render passes |
|---|--:|--:|--:|--:|--:|--:|--:|
| safehouse | 438 (232) to 193 (0) | 374 (354) to 17 (0) | 2195 (19) to 1661 (0) | 832 (2) to 471 (0) | 3.2 to 0.15 | 1176 to 688 | 37 to 33 |
| horde | 308 (116) to 185 (0) | 250 (226) to 22 (0) | 1159 (3) to 1021 (0) | 449 (1) to 317 (0) | 2.7 to 0.03 | 664 to 470 | 37 to 34 |
| circus | 250 (100) to 124 (0) | 168 (126) to 31 (0) | 2562 (0) to 1980 (0) | 1570 (0) to 1088 (0) | 3.0 to 0.01 | 2353 to 1564 | 59 to 48 |
| nursery | 282 (114) to 166 (0) | 176 (149) to 27 (0) | 1801 (6) to 1726 (0) | 2176 (0) to 2089 (0) | 3.0 to 0.03 | 2980 to 2837 | 45 to 44 |
| palace | 116 (34) to 72 (0) | 80 (59) to 17 (0) | 622 (0) to 358 (0) | 602 (0) to 194 (0) | 3.0 to 0.01 | 950 to 307 | 33 to 29 |
| tower | 338 (166) to 148 (0) | 223 (191) to 24 (0) | 2458 (8) to 1723 (0) | 2353 (0) to 1577 (0) | 2.7 to 0.06 | 3854 to 2510 | 46 to 38 |
| rain | 324 (112) to 206 (0) | 253 (223) to 27 (0) | 1440 (2) to 1219 (0) | 628 (0) to 422 (0) | 3.0 to 0.10 | 899 to 597 | 43 to 40 |
| street | 267 (149) to 115 (0) | 200 (181) to 18 (0) | 791 (4) to 742 (0) | 222 (0) to 174 (0) | 3.1 to 0.01 | 345 to 282 | 28 to 27 |
| menu | 36 (0) to 36 (0) | 5 (0) to 5 (0) | 92 (0) to 92 (0) | 19 (0) to 19 (0) | 1.0 to 0.01 | 68 to 68 | 23 to 23 |

Every redundant set is gone (0 in every scene). The 0.01 to 0.15 new buffers a frame that remain are the frame buffers' pool growing when a frame needs more buffers of a size than any frame before it did (a burst of particles or palettes; 30 new ones in one frame of the Safe House run, none in the frames around it), not a buffer a frame. The draw and pass columns fall because of the shadow rule: the missing passes are maps not redrawn (the Circus 11 of its 20, the Tower 8 of 15), and the Palace draws 307 instead of 950. The Nursery and the Horde gain least: the Nursery's 32 party flags are SplashRabbids casters whose vertex noise moves with the clock, so every map that keeps one is redrawn every frame, as it must be, and the Horde's zombies are kept by most of its maps.

Instructions per frame (millions, retired, main process; the counter's noise is 0.2 to 0.7 %), the base build against this one:

| scene | before | after | change |
|---|--:|--:|--:|
| safehouse | 42.02 | 38.76 | -7.8 % |
| horde | 58.80 | 57.50 | -2.2 % |
| circus | 55.97 | 49.90 | -10.8 % |
| nursery | 51.90 | 51.24 | -1.3 % |
| palace | 27.09 | 23.30 | -14.0 % |
| tower | 54.06 | 47.48 | -12.2 % |
| rain | 47.40 | 45.51 | -4.0 % |
| street | 40.48 | 40.00 | -1.2 % |
| menu | 6.70 | 6.65 | -0.7 % |

The GPU, from the command buffers' own timestamps (`gpu_ms_per_frame`; the base build and this one alternated, two rounds each, within the hour, the machine's load average 7 to 10; the two rounds of one build differ by up to 20 %, so read the means as 4 to 12 % fewer milliseconds, not a precise figure): the Circus 10.16 and 10.01 ms to 9.15 and 8.53 (-12 % of the means), the Tower 9.43 and 7.86 to 8.51 and 7.62 (-7 %), the Safe House 7.04 and 7.15 to 6.41 and 6.91 (-6 %), the Palace 5.32 and 5.69 to 4.81 and 5.03 (-11 %), the rain 7.43 and 7.46 to 7.14 and 7.09 (-4 %). A map left alone also skips its sector tests, its draws' constants and Metal's calls for them, which is where the CPU's gain is.

### 14.3 The proof

- **The maps, every frame, byte for byte.** `ZD_SHADOW_HASH` on the base build (with the tool patched in) and on this one, the eight perf_bench scenes run whole (warm-up and measured frames, the two builds side by side): every map's texel hash, every frame, **identical in all eight scenes**: safehouse 5,105 map-frames over 1,021 frames, horde 4,523 over 1,101, circus 30,076 over 1,665, nursery 13,883, palace 6,126, tower 15,401, rain 5,962 and street 1,021 over 1,021 each, and the final screenshot of each is byte identical. The hash sees a difference: the Circus's moving maps took 148 and 270 different values over the run, its static ones one.
- `tools/perf_identical.py` against the base build, the 25 cases: **25 of 25 identical** (14 goldens, six headless gameplay runs, five renders).
- `tools/regress.sh --renders -j 2` against main's stored baselines (not updated): **PASS, all 248 renders**; 246 at 0 pixels differing (max 0), and `gs_park_ao` (2 pixels, max 3) and `ravens_flat_disco_room` (10 pixels, max 8) inside the script's threshold: the project's run-to-run cases. The base build differs from itself in `ravens_flat_disco_room` in two runs of six (4 pixels, max 1; and 37 pixels, max 5; against its first run), and this build matched that first run in six of six, with the rule off (`ZD_SHADOW_REDRAW_ALL=1`) and with the state cache off (`ZD_NO_STATE_CACHE=1`) too.

### 14.4 What is left

- The shadow rule is the first step of F7 only: a map that keeps a moving caster is drawn whole again; the sun's cascades are as before, and a runtime light's map (the torch's job is made again every frame) is redrawn every frame.
- The SplashRabbids casters whose clock moves their vertices (the Nursery's flags) redraw every map that keeps one: right, and the largest part of the Nursery's remaining shadow work. A map's cost could fall further by drawing only the casters that changed into a retained map (not possible with a cleared depth target: a different design).
- P2-D proper (the display path, deferred lighting from tile memory) and P2-F (FIRe's retained vertices) are not started here.


## 15. Phase 2 progress: the leftovers of P2-C and P2-E, the sound thread (F6, F10, F13, F16)

2026-11-13. Every output below is byte for byte the base build's (15.5).

### 15.1 The level loop's creep (F6's leftover): found and let go

Section 13.2 left "about 2.3 MiB a cycle, 0.25 of it GPU memory" in the loop of level states. The loop is now a benchmark scene (`tools/perf_bench.py --scene load_loop`: the Safe House room and the Supermarket's airlock, twelve cycles of two loads, a load every 8 s, the synchronous `--play-load` commit), and its tick line (`ZD_BENCH_TICK`) carries the malloc zones' live bytes and blocks and what they have taken from the system, which tell a leak from the allocator holding free memory. The base build's loop ran 12 cycles at 480 x 270; the state A (the room) 240 frames after each of its loads, footprint in MiB:

| cycle | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 |
|---|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|
| base (`43d05abc`: P2-A, P2-B and P2-C merged) | 1,190 | 1,211 | 1,240 | 1,245 | 1,301 | 1,324 | 1,336 | 1,345 | 1,348 | 1,367 | 1,369 | 1,372 |
| this change | 1,170 | 1,199 | 1,199 | 1,207 | 1,207 | 1,207 | 1,232 | 1,234 | 1,235 | 1,236 | 1,236 | 1,236 |

What `MallocStackLogging` and `heap` found, the base build's cycle 2 against cycle 6 (four cycles, eight loads: live heap 396 to 421 MiB, 1.30 to 1.38 million blocks, +22,000 blocks and +5.7 MiB a cycle; the GPU's allocation count +2 a cycle):

| kept | per load | where |
|---|--:|---|
| the scenes and the collision worlds of every commit | 3.3 MB (the `SceneAiObject`, `DrawInstance`, octree-node, `SceneSoundObject`, `SceneRenderParams` and `SceneLight` lists, the `cob::Geometry` copies: 21 MB over eight loads) | `PlayerSession::levelScenes_` and `levelCollisions_` (`PlayerSessionLevel.cpp`): every commit pushed its scene and kept all of them for the session, though everything that points at a scene (the objects, the sectors, the renderer, the sound world, the status overlay) is set to the newest one before the commit's callback returns |
| 3,150 `MTLTextureDescriptor`s a cycle (0.8 MB) | | not the game: the offscreen loop (`--front-end-play`, the benchmark, the regression renders) ran the update, where a load's texture uploads autorelease their descriptors, outside an autorelease pool, and only the encode inside one; the window's frame wraps both (`Platform/MacOS/App.mm`, `frame()`). The loop's frame is now a pool as well (`render::inFramePool`, `Platform/Platform.h`) |
| 2 `MTLBuffer`s and one object, 0.14 to 0.38 MiB of GPU memory and about 4 KB of heap a cycle | | `rabbids::C4_Wall::stateApply` (the Supermarket's blockers: `init` makes the ghost of the charge with `OBJ_Duplicate`, `GPE_C4_WithGhost.obj`), once per load of that state. The DLL's destructor (`0x10183B60`) only drops the reference to the charge's object; the engine's unload drops "the copies the dropped objects made" by the maker that was applying when the copy was made, and a copy made by an object's `init` in the commit's init walk (`levelInitFinish`) had none: fixed 2026-11-24 (M036: the init walk runs each object's `initFinish` as the maker; the exe's own rule is the blanket delete of the copies at the next load's `WOR_Reinit`, `0x601BC0`, which the port does not mirror) ([open-traces](open-traces/a-flow-gpe.md), OT-1210) |

Fixed: the older scenes and collision worlds go once the commit's callback has returned (both commit paths), and the loop's frame is a pool. Over twenty cycles of the new build (480 x 270, `p2c2` runs of the same loop) the live heap in the room goes from 392.8 to 397.3 MiB (**+0.24 MiB and about +1,500 blocks a cycle, where the base build's grew +5.7 MiB and +22,000 blocks**) and in the airlock from 441.0 to 444.9; the footprint climbs in steps (1,199 MiB at cycle 2, 1,207 at 4, 1,235 at 8, 1,246 at 16, 1,247 at 20: `malloc` taking another region of the system at a transient peak of a load and not giving it back: `malloc_zone_pressure_relief` returns none of it) where the base build's rose at every cycle (+16 MiB a cycle, 1,372 at 12 and still rising). In the perf_bench scene (960 x 540, its sample vectors add about 0.1 MiB a cycle): +0.5 MiB and +571 blocks a cycle in the room, +0.4 MiB and +103 in the airlock. The C4 ghost's 0.14 to 0.38 MiB of GPU memory a cycle is what is left of the loop's creep, and the loop between two states that name no C4 wall (the room and the subway's airlock) holds 1,060.5 MiB of GPU memory to the tenth. Under `MallocScribble=1 MallocPreScribble=1` (freed blocks filled, new ones pre-filled) the loop (six cycles) and three area changes (`flow_area_subway`, `flow_area_nightmare`, `streaming_palace_kitchen`) run to their end with no read of a scene that was let go.

### 15.2 The outfits and the player's own visuals (F13's leftover): measured, not made the default

The zombies' outfits are 117 more visuals than the heads and accessories the kit prewarm already prepares (`ZD_PREWARM_OUTFITS=1`, default off, `k3d::stateVisuals`: the visuals of the objects each outfit's table (`.tbl`) names through its shapes' group, in the same 5 ms slices). The Front Gates horde (`perf_bench` scene `horde`, 600 frames after a 500-frame warm-up at 1280 x 720, `ZD_CPU_PROFILE visual` lines of 2 ms and more):

| | kit as before (heads, accessories) | with the outfits' parts |
|---|--:|--:|
| visuals / materials prepared at the load | 273 / 576 | 390 / 818 |
| first-use stalls in the 600 frames, three runs each (lines of 2 ms and more) | 40 to 42 lines, 244 to 280 ms (19 to 20 meshes 84 to 89 ms, 21 to 22 materials 160 to 190 ms) | 8 to 12 lines, 38 to 75 ms (3 to 6 meshes 13 to 32 ms, 5 to 6 materials 26 to 44 ms) |
| footprint after the first frame | 1,545 to 1,573 MiB | 1,876 to 1,884 MiB (+330: game textures 655 to 856 MiB, meshes 60 to 83 MiB) |
| instructions before the first frame | 13.8 billion | 17.5 billion (+3.75) |

So most of the stalls are the outfits' (the zombies that came: the casual, military, Scottish-guard, chav and armoured bodies of that kit, and the first-person arms and the rifle, which are the player's), and the cost is 330 MiB, which is not paid back at the next level state (the sweep lets the parts go with the state). It stays off, for these reasons: (1) Which parts a state's zombies wear is the gamecode's draw (a spawner's family set through the family table `0x102BCEA0`, the outfit and shape weights, the random table `DAT_10397CA0`, [zombies.md](gameplay/zombies.md) 7.7), so the kit's list is the whole the data can say: the kit holds the families the area's designers listed and the horde wore five of them in ten seconds, so narrowing it to what a state's spawners name needs that table and those weights, which are the gamecode's and not the engine's to copy. (2) The skin sets and the textile colours are picked with the same table, so a part's default material list is not what the zombie wears: the material stalls (about 22 of the 41 lines, 160 to 190 of the 244 to 280 ms) are mostly the picked variants, and the 5 to 6 left with every outfit prepared are those. (3) The hook that would prepare a narrower list belongs to `Renderer::prepareSceneResources` and `k3d::Scene` (the renderer's and the objects' agents). **The player's own puppet and gear** are not in the loader's reach: the gamecode makes the survivor's puppet after the commit from the profile (the first-person arms, lower body and upper body, the torch's accessory, the weapon), and the later loads find them already prepared (they are in the draw lists the sweep keeps); only the session's first level shows them as stalls (the arms 21 to 25 ms, the rifle's mesh 19 ms in the horde). What would settle both: a call on the renderer that prepares the current visual items (`VisualItem`s of the objects that exist) at the end of the commit, and a list of the spawners' families from the gamecode through the AI function table.

### 15.3 F16: the save workers and the streamer

The save and load jobs (`SaveGame/SaveImplementation.cpp`, a worker thread in the exe too) run at the utility class (the efficiency cores) like the streamer. The streamer's 5 ms poll is gone: it sleeps on a semaphore that `open`, `levelChanged`, its own quit and the audio thread's reads release (a read that leaves a stream's ring with a read's room, 32 KiB, releases it: the thread then fills the ring as it did, 32 KiB at a time, in the same order). Twelve streamed waves read with the mixer's pace (1,024 frames at a time) from the real archives, once and looped one and a half times, give the archive's samples in order, without a missed one.

### 15.4 P2-E: the audio thread (F10)

**The callback's work.** `Mixer::render` took the mutex the game thread's calls take for the whole block, allocated two buffers (`reverbSends_.assign`) and freed the voices that had played out. Now (`Sound/SLib/Mixer/SLibMixer.h`, `mixer/`):

- In the window (`Mixer::setRenderOnAudioThread`, which the viewer sets before the output starts) the game thread's calls (`play`, `setGain`, `setMatrix`, `setPitch`, `setFilter`, the sends, `stop`, `setPaused`, the reverb's and the echo's settings) are appended to a list under a lock held for a few instructions; a block takes the list at its start (two vectors swapped, so neither side allocates once their capacities settle) and applies it in order before it mixes, which is when the old code's setters took effect (they waited for the block that held the lock). What the game thread reads back (`playing`, `playedFrames`, `voiceCount`) is a snapshot the block publishes at its end, plus the voices the game thread has played and the block has not taken. Voices that play out are handed back to the game thread, which frees them (the next `play` or `stop`). The lock is taken twice a block, for a swap and a swap. The buffers are sized when the mixer is made (the aux sends for 16,384 frames, 512 voices, 4,096 commands); a larger block or more voices grow them once.
- Offline (the headless runs, the tools, the benchmark: the caller of `render` is the game's own thread) the setters apply at once as they did and nothing is queued, so a run's order of events is the old one's.
- The kernels a pitch change picks (64 cutoffs in steps of 1/64) are made once for the process, where a pitch change used to make one on the game thread under the lock the first time a cutoff was needed.

**The arithmetic is the old order of operations.** The per-sample loop (`Sound/SLib/Mixer/Voice.cpp`) is the old one with what does not change inside a block hoisted out of it: the filters' constants and flags, the kernel's rows, the per-channel states in locals, mono and stereo as compile-time channel counts (any other count the generic loop), the 16 weights computed in one loop before the sums, which keep their order (each channel's sum runs over the taps in order from zero); the position still advances by the same additions. The reverb's and the echo's rings step with a compare in place of a modulo per sample (the same indices). It builds with the same floating-point contraction as before (the mixer's files keep the default `-ffp-contract=on`).

| mixer's time per block of 512 frames (10.7 ms of audio), in the process, offline, the machine loaded | before | after | |
|---|--:|--:|--:|
| 16 mono voices | 1.16 ms | 0.32 ms | 3.6 x |
| 48 voices (a fifth stereo), low and high-pass filters | 4.60 ms | 1.04 ms | 4.4 x |
| the same with reverb and echo sends | 5.00 ms | 1.07 ms | 4.7 x |
| 96 voices (a third stereo), filters and sends | 10.26 ms | 1.94 ms | 5.3 x |

In the benchmark's scenes (`tools/perf_bench.py`, 2000 x 1300, the mixer runs on the main thread there; the machine loaded, so the instructions are the figure):

| scene | audio mixer ms per frame of sound, before / after | instructions per frame (millions), before / after |
|---|--:|--:|
| Safe House room | 1.26 / 0.33 (3.9 x) | 41.3 / 36.9 (-10.8 %) |
| Front Gates horde | 2.55 / 0.51 (5.0 x) | 58.6 / 47.5 (-18.9 %) |
| Church Circus | 3.16 / 0.63 (5.0 x) | 55.6 / 45.9 (-17.5 %) |
| the subway door's load (`door_load`) | 0.26 / 0.14 | 34.7 / 33.9 (-2.3 %) |
| the subway state (`subway_stay`) | 0.74 / 0.30 | 43.0 / 40.3 (-6.2 %) |

(In the game the mixer is on the audio thread, so these frame times are not the main thread's; they are the callback's work, which is the risk of a crackle. The footprints and the start-up instructions of the same runs are the base build's within the machine's noise: 1,534 / 1,543, 1,722 / 1,757, 1,688 / 1,691 MiB, 12.6 / 12.6, 13.9 / 13.9, 16.5 / 16.4 billion.)

**Checks that the callback is clean** (scratch programs, not in the repository): the new mixer in the audio-thread mode with a real second thread (the game thread playing, changing and stopping up to 60 voices as fast as it can, 185,000 calls, 1,500 blocks) makes **no allocation and no free in the callback** after its first hundred blocks, and a voice just played reads as playing at once every time; ThreadSanitizer finds nothing.

**`ZD_AUDIO_STATS=1`** (default off, [engine.md](engine.md), Profiling and loading) prints, every 10 s (`ZD_AUDIO_STATS=N` for N s) and when the mixer ends: the callbacks, the longest one against the time its block lasts, the longest wait for the lock, and the callbacks that took more than half their budget and more than all of it (a dropout). `zd_sound --render` with it: `callbacks 300, max 0.104 ms, max lock wait 0.0 us, over half the budget 0` for the Safe House room.

### 15.5 The proof

- **The sound output is byte for byte the base build's.** Twelve full renders of the game's mixed audio, each compared by SHA-256 between a build of the base commit and this one: six `zd_sound` renders (the door hack's pitch, the steps' pitch, the room's reverb, the propagation, the sequence stop, 20 s of the Safe House room, 15 s of the Tower), four headless runs with `--sound-wav` (the door open and closed, a zombie bashing a door for 35 s, the rooftop waves, the helicopter's approach): all identical, 0.4 to 6.9 MB each. A scratch program runs the base commit's mixer (its source in a second namespace) beside the new one on 300 random scenarios (1 to 4 channels, 8 to 96 kHz sources, streams that run dry, pitch, filters, sends, stops, pauses, delays, block sizes of 1 to 4,096, reverb and echo on and off, the gains), offline and with the queue driven from one thread: every output sample bit for bit, and `playing`, `playedFrames` and `voiceCount` after every block and before it; a 1e-7 change in one filter constant fails it at once.
- `tools/perf_identical.py --a engine/build-base --b engine/build`, the base commit's build against this one: **25 of 25 identical**.
- `tools/regress.sh --texts --only` the cases the change touches (the sound mixer, the streamer, the loader and the flow): `sound_` (54 cases, the sound goldens `sound_rng`, `sound_kit`, `sound_mixer`, `sound_voices` among them), `audio` (4), `streaming` (2), `flow_area` (3), `loading_` (3), `load_no_page_flip`, `play_start_commit`, `world_loader`, `weather_loading`, `campaign` (3), `credits` (2), `ending`, `save_stream`, `tower_helicopter_stream`, `inventory_drop_area`, `zombie_door_bash` (2), `door_` (25) and `area_` (6): 112 cases, all identical but `circus_campaign`, whose `check_circus.py` fails with the same traceback in the baseline (the diff is the script's path only). The whole text list is 613 cases and takes hours, so it was not run to the end.
- `tools/regress.sh --renders -j 2` against main's stored baselines (no `--update`): **248 renders, every case passes, 246 with no pixel differing by more than 2** (`gs_park` and `gs_park_ao_lyngame` 1 pixel, the known run-to-run case), and the include-boundary check.
- Not run: the rest of `--texts` (about 500 of the 613 cases: nothing else touches the mixer, the streamer, the loader or the scenes' lifetime), and a live window (the sandbox opens no audio device: the queue's equivalence is the scratch test above, in the one-thread order, and the stress run above with a second thread).

### 15.6 What is left

- **The outfits and the player's visuals** (15.2): the kit-wide switch `ZD_PREWARM_OUTFITS` (-80 % of the horde's first-use stalls, +330 MiB); a prewarm of what a state's zombies will wear needs the gamecode's family table and weights through the AI function table, and a renderer entry that prepares the live visual items at the end of a commit (the renderer's and the scene's owners).
- **The C4 ghost** (15.1): one object and 0.14 to 0.38 MiB of GPU memory per Supermarket load, OT-1210.
- **FIRe's pipelines** (F13): left to the renderer's agent, as asked.
- **Footprint steps**: the allocator takes a region at a load's peak and keeps it (15.1); `malloc_zone_pressure_relief` returns nothing, so only a smaller peak (the scene's transient lists, the loader's reads) would lower the plateau.


## 16. Phase 2 progress: P2-D's display path and F8, P2-F, P2-G, and the render thread in the picture (2026-11-30)

The machine: the fanless Air (M4, AC power, no thermal warning recorded), 2000 x 1300, 900 frames a scene (the horde 600), the offscreen loop of section 2; **the load average was 4 to 12** (other agents building and running), so milliseconds move by 10 to 20 % between two runs of one build (the same build's Safe House GPU busy time was 4.72, 5.60 and 5.69 ms in three runs): the instruction counts and the per-pass shares are the measure. The base is the build of main at `fef9a7105`, built apart; the "new" build is the code of this section on the same sources otherwise.

### 16.1 F9 and F18, done (the display path)

- **F9, the viewport folded into the gamma ramp's pass** (`Renderer::Impl::encode`, `zd/core/gamma.hlsl`). In a window of another shape (the maintainer's 2000 x 1300 and every full screen on this Air: the game's 16:9 viewport is boxed) the frame was drawn into a viewport-sized target, run through the ramp into a second one (`gammaTarget` into the viewport target) and then copied into the drawable by the viewport pass. With the ramp on, the ramp's pass now writes the viewport's rectangle straight into the drawable (`ps_DisplayGammaViewport`: the same arithmetic as `ps_DisplayGamma`, the source read at the pixel minus the viewport's origin, the uncovered part cleared black as before). One full-screen pass and one viewport-sized target (9 MB at this size: the Circus's GPU allocation 1,162 to 1,153 MiB) are gone; the copy it replaced was exact (both targets are BGRA8Unorm), so the bytes are the same. The profile's `display: viewport` row (0.11 to 0.12 ms in the Circus, 0.07 to 0.08 in the Palace) is gone in the three alternating runs of each build (the ramp's own row grew by 0.01 to 0.05 ms where the neighbour's time used to land). **Measured gain: 0.07 to 0.12 ms of GPU time and 18 MB of bandwidth a frame, 1.5 to 2 % of the busy time, below the run-to-run noise of the total** (3 alternating rounds of each build: Safe House 4.72 / 5.60 / 5.69 against 5.42 / 5.97 / 5.64 ms; the pass rows are the evidence, not the totals). It is kept because it removes work and memory and costs nothing: with the ramp off (gamma 1) or in an exactly 16:9 window nothing changes. The ramp itself (`pow` in fast-math Metal: about six transcendental operations a pixel) is bandwidth-bound; a lookup table would not help and was not made.
- **F18, `framebufferOnly`** (`Platform::drawFrame`'s `outputRead`, `Renderer::outputRead`). The window's layer is framebuffer-only when the frame is drawn on the render thread (the window's default), and readable only for a frame that reads its drawable back: a capture (`P`, `ZD_CAPTURE`) and a display entry's TV view (the minimap's picture in picture: its image is blitted out of the output before the FIRe players draw over it). The layer's property is set only when it changes. `captureOutput` and the TV copy refuse (a log line) a framebuffer-only texture instead of issuing an invalid blit. Not changed, because the output would not stay identical: the layer's sRGB colour-space tag on a P3 display (tagging it with the display's own space would show the game's colours unconverted: a visible difference, an enhancement). **Not measurable here**: the offscreen loop has no window, and the live window is vsync-limited (16.65 ms median frames at 60 Hz in a Safe House run); the compositor's saving is Apple's documented one, not a number of ours. Checked live: a window run with `ZD_CAPTURE=4` (30 frames of 2560 x 1440 with the bars, through the folded ramp) wrote all 30 PNGs from the readable drawables, and the window drew its other frames framebuffer-only.
- **Proof.** `tools/perf_identical.py` against the base build: 25 of 25 identical; `view_viewport_tall` and `view_viewport_wide` (the boxed cases that take the fold) are pixel for pixel equal to the base build's output run side by side (the stored baselines differ from both builds by 31 and 48 pixels, max 6 and 49: the same for the parent build, a difference that was there before); `ui_pause_*` unchanged.

### 16.2 F8, tile-memory deferred lighting: not done (blocked, with the reason)

The report's premise ("none of the G-buffer is needed again after the lights") does not hold in the code: between the G-buffer pass (`Renderer.mm`, `encodeScene`) and the deferred lights pass, other passes read or write the G-buffer, so it has to be stored: `encodeLensFlareQueries` and `encodeGBufferDepth` (the depth with the drawn ranges undone, `zReadRT`), `encodeTextureProjection` (a render pass of its own that writes the G-buffer's colour targets), the AO compute, `encodeSunShadowMask`, and `cullLights`, a **compute** pass over the depth (`zReadRT`) whose per-tile light masks the lights pass reads. A compute pass cannot sit inside a render pass, so one render pass with programmable blending would need the culling moved into the fragment stage and the projectors' writes moved into the pass: a rewrite of the order of the passes, not a change of storage. Memoryless attachments are impossible for the same reason, and the fog, the sky and the post chain read the stored depth and stencil later. Whether such a rewrite can be bit-identical (the tile lists, the order of the lights' sums) is not known without writing it, and it is the report's own "large and riskiest" item: left for a task of its own, with the passes' order as its first question. No output was changed.

### 16.3 P2-F, FIRe's retained vertices: no gain, not done

The walk that builds a movie's triangles (`FireRecording::record`, which runs `drawPlayer`: the display-list walk, the tessellated meshes already cached per scale and matrix by `Player::mesh`) is, in the main thread's `sample` (the sync order, 2000 x 1300): **0.94 % of the Safe House's thread and 3.06 % of the menu's** (`FirePass::encode` 0.98 % and 2.9 %; the whole of FIRe including the timelines 8.0 % and 15.6 %). A cache that cost nothing would save under a hundredth of a frame's CPU in play (about 0.06 ms of 5.6), and a retained list needs an invalidation for everything the walk reads (every object's matrix, colour transform, visibility, blend, mask partner, the text layouts, the gradient ramps and the children lists): a large surface for a gain below the machine's noise. The cost in FIRe is the ActionScript timelines (`TimelineScripts::runFrame`: 3.7 % of the Safe House's thread, 6.9 % of the menu's), which F11 named and P2-F did not own; not touched. A measured no-gain; nothing kept.

### 16.4 P2-G, `ZD_LTO` and `ZD_O3`: options, off by default, gated

`engine/CMakeLists.txt` has two options, both OFF: `-DZD_LTO=ON` (`-flto=thin` at compile and link) and `-DZD_O3=ON` (`-O3` in place of `-O2` in the RelWithDebInfo and Release flags). The default build's flags are unchanged (checked in `build.ninja`: `-O2 -g -DNDEBUG`, no `-flto`); the per-file `-ffp-contract=off` of the bit-exact files stays, and there is no `-ffast-math`. The two were built together (`ZD_LTO=ON ZD_O3=ON`, 1,091 steps, about 15 minutes at -j 2, then the links at 30 to 37 s each) and compared with the default build of the same sources:

- **Output: `tools/perf_identical.py`, 52 of 52 identical**: the 25 default cases (the 14 bit-exact goldens, six headless gameplay runs, five renders) and 27 more (the 22 of section 8.2's extended set, `view_viewport_tall`, `view_viewport_wide`, `ui_pause_root`, `minimap_pip_tall` and `render_thread_inline_eq`: threaded equals inline in the LTO build too).
- **Instructions a frame** (millions; two builds of the same sources, the load 5 to 8; the counter's noise 0.2 to 0.7 %): Safe House 36.16 to 35.09 (-3.0 %), horde 47.59 to 44.75 (-6.0 %), Circus 39.68 to 36.79 (-7.3 %), Nursery 49.39 to 44.76 (-9.4 %), Palace 19.92 to 18.39 (-7.7 %), Tower 40.59 to 38.66 (-4.8 %), rain 37.57 to 35.70 (-5.0 %), street 30.62 to 29.12 (-4.9 %), menu 5.56 to 5.50 (-1.1 %): **3 to 9 % fewer instructions** (section 7 had 3 to 5 % for ThinLTO alone and 2 to 4 % for -O3 alone). The cycle counts of the two runs are inside the machine's noise, as in section 7 (Safe House 15.2 and 17.4 million, horde 21.0 and 19.4): the gain shows in instructions, not in cycles, on this loaded machine.
- Why the floats stay identical (the reasons of section 7, still true): no reassociation without `-ffast-math`, the unfused operations stay unfused where the bit-exact files forbid contraction, and inlining under LTO keeps them so. The test above is the gate; a release build is checked with it before it ships. **Verdict: safe on 52 cases and 3 to 9 % of the instructions; use the options for the shipped build only** (the executable is 4 % smaller, 9.20 against 9.57 MB, and each link takes 30 to 37 s: not for the edit-and-run loop).

### 16.5 The render thread in the picture (item 4)

`ZD_RENDER_THREAD=1 tools/perf_bench.py` works as it is: with the thread on, the bench's frame is the window's (the draw on the thread, no offscreen encode of its own) and its per-thread line splits the CPU: **`K3D_Render` is the render thread, `main` the update thread**. Per frame, ms of CPU (the load 5 to 8; each scene one run):

| scene | update thread (`main`) | render thread (`K3D_Render`) | the sync order's main thread (update + encode) | Minstr a frame |
|---|--:|--:|--:|--:|
| safehouse | 3.85 | 4.92 | 5.58 | 36.6 |
| horde | 6.52 | 4.47 | 8.20 | 48.0 |
| circus | 3.30 | 3.43 | 9.25 (that run's load) | 40.0 |

The two threads overlap, so the frame's CPU time is the longer of them (Safe House 4.9 ms against the sync order's 5.6 to 8.4, the horde 6.5 against 8.2 to 11.3: the load differs between the runs, the shape does not) plus the hand-over. The render thread is idle a third of a frame (the `sample` of its thread: 33 % in the wait for the next hand-over). **The longest serial piece of the hand-over**: `Impl::apply` (the submission's `set*` steps applied on the render thread before it encodes) is 5.5 % of the Safe House's render thread and 7.6 % of the horde's (about 0.3 to 0.5 ms a frame): `setObjectPlacements` (the hash lookups into `objectSectors` and `placedObjects`, and an emitter scan per placed object that has particles: 1.4 to 2.1 % self) and the particle set-up. The `FireRecording` replay is 1 % (3 % in the menu); its walk runs on the update thread at the hand-over. The render thread's own biggest items are the visibility tests (`SectorView::accepts`, `boxInsidePlanes`, `volumeAccepted`: 8 to 12 % inclusive, mostly the shadow maps' casters per map), `drawItem` (10 to 15 %), `collectVisualItems` (10 to 12 %) and Metal's own encoding (`renderCommandEncoderWithDescriptor` 6 %, draws 7 %). **Not optimised, deliberately**: `apply` is 0.3 to 0.5 ms on a thread that is idle a third of the frame and is neither the longest thread nor the frame's limit (the update thread is, in the horde; the GPU is, at the display's size), and the hand-over's copies are what the three modes must keep drawing identically; changing them for under 0.2 ms is not worth a risk to `render_thread_inline_eq`. `--bench` itself stays in the sync order (its offscreen encode) unless `ZD_RENDER_THREAD` is set.

### 16.6 Does the machine still heat? The split of a steady frame, and the top five costs

At 2000 x 1300, shared machine (instructions are the stable column), per frame:

| | Safe House | horde (Front Gates) |
|---|--:|--:|
| instructions, main thread (sync order) | **36.2 M** (phase 1: 62.2, -42 %) | **47.6 M** (85.4, -44 %) |
| CPU, update thread / render thread | 3.85 / 4.92 ms | 6.52 / 4.47 ms |
| GPU busy (the command buffers' timestamps) | 4.7 to 5.9 ms | 6.2 to 6.9 ms |
| share of a 16.7 ms frame, CPU / GPU | 29 % / 28 to 35 % | 39 % / 37 to 41 % |
| the shadow maps' share of the GPU's busy time (phase 1) | 5 % (16 %) | 16 % (15 %) |

So **both sides are about a third of a 60 Hz frame at this size and neither idles for long in a bigger window** (at the display's native 2560 x 1664 the GPU grows 1.4 to 2.4 times, section 3.8): the machine will still warm up in a long session, but it does 42 to 44 % fewer instructions a frame than at the start of phase 2 (P2-A to P2-E, this section's options would take 3 to 9 % more), and the shadow maps are no longer a sixth of the Safe House's GPU time. The maintainer's 24 ms frame is not reproduced here and the rest cannot be got without the window (section 10). The remaining work is not one thing; the top five, as shares of the busy time (GPU) and of the thread (CPU):

1. **Deferred lights, GPU**: 1.46 ms in the Safe House (31 % of its busy time), 1.12 in the horde (18 %): the biggest single pass; F8's rewrite is the way in (16.2).
2. **The G-buffer, GPU**: 1.04 ms in the Safe House (22 %), 0.39 in the horde (6 %); with the G-buffer depth pass (0.16 to 0.18) and the light culling (0.21 to 0.24) beside it.
3. **The post chain, GPU**: ten small passes (main 0.37 to 0.47, AA 0.21 to 0.30, scene 0.17 to 0.24, the nine bloom blurs 0.16 to 0.18, chromatic aberration 0.11 to 0.14, the gamma ramp 0.23 to 0.44): **1.5 to 2.0 ms, about 30 % of the busy time**, each pass reading and writing a full-size target: fusing them is a shader-level change for a later task.
4. **The update thread, CPU**: the object pass (gamecode, AI, animation: 17 % of the sync main thread in the Safe House), MOTION (5.8 %) and the hand-over's sweeps; 3.9 ms in the Safe House and 6.5 in the horde, where it is the longest thread.
5. **The render thread's visibility and encode, CPU**: `SectorView::accepts` and its box tests (about 15 % of the thread's busy time, for the shadow maps' casters), `drawItem` (10 to 15 %), `collectVisualItems` (10 to 12 %) and Metal's encode calls (13 to 20 %): 4.5 to 4.9 ms.

The forward pass (0.88 ms in the horde), the shadow maps in the horde (1.0 ms) and the menu (5.9 ms of GPU for a 3D backdrop: the front end's own) follow. The deliberate non-faithful levers remain the enhancements' (a frame cap, a render scale, fewer shadow maps: section 9).

### 16.7 Proof

`tools/perf_identical.py`: 25 of 25 identical for the display path against the base build, and 52 of 52 for the LTO and -O3 build against the default build; the boxed render cases pixel for pixel against the parent build; the regress run of the final commit is in the task's report. No baseline is expected to change.
