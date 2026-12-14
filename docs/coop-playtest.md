# Co-op playtest

See [Co-op known bugs](coop-known-bugs.md) for open playtest reports.

Use the matching co-op builds on both computers. Check the build number in **Co-op Campaign**. Each player needs their own PC game data. Extract the whole package, launch ZOMBI and select the retail Data folder.

Back up existing saves before starting a new game. The host uses campaign slot 0 and the guest uses slot 2.

1. On the Mac, choose **Co-op Campaign → Host a Game → New Game**. Wait in the lobby.
2. On Windows, choose **Co-op Campaign → Join a Game → Join by Address**. Enter the Mac's IPv4 address and port.
3. Once both names appear, the host selects **Start**.

On the same LAN, use **Copy Address** on the host. For separate networks, connect both computers to the same private VPN and use the Mac's VPN IPv4 address with port 27960 (for example, `100.64.0.5:27960`). Allow ZOMBI to receive UDP on that network. The lobby uses a direct connection with no relay.

For stress testing, switch **Co-op Log** on for both players before hosting or joining. If something breaks, keep both logs and note what each player was doing.

- macOS logs are in `~/Library/Logs/ZOMBI`.
- Windows logs are in `%APPDATA%\zdecomp\logs`.
