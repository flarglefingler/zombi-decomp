# Sound: The sound system and its SLib, Snf, Snk, Snl interfaces

Original: `SND_*` natives, `SLib_*` (JD4: 137 files), `slib::`.
LyN tag: SND / SLib      Namespace: `LyN::Sound`      Folder before: lyn/snd
What it is: sub-folders keep the exe's names (`SLib`, `Snf`, `Snk`, `Snl`).
Holds: the folders `SLib/` (`Mixer/`, `Resources/`, `System/`), `Snf/`; 6 files (`SnkKit`, `SnkKitModifier`, `SnlModifier`, `SoundNatives`, `SoundWorld`, `SoundWorldInspect`; the snk and snl interfaces are folded into `SnkKitModifier` and `SnlModifier`). `SLib/Resources` holds `ChainSource`, `PlayModes`, `Set`, `Smx`, `Wave`; `SLib/System` the `SLibSystem` header and its five sources (`SLibSystem`, `SLibSystemPlay`, `SLibSystemPause`, `SLibSystemUsers`, `SLibSystemUpdate`), `SLibSystemProbes`, `Propagation` (with `PropagationWorld.h`), `Micro`, `SystemState`; `Snf` holds `BindGeometry`, `BindShape`, `BindPerimeter`, `BindProgress`, `Field` (with `FieldRuntime.h`), `LayerUpdate`.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): `Snk/` and `Snl/` hold one class each and fold into this folder (`SnkKit`, `SnlModifier`, the exe's names stay in the files); `SLib/` has three sub-folders (`Mixer/`, `Resources/`, `System/`) instead of 32 files in one; `PropagationWorld` joins `SLib/System/Propagation`.
Natives: `SND_*` (62 in the AI table, `data/abi_map.csv`)
Docs: [docs/formats/sound.md](../../../../docs/formats/sound.md)
