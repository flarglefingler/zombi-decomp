# App: `ZOMBI.app`'s window and headless mode

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; `ZOMBI.app`'s window and headless mode.
Namespace: `Host::App`      Folder before: host/app
Holds: `Main.cpp` (the program's entry: `--headless`, `--list-switches`, the window), `Viewer.cpp` and `Viewer.h` (the window and the offscreen modes; `viewerMain` stays whole), `DataFolder.cpp` and `DataFolder.h` (where the game's Data folder is looked for), `StartupError.cpp` and `StartupError.h` (the exe's start-up failure boxes, `0x45BED0` and `0x45BCB6`; also compiled into `zd_dump` for its `--check-assert`), `MouseLog.h`, `Bench.cpp` and `Bench.h` (the benchmark run and the types of its measurements, which `Platform/MacOS/BenchStats.cpp` fills), `App.cmake` (the portable ZOMBI target). The .app's plist, icon and data-clone scripts are macOS packaging: `Platform/MacOS/`.
