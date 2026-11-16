# Camera: Viewports and the view

Original: `CAM_*` (JD4).
LyN tag: CAM      Namespace: `LyN::Camera`      Folder before: lyn/cam
What it is: viewports, the view and field of view the gamecode sets.
Holds: 2 files (`CameraModifier`, `View`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the game's viewport in the window (`display_viewport`) comes in from `K3D` and joins `View`.
Natives: `CAM_*` (39 in the AI table, `data/abi_map.csv`)
