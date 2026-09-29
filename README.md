# zombi-decomp

Research, tooling and an eventual native reimplementation of **ZOMBI / ZombiU** (Ubisoft, 2012), which runs on the LyN engine.

The goal is code that behaves the same as the original, not a byte-for-byte matching decompilation. The engine layer (renderer, audio, input, file IO) gets reimplemented with cross-platform libraries. The game logic is recovered from the original gamecode DLL.

## Status

Early research. See [docs/recon.md](docs/recon.md) for what's known so far.

## Ground rules

- **No game files in this repo.** You need your own copy of the game. Put it under `references/`, which git ignores.
- **No leaked Ubisoft source code or scripts.** Everything here comes from analyzing the retail game.
- **It has to look and feel like ZOMBI.** Reimplement first, fix bugs later. See [docs/fidelity.md](docs/fidelity.md).

## Setup

```bash
python3 -m venv .venv
.venv/bin/pip install -r requirements.txt
```

## Engine

A native macOS engine (C++20 + Metal) lives in `engine/`. For now it's a level viewer. See [docs/engine.md](docs/engine.md).

```bash
cmake -S engine -B engine/build -G Ninja && ninja -C engine/build
engine/build/zd_viewer --map "/SafeHouse_Room/MAP_Topo/"
```

## Tools

| Tool | What it does |
|---|---|
| `tools/abi_map.py` | Builds `data/abi_map.csv`, which maps every engine function the gamecode can call (index, name, exe address, number of call sites) |

```bash
.venv/bin/python tools/abi_map.py references/app_339230/depot_339231 data/abi_map.csv
```

## Related

- [ZOMBI-Manager](https://github.com/flarglefingler/ZOMBI-Manager): BFZ archive browser and Blender importer
