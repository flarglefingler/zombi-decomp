# A co-op campaign

[README.md](README.md) has this folder's rules. Worked out between the user and Claude on 2026-10-17. Nothing is built yet.

## 1. The idea (the user's)

Friends play the campaign together:
- the host starts a new game or one of their saves, and the others join;
- the game plays as it usually does, except that more than one survivor is in it;
- every player is a randomly made survivor, with no fixed cast;
- each player's loot and Safe House chest are their own, and dropping items for each other still works.

**Scope:**
- A LAN, or the internet through Tailscale, which makes a friend's Mac look like it's on the LAN.
- Friends only, with no public servers. So there is no anti-cheat, and each player's machine is trusted for its own player.
- Every player needs a Mac and their own copy of ZOMBI's data.

**Where:** its own branch off main, started after the milestone. Co-op rewrites gamecode that assumes one player, so merges from main get harder the longer both change at once.

## 2. What the original gives us [V]

- **The gamecode assumes one player almost everywhere:**
  - zombies' targets;
  - trigger zones (the 92 `rabbids::DynLoading` triggers test player 0's pivot against their zone; [../gameplay/flow/streaming.md](../gameplay/flow/streaming.md) 3);
  - cinematics taking the camera;
  - the GamePad, the HUD and the minimap;
  - the mission scripts and the saves.

  Each needs a "which player" answer. That, and not the network code, is most of the work.
- **The Wii U's multiplayer leftovers are King of Zombies.** That mode was one survivor against a zombie "king" on the GamePad, with the survivor shown as an icon.
  - Its remains: `GF+0x84` bit 6, the game flow's multiplayer flag ([../gameplay/flow/campaign.md](../gameplay/flow/campaign.md)); `rabbids_save::Versus`, its scoreboard ([../gameplay/flow/saves.md](../gameplay/flow/saves.md)); `PlayerManager`'s `m_ForceUseNetworkPlayer` model (`engine/src/Rabbids/Player/PlayerManager/player_manager.h`); and the HUD_ASYMETRIC and HUD_COMMANDER movies ([../formats/fire.md](../formats/fire.md)).
  - We don't reuse those HUD movies; they belong to a different mode.
  - The data has **no third-person animations for the player** (the user).
- **One area is loaded at a time.** A level state is a `.wog` of many worlds: 45–52 in slot 0 in the documented examples, with the rooms behind doors streamed into slots 1–7. An area change drops every world the new state doesn't name and keeps only the session's kits ([../gameplay/flow/streaming.md](../gameplay/flow/streaming.md) 1, 4).
- **The dead survivor's zombie.** `rabbids::PlayerZombieSpawner` dresses `Zombie_Actor.obj` in the previous survivor's look and gives it their bag ([../gameplay/flow/death.md](../gameplay/flow/death.md)). It runs "outside network games", so the original already had a network case there. The Wii U also had **friends' zombies** (`Exec_AllowFriendZombies`, the profile's `allowFriendZombies`), which are off on PC.
- **The next survivor:** a rebirth chooses one through `0x102D8FB0`, after `0x101BB790` copies the rebirth state ([../deviations.md](../deviations.md) T101). Every joining player can be made the same way. Whether the choice is random or cycles through a list is still to check against the "randomly made" goal.

## 3. The network: a listen server

The host plays the game normally, with no lag of its own. Guests send what they do and receive the world. Lockstep was considered and dropped: it would have been cheaper to build, because only inputs travel, but every player would feel the slowest player's lag.

### 3.1 Who owns what

- **The host** owns everything that matters to the game:
  - zombies, doors, items and missions;
  - physics, explosions and fire;
  - the save's mission progress.
- **Each guest** owns only its own player's movement, camera and aim.
  - It moves at once on its own screen and sends its position and aim many times a second.
  - The host trusts what it's sent, because players are friends only. So there's no correct-and-rewind code.
- **On a guest, everything else is a puppet.** The zombies' and objects' AI is off. They take their place and animation from the host's updates.
- **Purely cosmetic systems run locally on every machine, unsynced:** flickering lights, weather, particles.

### 3.2 What travels

- **Updates, about 20 a second, unreliable:**
  - for each zombie and moving object: its position, facing, and which animation it's playing at what time;
  - never bones. The guest plays the same animation itself, so footsteps and the animation's effects come out locally.
  - A lost packet doesn't matter: the next one replaces it.
- **Events, reliable:**
  - doors and items;
  - damage, grabs and explosions;
  - objectives;
  - cinematics and dialogue lines.
- **Bandwidth:** a few dozen zombies come to a few tens of KB a second.

### 3.3 Smoothing

A guest shows everyone else about 100 ms in the past and interpolates between the last two updates. If updates stop for a moment, it extrapolates briefly; if a puppet is far off, it snaps.

### 3.4 Hits

- **A guest decides its own hits:** what's under its crosshair or bat is what it hits. It sends the host, for example, "zombie 12, head, this much damage", and the host applies it.
- **The guest's blood and sound play at once,** so a hit feels instant. The zombie's reaction arrives one round trip later: about 1 ms on a LAN, and roughly 30–80 ms between friends over the internet.

### 3.5 The plumbing

- **Transport:** ENet, a small, proven UDP library under the MIT licence, with reliable and unreliable channels. It's fetched like SDL3: a pinned release checked against its SHA-256 ([../engine.md](../engine.md)).
- **Finding a game on a LAN:** Bonjour, which is built into macOS (`dns_sd`).
- **Over the internet:** Tailscale. Our port has no Steam app ID of its own, and borrowing ZOMBI's or Valve's test ID is a grey area. So invites through a service come last, if ever, behind our own small interface.

