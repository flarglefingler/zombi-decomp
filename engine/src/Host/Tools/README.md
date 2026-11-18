# Tools: Our own command-line tools, one folder per executable of the build

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; our own command-line tools, one folder per executable of the build.
Namespace: `Host::Tools`      Folder before: host/tools
Holds: the folders `Dump/`, `Fire/`, `Physics/`, `Play/`, `Sound/`; 5 files (`Bink`, `Nav`, `NavChecks`, `Scene`, `Scr`). Wave 6b merged the check files of each tool into a few files by topic (`GeometryChecks`, `WorldChecks`, `FireChecks`, `Censuses`, `RayChecks`, `MotionChecks`, `MotionPairChecks`, `Play/Checks`, `NavChecks`, `SoundMixerChecks`, `SoundVoiceChecks`); the split of the big files follows in the same wave.
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the folders with one tool main (`Bink`, `Nav`, `Scene`, `Scr`) fold into this folder.
The tool executables' names (`zd_dump`, `zd_sound`...) are build targets and are kept; the folder names are the new ones.
