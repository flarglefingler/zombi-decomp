# A co-op campaign

[README.md](README.md) has this folder's rules. First written by the user and Claude on 2026-10-17; **phase 0 (the audit, the original's own hooks, the settled questions and the build order) was done on 2026-11-30** and is sections 3, 10, 11 and 12 below. Step C1 (slots) is not started; **step C2 (the transport) is built (section 12)**.

## 1. The idea (the user's)

Friends play the campaign together:
- the host starts a new game or one of their saves, and the others join;
- the game plays as it usually does, except that more than one survivor is in it;
- every player is a made survivor, with no fixed cast;
- each player's loot and Safe House chest are their own, and dropping items for each other still works.

**Scope:**
- A LAN, or the internet through Tailscale, which makes a friend's Mac look like it's on the LAN.
- Friends only, with no public servers. So there is no anti-cheat, and each player's machine is trusted for its own player.
- macOS only (the friend has a Mac). Every player needs a Mac and their own copy of ZOMBI's data (the same retail depot; the handshake checks it, 5.4).
- Designed for four slots (the original's number), tested with two.

## 2. Where it lives, and how it stays mergeable

- **Branch `coop`, cut from `enhancements` (2026-11-30).** `pc-base` stays the frozen faithful line and `enhancements` carries every other post-faithful change. Co-op breaks fidelity on purpose, so it never goes back: `enhancements` is merged into `coop` (`git merge enhancements`, never a rebase), the other way never. `coop` is not pushed until the user says so.
- **Off unless a session is active.** Every change to single-player behaviour sits behind `Coop::active()` (one global predicate, false until a session starts). A single-player run on `coop` must stay **identical** to `enhancements`: the regress baselines come out unchanged, and a step that rewrites code without a behaviour change (step C1) is also judged by `tools/regress.sh` (full) and the object-code fingerprint where it applies.
- **New code in its own places, so merges only collide on the seams:**

| What | Where | Why there |
|---|---|---|
| The transport, the session, discovery (bytes in, bytes out, no game knowledge) | a `Network` folder in `Host` (`Host::Network`), one OS-neutral library (ENet) and `MacOS/` for Bonjour | the original has no network code of its own to mirror (3.4); the host is where ours goes |
| The boundary the gamecode uses to reach the session | a new header in `Abi` (`Coop`): an interface `coop::Session` (is a session on, am I the host, my player, the peers, `send` and `poll` on channels) | the gamecode may reach the engine and host only through `Abi/` ([../conventions.md](../conventions.md) 2); a stand-in, so its rows in `docs/names.csv` say `invented` |
| What the game replicates and how (zombie puppets, doors, loot, events, the remote players' bodies) | a `Coop` folder in `Rabbids` (namespace `Rabbids`, family README) | game concepts stay with the gamecode; one folder is the merge surface |
| The loopback and bot harness, the check scripts | `Host/Tools/Play/` options (`--coop-*`) and the `coop_*` check scripts under `tools/` | next to the player tool, with its own regress cases `coop_*` |

- **Seams in existing files are small and named.** Each step below lists the existing files it touches; the **merge ledger** (section 13) is kept up to date as steps land, so a merge from `enhancements` can be checked file by file. No unrelated reformat, rename or move.
- **Rules that apply as everywhere:** names per [../conventions.md](../conventions.md) 4 with a row in `docs/names.csv` (`python3 tools/cleanup_names.py sort`, then `validate`); every `ZD_*` variable in `Gear/Logging/DebugSwitchTable.cpp` and [../debug_switches.md](../debug_switches.md) (`python3 tools/debug_switches.py check`); each deliberate difference a row of [../deviations.md](../deviations.md), numbers **T500 to T599 reserved for co-op**; `tools/format.sh` on changed files; docs in the same commit. A run of the game always inlines `ZD_SAVE_DIR` and `ZD_CONFIG_DIR` (a session's own save folders for the guest too).
- **Stay out of `Host/Render`.** Co-op needs no renderer change (each machine draws its own player's view); the other agent's Vulkan backend owns it.

## 3. What the original gives us

Phase 0 read the DLL and the exe in Ghidra and counted the port's sites (2026-11-30; the full notes are [coop/original-hooks.md](coop/original-hooks.md) and [coop/audit-gamecode.md](coop/audit-gamecode.md); the numbers are in section 10).

### 3.1 The original already has four player slots [V]

- `rabbids::PlayerManager` holds **four slots** (`+0x10C4 + 8·i` active, `+0x10C8 + 8·i` the `Player`, the live count `+0x10E4`). A `Player` has its own controller (`+0x34`), cameras (`+0x38`, `+0x3C`), main view (`+0x40`), actor (`+0x44`), pad (`+0x2C`) and a **role** (`+0x18`: 0 survivor, 1 commander).
- Every lookup the gamecode needs exists in the DLL: by slot (`0x102DBCF0`, `0x102DB320`), by controller (`0x102DB210`), by actor object (`0x102DB250`), by view (`0x102DB290`), **the nearest player** (`0x102DB110`), all players (`0x102DB580`), all survivors (`0x102DB610`, `0x102DB660`), the free-slot allocator (`0x102DA610`), the adder (`0x102DC630(role, pad, type, flag)`, called by `0x1019CDE0` for the multiplayer branch: a survivor on a pad, a commander on the GamePad). `InteractiveObjectsManager` keeps a selection per player, `ActorDetector` perceives every survivor, `CheckPoint` loops the slots, the views manager lays out up to two survivors (`0x102DFE30`), the explosions shake every player's camera.
- **Our port collapses all of it to slot 0**: `PlayerManager::slot(i)` is `&player_` for `i == 0`, and the manager, the controller and slot 0 are one object. Widening that is the first code step (C1), and it needs no invention.

### 3.2 What the original's multiplayer was [V]

It was the Wii U's asymmetric mode (one "King of Zombies" commander on the GamePad against up to two survivors): `GF+0x84` bit 6 (`GameFlow::kFlagMultiplayer`), `rabbids_save::Versus`, the HUD_ASYMETRIC and HUD_COMMANDER movies, the `Versus`/RTS classes. **Not usable as co-op.** About 50 DLL functions read bit 6 (31 branches in 20 of our files) and every one of them turns a campaign feature off: missions (`MissionManager.cpp:449, 837`), the death and rebirth bookkeeping, `PlayerZombieSpawner`, the cadavers' auto-death, the pause rule, the HUD's mask. **Co-op never sets bit 6**; it has its own predicate (`Coop::active()`, and "more than one survivor" = the live count).

### 3.3 `0x102DBC80`, `0x102D9470` and `m_ForceUseNetworkPlayer` are not network code [V]

The first two are the new-character preview (the DNA pick by the save's character index, the cinematic survivor `CinePj_Survivor`), and the flag only means "make the survivor through the entity manager's request" (a `MapOverwriter` sets it in the campaign). The comment in `PlayerManager.h` that calls them "the network players' part" is a misnomer, to be corrected in step C1.

### 3.4 The real network hooks, all stubs on PC [V]

- `rabbids::NetworkManager` (`0x102D5B20`, `m_NetworkEnabled`, `m_SessionName`) drives the DLL's `gamenet::Interface` (global `0x1035C304`). In the exe that interface is a **null object** (vtable `0x00C8FDC0`: most slots return nothing or a constant), so every "am I the session master" test (`0x102D5830`) is true.
- The model it shows is the one this plan chose: **the session master owns the world**. The DLL gates on it: the entity manager's request pump (`0x102A71F0`), the entity's own spawning (`0x1025CAA0`), `PlayerZombieSpawner` (`0x10237D60`, "outside network games"), the AI manager's "think" (`0x1029FF80`). Entities carry a 64-bit network id in their handle (`0x102A6C50`, `0x102A6CC0`, `0x102A7310`), and every object made by the entity manager is registered with the net layer (`0x102A6A60`).
- The exe's own `REP_*` natives (replication master/slave, dead reckoning: 21 slots) are empty stubs with **no caller in the DLL**; its Winsock start (`0x58FDB0`) opens no socket; its UbiServices stack is accounts and leaderboards. None of it carries over.
- **Use of this:** `gamenet::Interface` becomes a real class of ours behind the `Abi` Coop header, so the DLL's own master tests (`0x102D5830` and its eight readers) work unchanged and the gamecode's seam is the one the original already drew. The sync protocol itself is ours; `REP_*` stays a vocabulary.

### 3.5 Other facts that shape the plan

- **The gamecode assumes one player in the data, not only in the code.** The 93 `rabbids::DynLoading` objects (92 `Test_PivotInBV`) test "player 0" in a zone (`TriggerTestObjects.cpp:882` reads the data's player index; key 0 and 1 exist in the data). One edit covers all 92: key 0 means "any live player".
- **One area is loaded at a time**: a level state is a `.wog` of many worlds; an area change drops what the new state doesn't name ([../gameplay/flow/streaming.md](../gameplay/flow/streaming.md) 1, 4). The Safe House is one of those states, and dying reloads it for the whole session (`GameFlowDeath.cpp`, the flow's death state `0x1B`).
- **The next survivor is a cyclic walk, not random** (`0x102D8FB0`: `(index + 1) % count`, skipping a used non-reusable entry; only the body picks draw from the DLL's own generator). A survivor per joining player needs a new selector over the same records (section 11, question 1).
- **The dead survivor's zombie** (`PlayerZombieSpawner`) runs "outside network games" in the DLL and is one record (`SaveManager::lastZombie_`) today.
- **The pause stops the world** (the flow's pause state `0x15` pauses the world and SLib's level 0) and **losing the window's focus pauses** ([../gameplay/flow/front_end.md](../gameplay/flow/front_end.md) 6): neither can stay in a session, or one player's pause freezes the others.
- **There is a cinematic rule for several players**: `0x10288D00` (mirrored) lets the pause come always in multiplayer, and a cinematic event has a `hidePlayers` flag.
- **The data has no third-person walk animations for the player** (the user). The third-person body `HumanPuppetThird` exists for the backpack's kneel, the death and the grabs' kills, with an aiming IK (`HumanPuppetThirdIK.cpp`).
- **The menu machine has a multiplayer state** `0x21` (`0x101AF790`) that nothing on PC reaches ([../gameplay/flow/front_end.md](../gameplay/flow/front_end.md)).

## 4. The model: every machine's own player is slot 0

The decision that keeps the diff small (phase 0; evidence in 10).

- **On every machine, the local survivor is slot 0**: its controller, camera, HUD, GamePad, minimap, inventory and save are exactly today's single-player code. The 134 `DRCManager` sites, the 73 `gameHud()` sites, the input, the sound listener and the pad stay untouched, and so does a single-player run.
- **The other players are slots 1 to 3** with `Player::remote` set: they have no controller and no camera of their own, and their actor is a body fed by the net (guest-authoritative movement, 5.1). A table maps the session's player id to the local slot (the host's slot 0 is the guest's slot 1, and so on); messages carry the session's id, never the slot.
- **The world rules run on the host only**, over all slots: zombie targets, triggers, streaming, damage, missions, doors. These are the 61 hard-wired player-0 sites (the real work, section 10). On a guest they are off; what the guest runs is its own player and puppets of everything else.
- **A remote body is a `PlayableActor`**: the zombies' grabs, damage and detection cast their target to it (`ZombieGrabs.cpp`, `ActorDetector.cpp`, the type test `kEntityTypePlayer`), and the DLL itself makes a slot's actor as a copy of `PC_Actor.obj` through the entity manager (`0x102D93A0`). Its controller and HUD parts are inert on a remote one.
- **A bot is a remote player fed by a script.** The same remote-body code takes its state from a recorded trajectory instead of the net, so the whole host-side rule set can be tested in one process, with no network (section 12, tests).

## 5. The network: a listen server

The host plays the game normally, with no lag of its own. Guests send what they do and receive the world. Lockstep was considered and dropped: it would have been cheaper to build, because only inputs travel, but every player would feel the slowest player's lag, and the gamecode's own random generator and the physics are not built to replay identically on two machines.

### 5.1 Who owns what

- **The host** owns everything that matters to the game: zombies, doors, items, missions, physics, explosions and fire, the save's mission progress. It is the session master (3.4).
- **Each guest** owns its own player's movement, camera, aim and **inventory** (5.3, section 7). It moves at once on its own screen and sends its state many times a second; the host trusts it (friends only), so there is no correct-and-rewind code.
- **On a guest, everything else is a puppet**: the zombies' and objects' AI is off, and they take place and animation from the host's updates. The guest still runs its physics for its own body and the cosmetic world.
- **Purely cosmetic systems run locally on every machine, unsynced:** flickering lights, weather, particles, ambient animals.

### 5.2 What travels

- **State updates, about 20 a second, unreliable, per entity id:** position, facing, the playing action and its time, for each zombie and moving object; never bones. The guest plays the same animation itself, so footsteps and animation effects come out locally. A lost packet doesn't matter, the next replaces it.
- **Events, reliable:** doors and items, damage, grabs and explosions, objectives, cinematics and dialogue lines, spawns and destruction (one entity-creation choke point: the entity manager's request queue, 3.4).
- **The session's start:** the host's save snapshot (the same bytes a save writes) and the state to load; the guest loads it as a continue with its own player block (5.3).
- **Bandwidth:** a few dozen zombies come to a few tens of KB a second.

### 5.3 Joining and saves

- **Joining happens at a save.** The host loads a save or starts a new game, and on a join sends the snapshot (campaign progress and world records); the guest enters the game through the normal continue path, from a profile built from that snapshot plus **its own player block** (its inventory, chest and survivor, kept in the guest's own file beside the campaign's id, so the guest plays the next session with its own gear). The on-disk save format is the original's and is not changed: the per-player block is a second file ([../gameplay/flow/saves.md](../gameplay/flow/saves.md)).
- **If the host quits, the session ends.** Guests go back to the menu with their own block as at their last save.

### 5.4 The plumbing (as built in step C2)

Everything below is in `engine/src/Host/Network` ([its README](../../engine/src/Host/Network/README.md)) and builds with no engine and no gamecode: `Network.cmake` makes the library `zd_network`, `Host/Tools/Net` the test tool `zd_net_test` ([../engine.md](../engine.md), the tools). The net layer is new, not a deviation from the original (it has no network code to mirror, 3.4), so it has no row in `deviations.md`.

- **Transport: ENet 1.3.18** (MIT, UDP, reliable and unreliable channels; the newest 1.3.x tag, `lsalzman/enet` has no GitHub releases, only tags). Fetched like SDL3 by `Network.cmake` (`FetchContent`, the tag archive `https://github.com/lsalzman/enet/archive/refs/tags/v1.3.18.tar.gz`, `URL_HASH SHA256=28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd`, computed by us on two downloads); built statically into the build directory, nothing installed; `THIRD_PARTY_NOTICES.md` has its MIT notice.
  - `Transport` is the abstract pipe (`listen`, `connect`, `disconnect`, `send(peer, channel, bytes, reliable)`, `poll(events)`, `peerStatistics`), with three channels: 0 control (reliable, ordered: the session's own), 1 events (reliable, ordered) and 2 state (unreliable). Statistics per peer: round trip and its variance, loss, bytes and packets each way.
  - **ENet's packet throttle is turned off** (`enet_peer_throttle_configure(..., deceleration 0)`): left on, ENet drops unreliable packets when its round-trip estimate rises, which a frame loop's polling does on loopback (8 of 200 states lost in the first two-process run, for no reason a loss counter could give). A state update is small and a lost one costs nothing, but a throttled one would make a measured loss meaningless.
- **The simulated link** (`SimulatedLink`) wraps any transport: fixed latency, jitter, loss and duplication from a **seed** and an **explicit tick counter** (`setTick`/`advance`, one tick a frame; never wall time). Four draws of a splitmix64 generator per send, so the dropped packets are a function of the seed and the order of sends alone. Unreliable packets are dropped, delayed and swapped; a reliable one is never dropped or reordered (a "lost" one waits two round trips and holds back its channel, as a reliable ordered stream does); a disconnect leaves after the data before it. It delays what its own side sends: a two-way link wraps both ends. Repeatability: the same seed gives the same delivery tick for tick (a hash of every delivery, `sim_same_seed_same_run`) and the same dropped set (the drop hash, equal in two real two-process runs); another seed gives another. The test lockstep of 5.7 (`ZD_COOP_TEST_LOCKSTEP`) is **not built here**: the tick counter is its clock, and the barrier and its switch belong to the game's integration (C3), which is what reads a switch (the table and `debug_switches.md` are untouched by C2).
- **`LoopbackTransport`** is the in-memory pair (a `LoopbackNetwork` shared by any number of ends) the unit checks use.
- **The session** (`Session`) is over any transport: `host(port)`, `join(address:port)` (Tailscale and LAN are just addresses), `leave()`, `update(nowMilliseconds, events)` on a clock the caller owns, `send(player, channel, bytes, reliable)` and `sendToAll`. Up to four players: the host is **player 0**, each guest takes the lowest free id from 1; guests talk to the host only, and the host relays what it chooses. **The handshake** is a `Hello` (protocol version first, then build id, a **32-byte data fingerprint the caller supplies** and the player's name) answered by a `Welcome` (the guest's id and everyone in) or a `Refuse` with a **reason code and a text**: `ProtocolVersion` (said before the rest of `Hello` is read), `DataFingerprint` (the text gives the first four bytes of both), `BuildMismatch` (the host may turn that check off), `SessionFull`. The others get `PlayerJoined` and `PlayerLeft`; a guest `Leave`s, the host sends `HostQuit` and the guests end. A peer that connects and never says `Hello` is dropped after 5 s, a join with no answer ends after 10 s. **Which bytes make the fingerprint** (the Data folder's archive list and sizes, 5.4's first plan) is the integration's to decide: C2 only compares what it is given.
- **The framing** (`Message`): a five-byte header (type, a little-endian length) and a bounded reader and writer (a packet over 1 MiB, a string over 255 bytes, a length that does not match, an unread tail, a read past the end: refused). The session treats a malformed packet, a name with control characters, a second `Hello` or a packet at the wrong time as a protocol violation: the peer is disconnected and nothing it said is used. Checked with 20,000 random packets, 500 strangers sending the host garbage and mutated `Hello`s, and 300 hosts sending a guest garbage.
- **Finding a game on a LAN: Bonjour** (`Discovery` is the interface; `MacOS/BonjourDiscovery` is `dns_sd`, built into macOS; `FakeDiscovery` is for tests): the host announces a `_zombi-coop._udp` service (the transport is UDP) with its port and a short text record, a guest browses, resolves each service to an IPv4 address and gets `Found` and `Lost` events. Checked on this Mac with `zd_net_test --bonjour` (a service found with its port and text and lost when withdrawn; not in the regress case, which stays on loopback). A packaged `.app` on macOS 15 and later also needs `NSBonjourServices` and `NSLocalNetworkUsageDescription` in its Info.plist (C11).
- **The gamecode's side** is `Abi/Coop.h` (`coop::Session`: is a session on, am I the host, my player id, the peers, `send` and `poll` on the channels, the clock; `coop::NoSession` for single player), header-only and **not wired into `Abi/Library.h`**: C3 does that and writes the adapter from `Host::Network::Session` to it.
- **The macOS firewall** asks once to allow incoming connections for an unsigned app; the host has to accept it. Noted for the user's first real test.
- **Over the internet:** Tailscale only. Our port has no Steam app id of its own; invites through a service come last, if ever, behind the `Abi` Coop header.

### 5.5 Smoothing and hits

- A guest shows everyone else about 100 ms in the past and interpolates between the last two updates; if updates stop for a moment it extrapolates briefly; a puppet far off snaps.
- **A guest decides its own hits** (what is under its crosshair or bat) and sends "zombie 12, head, this much damage"; the host applies it. The guest's blood and sound play at once; the zombie's reaction arrives one round trip later (about 1 ms on a LAN, 30 to 80 ms over the internet).
- **Grabs:** the host decides a bite, then the guest's camera binds to the zombie, which must snap to the host's exact pose. Ragdolls run on each machine and settle where the host's ended, because the dropped bag lands there.

### 5.6 The frame

The render thread (2026-11-30) changed nothing for co-op: the network's receive runs at the start of the frame (`PlayerSession::frameStart`, before the object pass) and its send at the end (`frameEnd`); the draw works on the submitted frame as today. The window's default is the threaded draw; headless runs are the synchronous order.

### 5.7 Testing without a second Mac

Two processes on one Mac cannot be one process (the gamecode has singletons: `PlayerManager::instance()`, `Universe::instance()`, `GameFlow::instance()`), so the harness is **two processes over loopback**:

- **Headless host and headless guest**, each `ZOMBI --headless` with `--coop-host` or `--coop-join`, scripted input (`InputScript`) and the dev console (`--console FRAME,TEXT`), printing coded check lines that the `coop_*` check scripts under `tools/` read (the output contract applies).
- **A deterministic test clock** (`ZD_COOP_TEST_LOCKSTEP`, test-only, never in play): both processes step their frames against a per-frame barrier on a reliable test channel and the transport's **simulated latency, jitter and loss** are driven by the frame counter, so a run is repeatable. This is the old "regress runs a host and a guest" idea, made explicit.
- **Bots** (section 4) test the host's rules in one process, no network at all.
- **Two windows on one Mac** (a host and a guest window, loopback) are the manual look at the feel, with the user watching; the friend's Mac is the final check (section 12, "only the user and a friend").

## 6. Areas, death and the Safe House

- **Area changes and cinematics wait for everyone.** A door that loads an area, a lift or a cinematic needs every player nearby (an "all present" test replaces the single-player trigger; the original's `SynchroLoading` and `ShortcutLoading` start from one door). The engine keeps one area loaded, so all players must be in it. A streaming trigger (`DynLoading`) fires for any player.
- **A player who dies:**
  1. The others see the body drop as a ragdoll. Later it gets up as a zombie carrying that player's bag, the game's own `PlayerZombieSpawner` (3.5), one record **per player** instead of one for the campaign.
  2. The dead player gets the game's death screen, then is reborn as a new survivor (7.1).
  3. **Two builds of this, in order** (section 11, question 2): **C9a**, the dead player is reborn at the area's entrance or its last bed with the rebirth rules' own state, without visiting the Safe House and with no loading screen (their chest is out of reach until the group is in the Safe House); **C9b**, the Safe House as a second loaded state beside the area (small, no zombies), the game's real rebirth for the one player.
- **If every player is dead,** the original's path runs for everyone: the flow's death state and the rebirth loading (`GameFlowDeath.cpp`), which replace the whole session. The flow's death event (`0x15`) is gated on "no live survivor is left".
- **Beds** save the game for all players and revive anyone down, with no cinematic.
- **Check first (C9b only):** whether the Safe House's coordinates overlap other areas' (shifted when it loads if they do); which Safe House scripts assume they are the only area loaded (`rabbids::MapOverwriter`'s map id and priority, the Prepper, the music); that each player's screen uses the lighting, weather and post-process of the area its own camera is in.
- **Pause and focus:** in a session the pause menu opens over a running world (no world pause, no SLib pause), and losing the window's focus does not pause (a deviation, T500).

## 7. Each player's things

- **Each player keeps their own inventory, chest and survivor in their own player block** (5.3). The host's save holds the mission progress and the world.
- **World loot is per player:** an item one player takes stays there for the others (a per-player "taken" set on the host, keyed by the world record). A loot container's contents are decided by the host and given to the guest's own inventory.
- **Dropped items are shared,** so players can hand things over (they are ordinary world items made through the entity manager).
- **Missions stay campaign-wide on the host.** An item objective counts when *any* player holds the item (`MissionManager.cpp:432, 732`). Difficulty scaling with the player count is left out (11).

### 7.1 Survivors

The original's pick is cyclic (3.5). For co-op, a joining player gets **a random unused survivor record** (a new selector over the same name database and the same body draw, deviation T501), so no two players look the same; the host's own survivor is the campaign's. A dead player's rebirth still uses the original's walk from their own last record.

## 8. The other players' bodies

The data has no third-person walk for the player (3.5), so the bodies are built from what exists:

- **The skeleton and looks are already there.** The game dresses a body in a survivor's clothes and head (`HumanPuppetThird`, the dead survivor's zombie), so every survivor look fits that skeleton.
- **The legs are procedural:** a handful of key poses blended by speed and direction, with IK placing the feet (Overgrowth's approach, David Rosen, "An Indie Approach to Procedural Animation", GDC 2014).
- **The arms come from the first-person animations, through IK:** take only where the hands and the weapon are relative to the camera, and solve normal arms on a normal body. The spine and head follow the player's aim; the first-person clips' bent heads and torsos are never used. The third-person puppet's aiming IK is the starting point.
- **Deaths are ragdolls.** The engine has them.
- **Motion capture can replace the stiffest parts later** (needs the mount layer and glTF, [modding-suite.md](modding-suite.md)); co-op doesn't wait for it.
- The first version (C3) is a capsule with the third-person body standing and sliding, no animation; the bodies are step C8.

## 9. The interface

- **Name tags.** On the Wii U, friends' zombies, John Doe and your previous survivor showed a tag over the head: the name in white with short red lines either side, and a smaller "Score N" underneath (the user's screenshot, 2026-10-17). The former survivor's HUD part is mirrored (2026-11-13) but no shipped HUD movie draws it ([../gameplay/zombie_actor_fields.md](../gameplay/zombie_actor_fields.md) 6.7), so players get a tag built to the same look; the score line can show the `ScoreManager`'s live score.
- **The minimap and the macro map** show the other players as sonar entries (`SonarActor`, always detectable, the minimap's own icon frame for "another", [../gameplay/minimap.md](../gameplay/minimap.md) 3): a remote body registers one (deviation T502, [I]). The GamePad's other applications stay the local player's.
- **The menu is code-driven [V]**: the gamecode builds each menu page as a list of rows, each a text id, an action and a description, and the HUD_MENU movie draws whatever list it is given ([../gameplay/flow/front_end.md](../gameplay/flow/front_end.md) 1, 3). A MULTIPLAYER entry and its pages (pick a save, the party's players, your name, create and join) are code changes, no movie editing; the machine's state `0x21` is the place for it.
- **New texts** (HOST, JOIN, waiting for the host…): **the mount layer is not built** ([modding-suite.md](modding-suite.md)), so they come from a small in-memory text table consulted by the text store for ids in a reserved range (a seam in `LyN/Texts`, deviation T503), until a mount layer exists. Section 11, question 3.
- **Dialogue and the Prepper** speak for the local player; with several survivors the host's missions decide when a line plays and every machine plays it.

## 10. The phase 0 audit (numbers)

Counted on `coop` at `adfac979a` (2026-11-30); the sites were sorted by their enclosing function (about ±10 per bucket) and the representative ones read by hand.

| Measure | Count |
|---|---|
| `PlayerManager::instance()` call sites, all in `Rabbids/` (none in `LyN/`, `Host/`, `Abi/`) | 251 |
| …per family | UserInterface 67, Gameplay 40, Triggers 27, Flow 25, tools (Inspection, TestSupport) 26, Bunnies 13, Save 11, Player 10, Managers 8, Camera 6, Behaviours 5, Effects 5, Weapons 5, Entity 2, Audio 1 |
| …by class | hard-wired to player 0: 61; loops over the four slots: 24; by a slot index: 16; the one actor, puppet or camera: 24; the global cinematic state: 19; config, text bank, lists, names, bindings and the rest: about 107 |
| literal `slot(0)`, `player(0)`, `slotActive(0)`, `slots_[0]` / `playerActor(0)` | 68 (7 in tools) / 3 |
| `PlayerManager::actor()` callers | 36 (17 tools and tests) |
| `kEntityTypePlayer` (type `0x15`) tests (already match any player entity) | 21 in 7 files |
| the constant 4 re-declared per file (`kPlayerSlotCount`…) | 55 uses in 21 files |
| `GameFlow::kFlagMultiplayer` branches (versus; co-op must not set it) | 31 in 20 files |
| `DRCManager::instance()` (one GamePad) / `gameHud()` (one HUD) | 134 / 73 |
| `abi_map.csv` natives that take "the player" | 0 (only `IO_Joystick*` take a pad index) |
| `LyN/` logic that names the player | 0 (the sector raise is per caller; one sound listener) |

| Area | Sites and where | What to change (minimum) | Main risk |
|---|---|---|---|
| **Zombies' targets and senses** | 17 in `Bunnies` 13, `Behaviours/Zombies` 2, `Entity/ActorDetector` 2; the perception already loops the four slots; 8 slot-aware, 3 hard, 7 "first valid player" (loot, scream, kill credit, virucide roll, jammer torch, gas leak) | `ActorDetector::bestTarget` takes the first detected slot: pick by a rule (nearest, sticky); `slots_[]` compacted but looked up by real index (correct only while slot 0 is occupied); `attackerLearn` writes `slots_[0]`; the seven idioms become "the interacting, hit or nearest player"; `EnemyManager::managerUpdate` and `EnemyInWave::filterRebuild` loop (a spawn point out of *every* player's view) | with one player nothing may move (regress); the compaction mismatch is an original latent bug that shows when slot 0 is empty |
| **Triggers, zones, the 93 DynLoading** | 27 in `Triggers` (8 hard, 6 loops, 6 data-indexed, 7 cinematic) + 3 `playerActor(0)`; `LyN/Zones` 0 | `pivotInBV` key 0 = any live player (covers the 92); `isNearEnough` (26 data uses default to player 0), `isOnePlayerAlive` (checks slot 0 only), `checkInputs`, `objectInBlueLightRange`, the nine literal-0 execs → the triggering player or any | a census of the data's player ids (key 1 is used by some data; 2,108 `TriggerTest` uses) before any "0 = any" rule |
| **Damage, grabs, death, rebirth** | 13 sites; grabs and damage already per target actor; `GameFlowDeath.cpp`, `SaveManagerPlayer.cpp`, `PlayerZombieSpawner.cpp`, `LevelManager.cpp` | the flow's death state only when no survivor is left; a local "dead, waiting" state per player; `lastZombie_`, rebirth and spawner records per player | the rebirth loading replaces the whole session; two players dying change the random-table order |
| **Area streaming, level changes, Safe House** | Flow 25 (6 hard); `GameFlowSession.cpp` makes and places slot 0 only (the DLL's rank offset along X is not mirrored); `levelSwap` | an "all present" gate on area doors, lifts and cinematics; `playerAdd/Spawn/Place` take the slot; the character kit of each player is a second session kit | the loader's sweep (`0x601BC0`) removes "the previous life's player"; Safe House coordinates |
| **Saves** | Save 11 (6 hard); the `"player"` node 33 references; one `inventory_`, `health_`, `lastZombie_`, `newCharacter_` | per-player block beside the profile (the on-disk format unchanged, 5.3); `snapshot`, `restore`, `playerApply`, `lastZombieRecord`, `rebirth` take a slot | world loot "taken by whom"; the DNA draw order against the shared generator |
| **Missions, objectives, scripts, cinematics** | Missions 4 + DialogManager 2; cinematic state 19 sites (Triggers 7, Managers 7, UI 2, Flow 2, Bunnies 1); `LyN/Script` 0 | the host runs the scripts; item objectives count any player; each machine plays a cinematic on its own camera | one current cinematic with a single-slot arbiter (`0x10288E40`): no original behaviour for two |
| **Objects that react to the player** | Gameplay 40 (interactive selection per player already, doors, loot ×4, traps, explosions, scanner, Sondra, torch, weather ×5), Weapons 5, Effects 5 | "the player this object is dealing with" (the user, the sender, the occupant); a loop for existence checks | the host's player gets every item if a host-side `player(0)` is left (loot, doors, traps) |
| **HUD, GamePad, minimap, input, listener** | 67 UI sites, DRC 134, HUD 73; sound: one listener; renderer: four views on one display | none: slot 0 is the local player (4); the remote players' sonar entries | none structural |

## 11. Open questions of 2026-10-17: what evidence settles

| Question | Settled how |
|---|---|
| The minimap, the macro map and the Pad: how other players are shown | Remote bodies register as sonar entries on the minimap (9); the pad stays the local player's. [I], T502 |
| Cinematics with more than one player | Each machine plays the cinematic on its own player's camera; the host starts it when every player is in range and waits for all to be ready; the other bodies are hidden for its length (the event's `hidePlayers` flag is the original's own mechanism, `PlayerManager::cinematicHidesPlayers`). A cinematic that depends on a body's position uses the host's. Built last (C10). **To confirm** |
| Grabs | As in 5.5: the host decides, the guest's camera binds to the zombie's pose; the zombie snaps to the host's pose. Built with the hits (C5) |
| Ragdolls | Each machine runs its own and settles where the host's ended (5.5) |
| Difficulty scaling | None. Zombie counts and damage as in the original. [I] A later option if play feels wrong |
| The Prepper's lines | The host's missions decide, every machine plays the line (9) |
| Random or cyclic survivor | Cyclic in the original (3.5); co-op uses a new random-unused selector (7.1), T501 |

**Questions for the user** (short, in the order they block work):

1. **Survivors:** a joining player gets a random unused survivor (the original walks a fixed list). OK?
2. **Death:** build the simple rebirth first (the dead player is reborn at the area's entrance or last bed, no Safe House trip; the second-loaded-state Safe House comes after, C9b)? The full plan's version is a bigger and riskier first build.
3. **Texts:** the menu's new words (HOST, JOIN…) from a small built-in text table in `LyN/Texts` now, because the mount layer is a long way off?
4. **ENet:** may the build download it (a pinned release, SHA-256 checked, like SDL3) when step C2 is started? Nothing is installed. *(Approved by the user; done in C2, 5.4.)*
5. **Pause and focus:** in a session the pause menu does not stop the world and losing focus does not pause (6). OK?
6. **Cinematics:** the policy above (each machine on its own camera, host waits for all, other bodies hidden). OK?
7. **Scope check:** two players first, four slots in the design and never tested beyond two. OK?

## 12. The order of work

Each step is one agent's job (one session of work with its own checks), small enough to merge on its own. "Touches" are the existing files changed, beyond new ones in the folders of section 2. Every step keeps single player identical.

| Step | What | Touches (existing files) | Tested without a second Mac | Only the user and a friend |
|---|---|---|---|---|
| **C1. Slots** (done 2026-12-01) | The manager's single slot into four slot records: `players_[4]` and `slotActive_[4]` replace `player_` and `active_`; `slot`, `slotActive`, `player`, `playerAdd` and `playersRemove` index them (`kSlotCount`, `kLocalSlot`); `playerSpawn` and `playerPlace` stay the local player's (a remote body is made by the session, C3); `Player::remote`; `Player::index` set by `playerAdd`; the comments about "network players" corrected (3.3). **No behaviour change.** Left to C6 because each changes behaviour or is a per-site decision: `ActorDetector`'s target rule and its compaction fix, `attackerLearn`, the first-valid-player idioms, the 4 re-declared in 21 files (different integer types, each the bound of one DLL function, so they stay). | `Rabbids/Player/PlayerManager/` (`PlayerManager.h`, `.cpp`, `PlayerManagerInput.cpp`, `PlayerManagerMiniMap.cpp`, `PlayerManagerState.h`), `docs/names.csv` | full `tools/regress.sh` identical (done: 946 of 947 cases identical; `safehouse_navmesh`'s baseline of 2026-11-25 is stale, the `enhancements` build differs from it by the same 2,194 pixels) | – |
| **C2. Transport** (**done 2026-12-01**, commit `fce522301`) | the `Network` folder: ENet, the session (host, join by address, handshake with data fingerprint), channels, packet statistics, the **simulated link** (latency, jitter, loss; the test lockstep's clock is its tick counter, the lockstep itself comes with C3); Bonjour announce and browse; `zd_net_test` tool; the `Abi` Coop header (`coop::Session`; `Coop::active()` is C3's) | `engine/CMakeLists.txt` (one include line), `tools/regress.sh` (the `net_transport` case); **not done here**: `Gear/Logging/DebugSwitchTable.cpp` and `docs/debug_switches.md` (no `ZD_COOP_*` switch is read yet), `Host/Tools/Play/HeadlessOptions.*` (`--coop-host`, `--coop-join`: C3) | `tools/check_net_transport.py` (regress `net_transport`, no game data, no engine build): 85 unit checks, two `zd_net_test` processes over loopback UDP on a free port (handshake, 200 states and ten reliable events each way, none lost, in order), a host refusing a wrong version and wrong data and then taking a good guest, and the simulated link in two real processes run twice with the same drops both times | Bonjour across a real LAN, the firewall prompt, Tailscale |
| **C3. The spike** (done 2026-12-01, 12.1) | Two players in one area on loopback: the guest sends its pose; the host makes a remote body (a `PlayableActor` copy, capsule, no animation: 4); the host's zombies as puppets on the guest (position and action only); delay and drift measured | `Rabbids/Entity/EntityManager.cpp` (the one creation choke point, 3.4), `Rabbids/Managers/AIManager.cpp` (the master gate), `Rabbids/Bunnies/BunnyActor/*` (puppet mode), `Host/Tools/Play/PlayerSession.cpp` (receive at `frameStart`, send at `frameEnd`) | headless host and guest with a scripted walk: the guest's puppet positions against the host's, per frame (a `coop_spike` check script): max drift, mean delay, with the simulated link at 0, 30, 80 ms and 5 % loss; a bot in one process | the same on two Macs: the real delay, a subjective feel of the interpolation, Wi-Fi |
| **C4. Session and join from a save** (done 2026-12-01, 12.2) | The host's snapshot to the guest; the guest's continue path with its own player block (5.3); leave and rejoin; the host quitting ends the session | `Rabbids/Save/SaveManager/*` (a snapshot in memory, a second player-block file), `Rabbids/Flow/GameFlow/GameFlowSession.cpp` (players made from the session), `Rabbids/UserInterface/Menus/MainMenu` (a developer entry first) | headless host and guest from the same save; the guest's block saved and reloaded (a `coop_join` check script); `ZD_SAVE_DIR` per process | joining a save of the friend's real campaign |
| **C5. The world's replication** | First a **census** (a census tool, a table of every class the loaded levels register: host-only, cosmetic, or needing sync, with the evidence); then in order: zombie state and the hits and grabs; doors and movers; loot containers and dropped items (per-player taken set); destructibles, explosions and fire; the scripts' events and the sequencers' state | `Rabbids/Gameplay/*` (a hook per class in the census, each a few lines), `Rabbids/Weapons/*`, `Rabbids/Behaviours/Zombies/*` | host and guest scripted through one mission's route (a door, a loot, a fight): the guest's world equals the host's at checkpoints (a state digest printed by both, compared); the bot for the host side | feel of the hits, the lag of a bat swing |
| **C6. The host's multi-player rules** | The 61 hard-wired sites by area: triggers (key 0 = any, after the data census), `DynLoading` for any player, damage and kill credit by the actual player, missions "any player", checkpoints, the "all present" gate for area changes and lifts, the placement of several players at a start | `Rabbids/Triggers/*`, `Rabbids/Flow/*`, `Rabbids/Gameplay/Doors/Door.cpp`, `Rabbids/Gameplay/Hazards/*`, `Rabbids/Weapons/Projectiles/*`, `Rabbids/Effects/WeatherManager.cpp` | a bot (or two) in one process through the campaign's early missions with the dev console; a `coop_rules` check script (a zone loaded by the bot, a trigger by either, an area change waiting) | a whole mission together |
| **C7. Each player's things** | The per-player inventory, chest and loot over the net; the host's world-loot "taken" sets; handing items over; the score and name per player | `Rabbids/Player/Inventory.cpp`, `Rabbids/Gameplay/Loot/*`, `Rabbids/Gameplay/Interactive/*` | host and guest loot the same container; each ends with their own inventory and the other's world intact | the Safe House chest across sessions |
| **C8. The bodies** | Procedural legs, the arms by IK, the aim, the ragdoll on death, the name tags and the minimap entries | `Rabbids/Player/PlayableActor/PlayableActorPuppets.cpp`, `Rabbids/Player/HumanPuppetThird/*`, `Rabbids/UserInterface/Hud` (the tag), `PlayerManagerMiniMap.cpp` | the body headless against recorded poses (feet on the ground, no hip pop) and screenshots of a bot in a few places (a render case, not a baseline of single player) | how the bodies look and read in play (the user's eye) |
| **C9a. Death and rebirth, simple** | A death with others alive: ragdoll, the player's zombie, a new survivor at the area's entrance or last bed, the death screen; all-dead runs the original path | `Rabbids/Flow/GameFlow/GameFlowDeath.cpp`, `Rabbids/Save/SaveManager/SaveManagerPlayer.cpp`, `Rabbids/Bunnies/Spawning/PlayerZombieSpawner.cpp`, `Rabbids/Player/PlayableActor/PlayableActorHealth.cpp` | a bot killed by a zombie in one process, then the same in a host and guest; the all-dead path equals the single-player death | the feel, a guest dying |
| **C9b. The Safe House as a second state** | The Safe House loaded beside the area, the guest's rebirth and chest trip with no loading screen | `LyN/World` (the loader's sweep and the session swap, `Host/Tools/Play/PlayerSessionLevel.cpp`), `Rabbids/Flow/MapOverwriter.cpp`, `Rabbids/Flow/Loading/*` | the Safe House's coordinates against every area (a script over the data); load and unload round-trips headless | a real death and rebirth together |
| **C10. Cinematics, area gating, missions** | The cinematic policy (11): the host's start when all are in range, per-machine playback, hidden bodies, the host waiting for all; the missions through the campaign | `Rabbids/Triggers/ActivatorEvent.cpp`, `Rabbids/Player/PlayerManager/PlayerManagerLists.cpp` (the cinematic state), `Rabbids/Managers/GameManager.cpp` | the early cinematics headless with a bot and with a host and guest; the route of the first missions | the whole campaign, cinematics, endings |
| **C11. The menu, the names, the polish** | The MULTIPLAYER entry and its pages (state `0x21`), the in-memory texts, names and tags, the pause and focus rules, disconnect handling, a "friends only" note, difficulty if the play asks | `Rabbids/UserInterface/Menus/MainMenu/*`, `LyN/Texts` (the text table), `Rabbids/UserInterface/GamePad/*` (the pause) | the menu driven by `--front-end-play`; a disconnect mid-fight | the full evening with a friend |

### 12.1 What the spike found (C3, 2026-12-01)

Built: the session is the gamecode's `coop::Session` (registered in the interface registry by `PlayerSession::coopSessionSet`, read by `Library::start`); `ZOMBI --headless` takes `--coop-host PORT[,NAME]`, `--coop-join ADDRESS:PORT[,NAME]`, `--coop-sim SPEC` (the simulated link) and `--coop-pace` (frames in real time, so two processes run side by side); `ZD_COOP_TRACE=1` prints the check lines. The case `coop_spike` (`tools/check_coop_spike.py`) runs a host and a guest in the Safe House subway, each with its own save and config folders, over real loopback UDP: the guest's pose reaches the host about 20 times a second and the host's body for it (slot 1, `Player::remote`) stands where the last pose put it (0.0 mm off, from 140 poses over a 13 m walk); the host's zombies reach the guest, matched to its own copies by their spawner's save key (21 spawners' zombies, every batch whole after the first seconds), and the guest shows each where the host had it at the host time it shows (95 % of 900 to 1,000 compared states within 1 mm; one that arrived a frame late shows the one before it, up to 0.3 to 0.4 m for a fast zombie in the worst run).

What it measured and what it showed:
- **Delay and drift on loopback:** the extra delay of a state over the least of its window is 0 to 34 ms (one to two frames of the 60 Hz pacing), the guest shows 100 ms in the past by design; no loss, no reordering. Numbers over a real LAN, Wi-Fi and Tailscale are the user's and a friend's to take (C3's "feel" test), and the simulated link (`--coop-sim latency_ms=60,loss=0.05,...`) runs the same case with them.
- **The session's clock must be the wall clock.** Counted as frames times the frame's length it falls behind on a frame that takes long (a loaded machine) and the guest then shows the host's world further and further in the past, and a headless run's unpaced boot frames run it at another rate than the other process's; the guest's offset estimate is the least of the last 60 batches (three seconds), not of all. A window and a paced headless run (`--coop-pace`) take the wall clock (`CoopOptions::wallClock`); an unpaced headless run keeps the frames' clock.
- **A zombie needs an id the world gives it.** The first tries named a zombie by its place in the alive list (it shifts whenever one is made or dies) and then by the order it was first seen (the two machines see them in another order): both mispaired zombies by one place for stretches. A spawner's save key names the spawner's own zombie and is stable on every machine; the hordes' and any zombie made at run time need the entity manager's request queue as the id's source (3.4), which is C5.
- **The guest's own spawners still make zombies** from the level's data, close to where the host's do only because both players stand at the same start; the host's spawns as events is C5.
- **Host-side rules over a remote body are untried:** the host's zombies perceive it (`validPlayers` takes any slot with an actor) but a grab reads the player's controller, which a remote player has not; C6.
- **Guest-only side effects:** the guest still runs its own gamecode for everything but the zombies (doors, hordes, scripts): nothing else is a puppet yet.

### 12.2 What C4 built (2026-12-01)

- **The package.** `CoopOptions::package` is the host's save as it stands on disk (the headless host's `--continue N`: "joining happens at a save"); `CoopSession` sends it to each guest as it is let in, reliable and in order on the events channel in 16,000-byte chunks behind a start message (the host layer's own messages begin with the byte `0xF0`, which the gamecode's packets never do, and never reach the gamecode's `poll`); a host with no save sends a start of size 0. The guest's `coopStart` waits for it (the session is up when the join is accepted *and* the package is whole), writes it as `ZombiU_data_2` and continues from slot 2 (`coop::kGuestSaveSlot`, which `SaveManager::continueLoad` accepts beside the front end's two): the guest's own campaign slots are never touched.
- **The guest's player block.** The host's profile is the campaign; the `player` field of it is the guest's own. A guest's profile save also writes that block into `ZombiU_coopplayer_<hash of the host's name>` (a job of its own beside the profile's and the info's; the file's version is 0, the envelope gives a name with neither "info", "data" nor "global" that); the next continue of slot 2 with that host puts it back. The first time there is none: the new-game player, and the survivor is picked when the player manager starts (it does not exist yet while the continue is read): the rebirth's replacement of the state from a random start along the name database, which the walk then skips past the used ones, the host's among them (T502). [I] The host's name stands for the campaign until the campaign has an id of its own.
- **Leaving.** `PlayerManager::remotePlayerRemove` destroys a guest's body and frees its slot when the guest is gone from the peer list; the next guest gets the lowest free id and a body again. A host that ends is a notice on the guest (`HostQuit` or the lost connection) and the guest goes on as a single player (`CoopLink::active()` is false); the menu's return is C11.
- **Checked** (`coop_join`, `tools/check_coop_join.py`): the guest gets exactly the host's save's bytes (34,990 in the run), keeps them in slot 2 and has no slot 0 or 1; it continues ("save: continued slot 2") as a survivor that is not the host's; its pose reaches the host; its bed saves slot 2 and the player file; the next session gives the same survivor back with none picked; a guest leaves and another joins the host's running session (body made, removed, made); the host ends and the guest is told.
- **Not done:** the guest takes only the `player` block as its own: the quest items, the macro map and the notebook's records of the profile are the host's (C7 decides which are per player); the host's save is the one on disk when the guest joins, not the live game (a live snapshot, C9's bed); a join from the window's menu (C11).

### 12.3 C5, part 1: the guest's hits (2026-12-01)

A guest's paf on one of the host's zombies is sent to the host (the paf's fields and first body part, reliable, on the events channel) and not applied on the guest; the host delivers it to the zombie as a hit of the guest's body (`pafDeliverTo`). The seam is the one loop that hands a paf to its listeners (`pafMessageSend`, `0x10010780`), so melee, shots and shoves, which all go through it, take the same road; only a paf whose sender is the local player is routed (the guest's own explosions and the like are the rest of C5). `coop_world` (`tools/check_coop_world.py`) shoves the roaming zombie from a guest: the host receives and delivers the hit (`delivered=1`), the zombie's action changes on the host and the guest shows the host's actions. Not yet: the guest's own blood and sound at once (5.5), the zombie's death and ragdoll on the guest (it shows the host's actions, not a ragdoll), grabs of the guest's body.

### 12.4 C5, part 2: the world's places and the guest's use (2026-12-01)

The replication census ([coop/replication-census.md](coop/replication-census.md): 137 registered classes, about 60 % need nothing, the rest by their letters) and the first two mechanisms it recommends:
- **The level objects' places, at the engine** (T504): `Objects::flush` names each level object whose matrix changed; `CoopWorld` (`Host/Tools/Play`) sends those that moved, 20 a second on the unreliable state channel, and a guest sets them 100 ms in the past between two states, after its own object pass and before its flush. It needs no class of the gamecode: a door the host opens swings open on the guest (to the degree, `coop_world`), and so would a lift, a mover or a pushed prop. A run in the Safe House sends 720 objects at the load and 0 to 26 after (the doors, the props). What a gamecode class holds besides the place stays the guest's own.
- **A guest's use goes to the host** (T505): `InteractiveCallback::use` on a guest sends the owner's key and a coop tag (a door's open/close is 0; anything else is not forwarded yet) and runs nothing; the host runs its own callback as the guest's body. A guest's `Door::open` does nothing (the doors are the host's). `coop_world` has the guest use the Palace's plain metal door: the host opens it, and it swings on both.
- **Found on the way:** `ai::EngineInterface::objectGet(key)` is the loader's lookup of the *model* (the template); a placed object is `levelObjectGet(key)`. A remote player's body has no controller, so a callback that keeps it as its user reads a null controller in its next input (`InteractiveTemplate::input`): the host sets it for the call only.
- **Next, from the census:** a guest gate for the 13 save-record writers (a guest's own gamecode still writes the shared records), the exec triggers replayed on the guest (`ai::Trigger::run`), the spawn and destroy stream (there are 103 `OBJ_Duplicate` sites and no one choke point), loot containers' contents (the host's random generator decides them), destructibles and explosions.

### 12.5 C5, part 3: the scripts' execs (2026-12-01)

The scripts are the campaign's backbone, and every one of their effects is an exec call through `ai::Trigger::run`. A bound exec trigger has an id (its method, object, classes and parameters' bytes, with the object of the instance it runs on: the same on every machine with the same data); the host names each exec it runs, a guest runs its own copy of that trigger (T506). The guest's own execs are held back, so nothing runs twice. `coop_world`: of the 447 execs a host runs in the Safe House subway's first seconds, the guest finds and replays 447 (the level's init flags, the CCTV, the sequencers' steps). **Not yet:** the replay's effect is not compared object by object (no state digest tool: the engine has no iterator over the level's objects); a late join's catch-up (the host's current state); the events' cues.

### 12.6 C6, part 1: the host's rules over the players (2026-12-01)

Three seams, each off with one player: `Test_PivotInBV` with the data's player 0 counts a remote body in the zone (so a streaming zone loads for whoever stands in it), `Test_IsOnePlayerAlive` loops the players, and a zombie's best target is the nearest detected player (T507). `coop_world`: an omniscient zombie 22 m from the host's player and 9 m from the guest's body walks to the guest's body (9.4 m to 1.4 m). **Found, not done:** a zombie's attack on a remote body does nothing yet: the damage code reaches a player through its puppet's modifier (`pafMessageSend`'s target), which a remote body has not, so the zombie's hits and grabs never land on a guest; forwarding them to the guest's own player (the guest takes the paf as if its body were hit, and grabs bind its camera to the zombie) is the next piece, with the death and rebirth (C9). The "all present" gate for area changes, the placement of several players at a start and the checkpoints are C6's rest.

### 12.7 Trying it in two windows (2026-12-01)

`--coop-host PORT[,NAME]`, `--coop-join ADDRESS:PORT[,NAME]` and `--coop-sim SPEC` are options of the window's `--play` path as well as of the headless mode (`Host/Tools/Play/CoopLaunch.*` is the one launcher of both), so two windows, on one Mac over loopback or on two, can play the same area. It is the developer's direct start, not the front end (the menu is C11): both run the same level state, and each needs its own save and config folders when they share a machine. On one Mac:

```
# window 1, the host: its port is printed on stderr ("coop listening port=N")
ZD_SAVE_DIR=/tmp/zd-host ZD_CONFIG_DIR=/tmp/zd-host/config ZD_COOP_TRACE=1 engine/build/ZOMBI.app/Contents/MacOS/ZOMBI \
  --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 7,-7,55.5,-90 --coop-host 0,Host
# window 2, the guest (the same --wog; the address and the host's port)
ZD_SAVE_DIR=/tmp/zd-guest ZD_CONFIG_DIR=/tmp/zd-guest/config engine/build/ZOMBI.app/Contents/MacOS/ZOMBI \
  --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --play --play-torch-full --play-start 7,-7,55.5,-90 --coop-join 127.0.0.1:PORT,Guest
```

The host's window waits (up to 60 s) for the guest. What works there today: both play their own player; the host's zombies, doors, lifts and scripts' effects show on the guest; the guest's hits, shoves and door uses act on the host's world; the guest's body exists on the host as an invisible actor zombies chase but cannot hurt. What does not: the other player is not seen, nobody can be hurt or die in a session, area changes are not synchronised, loot and pickups are not shared, cinematics play on both machines on their own. Over a real network use the host's address in place of `127.0.0.1` (the macOS firewall asks the host once to allow incoming connections).

**Checks per kind of step.** A step that touches gamecode a single-player run reaches (C1, C6, C7, C9, C10): the full suite at its milestone and `--texts` plus the cases it can affect in between; C2 and C3 add new cases and touch nothing a baseline reads; a docs-only commit runs `tools/check_doc_paths.py --baseline …`, `names.csv validate` and `debug_switches.py check`. Never `--update` the shared baselines; the new `coop_*` cases get their own.

**Order.** C1 first and alone (the hub folder, so the merges from `enhancements` that follow are small), then C2 (independent of C1; the two can run as two agents in parallel on disjoint files), then C3 to C11. The user and a friend test at C3 (feel), C5 (a mission), C9 and C11.

## 13. The merge ledger

The existing files each step has changed, kept current as steps land, for checking a `git merge enhancements`.

- **C1:** the five files of `engine/src/Rabbids/Player/PlayerManager/` named above (about 75 lines, mostly `player_` to `players_[kLocalSlot]` and `active_` to `slotActive_[kLocalSlot]`) and `docs/names.csv` (five appended rows). A conflict in these files is resolved by taking the `enhancements` side and redoing the two renames. - **C3:** `engine/CMakeLists.txt` (two sources in `rabbids`, the `zd_network` link of `zd_play`), `Abi/Coop.h` (the registry name), `Gear/Logging/Trace.h`, `Trace.cpp` and `DebugSwitchTable.cpp` (the channel `Coop`, `ZD_COOP_TRACE`; `Trace.h` recompiles the project), `docs/debug_switches.md`; the gamecode's seams, one call each: `Rabbids/Library/Library.cpp` (the session from the registry), `Rabbids/Entity/Entity.cpp` (`afterPhysics`), `Rabbids/Bunnies/BunnyActor/BunnyActor.cpp` (`mayThink`), `Rabbids/Player/PlayerManager/PlayerManagerMiniMap.cpp` (`update`), `Rabbids/Gameplay/Interactive/InteractiveObjectsManager.cpp` (`playersCollect` leaves remote players out), `Rabbids/Player/PlayerManager/PlayerManager.h` (`remotePlayerMake`); the host: `Host/Tools/Play/PlayerSession.*`, `HeadlessOptions.*`, `HeadlessRun.*`; `Host/Network/Network.cmake`; `tools/regress.sh` (the case `coop_spike`); `docs/names.csv`, `docs/deviations.md` (T500, T501), `docs/after-finishing/lyn-log-codes.md` (9014, 9015) and the READMEs of `Rabbids`, `Rabbids/Player` and `Host/Network`. New: `Rabbids/Coop/`, `Host/Network/CoopSession.*`, `PlayerManagerRemote.cpp`, `tools/check_coop_spike.py`.

- **C4:** `Rabbids/Save/SaveManager/SaveManager.h` (the coop members and `coopSurvivorPending_`), `SaveManager.cpp` (`continueLoad` accepts the guest slot and applies the guest's block; the profile write queues the guest's player file), `Rabbids/Player/PlayerManager/PlayerManager.cpp` (`start` makes the pending survivor), `PlayerManager.h` (`remotePlayerRemove`), `Rabbids/Coop/CoopLink.cpp`, `Host/Network/CoopSession.*`, `Abi/Coop.h` (`kGuestSaveSlot`), `Host/Tools/Play/HeadlessRun.*` (the session starts before the continue; the package), `PlayerSession.cpp` (the notices); `engine/CMakeLists.txt` (one source), `tools/regress.sh` (`coop_join`); `docs/names.csv`, `docs/deviations.md` (T502), `lyn-log-codes.md` (9016). New: `SaveManagerCoop.cpp`, `tools/check_coop_join.py`.\n\n- **C5, part 1:** `Rabbids/Weapons/DamageInfo.cpp` and `.h` (the loop of `pafMessageSend` asks `CoopLink::pafIntercept`; `pafDeliverTo`), `Rabbids/Coop/CoopLink.*`, `tools/regress.sh` (`coop_world`), `docs/deviations.md` (T503). New: `tools/check_coop_world.py`.\n\n- **C5, part 2:** `LyN/World/Objects.h` and `ObjectsPass.cpp` (the matrix observer: `Objects.h` is a hub header), `Host/Tools/Play/PlayerSession.*` (the `CoopWorld`, applied before the flush on a guest, sent after it on the host), `Host/Network/CoopSession.*` (the host layer's messages), `engine/CMakeLists.txt` (one source), `Rabbids/Gameplay/Interactive/InteractiveCallback.*` (`coopTag`, the forward in `use`), `Rabbids/Gameplay/Doors/Door.cpp` and `Door.h` (the tag, `open` on a guest, the non-const `callback()`), `Rabbids/Coop/CoopLink.*`, `docs/deviations.md` (T504, T505). New: `Host/Tools/Play/CoopWorld.*`, `docs/after-finishing/coop/replication-census.md`.\n\n- **C5, part 3:** `Rabbids/Triggers/Trigger.cpp` and `Trigger.h` (the coop id and registry, the guest's hold-back, the host's send, `runReplayed`), `Rabbids/Coop/CoopLink.*`, `Rabbids/Gameplay/Doors/Door.cpp` (`open` lets a replay through), `docs/deviations.md` (T506), `tools/check_coop_world.py`.\n\n- **C6, part 1:** `Rabbids/Triggers/TriggerTestObjects.cpp` (`pivotInBV`, `isOnePlayerAlive`), `Rabbids/Entity/ActorDetector.cpp` (`bestTarget`), `docs/deviations.md` (T507), `tools/check_coop_world.py`.\n\n- **The window's options:** `Host/App/Viewer.cpp` (the three options, the launcher before the player session), `Host/Tools/Play/HeadlessOptions.*`, `HeadlessRun.*` (they use the launcher), `engine/CMakeLists.txt` (`CoopLaunch.cpp`). New: `Host/Tools/Play/CoopLaunch.*`.\n\nA merge from `enhancements` is done whenever it has moved and says so in the report; after it, the cheap checks (names, switches, docs paths) and a trimmed regress run.

| Step | Existing file | What changed |
|---|---|---|
| C2 | `engine/CMakeLists.txt` | one include line at the end (`src/Host/Tools/Net/Net.cmake`) |
| C2 | `tools/regress.sh` | the case `net_transport` in the list of text cases, and `check_net_transport.py` in the one condition that lists the Python checks |
| C2 | `docs/names.csv` | 92 added rows (the new namespaces, folders, files, types and constants; source `invented`) |
| C2 | `THIRD_PARTY_NOTICES.md` | ENet's MIT notice |
| C2 | `docs/architecture.md`, `docs/engine.md`, `engine/src/Host/README.md`, `engine/src/Host/Tools/README.md`, `engine/src/Abi/README.md` | a row or a few words each for `Host/Network`, `Host/Tools/Net` and `Abi/Coop.h` |
| C2 | `docs/after-finishing/coop.md` | 5.4, this table and the step table |

New in C2 (no merge conflict possible): `engine/src/Host/Network/`, `engine/src/Host/Tools/Net/`, `engine/src/Abi/Coop.h`, `tools/check_net_transport.py`. Not touched: `Gear/Logging/DebugSwitchTable.cpp`, `docs/debug_switches.md`, `Rabbids/`, `LyN/`, `Host/Render`.

A merge from `enhancements` is done whenever it has moved and says so in the report; after it, the cheap checks (names, switches, docs paths) and a trimmed regress run.

## 14. What changed since 2026-10-17 (the stale list)

- The plan said "its own branch off main, after the milestone": the faithful build was frozen as `pc-base` (2026-11-30) and the line is `enhancements`; section 2.
- It said the original has "one player almost everywhere": it has four slots and most lookups; the port has one (3.1).
- It said the multiplayer remains were only King of Zombies: they are, and they are a trap (bit 6 switches 31 campaign branches off, 3.2); the "network player" model it listed is a misnomer (3.3); the real hooks are `NetworkManager` and `gamenet::Interface` (3.4), new.
- "Whether the choice is random or cyclic": cyclic (3.5, 7.1).
- It assumed a mount layer for the menu texts: not built (9).
- It did not know that the pause stops the world and that losing focus pauses (3.5, 6), the render thread, the developer console (`ZD_CONSOLE`, usable as a test driver), or that the `PlayerManager` folder is touched by 22 of the 90 gamecode commits since 1 November: the reason for C1 first and alone.
- The ENet fetch note pointed at `engine.md`; the SDL3 pin is `Host/Platform/Sdl3.cmake`.
- Test plan: the regression cases do replay inputs, but the gamecode has singletons, so a host and a guest are two processes with a test clock and a simulated link (5.7); the bots are new.
