# Engine

Native macOS reimplementation, in C++20 with Metal. It starts as a level viewer, but it's laid out like LyN so it can grow into the engine: the data modules mirror the original's modules, and the viewer is a thin app on top.

## Build and run

```bash
cmake -S engine -B engine/build -G Ninja
ninja -C engine/build
engine/build/zd_viewer --map "/SafeHouse_Room/MAP_Topo/"
```

Run it from the repo root: by default it reads the game from `references/app_339230/depot_339231/Data` and the world list from `references/ZOMBI-Manager-main/Wor Descriptors.txt` (override with `--data` / `--worlog`). Worlds can also be given as keys: `zd_viewer ADD0ED19`.

Controls: drag to look, WASD to move, Q/E down/up, Shift to go faster, scroll to change speed, Esc to quit.

`--screenshot out.png [--size 1600x900] [--camera x,y,z,yawDeg,pitchDeg]` renders one frame offscreen and exits.

## Layout

| Directory | What | LyN equivalent |
|---|---|---|
| `src/core` | types, byte readers, math, logging | |
| `src/big` | `.bfz` archives, key library, LZO1X decompressor (our own) | BIG |
| `src/res` | resource container (header, data, reference table) and reader | file header / serializer |
| `src/obj` | game objects: transform, components | OBJ |
| `src/wor` | worlds (object lists) | WOR |
| `src/k3d` | visuals/meshes, materials, textures, asset cache, scene assembly | K3D |
| `src/render` | renderer interface; `metal/` backend | K3D renderer |
| `src/platform` | window, input, main loop; `macos/` backend | |
| `src/app` | the viewer | |
| `src/tools` | `zd_dump`, `zd_scene`: checks against the Python tools | |
| `shaders` | hand-written Metal shaders | `Shaders/*.fx` |

Rules:
- Everything below `render` and `platform` is plain C++ with no Apple frameworks.
- Loaders follow the original loaders field by field (addresses in comments), and names follow the original labels where known.
- Assets are loaded by key and cached (`k3d::Assets`). A key that fails is logged once and skipped, so one bad asset doesn't take the level down.

## Verified against the Python tools

- `zd_dump`: 312 files, including one of 155 MB, byte-identical to `tools/zombi/bfz.py`.
- `zd_scene ADD0ED19`: same counts as `tools/export_glb.py` (789 objects, 704 instances, 353 meshes, 129,711 triangles, 218 materials: 138 opaque / 49 mask / 31 blend).

## Not done yet

- Baked lighting (lightmaps, per-vertex RLI streams). Lighting is a placeholder sun + sky.
- Normal/specular maps, the real alpha test threshold, other material classes (BasicOpaque, sky, sprites...), cube maps, animated textures.
- Culling, streaming, anything beyond static geometry.
