# MotionLibrary: The physics library: bodies, shapes, narrowphase, solver

Original: the exe's `Motion` module (Wii U vtables `Motion::*`, `Motion::Module`).
LyN tag: mot      Namespace: `LyN::MotionLibrary`      Folder before: lyn/mot
What it is: the physics library: bodies, shapes, narrowphase, solver.
Holds: the folders `Collision/`, `Joints/`, `Queries/`, `Shapes/`, `Solver/`; 4 files (`Body`, `Math`, `MotWorld`, `RigidBody`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the one-file `Ccd/` folder folds into `Queries/Sweeps` (conservative advance).
Docs: [docs/formats/motion.md](../../../../docs/formats/motion.md)
