# Replication census for the co-op world step (C5)

Written 2026-12-01 for the `coop` branch (tip `c731e08d4`, after C4). Read-only study of `engine/src/Rabbids` and the docs; nothing was built or run, and the game data is not in this worktree, so instance counts are the ones the docs state (with the doc named) and are blank where no doc counts them.

The model it assumes is `docs/after-finishing/coop.md` sections 4, 5 and 12: the host runs the world; a guest runs its own player (slot 0 on every machine) and shows the host's world; the host's body on a guest is a `Player::remote` slot. Marks: a file and line is something I opened; "decision" is a proposal of this study, not a fact about the original.

## SUMMARY

### Counts

137 classes are registered by `registerClass<>` (136 in `Rabbids/Library/Library.cpp`, `SoundAction` in `Audio/SoundPlayers.cpp`). Each carries one to three letters; the first is its main one.

| Letter | Meaning | Main letter | Any letter |
|---|---|---|---|
| H | host-only logic | 27 | 33 |
| P | persistent world state with a SaveManager record | 11 | 15 |
| T | transient transform/animation state | 6 | 12 |
| E | one-shot events | 7 | 36 |
| C | cosmetic/local, unsynced | 31 | 33 |
| L | the local player's UI/input/inventory | 52 | 56 |
| X | needs a design decision | 3 | 18 |

- 15 classes carry P: 13 have a **world record** (the `World` struct of `SaveManager.h:379`, 13 record kinds) and two (`MissionManager`, `RessourcesManager`) a profile record (missions: captured at each change, `MissionManager.cpp:522, :775, :788`; resources: by `snapshot()` at a bed, an area load or a death). The 13: `Door`, `Ladder`, `AI_InteractiveObjectCallback` (two kinds: `loots`, `dialogs`), `PickableObject` and `AI_MineTrap` (both `pickups`), `HUB_CCTV`, `C4_Wall`, `MountedWeapon`, `Sequencer_LD`, `ActivatorEvent`, `ScannerPickable`, `AI_Spawner_Template`, `AI_Horde`.
- 83 classes have L (52) or C (31) as their main letter: **no replication work** (about 60 % of the registered classes; a few of them are the receiving side of an event another class sends).27 are host-only logic (H): they need a switch that turns them off on a guest, not a message.
- 55 classes carry a P, T, E or X letter: that is the replication work. 18 carry an X; the decisions are listed at the end.

### The 15 classes that matter most for playing the campaign together

