# K3D: Scene, materials, visuals and occluders

Original: `K3D_*` (JD4: 214 files); `LyN\Contrib\K3D\Sources\` (PS4 and Wii U paths).
LyN tag: K3D      Namespace: `LyN::K3D`      Folder before: lyn/k3d
What it is: kept: a product name.
Holds: the folders `GpuSprite/`, `MaterialAnimation/`, `Occluder/`, `Visual/`; 14 files (`Curve`, `EffectModifier`, `LensFlare`, `LightModifier`, `Lights`, `Material`, `ObjectVolume`, `RenderParamsManager`, `Scene`, `SectorItems` (the sectors' item arrays sorted by view distance, which the view's collection walks), `Textures`, `Visibility`, `VolumeTest` (what an item's bounding volume answers to a view's collection: the box's, sphere's and spot cone's tests of `0x47D820`), `VisibilityInspect` (the sector system's listing that `zd_scene --sectors` prints), `WorldVisuals`). The wave 5 merges are done: these are the final file names.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `display_viewport` moves to `Camera`; `AssetCache` joins `Scene` (the `Assets` class), `Trail` joins `EffectModifier`, `TextureProjector` joins `Textures`.
Natives: `K3D_*` (37 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/gpu_sprite.md](../../../../docs/formats/gpu_sprite.md), [docs/formats/lighting.md](../../../../docs/formats/lighting.md), [docs/formats/material.md](../../../../docs/formats/material.md), [docs/formats/vfx.md](../../../../docs/formats/vfx.md)
