# NavigationModifier: The world modifier that carries a `.nav` into Pilot

Original: `ViD_ENGTYPE_NAVigation`, `NavmeshMOB`; class 0x50 / 0x51.
LyN tag: NAV / NMOB      Namespace: `LyN::NavigationModifier`      Folder before: lyn/nav
What it is: the world modifier that carries a `.nav` into Pilot.
Holds: 1 file (`NavModifier`: the navigation world modifier, the `.nav` and `.nmo` readers and the NMOB object modifier).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the one-class `Nmob/` folder folds into `NavModifier`.
Natives: `NAV_*` (2 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/nav.md](../../../../docs/formats/nav.md)