### 3.6 Sessions

- **Joining happens at a save.** Everyone loads the same save, and play starts from there.
- **If the host quits, the session ends.** Guests go back to the menu with their character as it was at their last save.

### 3.7 Testing

The engine is deterministic: the regression cases replay inputs into identical frames. So a host and a guest can run headless inside `tools/regress.sh`, with simulated lag and packet loss, and network bugs become repeatable cases.

## 4. Areas, death and the Safe House

- **Area changes and cinematics wait for everyone.** A door that loads an area, a lift or a cinematic needs every player nearby. This isn't only to stop players rushing ahead: the engine keeps one area loaded (2), so all players must be in it.
- **A player who dies:**
  1. The others see the body drop as a ragdoll. Later it gets up as a zombie carrying that player's bag, the game's own `PlayerZombieSpawner` (2). Only the timing is new.
  2. The dead player gets the game's death screen, then wakes in the Safe House bed with the normal rebirth, as a new survivor.
  3. They take gear from their own chest and leave. The Safe House's exit puts them at the current area's entrance or a manhole, which is already loaded, so there's no loading screen.
- **The Safe House stays loaded as a second state** beside the current area. It's small and has no zombies. Loading two real areas at once is not part of this plan.
- **If every player is dead,** the normal rebirth runs for everyone.
- **Beds** save the game for all players and revive anyone down, with no cinematic.
- **Check these first:**
  - whether the Safe House's coordinates overlap other areas'. If they do, the Safe House is shifted when it loads;
  - which Safe House scripts assume they're the only area loaded: `rabbids::MapOverwriter`'s map id and priority, the Prepper, the music;
  - that each player's screen uses the lighting, weather and post-process of the area its own camera is in.

## 5. Each player's things

- **Each player keeps their own inventory, chest and survivor in their own save.** The host's save holds the mission progress.
- **World loot is per player:** an item one player takes stays there for the others.
- **Dropped items are shared,** so players can hand things over.

## 6. The other players' bodies

The data has no third-person animations for the player (2), so the bodies are built from what exists:

- **The skeleton and looks are already there.** The game dresses a zombie body in a survivor's clothes and head (the dead survivor's zombie, 2), so every survivor look already fits that skeleton.
- **The legs are procedural:** a handful of key poses blended by speed and direction, with IK placing the feet. Overgrowth's approach is the reference: David Rosen, "An Indie Approach to Procedural Animation", GDC 2014.
- **The arms come from the first-person animations, through IK.**
  - Take only where the hands and the weapon are relative to the camera, and solve normal arms on a normal body to reach them.
  - The spine and head follow the player's aim.
  - So the first-person clips' bent heads and torsos, made for the camera, are never used.
- **Deaths are ragdolls.** The engine has them already.
- **Motion capture can replace the stiffest parts later,** such as the bat swings. It needs the mount layer and glTF animations ([modding-suite.md](modding-suite.md)), but co-op doesn't wait for it.

## 7. The interface

- **Name tags.** On the Wii U, friends' zombies, John Doe and your previous survivor showed a tag over the head: the name in white, with short red lines either side, and a smaller "Score N" line underneath (the user's screenshot, 2026-10-17).
  - Whether the PC code still has it hasn't been looked for. If it does, players use it; if not, we build one with the same look.
  - The score line can show each player's live score from the game's `ScoreManager`.
- **The menu is code-driven [V].**
  - The gamecode builds each menu page as a list of rows, each a text id, an action and a description. The HUD_MENU movie draws whatever list it's given; its list functions are `displaySoloMultiEvent` and `displaySoloMultiScrollbarEvent` ([../gameplay/flow/front_end.md](../gameplay/flow/front_end.md) 1, 3).
  - So a MULTIPLAYER entry and its pages are code changes, with no movie editing.
  - The menu machine still has a multiplayer state, `0x21` (`0x101AF790`), that nothing on PC reaches. The top menu is CAMPAIGN, OPTIONS, QUIT.
- **The menu's pages,** to brainstorm when we get there:
  - picking a save;
  - the party's players;
  - your name;
  - create and join.
- **New texts** (HOST, JOIN, waiting for the host and so on) go in our own `.txd` through the mount layer ([modding-suite.md](modding-suite.md)). We already read the format: `.txd` version 10 ([../engine.md](../engine.md)). Not checked yet: whether a translated "MULTIPLAYER" line survives from the Wii U.

## 8. Open questions

- The minimap, the macro map and the Pad: how other players are shown.
- Cinematics with more than one player: whose camera, and whether the other bodies appear.
- Grabs: when a zombie bites a guest, the host decides it, then the guest's camera binds to the zombie. The zombie must snap to the host's exact pose.
- Ragdolls: each machine runs its own and settles where the host's ended, because the dropped bag lands there.
- Difficulty: whether zombie counts or damage scale with the number of players.
- What the Prepper's lines do with more than one survivor.

## 9. The order of work

1. **A spike on two Macs in one area.** The guest is a moving body with no animation yet, and the host's zombies are puppets on the guest. Measure the delay and how far puppets drift.
2. **The network layer:** ENet, Bonjour, sessions, joining from a save.
3. **More than one player in the gamecode:** zombies' targets, trigger zones, damage, grabs.
4. **Each player's inventory, HUD, Pad, loot, chest and save.**
5. **The bodies:** legs, the arms' IK, ragdolls.
6. **Death and the Safe House as a second state.**
7. **Cinematics, area gating and the missions.**
8. **The menu, names and tags,** with their texts through the mount layer.
