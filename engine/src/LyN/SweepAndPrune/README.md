# SweepAndPrune: The broadphase of the collision objects and the characters

Original: `SnP_*` (JD4: `SnP_Manager`; the exe's `SNP_SizeColmapZDM` setting).
LyN tag: SnP      Namespace: `LyN::SweepAndPrune`      Folder before: (new: the DYN's pairs were a sphere test in `LyN/Dynamics`)
What it is: LyN's sweep-and-prune manager: a reference for each collision object and each DYN, their boxes' endpoints in three sorted lists, the pairs of overlapping references, and the queue and the suspended references. The DYN's collision pass reads the pairs of its reference (`Dyn::collideCandidates`, `0x7B8F60`).
Holds: 8 files (`Manager` with `ManagerInspect`, `Axis`, `Reference`, `Body`, `BodyBoxes`, and this README); the DYN's side is `Dynamics/DynSnp.cpp` and the COB's is `Instance` in `CollisionObject/COB.h`.
Reads: nothing (the sizes are `default.cfg`'s `SNP_SizeColmapZDM`, 3600).      Natives: none.
Docs: [docs/formats/sweep_and_prune.md](../../../../docs/formats/sweep_and_prune.md); the golden is `tools/snp_golden.py` (`zd_physics --snp-check`, regress `snp`).
