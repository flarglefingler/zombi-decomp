# Actions: Action kits, actions and the action tree

Original: `ACT_*` (JD4: 314 functions, `ACT_node_action.cpp`); engine object type `ViD_ENGTYPE_ACTions`.
LyN tag: ACT      Namespace: `LyN::Actions`      Folder before: `lyn/act`
What it is: action kits (.ack), actions (.act), the action tree, the ACT natives.
Holds: the folders `Tree/`; 7 files (`Action`, `ActionKit`, `ActionModifier`, `ActionNatives`, `CurSignals`, `MagicBox`, `SignalSounds`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Reads: `.ack`, `.act`      Natives: `ACT_*` (115 in the AI table, `data/abi_map.csv`)
