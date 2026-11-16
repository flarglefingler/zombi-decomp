# Platform: The platform layer: SDL3's window, keyboard and gamepads, and the CoreAudio output

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; the platform layer: SDL3's window, keyboard and gamepads, and the CoreAudio output.
Namespace: `Host::Platform`      Folder before: host/platform
Holds: the folders `Sdl/`; 2 files (`Platform`, `Sdl3`). The split of the big files is wave 6 of the facelift (target-structure.md section 11).
Map review 2026-11-16 ([target-structure.md](../../../../docs/after-finishing/target-structure.md), "Map review"): the one-file `MacOS/` folder folds into `Platform` (`MacOSAudio`); the three small interface headers are one `Platform`.
