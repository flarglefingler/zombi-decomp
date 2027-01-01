# ZOMBI Decompilation

A decompilation of the PC version of Ubisoft’s **ZOMBI**. Both the LyN engine and the game code were reverse engineered to run natively on Windows, Linux, and macOS.

## Play

You’ll need your own PC copy of ZOMBI. The game data isn’t included.

1. Download the build for your platform from [Releases](https://github.com/flarglefingler/zombi-decomp/releases) and extract it.
2. Launch `ZOMBI.exe` on Windows, `ZOMBI` on Linux, or `ZOMBI.app` on macOS.
3. Select the original game’s `Data` folder when prompted. Look for the folder containing the `.bfz` files.

You can also put `Data` next to the executable or app before launching to skip the prompt.

## Report a problem

Found a bug? [Open an issue](https://github.com/flarglefingler/zombi-decomp/issues) on GitHub. Say what happened, where in the game it was and which system you play on.

## Build

- [Windows](docs/build.md#windows)
- [Linux](docs/build.md#linux)
- [macOS](docs/build.md#macos)

Windows and Linux use Vulkan. macOS uses Metal by default, with Vulkan available through MoltenVK.

## Branches

- `enhancements`: the main branch, a polished version of the game
- `coop`: co-op campaign
- `vr`: PCVR support
- `pc-base`: the finished decompilation the other branches build on, without any later enhancements

## Agents

AI agents should read [AGENTS.md](AGENTS.md) before making changes.

## License

The project's own code is under [GPL-3.0](LICENSE). That doesn't cover Ubisoft's names, logos, artwork or screenshots, or the components in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). This is an unofficial fan project, not affiliated with or endorsed by Ubisoft.
