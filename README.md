# ZOMBI Co-op

Co-op for the [ZOMBI decompilation](https://github.com/flarglefingler/zombi-decomp): play the campaign with up to four players, on Windows and macOS together.

This is experimental. It has been playtested up to the Church and Circus areas, so expect surprises after that. How well it plays also depends on everyone's ping.

## Play

Every player needs their own PC copy of ZOMBI (the game data isn't included) and **the same build** of this branch. The build number is shown in the **Co-op Campaign** menu.

1. Download the co-op build from [Releases](https://github.com/flarglefingler/zombi-decomp/releases), or [build it yourself](#build), and put it in a new folder.
2. Put the original game's `Data` folder next to `ZOMBI.exe` or `ZOMBI.app`.
3. Back up your saves, then start the game.

## Host

1. Go to **Co-op Campaign → Host a Game** and start a new game or continue a save.
2. Send your friends your address (below).
3. Press **Start** once everyone is in the lobby.

| You're playing | What to send |
|---|---|
| On the same network | Nothing: they can use **Find LAN Games**. If that fails, **Copy LAN Address** |
| Over a private network (Tailscale, Hamachi) | Your address on that network, then `:27960` |
| Over the internet | Forward **UDP port 27960** to your computer, then send your public IP and `:27960` |

Only give your public IP to people you trust.

## Join

Go to **Co-op Campaign → Join a Game**, then pick **Find LAN Games** or **Join by Address**.

If you drop out, join the same address again. The host can keep playing, and you come back next to them.

## Saving

Only the host can save, by sleeping. Each guest's survivor and items are saved on their own computer at the same time, so anything picked up since the last save can be lost if you leave.

## Something wrong?

Check the [known bugs](docs/coop-known-bugs.md) first, then [open an issue](https://github.com/flarglefingler/zombi-decomp/issues) with your build number, what happened and whether you were hosting. Turning on **Debug Log** in the co-op settings before you play helps a lot:

- **Windows:** `%APPDATA%\zdecomp\logs`
- **macOS:** `~/Library/Logs/ZOMBI`

Logs can contain IP addresses, so check them before posting.

The [player guide](docs/after-finishing/coop/README.md) has more detail, and [docs/after-finishing/coop.md](docs/after-finishing/coop.md) explains how co-op works inside.

## Build

- [Windows](docs/build.md#windows)
- [Linux](docs/build.md#linux)
- [macOS](docs/build.md#macos)

## Branches

- `enhancements`: the main branch, a polished version of the game
- `coop` (this one): co-op campaign
- `vr`: PCVR support
- `pc-base`: the finished decompilation the other branches build on, without any later enhancements

## Agents

AI agents should read [AGENTS.md](AGENTS.md) before making changes.

## License

The project's own code is under [GPL-3.0](LICENSE). That doesn't cover Ubisoft's names, logos, artwork or screenshots, or the components in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). This is an unofficial fan project, not affiliated with or endorsed by Ubisoft.
