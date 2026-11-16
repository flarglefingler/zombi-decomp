# Sound: The sound system and its SLib, Snf, Snk, Snl interfaces

Original: `SND_*` natives, `SLib_*` (JD4: 137 files), `slib::`.
LyN tag: SND / SLib      Namespace: `LyN::Sound`      Folder before: lyn/snd
What it is: sub-folders keep the exe's names (`SLib`, `Snf`, `Snk`, `Snl`).
Holds: the folders `SLib/`, `Snf/`; 4 files (`SnkKit`, `SnlModifier`, `SoundNatives`, `SoundWorld`). The files that the map merges or splits keep their old names until this module's merge (wave 5 of the facelift, [target-structure.md](../../../../docs/after-finishing/target-structure.md) section 12).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Snk/` and `Snl/` hold one class each and fold into this folder (`SnkKit`, `SnlModifier`, the exe's names stay in the files); `SLib/` has three sub-folders (`Mixer/`, `Resources/`, `System/`) instead of 32 files in one; `PropagationWorld` joins `SLib/System/Propagation`.
Natives: `SND_*` (62 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/sound.md](../../../../docs/formats/sound.md)
