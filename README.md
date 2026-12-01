<p align="center">
  <img src="data/github/logo.png" alt="ZOMBI" width="360">
</p>

# ZOMBI, rebuilt for macOS

This project is a native macOS reimplementation of the PC release of **ZOMBI** (the PC version of ZombiU, by Ubisoft). It is written in C++20 with Metal, and it is built from the original program: the engine (`ZOMBI.exe`, Ubisoft's LyN engine) and the gamecode (`Rabbids.win32.f.dll`) were read and rewritten function by function. The goal is a game that looks, sounds and plays like the original, bugs included, running natively on a Mac.

It is not a remake, a remaster or a port of someone else's source. It reads **your own copy of the game's data**; nothing from the game is in this repository.

<table>
  <tr>
    <td width="50%"><img src="data/github/nightmare.jpg" alt="Escaping the infected in the Nightmare" width="480"></td>
    <td width="50%"><img src="data/github/safehouse.jpg" alt="The Safe House and the GamePad minimap" width="480"></td>
  </tr>
  <tr><td align="center">The Nightmare</td><td align="center">The Safe House</td></tr>
</table>

## Where it stands

You can start a new game, fight, explore, loot, craft and upgrade at the Safe House's workbench, save, die and come back as a new survivor, and follow the missions on to the **ending cinematic**; the credits and the hand-off to the last mission are implemented. That is not the same as finished: a full start-to-finish run has not been verified in the live game, and many details still wait for a comparison with the retail game ([retail checklist](docs/retail-checklist.md)). Where we know we differ, it is written down ([deviations](docs/deviations.md)); the original's own bugs that we reproduce are in [known bugs](docs/known-bugs.md). The honest status and the plan are in [the roadmap](docs/roadmap.md).

Only macOS is supported today. The code is organised so that another operating system is a new folder rather than a rewrite ([Platform README](engine/src/Host/Platform/README.md)), but no other port exists.

## What you need

- A Mac running macOS, developed and tested on Apple silicon.
- Xcode command line tools (`xcode-select --install`), [CMake](https://cmake.org) 3.25 or newer and [Ninja](https://ninja-build.org).
- An internet connection for the first build: it downloads SDL3 and FFmpeg at pinned versions (FFmpeg is built with only the Bink video decoders the game uses). Without a network see [the engine guide](docs/engine.md).
- **Your own copy of the game's PC data**: the game's `Data` folder from a legitimate PC installation (the folder that holds the `.bfz` archives). The repository contains no game files, audio, video or other assets, and none are redistributed.

## Build and run

From the repository's root:

```sh
cmake -S engine -B engine/build -G Ninja
ninja -C engine/build
open engine/build/ZOMBI.app
```

The first launch asks you to choose your `Data` folder and remembers it. You can instead clone the data into the app once (it costs no extra disk on APFS) with `ninja -C engine/build zombi_data`, or point at it each time with `--data <folder>`. Your saves and settings go in `~/Library/Application Support/zdecomp`.

In the game: WASD to move, hold Left Shift to run, the mouse to look, E to use what the prompt offers, F for the torch, Esc for the pause menu.

To go straight into a level (for example the Safe House) from a terminal:

```sh
engine/build/ZOMBI.app/Contents/MacOS/ZOMBI --wog M01M02_SafeHouseRoomSASS --play
```

Every option, the developer tools and the debug variables are in [the engine guide](docs/engine.md). `tools/regress.sh` runs the regression checks against stored baselines.

## Where things live

`engine/src` follows the original's own split: `LyN/` is the exe's engine (one folder per LyN module), `Rabbids/` is the DLL's gamecode, `Abi/` is the narrow boundary between them (the AI function table and a few C++ interfaces), `Host/` is what stands in for Windows and Direct3D (platform, Metal renderer, our tools and the app), and `Gear/` is LyN's base library. The full map, with how a frame flows and how to find a game feature, is in [docs/architecture.md](docs/architecture.md); the words you will meet (LyN, FIRe, SLib, Abi...) are in the [glossary](docs/glossary.md).

## Key documents

- [The docs' index](docs/README.md): every doc, in one page.
- [Fidelity](docs/fidelity.md): what "faithful" means here.
- [Conventions](docs/conventions.md): how the code is organised, named and checked.
- [Roadmap](docs/roadmap.md): the plan and the working rules.
- [Engine guide](docs/engine.md): build, run options, layout, tools, debug variables.
- [Deviations](docs/deviations.md) and [known bugs](docs/known-bugs.md): where we differ from the original, and the original's bugs we keep.
- [Formats](docs/formats/world.md), [the player](docs/player.md) and [levels](docs/levels.md): the specifications the code is checked against.

ZOMBI and ZombiU belong to Ubisoft. This project is not affiliated with or endorsed by Ubisoft.

---

### For contributors and AI assistants

If you are an AI assistant or want to contribute, read [CLAUDE.md](CLAUDE.md) first, then [docs/fidelity.md](docs/fidelity.md) and [docs/conventions.md](docs/conventions.md). In short: match the original, bugs included; no guessing (trace behaviour from the exe, the DLL or the data, and mark anything inferred `[I]`); follow the naming, structure and checking rules; keep game files out of the repository; and follow the commit and format rules there ([AGENTS.md](AGENTS.md) for other agents).
