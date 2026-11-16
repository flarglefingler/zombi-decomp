# CollisionObject: Collision objects, meshes and game materials

Original: `COB_*` (JD4: `COB_NavWall.cpp`), `GMAT`.
LyN tag: COB      Namespace: `LyN::CollisionObject`      Folder before: `lyn/cob`
What it is: collision objects (.coi), collision meshes, game materials, the COB world.
Holds: 4 files (`COB`, `CollisionModifier`, `Gmat`, `Reaper`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Reads: `.coi`      Natives: `COB_*` (21 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/physics.md](../../../../docs/formats/physics.md)
