# NavigationModifier: The world modifier that carries a `.nav` into Pilot

Original: `ViD_ENGTYPE_NAVigation`, `NavmeshMOB`; class 0x50 / 0x51.
LyN tag: NAV / NMOB      Namespace: `LyN::NavigationModifier`      Folder before: `lyn/nav`
What it is: the world modifier that carries a `.nav` into Pilot.
Holds: the folders `Nmob/`; 2 files (`NavFile`, `NavModifier`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Natives: `NAV_*` (2 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/nav.md](../../../../docs/formats/nav.md)
