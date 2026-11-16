# Zones: Zones and their volume queries

Original: `ZDE_*` (JD4: 82 symbols), log tag `[ZON]`.
LyN tag: ZDE      Namespace: `LyN::Zones`      Folder before: `lyn/zde`
What it is: zones (.zde): sphere/box volumes and their queries.
Holds: 6 files (`Zone`, `ZoneModifier`, `ZoneNatives`, `ZoneWorld`, `zone`, `zone_point`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Reads: `.zde`      Natives: `ZDE_*` (21 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/physics.md](../../../../docs/formats/physics.md)
