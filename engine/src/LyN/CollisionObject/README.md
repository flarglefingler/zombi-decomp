# CollisionObject: Collision objects, meshes and game materials

Original: `COB_*` (JD4: COB_NavWall.cpp), `GMAT`.
LyN tag: COB      Namespace: `LyN::CollisionObject`      Folder before: lyn/cob
What it is: collision objects (.coi), collision meshes, game materials, the COB world (each instance is a body of the sweep-and-prune manager, `LyN/SweepAndPrune`).
Holds: 3 files (`COB`, `CollisionModifier`, `Reaper`). The wave 5 merges are done: these are the final file names.
Reads: `.coi`      Natives: `COB_*` (21 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/physics.md](../../../../docs/formats/physics.md)
