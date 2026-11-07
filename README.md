<p align="center">
  <img src="data/github/logo.png" alt="ZOMBI" width="420">
  <br>
  <strong>— Decompilation —</strong>
</p>

A native reconstruction of **ZOMBI's LyN engine and game code** from the PC release. The engine is written in C++20, with the game code in a separate library behind the original ABI. The aim is to preserve how the game looks and plays while bringing it to modern platforms.

The current port runs on **macOS with Metal**. Other platforms are not supported yet.

![AI table coverage](https://img.shields.io/badge/AI_table-261%2F377_%2869.2%25%29-blue)
![DLL call-site coverage](https://img.shields.io/badge/DLL_call_sites-89.1%25-blue)

## Status

The current playthrough reaches the **ending cinematic**. Credits and the handoff to the final Tower mission are implemented; a complete start-to-finish run still awaits live verification. Combat, exploration, inventory, saves, rebirth and mission progression run; fidelity checks remain in progress.

The percentages above measure the reconstructed AI function table: **261 of the 377 functions called by the DLL**, covering **4,467 of 5,015 call sites**. They are not an estimate of overall game completion.

<table>
  <tr>
    <td width="50%"><img src="data/github/nightmare.jpg" alt="Escaping the infected in Nightmare" width="480"></td>
    <td width="50%"><img src="data/github/safehouse.jpg" alt="The Safe House and Prepper Pad minimap" width="480"></td>
  </tr>
  <tr><td align="center">Nightmare</td><td align="center">Safe House</td></tr>
</table>

## Build and play

You need macOS, Xcode Command Line Tools, CMake, Ninja, and your own PC copy of ZOMBI. SDL3 and the Bink decoder's FFmpeg libraries are fetched at pinned versions during the first build.

```sh
cmake -S engine -B engine/build -G Ninja
cmake --build engine/build -j 2
open engine/build/ZOMBI.app
```

Choose your installation's **Data** folder when prompted. The app remembers it. Your saves and settings go in `~/Library/Application Support/zdecomp`.

For other data-folder options, developer tools and troubleshooting, see [the engine guide](docs/engine.md).

## Development

Behavior is traced from the original binaries and data, with evidence recorded in the source and [technical docs](docs/roadmap.md). Known original bugs and remaining differences are tracked separately.

**Contributors and coding agents: start with [AGENTS.md](AGENTS.md).**

No game archives, videos or audio are distributed with this project. You must supply your own installation. ZOMBI and ZombiU belong to Ubisoft; this project is not affiliated with or endorsed by Ubisoft.