| # | Class | Why | How it reaches the guest |
|---|---|---|---|
| 1 | `sharedLib::TriggerExec` (and `Sequencer_LD`, `ActivatorEvent`, the mission scripts) | 797 sequencers, 5,423 triggers; every mission step is an exec: `Exec_GaoControlFlagSet` 1,300 calls, `Exec_MdfActive` 291, mission calls over 190 | **Exec replay** at `ai::Trigger::run` (`Triggers/Trigger.cpp:95`) plus the sequencers' own records (P); the guest's sequencers off |
| 2 | `Door` | 234 doors; every area is doors | P `doorWrite` (one record per open/close pair and lock change) + E at the start of the move + guest "use" request to the host |
| 3 | `AI_InteractiveObjectCallback` (loot) | every container, the chest, corpses | request/reply for the contents (they are drawn with the machine's random generator), P `lootWrite` is per player (coop.md 7), E open/close |
| 4 | `PickableObject` | ammo, medicine, quest items, dropped bags | P `pickupWrite` (per player taken set), E spawn/destroy for run-time ones |
| 5 | `AI_Spawner_Template` | 1,304 spawners, every zombie of the story | T (done in C3), E spawn (id), P `spawnerWrite` |
| 6 | `AI_Horde` | 25 hordes (M03 and every set piece) | E spawn with an id (C3's id is the spawner's save key, hordes have none), P `hordeWrite` |
| 7 | `BunnyActor` / `BunnyPuppet` | the enemy: state, hits, grabs, death, specials | T (done for spawner zombies), E death/grab/special, hits guest -> host (done) |
| 8 | `GPE_Destructible_Gen` | 28 (26 explosive barrels and tanks) | E destroyed (direction, impulse), host decides the chain |
| 9 | `Effect_Explosion` | grenades, molotov, barrels, explosive zombies, spit, C4 | E start (template, position, type, duration), damage host-side |
| 10 | `AI_Mover` | 104 lifts, sliding doors, cages, fans | E start/stop (`Exec_Move`, covered by exec replay) + position at 5 to 10 Hz for a lift a player rides |
| 11 | `MissionManager` | objectives, banners, minimap markers | E per call (all calls are execs, covered by exec replay) and its profile record, captured at each change |
| 12 | `MountedWeapon` | the mounted guns | P `mountedWeaponWrite` (ammo), X one user at a time, E fire events |
| 13 | `HUB_CCTV` + `ScannerPickable` (the CCTV, scanner and macro-map chain) | the scan/CCTV loop of the Safe House | P `hubWrite` and `scannerWrite`; `CCTV_Office` itself is L (one desk) |
| 14 | `C4_Wall` and `Ladder` | one-way world changes the story blocks on | P `c4Write`, `ladderWrite` (guest applies `stateApply(true)` / the unfold path) |
| 15 | `Projectile_Throwing` / `Weapon_Entity_Disposable` | grenades, molotov, flares thrown by either player | E throw request to the host, host owns it (T in flight, E at the impact) |

Close behind: `ActivatorEvent` (cinematics, C10), `Dialog` (267 line calls), `InteractiveObjects` (38 generators and switches, no record at all), `AI_MineTrap`, `ItemsDropManager`, `SynchroLoading`, `Sondra`.

### What the code says that changes the plan

1. **There is no single creation choke point.** coop.md 3.4 and 5.2 name the entity manager's request queue. In the gamecode it serves the zombies (`AI_Spawner_Template.cpp:185`, `EnemyInWave.cpp`), the player zombie spawner (`PlayerZombieSpawner.cpp`), `Entity.cpp:80` and `ActorDamage.cpp`, 12 mentions in 8 files. Effects, projectiles, dropped items, C4 explosions and mines are made by `OBJ_Duplicate` directly: **103 sites in 46 files** (`grep -rn OBJ_Duplicate engine/src/Rabbids`), and destroyed by `OBJ_DestroyRequest` (72 sites, 33 files). A spawn/destroy event stream belongs on those two natives (`LyN/World`), with a class filter, not on the request queue. Id of a run-time object: the host's own counter, sent in the spawn event; a placed object's id is its `saveKeyGet()` (same on every machine, what C3 already uses for spawners).
2. **The gamecode's random generator decides world-visible things, and each machine seeds it differently.** `CharactersCyclingManager::reset` reseeds it with the local clock's second (`Puppet/Outfits/CharactersCyclingManager.cpp:130`). `g_zd_Random` / `g_zd_RandomTable` are used by 30 files; those that matter for a shared world: zombie outfits (`CharactersCyclingManager.cpp:381`), loot container contents (`AI_InteractiveObjectCallback.cpp:183`), the cinematic skip roll (`ActivatorEvent.cpp:172`), the dialogue line pick (`DialogManager.cpp:255`), `Section_LD`'s path, `EnemyInWave` spawn points, `RessourcesManager`, `ItemsDropManager`, and 20 more files. For every one the **host's result must travel with the event** (outfit ids, item list, skip flag, line index), never the seed.
3. **The record hooks cover persistence, not transient state.** The 13 records are written only for objects with their save flag (`m_Save`) and only into the current map (`SaveManager::currentWorld()`, `SaveManagerOptions.cpp:334`). `Door` writes at Opened and Closed (`DoorStates.cpp:108, :478`), not when the move starts. The loads are the guest's catch-up for free: at a join, or an area change, send `worlds_[currentMap]` (the same lists a save writes). Everything a script switches on or off without a record (lights, spawners switched on, objects applied or hidden) travels as **exec replay**, item 4.
4. **Exec replay is the cheap way to cover most script effects.** `ai::Trigger` holds the method hash (`operation_`), the class (`classId_`), the target key (`objectKey_`, 0 = the owner's own object) and the parameter bytes; `run()` is the one place 6,302 of the data's 6,600 calls pass (`Trigger.cpp:95`; the other 298 are the event lists' cues through `runCueStock`, `:141`). On the host, forward every exec trigger (method name starts with `Exec_`) to the guest; the guest finds the target's AI instance by key and class and calls the registered method (the engine's class registrator, as `Trigger::bind` does). Needs the guest's own `Sequencer_LD` / `ActivatorEvent` / `Door` AIs switched off (item 5) so the exec is not run twice. Exec methods that read "the player" (slot 0: `Exec_Teleporter`, `Exec_ForcePlayerMoves_Set`, `Exec_StartPlayerAction`, `Exec_SwitchPlayerFlashLightMode`...) then act on each machine's own player; that is the right result for most and a C6 decision for the rest.
5. **A guest still runs everything but the zombies.** The only seams today are `Entity::afterPhysics` (`Entity.cpp:275`), `BunnyActor::mayThink` (`BunnyActor.cpp:568`), the paf intercept (`DamageInfo.cpp:136`) and `PlayerManager` update (`CoopLink::update`). `AIManager` has no master gate yet, although coop.md 12 (C3) names it: the guest's `Sequencer_LD`, `Door`, `AI_Horde`, `AI_Spawner_Template`, `Section_LD`, `AI_Mover`, `GPE_Destructible_Gen` and `ActivatorEvent` still run on their own copy of the world. Step 0 of the order below closes that; every class marked H or P/T/E here needs it.
6. **Policy conflict to settle before the loot and pick-up hooks.** coop.md 7 says world loot is per player (a per-player taken set on the host) and dropped items are shared. A guest's `lootWrite`/`pickupWrite` must therefore NOT be forwarded as a shared record write: it is the guest's taken set. Only the world-fact records (doors, ladders, C4, hubs, scanned, spawners, hordes, sequencers, activators, mounted ammo, map mines) are shared.

### Recommended order (cheapest first)

| Step | What | Classes it covers | Size |
|---|---|---|---|
| 0 | **Guest gate**: the models of the H classes (and the P/T/E classes' own logic) do not update on a guest; one switch in `AIManager`'s update over the class list. The list is not simply "all H": the classes that change the world (`Sequencer_LD`, `AI_Spawner_Template`, `AI_Horde`, `Section_LD`, `AI_Mover`, `Door`'s own logic, `GPE_Destructible_Gen`, `ActivatorEvent`, `InteractiveObjects`, `CheckPoint`, `Sondra`) go off; H managers that only read the world (`EnemyManager` for the music, `InterestManager`) may stay on | all of them; without it every later step doubles | small, risky for the guest's own player (regress: a single-player run must not change) |
| 1 | **World-record funnel**: the 13 `SaveManager::*Write` functions (`SaveManagerOptions.cpp:342` to `:493`, plus `SaveManager.cpp:179, :192`) all end in `recordForWrite(world->…, key)`. Hook once: reliable event `{kind, key, payload}` to the guests; on the guest a `liveApply(kind, key)` per class that reuses the class's init-time `*Read` path (13 read sites: `Door.cpp:461`, `C4_Wall.cpp:81` `stateApply`, `PickableObject.cpp:122`, `MovementAreas.cpp:163`, `AI_Spawner_Template.cpp:109`, `AI_Horde.cpp:72`, `Sequencer_LD.cpp:139`, `ActivatorEvent.cpp:178`, `ScannerPickable.cpp:168`, `LootSpawners.cpp:49`, `AppMountedWeapon.cpp:201`). The same code sends `worlds_[currentMap]` to a guest at a join | doors, ladders, C4, hubs, scanner state, spawners done, hordes' waves, sequencers' bits, cinematics done, mounted ammo, map mines; and the late-join catch-up | small to medium: one funnel, 13 small apply functions |
| 2 | **Exec replay** at `Trigger::run` | the mission scripts: `Exec_GaoControlFlagSet`, `MdfActive`, `MultipleCustomBitsSet`, missions (108 + 84 + ...), `Exec_OpenDoor/CloseDoor/Lock/UnlockAll`, dialogue, weather, fades, `Exec_Move`, `Exec_OnOffWave`, `Exec_SeqStart`; covers `MissionManager`, `Dialog`, `WeatherManager`, `AI_Mover` start/stop | medium; most of the campaign's state with one hook |
| 3 | **Requests guest -> host**: "use" on a door, a container, a pick-up, a bed, a lockpick or digicode result, a thrown item, a mounted gun | `Door`, `AI_InteractiveObjectCallback`, `PickableObject`, `AppDoorPicking`, `APPDigicode`, `Weapon_Entity_Disposable`, `MountedWeapon`, `InteractiveBed` | medium; reuses the `Door::open(opener…)` entry that takes a `Player*` |
| 4 | **Spawn/destroy stream** on `OBJ_Duplicate` / `OBJ_DestroyRequest` for a class list (zombies of hordes, `PickableObject` drops, `Projectile_Throwing`, `Effect_Explosion`, `AI_Trap`) with the host's counter as id; the guest builds from the template key and the ids of the outfit | `AI_Horde` zombies, dropped items, thrown items, explosions, fire puddles, traps | medium to large; replaces C3's spawner-key id |
| 5 | **Zombie state, extended**: awareness byte (the music's stress), outfit ids, death/grab/special events, headshot flag | `BunnyActor`, `BunnyPuppet`, `EnemyManager` | medium |
| 6 | **Loot contents**: request/reply of a container's items, the per-player taken set, the corpse containers' contents from `ItemsDropManager` | `AI_InteractiveObjectCallback`, `PickableObject`, `ItemsDropManager`, `RessourcesManager` | medium (with C7) |
| 7 | **Destructibles, explosions, fire**: E destroyed / effect start with ids; host damage over every body | `GPE_Destructible_Gen`, `Effect_Explosion`, `C4_Wall` plant, `AI_MineTrap` | medium |
| 8 | **Movers' position correction** and the lift passengers | `AI_Mover` | small |
| 9 | The cinematic start and hidden bodies, area changes (C10, C6): `ActivatorEvent`, `SynchroLoading`, `ShortcutLoading`, `DynLoading` | | belongs to C6 and C10 |

Check for steps 1 and 2 (state digest, coop.md 12 C5 row): both machines print a hash of the 13 record lists of the current map and of the objects' apply bits; compared at checkpoints. Step 1 alone gives a testable result after one session: open a door, kill a spawner's zombie, blow a C4 wall.

---

## Class table

Paths are under `engine/src/Rabbids/`. "Count" is what a doc states (the source doc is named in the note when it matters); blank means no doc counts it. Record kind (P) is the `SaveManager::World` list in `Save/SaveManager/SaveManager.h:379`; line numbers are the write site.

### Player, cameras (10)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `PlayableActor` | `Player/PlayableActor/PlayableActor.h` | L,T | slots 0..3 | Slot 0 is the machine's own actor and never replicated. A remote body (slot 1..3, `Player::remote`, made by `PlayerManager::remotePlayerMake`) takes pose from the net: T, 20 Hz, already sent by C3 (`CoopLink` `kPacketPlayerPose`: position, sight, banking). Still to send for C8: action id and time, aim pitch, torch mode, held weapon type, crouch/climb flags. Health and death are E (host decides damage; death starts the ragdoll on every machine, section 6 of coop.md). |
| `HumanPuppetFPS` | `Player/HumanPuppetFPS/HumanPuppetFPS.h` | L |  | First-person arms of the machine's own player. Never replicated. |
| `HumanPuppetThird` | `Player/HumanPuppetThird/HumanPuppetThird.h` | L,T |  | Own third-person body (kneel, grabs, kills). Remote bodies use it for their look (C8): needs the remote's DNA (survivor record) once and an action id and time at 20 Hz. |
| `CAM_BaseCamera` | `Camera/BaseCameras.h` | L |  | The local player's cameras. Never replicated. |
| `CAM_CinematicCamera` | `Camera/BaseCameras.h` | L,E |  | Plays on each machine's own view; starts by the cinematic event (see `ActivatorEvent`). |
| `CAM_PlayableActorCamera` | `Camera/CAM_PlayableActorCamera.h` | L |  | Own first-person camera (and its `kFlagMultiplayer` sound branch). Never replicated. |
| `ViewportManager` | `Camera/ViewportManager.h` | L |  | Views of the local machine (4 engine views, none for remote players). |
| `PlayerManager` | `Player/PlayerManager/PlayerManager.h` | H,L |  | Slots, input, cinematic state. Local input/HUD part is L; the slot table is H (host: all slots; guest: slot 0 plus the host's body as a remote slot). Hard-wired player-0 sites are C6, not replication. |
| `Inventory` | `Player/Inventory.h` | L |  | Each machine owns its player's inventory (coop.md 5.1, 7). Only what a pick-up or a hand-over changes in the world is sent (`PickableObject`). |
| `GPE_TorchLight` | `Player/GPE_TorchLight.h` | C |  | Halo and flare on the third-person torch. A remote body's torch mode is one flag in its pose state; the effect is local. |

### Managers and brains (27)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `AIManager` | `Managers/AIManager.h` | H | 1 | Order of the managers' updates; the master gate for the guest (where the world's AI is switched off) goes here; nothing to send. |
| `AIDirector` | `Bunnies/Horde/AI_Horde.h` | H | 1 | Wii U horde director, inactive in the data (census 2.1). Nothing. |
| `EntityManager` | `Entity/EntityManager.h` | H,X | 1 | Request queue for zombies and entities that activate (about a dozen call sites). NOT the only creation path: 103 `OBJ_Duplicate` sites in 46 files make effects, projectiles, drops and explosions without it (see the summary). Design decision: the spawn/destroy stream hooks the natives (`OBJ_Duplicate`, `OBJ_DestroyRequest`, 72 sites in 33 files), not the request queue. |
| `BasicGlobal` | `Flow/Universe.h` | H | 1 | Global kit object. Nothing. |
| `Universe` | `Flow/Universe.h` | H | 1 | Owns `saves()` and the flow; host-only world state. The guest's copy runs the same code on its slot-2 save copy (C4). Nothing to send beyond the records below. |
| `LevelManager` | `Flow/LevelManager.h` | H | 1 | The level's player spawns; checkpoints move it. Host: C6 places several players. Nothing to replicate. |
| `OutgameManager` | `Flow/LevelManager.h` | L | 1 | Front-end camera and menu sounds. Local. |
| `ScoreManager` | `Flow/LevelManager.h` | L,X | 1 | Adds score events to the player's score; score is per player (C7). Decision: each machine keeps its own, the host sends kill credit as an event (who killed) so the guest's score counts its own kills. |
| `AchievementManager` | `Managers/AIManager.h` | L | 1 | Local achievements. Nothing. |
| `GameManager` | `Managers/GameManager.h` | L,H | 1 | Owns the HUD and the weapon tables (L); lists of `ProhibitedPlayerZombie` and discovered shortcuts are host (H). Nothing sent. |
| `GMatManager` | `Managers/GameMaterialManagers.h` | C | 1 | Material-sound tables. Local. |
| `MaterialAssociationManager` | `Managers/GameMaterialManagers.h` | C | 1 | Material tables. Local. |
| `MissionManager` | `Flow/Missions/MissionManager.h` | H,E,P | 1 | Missions and objectives, one object. Host decides (activate, validate, silence, reset: `MissionManager.h` lines 88 to 108); the profile's `missions` record is the persistent copy and is captured by the manager itself at each change (`SaveManager::missionsCapture`, `MissionManager.cpp:522, :775, :788`), so it is a second hook point beside the exec replay. The guest needs one E per call (mission id, objective id, kind) to show banners, recap and minimap markers; its own `update` chain must not complete objectives on its own (they read item counts of any player: host). |
| `TutorialManager` | `UserInterface/Hud/TutorialManager.h` | L | 1 | Tutorial prompts (49 `Exec_DisplayTutorial` calls). Each machine shows its own player's; records are in the profile, per player block (C7). |
| `EnemyManager` | `Bunnies/EnemyManager.h` | H,X | 1 | Zombies alive/dead lists, stress music, threat distance. Host runs it. Music stress is per listener: either each machine rates the host's zombie puppets locally (needs an awareness value 0..3 per zombie in the state update, one byte) or the host sends a stress value per player. |
| `InterestManager` | `Bunnies/InterestManager.h` | H,E | 1 | Zombie stimuli (noise). A guest's gunshot or footstep must reach the host's zombies: E, "stimulus at position, type, strength", sent with the shot event; the host feeds it in. |
| `InterestPoint` | `Bunnies/InterestManager.h` | H | 76 | Roaming points for zombies (zombies.md 5.11). Host only. |
| `ItemsDropManager` | `Gameplay/Loot/ItemsDropManager.h` | H,X | 1 | Deals items into zombies' loot by the player's needs (health, ammunition). Host decision; whose needs? Recommend the union over both players. The guest never sees it: it sees the corpse container's contents when it opens one (see `AI_InteractiveObjectCallback`). |
| `RessourcesManager` | `Gameplay/Loot/RessourcesManager.h` | H,P,X | 1 | Puts pick-ups at `RessourceSpawner` points by the profile's `ressourceDistribution` (profile record, captured by `snapshot()` at a bed, an area load or a death, not a world record) with the machine-local random generator; `Exec_RessourcesManager_Reroll` (9 calls). Guest must not roll its own: E at area load, "spawner key -> item type, count" list from the host (or the host sends the pick-ups it made as spawn events). |
| `CharactersCyclingManager` | `Puppet/Outfits/CharactersCyclingManager.h` | H,X | 1 | Makes the zombies' bodies with a RANDOM outfit from the shared generator, which its reset reseeds with the local clock's second (`CharactersCyclingManager.cpp:130`): two machines dress the same zombie differently. Decision: the spawn event carries the family and the shape ids (or the seed), and the guest builds the zombie from them. |
| `EnumObjectManager` | `Puppet/Outfits/CharactersCyclingManager.h` | C | 1 | Outfit lookup table (no state). Local. |
| `EnumListEnumManager` | `Puppet/Outfits/EnumManagers.h` | C | 1 | Outfit lookup table (no state). Local. |
| `EnumMtaManager` | `Puppet/Outfits/EnumManagers.h` | C | 1 | Outfit lookup table (no state). Local. |
| `EnumColorManager` | `Puppet/Outfits/EnumManagers.h` | C | 1 | Outfit lookup table (no state). Local. |
| `EnumSkinSetManager` | `Puppet/Outfits/EnumManagers.h` | C | 1 | Outfit lookup table (no state). Local. |
| `EnumTextileSetManager` | `Puppet/Outfits/EnumManagers.h` | C | 1 | Outfit lookup table (no state). Local. |
| `Shape_Manager` | `Puppet/Outfits/Shape_Manager.h` | C | per puppet | Body-part visibility of a puppet. Local; a remote body or zombie gets its look from the ids named in the spawn event. |

### Zombies, spawners, hordes (8)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `AI_Spawner_Template` | `Bunnies/Spawning/AI_Spawner_Template.h` | P,T,E | 1,304 (68 with triggers) | P: `spawnerWrite(key, dontRespawn)` at the zombie's death, only with `m_Save` (`AI_Spawner_Template.cpp:293`, record `spawners`); guest apply: status 2 (gone), drop its zombie. T: the spawner's one zombie, already sent by C3 (47 bytes a state: key, pose, action). E: the spawn itself (host counts `m_DelaiBeforeActivation`, spawns through the entity manager's request; `0x1023CF20`); the guest should not spawn on its own. Script methods (Exec_ChangeZombiPerception 212, Exec_RemoveSpawnedZombie 57, Exec_WakeUpSleeper 22) are host-side. |
| `AI_Horde` | `Bunnies/Horde/AI_Horde.h` | P,T,E | 25 | P: `hordeWrite(key, waveMask)` when the finished/can-activate mask changes (`AI_Horde.cpp:154`, only `m_Horde_Save`, first 32 waves). The zombies of a horde are made through spawners at run time and have no stable key (C3 counts only a spawner's own): needs the spawn event with an id from the host (E) and then T states. Exec_OnOffWave/KillWave (6 calls), Test_WaveThreshold (19): host. |
| `Section_LD` | `Bunnies/Spawning/Section_LD.h` | H,E | 62 (post-game Revisit worlds, 14 wait for a script) | Picks, at its first apply, with the seeded generator which spawners to switch on (491 objects, all spawners). Host decides; E "apply these object keys" (or covered by exec replay of its `m_TrigExec`). Without it two machines would pick different spawners. |
| `BunnyActor` | `Bunnies/BunnyActor/BunnyActor.h` | T,E | one per live zombie | The zombie. T: place, facing and the puppet's action (C3, spawner zombies only). E: death (kill type, who killed: for score and the corpse), grab begin/end (host decides, guest camera binds, 5.5), special types (screamer's scream, explosive zombie's explosion, spitter's spit, jammer), burning. Guest side: `mayThink()` false (done, `BunnyActor.cpp:568`). Hits go the other way: guest sends "zombie id, bone, damage" (done for the spawner zombies: `CoopLink::pafIntercept`). |
| `BunnyPuppet` | `Bunnies/BunnyPuppet/BunnyPuppet.h` | T,C |  | The zombie's body: action id and time come in the T state; footsteps, blood, gore and the ragdoll are local (C), settling where the host's does (5.5). |
| `PlayerZombieSpawner` | `Bunnies/Spawning/PlayerZombieSpawner.h` | H,X | 1 per dead survivor | The dead survivor's zombie (one `SaveManager::lastZombie_`, 0 in network games in the DLL). C9a makes it one per player. Host spawns; guests get it as a zombie (T). Not C5. |
| `ProhibitedPlayerZombie` | `Bunnies/Spawning/PlayerZombieSpawner.h` | H | 98 | Zones where a dead survivor's zombie is placed at the zone's object. Host only. |
| `Sondra` | `Gameplay/Sondra.h` | T,E | 2 with triggers (59 triggers) | The live ally of the Swamp and the Tower: an AI body that walks an ordered list of interest points and shoots. Host runs it. T: pose and action like a zombie (same state packet, key by object key); E: each shot (origin, direction) and her death/hide. |

### Doors, movers, traversal (10)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `Door` | `Gameplay/Doors/Door.h` | P,E | 234 (203 with triggers, 736 triggers) | P: `doorWrite(key, {state, unlockedBlockers, digicodeUnlockNumber})` at `closedEnter`/`openedEnter` (first change of `m_InitialState`, so every open/close pair) and on any lock change (`Door.cpp:205`, `:665`, `DoorBlocker.cpp:931`), record `doors`. Live apply on the guest: `Door::open(opener, force, sound, direction)` / the close path with the direction taken from `state` (1 or 2); `unlockedBlockers` is one bit per lock (`DoorBlocker::saveUnlocked`). The write is at the END of the move (Opened/Closed), so for a door the guest sees opening, E should be sent at `open()`/`close()` (start) with the direction, and the record on completion corrects it. A guest's E on a door goes to the host as a request ("use door K"); the host opens it with the remote `Player*` (opener side is computed from the opener). Smash/bash by zombies is host (door has damage_ and `smash`): E "door K smashed" and the `kFlagBroken` state. |
| `AI_Mover` | `Gameplay/AI_Mover.h` | T,E | 104 | Lifts, sliding doors, fans, cages, platforms. No save record. The motion is deterministic from `Exec_Move` start/stop (E, 46 starts and 3 stops in the data), so send start/stop with the host time and the mover's current leg and wait timer; add a corrected position at 5 to 10 Hz for a mover a player stands on (lift). 39 of the 104 are endless fans: no traffic after the start. |
| `Crossable_Gen` | `Gameplay/Traversal/Crossable_Gen.h` | H | 1,019 | Navigation links for zombies. Guest zombies are puppets: nothing. Host only. |
| `Ladder` | `Gameplay/Traversal/MovementAreas.h` | P,L | 37 | P: `ladderWrite(key, true)` when the ladder unfolds (`MovementAreas.cpp:242`, record `ladders`, one-way); guest apply: `unfolding_` path (reachPosition + sound). The climbing is the local player's (L) and the remote body's T state. |
| `CrouchArea` | `Gameplay/Traversal/MovementAreas.h` | L |  | Player-interaction area for the local player. Never replicated. |
| `SlideArea` | `Gameplay/Traversal/MovementAreas.h` | L | 31 | Local player's interaction area. |
| `ObstacleLow` | `Gameplay/Traversal/MovementAreas.h` | L | 279 | Local player's vault area. |
| `SynchroLoading` | `Flow/Loading/LoadingKinds.h` | X | 21 objects with triggers | Area change (airlocks, lifts). Coop.md 6: needs "all present" and the host starts the load for everyone: C6/C10, not C5. Event: "load state S" once all are in range. |
| `ShortcutLoading` | `Flow/Loading/LoadingKinds.h` | X |  | Manholes (macro map travel). Same decision as `SynchroLoading`. |
| `DynLoading` | `Flow/Loading/LoadingKinds.h` | C,X | 93 (92 `Test_PivotInBV`, key 0) | Streams the next rooms when a player is in a zone. Each machine runs it over ALL its slots (the remote body is on every machine), so both stream the same rooms without traffic; C6 changes key 0 to "any player". Waiting streaming doors (52) are covered by the door E. |

### Loot, pickups, items (6)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `AI_InteractiveObjectCallback` | `Gameplay/Loot/AI_InteractiveObjectCallback.h` | P,E,X | 113 name a hub (docs); lockers, boxes, chest, bodies | The loot container (type 2 = a zombie's body, 6 = the Safe House chest). P: `lootWrite(key, items)` when it is closed after a search (`:909`, only `m_Save`) and again by `AppInventory` after a take (`AppInventory.cpp:1063`, "even when m_Save is false"), record `loots`; `dialogWrite(key, index)` (`:874`, record `dialogs`) for the dialogue index. The items are drawn RANDOMLY at reset (`m_isRandomGenerated`, `g_zd_Random`, line 183), so the guest's copy holds other items: contents must come from the host at open time (request "open container K", reply item list), not from the record. Policy (coop.md 7): world loot is per player, so the host keeps a per-player taken set and the record is NOT a shared overwrite: do not forward a guest's `lootWrite` to the host's record. Open animation (parts open/close, sounds) is E, 2 events (open, close) with the container key. |
| `PickableObject` | `Gameplay/Loot/PickableObject.h` | P,E,T | 13 with triggers (14 triggers) | P: `pickupWrite(key, true)` at the use, only `m_Save` (`PickableObject.cpp:209`, record `pickups`); at init `picked_` is read back and the object destroyed. Policy (coop.md 7): a pick-up is per player, so on the guest it is a local "taken" and the host keeps the per-player set. Dropped items and items a zombie or the resources manager spawns (`m_Pickable` copies) are run-time objects: E spawn (type, count, position) and E destroy, shared so players hand things over; falling dropped items need T until at rest. 13 pick-ups have `m_PickedUpExecTriggers` (script effects: host). |
| `RessourceSpawner` | `Gameplay/Loot/LootSpawners.h` | H,E | 203 spawner zones (census 2.2) | A point the resources manager puts one item at. Host decides; the pick-up is a spawn E (see `RessourcesManager`). |
| `HUB_CCTV` | `Gameplay/Loot/LootSpawners.h` | P,L |  | P: `hubWrite(key, scanned)` when the hub's camera is analysed (`LootSpawners.cpp:69`, record `hubs`); the profile's `scannedHub` (HUBStatus) is a profile record. Guest apply: `scanned_ = true` (resources manager's area scanned). Scanning itself is the local UI. |
| `AI_Trap` | `Gameplay/Hazards/Traps.h` | E,T |  | The placed (thrown) trap's state machine (arm, fuse). A player's planted trap: E spawn (host owns it), the explosion E. |
| `AI_MineTrap` | `Gameplay/Hazards/Traps.h` | P,E | the map mines (the Catacombs' two, the Gas Station's trap) | P: `pickupWrite(key, true)` when a map mine explodes (`Traps.cpp:351`, only a "saved pickup"). E: mine armed/explodes (proximity: host over all players' positions). |

### Hazards and destructibles (9)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `GPE_Destructible` | `Gameplay/Hazards/Destructible.h` | E |  | Base of the destructibles; its owner group is never used in the data (census). See `GPE_Destructible_Gen`. |
| `GPE_Destructible_Gen` | `Gameplay/Hazards/Destructible.h` | E,H | 28 (26 barrels and gas tanks; 28 with 168 triggers) | Host decides damage and the chain of explosions. No save record. E: "destroyed K, hit direction, impulse" (the guest plays the destruction and the debris locally), plus the leak/fire on tanks (`tank_leak`). The scripts' `TrigExec_ObjectDestroy` (26 calls) run on the host (exec replay). |
| `C4_Wall` | `Gameplay/Hazards/C4_Wall.h` | P,E |  | P: `c4Write(key, true)` at the explosion (`C4_Wall.cpp:209`, record `c4Walls`); guest apply: `stateApply(true)` (wall hidden). E: the plant and the countdown (beeps 1 s before) and the explosion effect (`Effect_Zone` copy made by `OBJ_Duplicate`, host only). |
| `GPE_ZonePaf` | `Gameplay/Hazards/Paffable.h` | H |  | Damage volume. Damage is the host's, over every player body in the zone. No state to send (script `Exec_ActivateZonePaf` is exec replay). |
| `AI_Paffable` | `Gameplay/Hazards/Paffable.h` | H,E |  | Shootable props (a hit ladder `Test_PaffableOnPaf` is the M4 corbak trigger). A guest's hit goes to the host as a paf; the host's test result drives the script; the guest sees the effect via the script's exec replay. |
| `RadarJammer` | `Gameplay/Hazards/Paffable.h` | H,C |  | Placed jammer: shootable (host) and a jam radius on each local player's minimap (C, computed from the machine's own position). |
| `MountedWeapon` | `Gameplay/MountedWeapon.h` | P,X,E |  | P: `mountedWeaponWrite(key, ammoRemaining)` when the player leaves the gun (`AppMountedWeapon.cpp:234`, record `mountedWeapons`). X: one user at a time (host arbitrates), the gun's heat/firing effects are local to the user and E for the other machine (a fire event: key, direction, so tracer, muzzle flash and sound play there; the hits are the user's own, decided locally and sent as pafs). |
| `MountedWeapon_Gun` | `Gameplay/MountedWeapon.h` | X,E |  | The gun entity: shares the arbitration and fire events of `MountedWeapon`. |
| `GPE_Raven` | `Gameplay/GPE_Raven.h` | C,E | about 71 objects: crows 39 + 3 landing, rats 29 (ambient_animals.md) | Cinematic props started by event tracks when a player enters a zone. Not AI. Each machine's own zone events start the same tracks only if both see the zone; safer E "start track K" from the host. Shooting one (paf) and its corpse pick-up: host, E. |

### Scripts, cinematics, dialogue (14)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `Sequencer_LD` | `Triggers/Sequencer_LD.h` | H,P,E | 797 objects, 1,614 sequences, 5,423 triggers | The mission scripts: tests then execs. Must run ONLY on the host (a guest running them would fire every exec twice and read its own slot 0). P: `sequencerWrite(key, {complete, details bit per saved sequence})` when `saveOnChange_` (`m_Save`, `Sequencer_LD.cpp:199`), record `sequencers`; guest apply: mark the sequences complete (restore path `:139`). The sequence's exec effects are the real traffic: see the exec replay in the summary. |
| `ActivatorEvent` | `Triggers/ActivatorEvent.h` | E,P,X | 200 objects with triggers (260); 21 lock inputs | The cinematic (`CineEVT_*`). P: `activatorWrite(key, true)` at the end when `save_` (`ActivatorEvent.cpp:309`, record `activators`; read at init `:178`: a done cinematic is skipped). E: start (host starts when all are in range, C10) with the key, and each machine plays the event's tracks on its own camera. X: its init rolls `skipProba_` with the machine's random generator (`:172`): another machine could skip a cinematic the host plays, so the host decides and sends the skip. |
| `sharedLib::TriggerExec` | `Triggers/TriggerExec.h` | H,E | 76 methods; 34 used, 2,376 calls | The 76 generic exec methods (`Exec_GaoControlFlagSet` 1,300 calls: apply/render an object, `Exec_MdfActive` 291, `Exec_OBJ_MultipleCustomBitsSet` 120, `Exec_ValidateMissionObjective` 108, `Exec_ValidateMissionInSilence` 84, `Exec_Teleport` 79, `Exec_StartFade` 63...). THE choke point for scripted changes: `ai::Trigger::run` (`Triggers/Trigger.cpp`, `0x102FE8D0`). Replaying the host's exec triggers on the guest (target object key, class, method hash, parameter bytes) covers most mission effects at once. Methods that target "the player" (`Exec_Teleporter`, `Exec_ForcePlayerMoves_Set`, `Exec_StartPlayerAction`...) read slot 0 and so act on each machine's own player: decision in C6. |
| `sharedLib::TriggerTest` | `Triggers/TriggerTest.h` | H | 43 methods; 2,108 calls | Tests (`Test_PivotInBV` 935...). Host only. Nothing sent; they read host state. |
| `Dialog` | `UserInterface/DialogManager.h` | E |  | Level dialogue lines (`Exec_Dialog_Play` 267 calls). Host's script decides, EVERY machine plays: E "dialog key, line index" (the random line pick uses the machine generator, `DialogManager.cpp:255`; send the chosen entry). |
| `DialogManager` | `UserInterface/DialogManager.h` | C | 1 | The one voice that plays a line (priority, radio). Local; started by the `Dialog` event. |
| `InteractiveObjects` | `Gameplay/Interactive/InteractiveObjects.h` | E,X | 38 with triggers (121) | Generators, switches, mission placeholders: one-shot/timer/on/off panels. No save record, so the state is not in any P hook: E "panel K state" when a panel is used or its timer fires (host). The prompt is shown by the local player's manager (L). |
| `InteractiveObjectsManager` | `Gameplay/Interactive/InteractiveObjects.h` | L,H | 1 | Picks each local player's interactive template per frame. On a guest only the local one (L); a guest's "use" becomes a request to the host. On the host the remote players' uses arrive as requests. |
| `InteractiveBed` | `Gameplay/Interactive/SafeHouseStations.h` | L,H,X | Safe House beds (the Safe House and the shelters) | The use starts the player's sleep (behaviour 0x4A) and the save/snapshot. The save is the host's (coop.md 6: a bed saves for all and revives): guest sends "sleep at bed K"; host decides. |
| `GPE_Workbench` | `Gameplay/Interactive/SafeHouseStations.h` | L | 4 (Safe House and three shelters) | Opens the local GamePad workbench application on the player's own inventory. |
| `CCTV_Office` | `Gameplay/Interactive/SafeHouseStations.h` | L | 1 | The desk that opens the CCTV application (local). `Exec_CCTV_Apply` (12 calls) is exec replay. The CCTV application's results are `HUB_CCTV` records. |
| `CheckPoint` | `Flow/LevelManager.h` | H,X | 140 | Moves the level manager's player spawn to the zone a player stands in. Host over all players; which player's checkpoint counts is C6. |
| `MapOverwriter` | `Flow/MapOverwriter.h` | C,H | 1 per mission state | Runs on each machine at area load (weather, achievements, spawn from the same data); nothing to send. |
| `MapOverwriter_PlayerStart` | `Flow/MapOverwriter.h` | H |  | The player start of a state (C6: placement of several players). |

### Scanner, minimap, GamePad (25)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `ScannerPickable` | `Gameplay/Scanner/ScannerPickable.h` | P,L | one per scannable object | P: `scannerWrite(key, state)` (none/detected/analysed) when a state changes (`ScannerPickable.cpp:234`, record `scanners`); guest apply: the state for the object (a door's hack result, a hub scanned). Scanning is the local pad (L). Decision: analysed is a world fact (shared), detected is local. |
| `MiniMap_Objective` | `Gameplay/Scanner/ScannerPickableKinds.h` | L | 126 | Objective markers; follow the mission state on each machine (the E of `MissionManager`). |
| `MiniMap_Danger` | `Gameplay/MiniMapElements.h` | L |  | Danger marker beside barrels and tanks; switched by the destructible's local state. |
| `MiniMap_AreaText` | `Gameplay/MiniMapElements.h` | L |  | Area labels. Local. |
| `MiniMap_Sector` | `Gameplay/MiniMapElements.h` | L |  | Sector tiles. Local. |
| `NavGeometryGhost` | `Gameplay/MiniMapElements.h` | L |  | Floor plans for the minimap. Local. |
| `SonarActorMdl` | `Gameplay/MiniMapElements.h` | L |  | Sonar entries; the remote bodies register one each (coop.md 9, T502). |
| `MiniMap` | `UserInterface/GamePad/MiniMap/MiniMap.h` | L | 1 | GamePad application 11, the local player's. |
| `DRCManager` | `UserInterface/GamePad/DrcManager/DRCManager.h` | L | 1 | The one GamePad (134 sites). Always the machine's own player's. |
| `AppInventory` | `UserInterface/GamePad/AppInventory/AppInventory.h` | L,E | 1 | Own inventory screen and the loot screen. The loot screen's take changes the container (see `AI_InteractiveObjectCallback`). |
| `AppMountedWeapon` | `UserInterface/GamePad/MountedWeapon/AppMountedWeapon.h` | L | 1 | The maintainer's gun controls and camera (local). |
| `APPAim` | `UserInterface/GamePad/AppAim/APPAim.h` | L | 1 | GamePad application of the local player. |
| `APPQuestItems` | `UserInterface/GamePad/APPQuestItems.h` | L | 1 | Local view of the profile's quest items; whose items count for missions is decided in C7 (coop.md 7: any player holds it). |
| `APPMacroMap` | `UserInterface/GamePad/MacroMap/APPMacroMap.h` | L | 1 | Local view; the map's shortcut state is in the host's profile (the host's save): E on change if shared. |
| `AppSlider` | `UserInterface/GamePad/APPMashing.h` | L | 1 | GamePad application of the local player. |
| `AppDoorPicking` | `UserInterface/GamePad/AppDoorPicking.h` | L | 1 | The lockpick mini-game (local UI). Its result is a request to the host: "unlock lock i of door K" (the `unlockedBlockers` bit of the door record). |
| `APPDigicode` | `UserInterface/GamePad/APPDigicode.h` | L | 1 | The digicode keypad (local UI). The entered code goes to the host as a request; the door record's `digicodeUnlockNumber` is the result. |
| `APPMashing` | `UserInterface/GamePad/APPMashing.h` | L | 1 | GamePad application of the local player. |
| `APP_CCTV` | `UserInterface/GamePad/APP_CCTV.h` | L | 1 | GamePad application of the local player. |
| `APPWorkbench` | `UserInterface/GamePad/Workbench/APPWorkbench.h` | L | 1 | GamePad application of the local player. |
| `MissionRecap` | `UserInterface/GamePad/MissionRecap.h` | L | 1 | GamePad application of the local player. |
| `APPWeaponLevel` | `UserInterface/GamePad/DrcSmallApps.h` | L | 1 | GamePad application of the local player. |
| `APPNotebook` | `UserInterface/GamePad/APPNotebook.h` | L | 1 | Pages acquired are profile records of the machine's own save; per player block or the host's (C7 decides). |
| `APPCharacterID` | `UserInterface/GamePad/DrcSmallApps.h` | L | 1 | GamePad application of the local player. |
| `APPGameManual` | `UserInterface/GamePad/APPGameManual.h` | L | 1 | Pages acquired are profile records of the machine's own save; per player block or the host's (C7 decides). |

### Weapons and effects (21)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `Weapon_Entity` | `Weapons/Weapon_Entity/Weapon_Entity.h` | L |  | The held weapon's logic of the local player. A remote body shows its weapon type from the pose state. |
| `Weapon_Entity_Disposable` | `Weapons/Weapon_Entity/Weapon_Entity_Disposable.h` | L,E |  | Hand grenade, molotov, flare in hand. The throw is E to the host (type, position, velocity) so the host owns the projectile. |
| `Weapon_Entity_HandToHand` | `Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h` | L |  | Bat, pickaxe: strike decided on the guest (5.5), the paf goes to the host (done for spawner zombies, `pafIntercept`). |
| `Weapon_Puppet` | `Weapons/Weapon_Puppet.h` | C |  | Weapon models, muzzle flash and casings. Local; the other player's shots arrive as a fire event. |
| `Projectile_Bullet` | `Weapons/Projectiles/ProjectileKinds.h` | C,E |  | Hit-scan, decided at the press by the shooter's machine. The hit is a paf (E to host). The other machine needs one cosmetic event per shot: origin, direction, weapon, impact point (tracer, flash, sound, impact effect). |
| `Projectile_Arrow` | `Weapons/Projectiles/ProjectileKinds.h` | C,E |  | Crossbow bolt (same as a bullet). |
| `Projectile_Throwing` | `Weapons/Projectiles/ProjectileKinds.h` | T,E |  | A thrown grenade/molotov/flare, a MOTION body. Host owns it after the throw event: T at 20 Hz while moving, E at the impact. |
| `Projectile_SentFromHand` | `Weapons/Projectiles/Projectile_SentFromHand.h` | T,E |  | The spitter's slime ball: a zombie's, so host: spawn and impact E, T in flight. |
| `Effect_BulletImpact` | `Weapons/Projectiles/Effect_Base.h` | C |  | Impact effect of a shot. Local, made from the shot event. |
| `Effect_Explosion` | `Weapons/Projectiles/Effect_Explosion.h` | E,H |  | Explosions and lasting zones (fire puddles, spit): the host decides, spawns and sends the pafs. E: "effect template, position, orientation, type (1 explosion, 2 lasting zone), duration" so each machine plays its own particles and sounds; damage is host (over every player body). |
| `SFX_ParticuleAutoDestroy` | `Effects/SFX_ParticuleAutoDestroy.h` | C |  | One-shot particle objects. Local. |
| `GFX_LightAnim` | `Effects/LightEffects.h` | C | 78 (census M037) | Light animation. Local, unsynced. |
| `SynchronizedBlink` | `Effects/LightEffects.h` | C |  | Flicker. Local, unsynced (coop.md 5.1). |
| `SFX_MaterialSetup` | `Effects/SFXManager.h` | C | 16 | Layer switches (the shelter rugs), driven by the apply bits scripts set (exec replay). Local. |
| `SFXManager` | `Effects/SFXManager.h` | C,E | 1 | Screen fades and impacts; `Exec_StartFade` (63 calls) is exec replay. Local drawing. |
| `WeatherManager` | `Effects/WeatherManager.h` | C,E | 1 | Rain and lightning run locally. The scripts read it (`Test_IsRaining` 12 calls: host) and set it (`Exec_LightWeather` 8, `Exec_HeavyWeather` 5, `Exec_StopWeather` 4): exec replay carries them. |
| `FireManager` | `UserInterface/Hud/FireManager.h` | L | 1 | The bridge between the FIRe HUD movies and the gamecode. Not fire in the world. |
| `FireLocalizer` | `UserInterface/Hud/FireManager.h` | L |  | Text lookup for the HUD. |
| `AimingHelpManager` | `Weapons/AimingHelper.h` | L | 1 | Aim assist of the local pad. |
| `AimingHelper` | `Weapons/AimingHelper.h` | L | 4 | Aim assist targets. |
| `ObjOwner` | `Weapons/AimingHelper.h` | L |  | Helper of the aim assist. |

### Sound and music (7)

| Class | File | Letters | Count | What a guest needs; what is sent |
|---|---|---|---|---|
| `SoundManager` | `Audio/SoundManager.h` | C | 1 | Listener and global sound parameters: local. |
| `SoundAreaForManager` | `Audio/SoundPlayers.h` | C |  | Sound zones, local. |
| `SoundBankObject` | `Audio/SoundPlayers.h` | C |  | Sound banks. Local. |
| `SND_DistancePlayer` | `Audio/SoundPlayers.h` | C |  | Distance sounds. Local. |
| `SoundAction` | `Audio/SoundPlayers.cpp` | C |  | Sound action on an object. Local. |
| `MusicManager` | `Audio/Music.h` | C,X | 1 | Music priority and state, local. It reads the stress (`EnemyManager`, X) and mission states (replicated). |
| `MusicPlayer` | `Audio/Music.h` | C | 153 with triggers (260) | Music objects with start/stop tests and execs. Their tests read world and mission state, which each machine has by replication; run locally. |

## What the shipped data has (from the docs, by class)

The census of the data (`docs/formats/census.md` 2.1) counts 8,034 AI instances in 169 classes over 6,493 objects; the gamecode registers the classes above, 15 of them with no object in the data. Instances the docs count: `AI_Spawner_Template` 1,304 (`docs/gameplay/zombie_types.md`); `Crossable_Gen` 1,019 (zombies.md 6.2); `Sequencer_LD` 797 with 1,614 sequences and 5,423 triggers (scripts.md); `Door` 234 (doors.md); `ObstacleLow` 279 and `Ladder` 37 and `SlideArea` 31 (player.md); `CheckPoint` 140; `MiniMap_Objective` 126; `AI_Mover` 104 (mover.md); `ProhibitedPlayerZombie` 98; `DynLoading` 93; `InterestPoint` 76; `GFX_LightAnim` 78; `Section_LD` 62; `GPE_Destructible_Gen` 28; `AI_Horde` 25; `SFX_MaterialSetup` 16; ambient animals about 71 (ambient_animals.md); loot containers that name a hub 113 (known-bugs.md). Objects with triggers: `Door` 203, `ActivatorEvent` 200, `MusicPlayer` 153, `AI_Spawner_Template` 68, `InteractiveObjects` 38, `AI_Horde` 25, `SynchroLoading` 21, `PickableObject` 13, `Sondra` 2. Total counts of loot containers, pick-ups, `ActivatorEvent`s, `ScannerPickable`s and mounted guns are in no doc; `tools/level_scripts.py --classes` (needs the game data) prints them.

### Not gamecode classes, but needing sync

- **Dynamic props**: 731 objects with a dynamic body, 519 of them `PFB_GPE_PHY_*` props (barrels, cans, chairs...) with no AI (`docs/formats/motion.md` line 619). The host's physics runs them; T (position and rotation) for the awake ones near a player, or leave them local and accept drift (decision, probably "local plus snap when a player pushes it"). No class to hook: it is the MOTION world (`LyN/Motion`).
- **Ragdolls**: local, settle where the host's ended (coop.md 5.5).
- **Objects switched by scripts without an AI** (lights, particles, geometry via `Exec_GaoControlFlagSet`): exec replay.
- **43 AI classes the gamecode does not register** (census 2.1): inert in the engine's world, nothing to replicate; 73 objects have only such classes, and no shipped script acts on them (marker sweep M032).

## Open design decisions (the X letters)

1. Where the guest gate lives and its class list (step 0). A wrong list breaks the guest's own player.
2. Exec replay: which `Exec_` methods are replayed as they are, which act on "each machine's player" and which are host-only (`Exec_ZombieInfoGet`, `Exec_GetPlayerObject` write results back into the trigger).
3. Per-player taken sets for pick-ups and loot (coop.md 7) against the shared records: what the host stores and what a rejoining guest gets back.
4. Container contents: request/reply at the first open, or the host sends the contents of every container in the guest's area at the join. (Drawn with the machine's random generator at reset.)
5. Outfit identity of a zombie (family and shape ids in the spawn event).
6. The id of a run-time object (host counter in the spawn event) and the class filter on `OBJ_Duplicate` (cosmetic duplicates must not be replicated).
7. Cinematic skip roll, dialogue line, `Section_LD` path: host rolls, result travels.
8. `ItemsDropManager`: whose needs (health, ammunition) decide the zombies' loot with two players.
9. `EnemyManager` stress: per-zombie awareness in the state, or the host sends a stress value per player.
10. Score and kill credit per player (`ScoreManager`): the event carries who killed.
11. Mounted gun arbitration (one user), and what the other machine sees of the gun's fire.
12. `CheckPoint`, `SynchroLoading`, `ShortcutLoading`, `InteractiveBed`: whose position or whose presence counts (C6).
13. `InteractiveObjects` (generators, switches) have no record: their on/off state is not in a save at all; E per use, and what a late joiner sees (the sequencers' records that the switch drives).
14. Thrown items: who owns them (recommended: host after the throw event).


## Physics objects (added with the physics plan, coop.md 12.11)

| Kind | Count in the data | Reads it | Replicate? |
|---|---|---|---|
| Zombie ragdolls (`Fixed_Part_skeleton.mtn`, 11 bodies) | every zombie body | the loot interaction point, feeding, the zombies' targets, the hit map's follow-up | **yes**: the host streams the bodies while a zombie is in ragdoll (12.11) |
| Corpses at rest (lootable) | the dead of the level | loot, `corpses` list, saves | **yes**: the final rest pose, reliable |
| Doors (keyframed type 2 and door zones, 228) | 234 doors | prompts, locks, the navmesh links, zombies' bash | **yes**: state named (12.10), place by the level objects' places |
| Shelves (commodes: a lock and a placed object) | 10 | the door's `locked()` and prompt | **yes**: the lock's state (12.10), place by the level objects' places |
| Lifts, movers, cages, fans (`AI_Mover`, keyframed) | 104 | players riding, zombies' navmesh | **yes**: starts by exec replay (done), the car's place by the level objects' places (done) |
| Destructibles (`GPE_Destructible_Gen`) | 28 | damage, explosions, scripts' tests | **yes**: destroyed event; debris per machine |
| Thrown projectiles, mines, C4 | run-time | damage | **yes**: the host owns them |
| Dropped loot that falls (`PickableObject`) | run-time | walking to it, the taken set | **yes**: spawn event with the rest place |
| Small props `PFB_GPE_PHY_*` (dynamic, 768 in the game) | 768 | nothing in the gamecode or scripts | **no**: per machine (a prop in a doorway on one machine only blocks a door there) |
| `GPE_MovableObjects` (zone-pushed props) | 0 placed | none | no |
| Plastic curtains, hanging decor, shells, debris, blood | many | none | no |
| A prop a player climbs or pushes as a step | none found | the player's DYN | needs a decision if one is found |
