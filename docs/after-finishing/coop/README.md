# ZOMBI Co-op

Play the campaign with up to four players including yourself.
This is a work in progress based on my decompilation of ZOMBI. It has a few "perks" over the original game:

  - Game now runs in 64-bit instead of 32-bit, as such the game can utilize more cores and RAM
  - Game renders with modern apis (Vulkan and Metal) rather than ancientass DirectX9

There might still be a few bugs, some of them were intentionally preserved, but some were also fixed from the original

# How to install

You need the **PC release of the game (Ubisoft Connect / Steam)**. You only need to copy the `Data` folder.

## Windows

1. Open the folder where Ubisoft Connect installed **ZOMBI**. If you use Steam instead, go to your Library, right-click **ZOMBI** and choose **Manage → Browse local files**.
2. Extract the Windows ZIP into a new folder.
3. Copy/Move the entire `Data` folder from your ZOMBI install into that folder, next to `ZOMBI.exe`.
4. Run `ZOMBI.exe`. Keep the DLLs and `resources` folder beside it.
5. Profit

## macOS

This build is for Apple silicon Macs.

1. Get the `Data` folder from your PC copy of ZOMBI (Ubisoft Connect / Steam). If it's on another computer, copy it to your Mac.
2. Unzip the macOS build and move the folder somewhere you want to keep it.
3. Put `Data` next to `ZOMBI.app`, outside the app.
4. Open `ZOMBI.app`. If the game asks for a folder, select `Data`.
5. Profit

## Before you play

Open **Co-op Campaign**. Make sure the **BUILD** number on the right matches with your friends.

Under **Settings** you can change:

- **Name** — Leave it on Auto for an automatic name (Player1/2/3/4). Your name change will apply whenever u join a lobby
- **Display Nametags** — Shows nametags above players' heads
- **Hide IP Address** — Censors ip addresses, useful if ur recording/streaming. Clicking still copies it to ur clipboard.
- **Debug Log** — Spits out a log with some info incase anything goes haywire

## Host a game

1. Choose **Host a Game** and start a new game or continue your save.
2. Invite your friends using one of the options below.
3. Once everyone's ready, press **Start**. Only the host can sleep to save the campaign.

The host can turn on **Cheats** in the lobby under **Settings**. Press **~** in game to open the console. Type `give ` and press **Tab** to list weapons, or try `give UMP45 25 100`. Cheats turn off when you leave.

## How to share

If you are on the same network as ur friends:

  - Use **Find LAN Games** to search for lobbies on ur network.
  - If your game doesn't show up, use **Copy LAN Address** and send them the result.

If you are using a private network (like Tailscale/Hamachi):

  - Share your address on that network followed by `:27960`, and give that to ur friends.

If you are port forwarding:

  - Forward **UDP port 27960** on your router to the host computer. (You can look this up since it may differ depending on wifi provider)
  - Afterwards, find your public IP (you can look this up by searching "What is my IP address?"), write it down followed by `:27960` and hand it to ur friends

## Join a game

Go to **Co-op Campaign → Join a Game**.

- **Find LAN Games** lists games on your local network.
- **Join by Address** lets you paste the address your host sent you with **Ctrl+V** on Windows or **Cmd+V** on Mac. Press **Enter** to connect.

## Known issues and bug reports

I've tested up to the church and circus area so anything after that may warrant unknown results.
Depending on ping/latency, you may either have a pleasent time playing or an absolute shitty time, still improving this.

For help or bug reports, message me on Discord (**flarglefingler**) or [open an issue on GitHub](https://github.com/flarglefingler/zombi-decomp/issues). Please include ur build number and any relevant info (such as where it occured, the log if it exists, what exactly happened, if you were hosting, etc)

If you turned on **Debug Log**, you'll find the logs here:

- **Windows** — Paste `%APPDATA%\zdecomp\logs` into File Explorer.
- **macOS** — In Finder, press **Cmd+Shift+G** and paste `~/Library/Logs/ZOMBI`.

Check logs for private details like IP addresses before sharing them.
