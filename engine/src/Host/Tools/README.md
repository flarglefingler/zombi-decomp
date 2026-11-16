# Tools: Our own command-line tools, one folder per executable of the build

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; our own command-line tools, one folder per executable of the build.
Namespace: `Host::Tools`      Folder before: host/tools
Holds: the folders `Dump/`, `Fire/`, `Physics/`, `Play/`, `Sound/`; 4 files (`Bink`, `Nav`, `Scene`, `Scr`). The split of the big files is wave 6 of the facelift (target-structure.md section 11).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the folders with one tool main (`Bink`, `Nav`, `Scene`, `Scr`) fold into this folder.
The tool executables' names (`zd_dump`, `zd_sound`...) are build targets and are kept; the folder names are the new ones.
