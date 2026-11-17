# MotionLibrary: The physics library: bodies, shapes, narrowphase, solver

Original: the exe's `Motion` module (Wii U vtables `Motion::*`, `Motion::Module`).
LyN tag: mot      Namespace: `LyN::MotionLibrary`      Folder before: lyn/mot
What it is: the physics library: bodies, shapes, narrowphase, solver.
Holds: the folders `Collision/`, `Joints/`, `Queries/`, `Shapes/`, `Solver/`; 4 files (`Body`, `Math`, `MotWorld`, `RigidBody`). Merged in wave 5.1a: `Body` (with the contact and overlap reports and the material), `Math` (the transform and the packed vectors), `RigidBody` (with `Entity` and `Quaternion`), `MotWorld` (with the world description), `Collision/Polytope` and `PolytopeContacts`, `Collision/CollideTriangle`, `Collision/CollideBox`. 5.1b: `Collision/CollideConvex`, `CollideMesh`, `CollideSphere`, `Narrowphase` (with the dispatcher, the filter and the pair), `Contacts` (the contact, its record, the manifold and the reduction), `Gjk` (with the hull and box-segment routines, the sides and MPR). The files that the map merges or splits still keep their old names until this module's later batches (5.1c and 5.1d; [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the one-file `Ccd/` folder folds into `Queries/Sweeps` (conservative advance).
Docs: [docs/formats/motion.md](../../../../docs/formats/motion.md)
