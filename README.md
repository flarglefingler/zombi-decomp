# ZOMBI VR

PCVR support for the [ZOMBI decompilation](https://github.com/flarglefingler/zombi-decomp): the whole campaign in a headset, with your own hands. Swing the bat, aim down real sights, and pull the Prepper Pad off your hip to check the map.

This is experimental. It's built around Quest Touch controllers and has mostly been played on a Quest 2 connected to a Mac. Windows has had far less testing, and Linux VR hasn't been tried.

## What you need

- Your own PC copy of ZOMBI. The game data isn't included.
- A headset with Touch controllers. Others only work if your VR software maps them to Touch.
- **Windows:** SteamVR or Quest Link.
- **macOS:** [OXRSys](https://github.com/demonixis/OXRSys) on the Mac and the Quest, plus `adb` for playing over USB. On OXRSys 1.3.0, clicking the sticks (sprint and flashlight) does nothing, so use a newer version.

## Build

Follow the steps for [Windows](docs/build.md#windows) or [macOS](docs/build.md#macos) and add `-DZD_VR=ON` to the first `cmake` command. Use a build folder with no spaces in its path.

## Play

Connect the headset **before** you start the game. If it isn't found, the game opens in a normal window.

**Windows**

1. Put the game's `Data` folder next to `ZOMBI.exe`.
2. Start SteamVR or Quest Link.
3. Run `PLAY-VR.bat`. If you built the game yourself, set `ZD_VR=1` and run `ZOMBI.exe`.

**macOS**

Plug in the Quest, allow USB debugging, then run this with your own paths:

```sh
ZD_BUILD=<build folder> ZD_DATA=<Data folder> tools/play_vr.sh
```

VR keeps its own saves and settings when started this way.

## Controls

| Input | Action |
|---|---|
| Left stick | Move |
| Left stick click, while moving forward | Sprint |
| Right stick left / right | Turn |
| Right stick up / down | Switch weapon |
| Right stick click | Flashlight |
| Right trigger | Shoot, swing or throw |
| Left trigger (hold) | Scanner |
| Left grip (hold) | Hold your weapon with both hands |
| Right grip | Backpack |
| A / B | Use / second action |
| X / Y | Reload / scan |
| Menu button | Pause |

**Gestures**

- Swing your right hand to swing the bat, or make a throwing motion for grenades, molotovs and flares.
- Push both hands forward to shove.
- Turn both controllers over, backs of the hands together, to recenter and reset your height.

**Prepper Pad** (once you have it in the game)

- Hold the left grip at your left hip to grab it. Let go to put it back.
- Hold the right grip on its right edge to scan.
- Pull the **BACKPACK** tab down with your right finger to open the backpack, then tap or drag items. Push **BACK** up to close it.

**Menus**

- Point with the right controller and pull the trigger to click.
- The grips turn the inventory's pages, and B closes it.

## Something wrong?

[Open an issue](https://github.com/flarglefingler/zombi-decomp/issues) with your headset, the VR software you use and the newest log:

- **Windows:** `%APPDATA%\zdecomp\logs`
- **macOS:** `~/.cache/zdecomp/vr.log`

How VR works inside is in [docs/after-finishing/vr.md](docs/after-finishing/vr.md).

## Branches

- `enhancements`: the main branch, a polished version of the game
- `coop`: co-op campaign
- `vr` (this one): PCVR support
- `pc-base`: the finished decompilation the other branches build on, without any later enhancements

## Agents

AI agents should read [AGENTS.md](AGENTS.md) before making changes.

## License

The project's own code is under [GPL-3.0](LICENSE). That doesn't cover Ubisoft's names, logos, artwork or screenshots, or the components in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). This is an unofficial fan project, not affiliated with or endorsed by Ubisoft.
