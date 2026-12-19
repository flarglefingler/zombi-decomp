# ZOMBI Co-op

Play the campaign with up to four survivors, including the host. You can join a friend mid-game or reconnect if you drop out.

This is a work in progress based on my decompilation of ZOMBI. It runs in 64-bit, uses Vulkan on Windows and Metal on macOS, and fixes a few bugs from the original game.

**Everyone needs their own copy of ZOMBI on Steam.** The game files aren't included.

## Windows

1. In your Steam Library, right-click **ZOMBI** and choose **Manage → Browse local files**.
2. Extract the Windows ZIP into a new folder.
3. Copy the entire `Data` folder from the Steam install into that folder, next to `ZOMBI.exe`.
4. Run `ZOMBI.exe`. Keep the DLLs and `resources` folder beside it.

You can leave your Steam install as it is.

## macOS

This build is for Apple silicon Macs.

1. Get the `Data` folder from your Steam copy of the Windows game. If it's on another computer, copy it to your Mac.
2. Unzip the macOS build and move the folder somewhere you want to keep it.
3. Put `Data` next to `ZOMBI.app`, outside the app.
4. Open `ZOMBI.app`. If the game asks for a folder, select `Data`.

## Before you play

Open **Co-op Campaign**. Compare the **BUILD** number on the right with your friends. Everyone needs the same number, even across Windows and macOS.

Under **Settings** you can change:

- **Name** — Leave it on Auto for Player1, Player2, Player3 or Player4. If you're already in a lobby, changes apply next time you join or host.
- **Display Nametags** — Show names above other survivors. On by default.
- **Hide IP Address** — Mask addresses on screen. Turn this on before streaming or recording. Copy still puts the real address on your clipboard.
- **Debug Log** — Record extra details about your session to help track down bugs.

## Host a game

1. Choose **Host a Game** and start a new game or continue your save.
2. Invite your friends using one of the options below.
3. Once everyone's ready, press **Start**. Only the host can sleep to save the campaign.

| Where you're playing | What to share |
| --- | --- |
| Same home network | Friends can use **Find LAN Games**. If your game doesn't show up, use **Copy LAN Address** and send them the result. |
| Private network like Tailscale | Share the host's address on that network, followed by `:27960`. |
| Internet with port forwarding | Forward **UDP port 27960** on your router to the host computer. Share your public IPv4 address followed by `:27960` privately with your friends. |

An address like `192.168.1.20:27960` only works on your local network. **Copy LAN Address** won't give you your public IP.

## Join a game

Go to **Co-op Campaign → Join a Game**.

- **Find LAN Games** lists games on your local network.
- **Join by Address** lets you paste the address your host sent you with **Ctrl+V** on Windows or **Cmd+V** on Mac. Press **Enter** to connect.

If you disconnect, join the same game again.

## In the lobby

- **Appearance** lets you choose your first survivor's gender and profession for a new campaign. Select **Profession** to see the list. Continued saves keep your survivor.
- **Chat** works in the lobby and in-game. Press **Y** to type, **Enter** to send or **Esc** to cancel. Use **Page Up** and **Page Down** while typing to read older messages.

## Known issues and bug reports

I've tested up to the church and circus area. The ending is still untested. A slow connection to the host can cause delays or make things look different on each player's screen.

For help or bug reports, message **flarglefingler** on Discord. Include your build number, whether you were hosting or joining, where you were and what happened.

If you turned on **Debug Log**, you'll find the logs here:

- **Windows** — Paste `%APPDATA%\zdecomp\logs` into File Explorer.
- **macOS** — In Finder, press **Cmd+Shift+G** and paste `~/Library/Logs/ZOMBI`.

Check logs for private details like IP addresses before sharing them.
