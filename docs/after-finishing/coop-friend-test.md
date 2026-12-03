# A co-op test with a friend

How to play the co-op build with a friend on another Mac, and what to send back. The design and its state are in [coop.md](coop.md) (12.25 to 12.29); this page is the how-to.

## 1. The build

Both players run **the same build**: the menu shows its id under each co-op row ("Co-op build XXXXXXXX"), and a guest of another build is refused ("The host refused to let you in: …", with the reason). Any rebuild changes the id, so build once and send that copy.

- The host builds `ZOMBI.app` as usual (`cmake -S engine -B engine/build -G Ninja && ninja -C engine/build`).
- The copy sent **must not hold the game's files**: no `Contents/Resources/Data` inside the app (`ninja zombi_data` puts it there; delete it from the copy, or send a build that never ran that target). Zip the app (`ditto -c -k --keepParent ZOMBI.app ZOMBI-coop.zip`) and send the zip privately. Never send the game's Data, audio or videos.
- The friend's Mac should be like the host's (an Apple silicon Mac; the build is made for the host's architecture and macOS).
- The build is not notarised: on the friend's Mac, macOS will say it cannot check it. The friend opens it once with right-click → Open (or System Settings → Privacy & Security → Open Anyway).

## 2. The friend's own game data

Each player needs **their own copy** of the PC game's `Data` folder (ZOMBI on Steam, app 339230: the folder `Data` of the installed game, about 21 GB, from a PC install or Steam's own download of the Windows depot). The app finds it as [docs/engine.md](../engine.md) "The game data" says: a `Data` folder next to `ZOMBI.app` is the simplest; else the app asks for the folder at its first start and remembers it.

## 3. Host and join

1. Both start the game. Optional: **CO-OP CAMPAIGN → NAME** to type the name the others see (else `Player1`, `Player2`, ...).
2. **Both: CO-OP CAMPAIGN → CO-OP LOG: ON** (for the test's log, section 5).
3. The host: **CO-OP CAMPAIGN → HOST A GAME**, then its saved campaign (when it has one) or **NEW GAME**. The lobby page shows the address to give (COPY ADDRESS puts it on the clipboard).
4. The friend: **CO-OP CAMPAIGN → JOIN A GAME**. On the same network: **FIND GAMES ON THIS NETWORK** and Enter on the host's game (macOS asks once to allow the local network: allow it). Otherwise **JOIN BY ADDRESS**, then type (or paste with Cmd+V) the host's address (`192.168.1.20`, or `address:port` for another port than 27960), Enter. Both lobbies list the players.
5. The host chooses **START**: everyone loads the game (a guest plays a copy of the host's campaign in its own slot; its own campaign is never touched).

In play: **Y** opens the chat (Enter says it, Esc drops it). A pause menu is the player's own; the world stops only while everyone's is open. If the host leaves, the friend is sent back to the menu with the reason. Up to four players.

## 4. Over the internet

The session is **UDP on port 27960** (ENet). On one network (one house) the address the lobby shows works as it is. Across the internet, one of:

- **Tailscale** (simplest; free for personal use): both install Tailscale and join the same tailnet (the host shares its machine with the friend). The friend types the host's **Tailscale address** (`100.x.y.z`, from Tailscale's menu on the host's Mac), not the one the lobby shows. No router settings.
- **Port forwarding**: the host's router forwards **UDP 27960** to the host's Mac (its address on the home network, the one the lobby shows). The friend types the host's **public address** (what "what is my IP" shows on the host's network). Some providers (CGNAT) make this impossible; use Tailscale then.

macOS may ask the host whether ZOMBI may accept incoming connections: allow it (System Settings → Network → Firewall, if it was refused). A guest that cannot reach the host is told "The connection to the host was lost." once the attempt gives up.

## 5. What to report

With CO-OP LOG on, each player's game writes the session's lines into its log, in **`~/Library/Logs/ZOMBI`** (Finder: Go → Go to Folder…). After the test, each player sends:

- the newest `ZOMBI-….log` file(s) of that folder (both players' logs of the same session are what make a bug readable);
- after a crash: the same log (its last lines hold `fatal: crash: signal …` and the call stack), and the crash report macOS made (`~/Library/Logs/DiagnosticReports`, the newest `ZOMBI-….ips`);
- a few lines: what each one did, what each saw, roughly when (the game's clock: the log's times), and whether it happens again;
- the build id from the menu, and a screenshot or a short video when it is something seen.

Check the logs before sending them on: they hold the players' names and the addresses typed.
