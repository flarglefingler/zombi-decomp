# ZOMBI Decompilation

A decompilation of the PC version of Ubisoft’s **ZOMBI**. Both the LyN engine and the game code were reverse engineered to run natively on Windows, Linux, and macOS.

## Play

You’ll need your own PC copy of ZOMBI. The game data isn’t included.

1. Download the build for your platform from [Releases](https://github.com/flarglefingler/zombi-decomp/releases) and extract it.
2. Launch `ZOMBI.exe` on Windows, `ZOMBI` on Linux, or `ZOMBI.app` on macOS.
3. Select the original game’s `Data` folder when prompted. Look for the folder containing the `.bfz` files.

You can also put `Data` next to the executable or app before launching to skip the prompt.

## Co-op

This branch adds experimental campaign co-op. Use matching builds from this branch on both computers. See the [playtest guide](docs/coop-playtest.md) for hosting and joining.

## Build

- [Windows](docs/build.md#windows)
- [Linux](docs/build.md#linux)
- [macOS](docs/build.md#macos)

Windows and Linux use Vulkan. macOS uses Metal by default, with Vulkan available through MoltenVK.

## Agents

AI agents should read [AGENTS.md](AGENTS.md) before making changes.
