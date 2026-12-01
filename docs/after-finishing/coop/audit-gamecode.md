# Co-op audit: where the gamecode assumes one player

Read-only audit of the worktree `coop-0da849` (branch `coop`, tip `adfac979a`). Source under `engine/src`. Paths below are relative to `engine/src` unless they start with `docs/`. Nothing was edited, built or run.

## 0. How to read the numbers

**Classes** used in every table:

| Tag | Meaning |
|---|---|
| (a) | already goes through a slot / index / target API (`player(i)`, `slot(i)`, a `Player*` or `PlayableActor*` passed in, an entity-type test): easy, usually nothing to do |
| (b) | hard-wires player 0 / "the" player (`slot(0)`, `player(0)`, `slotActive(0)`, `slots_[0]`, `playerActor(0)`, `PlayerManager::actor()`): must change |
| (c) | loops over the four slots: already the right shape, the loop only needs more than one live slot |
| (d) | needs a design decision (whose camera, whose inventory, "first valid player" idiom, global cinematic or flow state) |

**Method.** `grep -rn "PlayerManager::instance()" Rabbids` gives 251 sites. Each was classified by the body of its enclosing function with a script (heuristic, expect about +-10 sites of error per bucket), then the representative sites in every area were read by hand. Raw literal counts are exact greps.

**Caveat on data.** `references/` is absent from this worktree, so the number of data objects that use each trigger variant (for example how many of the 935 `Test_PivotInBV` use mode 0 / key object 0 versus the by-type mode) was not counted. Where a data question matters it is marked `DATA?`.

### 0.1 Headline numbers

| Pattern | Count |
|---|---|
| `PlayerManager::instance()` call sites in `Rabbids/` | **251** (none in `LyN/`, `Host/`, `Abi/`: the engine and host never reach the player manager) |
| ...in game code, per family | UserInterface 67, Gameplay 40, Triggers 27, Flow 25, Inspection 14 (tools), Bunnies 13, TestSupport 12 (tools), Save 11, Player 10, Managers 8, Camera 6, Behaviours 5, Effects 5, Weapons 5, Entity 2, Audio 1 |
| Raw `slot(0)` / `player(0)` / `slotActive(0)` / `slots_[0]` | **68** (7 of them in Inspection/TestSupport tools) + 3 `playerActor(0)` in `Triggers/TriggerExecPlayer.cpp` |
| Classification of the 251 (primary bucket) | (b) player 0 hard-wired **61**; (a) slot-index API 16; (c) loops over 4 slots **24**; single-actor accessors (`->actor()`, `puppet()`, `camera()`) 24; input reads 7; global cinematic state 19; global config / text bank 29; manager-wide lists (minimap, doors, sonar) 27; survivor names, key bindings, HUD flags 16; other 28 |
| `PlayerManager::actor()` (the one actor) callers | 36 (17 are tools/tests) |
| `kEntityTypePlayer` (0x15) entity-type tests | 21 in 7 files: all type-based, so they already match any player entity |
| The constant `4` re-declared per file (`kPlayerSlotCount`, `kPlayerSlots`, `kMaxPlayers`) | 55 uses in 21 files |
| `GameFlow::kFlagMultiplayer` (the DLL's versus / King of Zombies flag) branches | **31** in 20 files; most turn campaign features OFF (missions, death flow, saves, HUD) |
| `DRCManager::instance()` (the single GamePad: inventory, map, scanner, quest items) | **134** call sites |
| `gameHud()` (one HUD) | 73 |
| `abi_map.csv` natives that take "the player" | **0** (only `IO_Joystick*` take a pad index, 4 XInput pads exist in `LyN/Input`) |
| `LyN/` references to "the player" | **0 in logic**: only a comment-level mention of the sector raise (`ViD_SectoUpdateApply`, called per actor by `PlayableActorPuppets.cpp:408`, count-based per caller) and the single sound listener |

### 0.2 The structural root (what makes everything else single-player)

`Rabbids/Player/PlayerManager/PlayerManager.h` is **manager, controller and player 0 in one object**:

- `PlayableActor* actor_`, `CAM_PlayableActorCamera* camera_`, `Player player_ // slot 0`, `bool active_ // slot 0's +0x10C4`, `count_` (header lines 635, 822-826).
- `slot(i)` returns `&player_` only for `i == 0`; `slotActive(i)` is `i == 0 && active_`; `player(i)` the same (header 356-363). `playerAdd` / `playerSpawn` / `playerPlace` return early for `index != 0` (`PlayerManager.cpp` ~680-760).
- The input state (`held_`, `changed_`, `wasHeld_`, `menuHeld_`, `actionSet_`, double-press table, `options`, key bindings) is one set of arrays, and `Player::controller` points back at the manager (`PlayerManagerState.h:191`, "[I] the manager's input stands in for the controller"). 108 sites read input through that pointer (`held`, `pressed`, `changed`, `menuPressed`...), 13 families.
- The DLL's real design is 4 slots, each with its own controller (+0x34), camera (+0x38), actor (+0x44), pad (+0x2C) and a `state` (0 survivor, 1 commander). The port keeps the `Player` struct per slot already (`Player::index`, `pad`, `type`, `cameras[2]`, `view`, `kills`, `score`, `playTime`) and everything downstream of `Player*` is per-player. So the cheap and correct fix is to move `actor_/camera_/player_/active_/controller state` into an array of 4 slot records and make `slot/slotActive/player/playerAdd/playerSpawn/playerPlace/createPlayer` index it. That alone converts most of the 61 "hard0" sites into slot-aware code, because they already use `slot(0)`, not `actor_`.

### 0.3 The five riskiest findings (summary)

1. **PlayerManager conflates manager + controller + slot 0** (0.2). One input state, one actor, one camera. Every other area depends on splitting it.
2. **The campaign is turned off by the DLL's own multiplayer flag.** 31 `kFlagMultiplayer` branches switch off missions (`MissionManager.cpp:449, 837`), the death/rebirth bookkeeping (`GameFlowDeath.cpp:138`), the player-zombie spawner (`PlayerZombieSpawner.cpp:95`), the death event (`PlayableActorHealth.cpp:313`), the HUD and flashlight. Co-op must not set bit 6; it needs its own "more than one local survivor" predicate and the `playerCount() != 1` / `players < 2` gates (`DRCManager.cpp:529`, `GameFlowSession.cpp`) re-audited.
3. **Death, rebirth and the Safe House are one global state machine.** The flow's death state (0x1B), `lifeEnded_`, the rebirth loading (`GameFlowDeath.cpp`), `SaveManager::rebirth`, one `lastZombie_` record and one `PlayerZombieSpawner` record all assume that the one survivor dying ends the session and reloads the Safe House state for everybody. A per-player death with the others still playing has no counterpart in the original.
4. **Zones/streaming triggers test "player 0" in the data.** 92 of the 93 `DynLoading` objects use `Test_PivotInBV` mode 0 with key object 0 (docs/gameplay/flow/streaming.md section 3). The code (`TriggerTestObjects.cpp:882 pivotInBV`: `playerManager->player(pivotState.keyObject)`) reads the data's player index literally; a second player standing in a streaming zone loads nothing. One edit point (interpret key 0 as "any live player", or run the test over all slots) covers all 92, but the unknown share of the other 935-92 `Test_PivotInBV` plus `Test_IsNearEnough` (defaults to player 0, `TriggerTestObjects.cpp:112`), `Test_CheckInputs`, `Test_IsOnePlayerAlive` (checks slot 0 only although its comment says "at most 4") needs a data census.
5. **Zombie perception is already 4-slot, but with first-slot-wins and a compaction mismatch.** `ActorDetector` keeps `Slot slots_[4]`, perceives every valid player, but `bestTarget()` returns the FIRST detected slot (not the nearest), `attackerLearn()` writes `slots_[0]` ([I]), and `validPlayers()` compacts the array so `slots_[i]` (compact index) is looked up with `playerManager->slot(i)` (real index) in `bestTarget`: correct only while slot 0 is occupied. Plus seven "first valid player" idioms (loot, scream, kill credit, virucide roll, jammer torch) that would always pick player 1.

Other things worth carrying: the GamePad (`DRCManager`, 134 sites) and the HUD (`gameHud()`, 73) are singletons bound to slot 0 (`DRCApplication`, `AppInventory`, `MiniMap` set `player_ = slot(0)`); the save holds one player state, one `inventory_`, one `lastZombie_`; cinematic state (`cinematicSet/Lock*`, 19 sites) is manager-wide and locks every player; the sound listener (`LyN/Sound`, "the one micro of the engine") and the renderer's four CAM views are single-camera on the TV.

---

## 1. Zombies' targets and senses

**Files** (instance sites): `Rabbids/Bunnies` 13, `Rabbids/Behaviours/Zombies` 2, `Rabbids/Entity/ActorDetector.cpp` 2, `Rabbids/Behaviours/DeathBehaviours.cpp` 1 (scare, see area 3). Type tests: `kEntityTypePlayer` 21 in `Entity/ActorDetector.cpp`, `Behaviours/Zombies/ZombieHitReactions.cpp`, `Bunnies/BunnyController/BunnyControllerStates.cpp`, `Bunnies/BunnyActor/BunnyActorDamage.cpp` (+ explosion, hazards).

**How a zombie picks its target.** Perception is in `Entity/ActorDetector.cpp` (a BunnyActor's base): every perception run `validPlayers()` (:87, `0x102DB660`, up to 4 slots with `state == 0` and an actor) then `playerPerceive(slot, actor)` per player (:552): sight (cone `m_SightAngle`, line of sight ray, `lineOfSight` :398), torch (`torchSees` :435, 15 degree cone), memory timer (`m_targetLifeTime`). Hearing and smell are NOT per player: they come from the interest manager's stimuli (`Bunnies/InterestManager.cpp`, `anyPlayer()` :68 only gates the update; stimulus emitters are objects). `BunnyController::bestTarget` -> `ActorDetector::bestTarget(playersOnly, playersFirst)` (:262) -> `BunnyController::targetTake/targetSet` keeps one `OBJRef target_` per zombie. Pursuit, attack, grab (`Behaviours/Zombies/ZombiePursuit.cpp`, `ZombieGrabs.cpp`, `BunnyControllerStates.cpp:788`) all work from that `target_` entity and cast it to `PlayableActor`, so everything after the pick is per-target (a). Zombie-to-player contact slots (grabber / puncher, `+0xE50/E54`) are per player actor.

| Site | What it does | Class |
|---|---|---|
| `Entity/ActorDetector.cpp:87 validPlayers`, `:198 playersDetect`, `:492-548 perception` | loops 4 slots, per-slot flags/timer/distance | (c) already |
| `Entity/ActorDetector.cpp:262 bestTarget` | first detected slot wins, break at first; then attacker / stimulus fallback | (d) nearest vs first vs threat |
| `Entity/ActorDetector.cpp:325 attackerLearn`, `:678` (second `slots_[0]`) | hit by a player with no target: that slot detected, `[I] slot 0, the single player` | (b) |
| `Bunnies/InterestManager.cpp:68 anyPlayer` | stimuli processed while any valid player | (c) |
| `Bunnies/EnemyManager.cpp:211 cadaversSort` -> `PlayerManager::nearestPlayer` (:`PlayerManager.cpp` ~620) | corpse culling by distance to the NEAREST player | (a) already multi-player |
| `Bunnies/EnemyManager.cpp:340 managerUpdate` | `player0`: water curtain flag, threat distance (`nearestDistance`, stress music), weapon-in-hand hint (lines 340-346, 405-422, 458) | (b) and (d): threat/music per listener |
| `Bunnies/Horde/EnemyInWave.cpp:301 filterRebuild` | horde spawn-point filter: distance from player 0's actor, "out of view" test with player 0's camera and rays (comment says "player 1's: the host has one player") | (b); needs (d): a point must be out of EVERY player's view |
| `Bunnies/BunnyActor/BunnyActor.cpp:589 update3` | first valid player: explosive gas leak and jammer torch use the distance to that one | (d) first-valid idiom |
| `Bunnies/BunnyActor/BunnyActor.cpp:970 smellSoundUpdate` | loops all slots, nearest live one inside smell range | (c) |
| `Bunnies/BunnyActor/BunnyActorDamage.cpp:573 finishHimEnd` | finishing blow kill-credit sender = first valid player | (d) should be the finisher |
| `Bunnies/BunnyActor/BunnyActorDamage.cpp:674 gamerTagRemove` | any local player exists | (c) |
| `Bunnies/BunnyActor/BunnyActorDamage.cpp:764 playerZombieLootTake` | previous survivor's loot goes to the first valid player's inventory | (d) should be the looter |
| `Bunnies/BunnyActor/BunnyActorLoot.cpp:61 virucideRoll` | counts valid players, uses the first with an inventory | (d) |
| `Bunnies/Spawning/AI_Spawner_Template.cpp:388 screamForce` | forced scream target = first valid player | (d) |
| `Behaviours/Zombies/ZombieSpecials.cpp:529 BehaviourScream::scream` | screamer's paf goes to the first valid player | (d) |
| `Bunnies/BunnyActor/BunnyActor.cpp:567 mayThink`, `Behaviours/Zombies/ZombieGrabs.cpp:282` | cinematic lock / text bank only | global, fine |
| `Bunnies/Spawning/PlayerZombieSpawner.cpp:205` | survivor name from DNA | global; spawner itself see area 3 |

**Counts:** instance sites 17 (13 + 2 + 2). (a)/(c) already slot-aware: 8. (b) hard-wired: 3. (d) first-valid or first-detected idiom: 7. Global: 3.

**Minimum change for 2+ players.** The perception half is done: only fix `bestTarget` to choose by a rule (nearest detected or "first detected, then sticky"), remove the compact-index mismatch (keep `slots_[]` indexed by real slot), make `attackerLearn` use the sender's `Player::index`, and turn the seven first-valid idioms into "the interacting / nearest / hit player" (each already has the entity in hand: `paf.sender`, the looter, the target). `EnemyManager::managerUpdate` and `EnemyInWave::filterRebuild` become loops (min distance, any-in-view) or per-local-player (the music). Network co-op: guests' zombies are puppets (docs/after-finishing/coop.md 3.1), so only the host runs perception, over remote players' actors.

**Main risk.** Behaviour changes for single player if the rule is not exactly "first slot wins" when one slot is occupied (regress baselines); and the compaction mismatch is a latent original bug that becomes visible the moment slot 0 is empty (guest-only host-side slots, a player who left).

---

## 2. Trigger zones, the 92 `DynLoading` triggers, Trigger*/TriggerTest*/TriggerExec*, ActorDetector

**Files** (`Rabbids/Triggers`, 27 instance sites): `TriggerTestObjects.cpp`, `TriggerTestGamePad.cpp`, `TriggerExec.cpp`, `TriggerExecObjects.cpp`, `TriggerExecPlayer.cpp`, `ActivatorEvent.cpp`; engine side `LyN/Zones` (0 player references: zone tests are position queries `ZDE_OverlapBvPos`, slot independent); `Rabbids/Flow/Loading/LoadingKinds.cpp` (`DynLoading`: **0 player references in the code**, it just runs its `m_TriggerTest`); `Rabbids/Entity/ActorDetector.cpp` (area 1).

**The 92 `DynLoading` triggers.** `LoadingKinds.cpp:87 DynLoading::update` -> `m_TriggerTest.run()` -> `TriggerTestObjects.cpp:882 pivotInBV`: in mode 0 (`kModeByObject`), key object 0 or 1 selects `playerManager->player(keyObject)` and tests its puppet's position in the zone; by-type mode 1 uses the puppet template key (`HumanPuppetFPS`) and matches any such puppet in the zone (`ZDE_OverlapSnPBvPosGetAllObj`, at most 30), so P2's puppet counts there automatically when it is a `HumanPuppetFPS`. The 92 streaming triggers use mode 0 key 0 (player 0). The original data therefore already has "player index" in it (0 or 1).

| Function (file:line) | What it tests | Class |
|---|---|---|
| `pivotInBV` (TriggerTestObjects.cpp:882) | `player(keyObject)` for key 0/1; by-type otherwise | (a) reads the index, but key 0 means "player 0" -> (d) semantics for the 92 `DynLoading` and an unknown share of the 935 `Test_PivotInBV` `DATA?` |
| `actorPivotInBV` (:825) | any active player's puppet in the zone, first found decides | (c) |
| `isNearEnough` (:112) | `m_obj2` null -> player 0's puppet (26 data uses) | (b) |
| `playerIsInDeepWater` (:131) | `player(0)` (comment: the shipped kits are single player) | (b) |
| `isOnePlayerAlive` (:169) | `slot(0)` only, though the DLL checks all 4 | (b) (DLL: loop) |
| `playerHealthRatio` (:194) | `player(m_PlayerId)` from data | (a) |
| `isFlashLightDisplayed` (:213), `checkIsShooting` (:230) | first / any of 4 slots | (c) |
| `checkInputs` (:260) | player 0's controller held actions | (b) |
| `objectInBlueLightRange` (:339) | player 0's position | (b) |
| `drcIsPressedByPlayer` (TriggerTestGamePad.cpp:170) | `player(m_PlayerId)` | (a) |
| `inventoryAddItem` (TriggerExec.cpp:129), `inventoryRemoveItem` (:149) | slot from data `player` | (a) |
| `drcUpgrade` (:168), `forceItemHasBeenSeen` (:180) | `slot(0)` | (b) |
| `teleporter` (TriggerExecObjects.cpp:222) | `slot(0)` | (b) |
| `targets` paf broadcast (TriggerExecObjects.cpp:540) | each valid player's first puppet (loop, max `kMaxPlayersHit`) | (c) |
| `playerActor(id)` (TriggerExecPlayer.cpp:128), used by `startPlayerAction` :152, `startPlayersound` :255, `shakeCamOfPlayer` :282 (id from data) | indexed | (a) |
| `playerActor(0)` in `forcePlayerMovesSet` :180, `forcePlayerDyn` :221, `teleportObjectToPlayerBone` :324 | literal 0 | (b) |
| `switchPlayerFlashLightMode` :94, `resetPlayerHealthAndFlashLight` :113 | first valid player | (d) first-valid |
| `ActivatorEvent.cpp` (7 sites: ctor/dtor, `startTest`:218, `sessionEnter/Exit`, `eventEnter/Exit`) | the cinematic registers in the manager-wide `cinematicSet/Add/Remove` | (d) global cinematic |
| `Triggers/Sequencer_LD.cpp` | 0 player references | fine |

**Counts:** instance sites 27 = 8 hard player 0, 6 loops, 6 indexed, 7 cinematic. Plus 3 `playerActor(0)`. Data-fed player ids (already (a)): 9 natives. 49 `Test_*`/`Exec_*` methods live in these files.

**Minimum change.** Give the player index in the data a meaning that includes co-op: treat key object 0 as "any live local-or-remote player" in `pivotInBV` (one place covers all 92 `DynLoading`), then replace the nine literal-0 reads by "the triggering player" where the trigger has one (zone tests) or loop-any where it is a state check. Cinematic `ActivatorEvent`s: see design in area 6.

**Main risk.** `DATA?`: key object 1 is already used by some data (Wii U second player) and other triggers' "player 0" are scattered over 2,108 TriggerTest uses; without a census a global "key 0 = any" can wrongly fire sequences twice or at the wrong time. Also `DynLoading` + area-load triggers firing from one player's position drag every player into the load (area 4).

---

## 3. Damage, grabs, death and rebirth of the player

**Files:** `Rabbids/Behaviours/DeathBehaviours.cpp` (scarePlayer :74), `Rabbids/Flow/GameFlow/GameFlowDeath.cpp` (:143 `deathBookkeeping`, :215 `deathEnter`, :243 `deathScreen`, :337 `deathUpdate`), `Rabbids/Player/PlayableActor/PlayableActorHealth.cpp:313`, `Rabbids/Entity/ActorDamage.cpp:389`, `Rabbids/Behaviours/Zombies/ZombieGrabs.cpp` (:170, :210, :279-305, :491-520), `Rabbids/Behaviours/Player/PlayerInteraction.cpp:1205` (rebirth wake), `Rabbids/Save/SaveManager/SaveManagerPlayer.cpp` (:386 `lastZombieRecord`, :503 `rebirth`), `Rabbids/Bunnies/Spawning/PlayerZombieSpawner.cpp` (:95, :205), `Rabbids/Flow/LevelManager.cpp:332 awardPoints`, `:353 deathDialog`. Docs: docs/gameplay/flow/death.md.

**Damage and grabs** are per target and already work for any `PlayableActor`: `ZombieGrabs.cpp` casts the target to `PlayableActor`, uses `playable->player()` for its controller (counter-input prompt, `:279`) and `ScoreManager::award(gamePlayer->index, event)` (:491) -> (a). The grab's counter prompt reads the grabbed player's own controller, which is the manager today (b once input is split).

**Death** is session-level in the original: the actor's death behaviour (`PlayableActorHealth.cpp:313`) posts the game flow's event 0x15 in single player (skipped when `kFlagMultiplayer`), which runs the flow's death state: `deathBookkeeping` (needs `players->actor()`, runs the death triggers, `SaveManager::lastZombieRecord`, the rebirth state), the 3 s recap and confirm, then the rebirth loading (a full `LoadingManager` state change to the Safe House). Death and rebirth bookkeeping is one `lifeEnded_` for the session.

| Site | Class |
|---|---|
| `GameFlowDeath.cpp:143, 215, 337` use `players->actor()`; `:243` `player(0)` | (b) and (d): which player died |
| `GameFlow::lifeEnded_`, rebirth rule `GF+0xE0`, `GF+0xDC` mode, `stateToLoad_` | (d) one global state |
| `DeathBehaviours.cpp:74 scarePlayer` (`slot(0)`) | (b) |
| `SaveManagerPlayer.cpp:386 lastZombieRecord` (player(0)), `rebirth` :503 | (b); one `lastZombie_` record per campaign today |
| `PlayerZombieSpawner.cpp` | one record at a time ("outside network games", the DLL's own network branch) -> (d) |
| `Behaviours/Player/PlayerInteraction.cpp:1205` | rebirth wake only |
| `Flow/LevelManager.cpp:353 deathDialog` | score of `player(0)` -> (b) |
| `LevelManager.cpp:332 awardPoints(player, points)` | (a) |

**Counts:** instance sites 13: (b) 6, (a) 3, (d) 4.

**Minimum change.** Per-player death needs the flow to keep running for the others: gate the event 0x15 / flow death state on "no live survivor left" (all-dead = the original path), and give a dead player a local "dead, waiting for rebirth" state with its own camera and screen. The Safe House as a second loaded state (docs/after-finishing/coop.md 4) avoids the area reload; otherwise rebirth means loading `M0x_SafeHouseRoomSASS` for everyone. `SaveManager::rebirth`, `lastZombie_` and `PlayerZombieSpawner` become per-player records.

**Main risk.** The rebirth loading is the heaviest piece (area 4): the original replaces the whole session. Also `newCharacter`, `deaths`, the DNA pick and `survivorUsed` flags are campaign-wide (`PlayerManager::start`, `SaveManager::rebirth`); two players dying at once would pick DNA in an order that changes the random-table draws (determinism of regress baselines).

---

## 4. Area streaming, level changes, the Safe House

**What is global and stays global** (one loaded area, as the plan says): the loaded state (`LoadingManager`, `Flow/Loading/*`), the level manager's player spawn `spawn(0)` (`Flow/LevelManager.h:52`, set by `MapOverwriter_PlayerStart::init` `MapOverwriter.cpp:162` and by checkpoints), the map id, rebirth rules, `Universe`, `GameFlow` mode/loading states.

| Piece | Where | Single-player assumption | Class |
|---|---|---|---|
| Streaming inside an area | `DynLoading` (`LoadingKinds.cpp:87-137`) | none in code; the data's "player 0" zone test (area 2) | (d) which player's position asks for a state |
| Area change | `SynchroLoading` door/lift (21), `ShortcutLoading` (`LoadingKinds.cpp:208`, manhole), `Door::streamingRequest(opener)` (`Gameplay/Doors/Door.cpp`), `GameFlow` level change + loading cinematic | triggered by a door open or a mashing; applies to the whole session | (d) wait for every player (plan: coop.md 4) |
| Players made and placed | `GameFlowSession.cpp:164 playersMake` (`playerAdd(0, pad, 1, true)`), `:364 setUpEnter` (`actor()->hudNewActor`), `:416-424 startEnter` (`playerPlace(0, spawnMatrix)`, rank offset along X is documented in the DLL but not mirrored) | slot 0 only | (b) |
| Loading cinematic guard | `GameFlow.cpp:475 loadingCineGuard` `player(0)` | slot 0 | (b) |
| Player start / checkpoint | `LevelManager.cpp:139 CheckPoint::update`: loops all 4 slots, any player in the zone sets the global spawn | already (c); the spawn itself is one object | (c) / (d) |
| Spawn of the player(s) | `MapOverwriter_PlayerStart`, `LevelManager::spawnSet(0)` | one `spawnPlayer_` (+0x94), one `spawnCommander_` (+0x9C) | (d): a second start offset or the first player's position |
| Safe House stations | `Gameplay/Interactive/SafeHouseStations.cpp`: `InteractiveBed::useForCheck(Player*)` / `beginCheck(Player*)`, `GPE_Workbench`, `CCTV_Office`: take `Player*` | per-user already; save/snapshot behind the bed is global (`SaveManager::snapshot` reads `player(0)`) | (a) the object, (b) the save |
| Engine session swap | `Host::Tools::PlayerSession::levelSwap`, `LyN/World` loader commit (docs/gameplay/flow/streaming.md 6) | keeps "the player's copies"; the sweep (`ObjectsModifiers.cpp:267, 422`, 0x601BC0) drops "the previous life's player" | (b) host side |
| Sector activation | `PlayableActorPuppets.cpp:408` `ViD_SectoUpdateApply(&pos, cap, 0, applySectors_, count)` | per actor, count-based; two actors in different sectors both keep their sectors raised | (a) |
| `playerCount() != 1` gate | `DRCManager.cpp:529`, `playersReady()` x3 in `GameFlowSession.cpp` | single-player gating | (b) re-audit |

**Counts:** instance sites in Flow 25 (GameFlow files about 15, Missions 5, LevelManager 3, MapOverwriter 1), 6 of them (b) `player(0)` or `slot(0)` (raw literal count in Flow: `GameFlow.cpp:475`, `GameFlowSession.cpp:369, 466`, `GameFlowDeath.cpp:244`, `LevelManager.cpp:354`, `MissionManager.cpp:733`).

**Minimum change.** Keep one area. Wait for every player at area doors / lifts / cinematics (an "all present" test replacing the single-player trigger test), place the players around the start with the DLL's rank offset (0x102DC6D0), and let the Safe House be loaded beside the area (plan) so rebirth needs no loading screen. All `playerAdd/spawn/place` calls then take the slot index.

**Main risk.** Coordinates of the Safe House versus other areas overlap (plan note), the loader's sweep (`0x601BC0`) removing "the player's copies", and the engine's loader and `levelSwap` assuming the session's kits (player character kit, voice kit, `m_WogList` entry of the profile's family) are one set. Each guest's character kit is a second set to load.

---

## 5. Saves

**Files:** `Rabbids/Save/SaveManager/SaveManager.h` (single `inventory_` :445, `health_` :446, `newCharacter_`, `lastZombie_`, `usedCharacters_`, `macromap_`, `quest_`, `shortcuts_`, `missions_`, `profile_`/`rebirthState_`/`defaultProfile_`), `SaveManagerPlayer.cpp` (678 lines; the `"player"` node is touched 21 times), `SaveManagerRecords.cpp` (7), `SaveManager.cpp` (4), `Rabbids/Save/Records/RecordsProfile.cpp`; engine side `LyN/SaveGame/SaveImplementation.cpp` (297 lines: file slots, 0 player references). Format: docs/gameplay/flow/saves.md 2-3.

**Per-player today (one of each in the profile):** `player.state` (new-character flag, DNA / name / body, loaded map, health, kills, play time, `inventoryLayout` 10 slots + 6 holsters, `inventoryState.currentItem`, `xp` weapon kills, score), `player.stats` (deaths, combined play time, high score), `questItemsState` (mission and lost items), `weaponProgression` (items seen, perks), `player.lastZombie` (previous survivor's record), `macromapState`, `tutorials`, `notebook`, `gamemanual`, the DRC level, the Safe House chest (`AI_InteractiveObjectCallback` loot type 6 per world record).

**Per-campaign:** `worlds` (per map id: loot inventories, doors, sequencer records, spawner templates, pickables, hordes, scanner pickables, CCTV hubs), `missionProgression`, `shortcuts`, `HUBStatus`, `ressourceDistribution`, `achievements`, difficulty flags, `Global` (options, key bindings, survivor high score, progression masks), `Versus`.

| Site | Class |
|---|---|
| `SaveManagerPlayer.cpp:103, 188, 200, 213, 246, 387` (snapshot, restore, `playerApply`, `lastZombieRecord`) all `player(0)` / `actor()` | (b) |
| `SaveManager::rebirth`, `characterDna()`, `inventory_` (`PlayerManager::inventoryStateSet(&inventory_)`) | (b); one record |
| `Inventory.cpp:261 gamePlayer`, `:391 itemInstance` | (b) `manager->player(0)` |
| `MissionManager.cpp:432 itemCount` (item objectives read the DRC inventory) | (d) whose inventory completes an item objective |
| World records, missions | per-campaign: fine on the host |
| `Rabbids/Save/Records/*`, `LyN/SaveGame` | player-agnostic transport |

**Counts:** Save family 11 instance sites (6 hard player 0, 2 options, 3 other); `"player"` node 33 references; Inventory 2.

**Minimum change.** Keep the profile as the campaign (host). Make `Profile.player` a per-player block keyed by slot (the on-disk `rabbids_save::Player` stays byte-compatible for slot 0) and give guests their own save of just that block (plan: coop.md 5). `snapshot/restore/playerApply/lastZombieRecord/rebirth` take a slot argument instead of `player(0)`. World loot records need "taken by whom" (plan: per-player world loot) or are shared first-come.

**Main risk.** The on-disk format is the original's (STMF); changing `Profile.player` into a list breaks continue-compatibility, so the per-player block must live beside the profile. Also `SaveManager` snapshots on area change and at beds; with several players the "player state replaced by `m_RebirthState`" / DNA draw order interacts with the shared random generator (`g_zd_Random`).

---

## 6. Missions, objectives, scripts, sequencers

**Files:** `Rabbids/Flow/Missions/MissionManager.cpp` (instance sites :531 text bank, :583 `validate`, :732 `objectiveDone`, :845 update), `Mission.cpp:110`, `Triggers/*` (area 2), `Triggers/Sequencer_LD.cpp` (0 player references), `Triggers/ActivatorEvent.cpp`, `Rabbids/Managers/GameManager.cpp` (cinematic query wrappers), the SCR VM in `LyN/Script` (0 player references), `abi_map.csv` (0 player natives).

| Site | What | Class |
|---|---|---|
| `MissionManager.cpp:583 validate` | loops the 4 slots, each active player gets the objective's `m_ScoreReward` | (c) |
| `:732 objectiveDone` | `slot(0)`; item objective if player 0's actor exists and the DRC inventory holds the item | (b) |
| `:432 itemCount` | `DRCManager::application(kInventory)` single inventory | (d) |
| `:837` | missions only update when `!kFlagMultiplayer` | (d) co-op must not set it |
| `ActivatorEvent` (cinematics) + `PlayerManager::cinematicSet/Add/Remove/Lock*/Hides*` (19 sites in Triggers 7, Managers 7, UI 2, Flow 2, Bunnies 1) | one current cinematic, takes the camera, locks inputs of all players and hides all players | (d) which cameras, whether other bodies show |
| Dialogues (`UserInterface/DialogManager.cpp:449, 538`) | `player(0)` / `slot(0)` for the HUD voice | (b)/(d) |
| Sequencers, script rules | data-driven; `m_PlayerId` fields feed natives (area 2) | (a) |

**Counts:** Missions 4 instance sites + DialogManager 2; 49 Exec/Test natives in `Triggers`; 19 cinematic sites; abi natives taking the player: 0.

**Minimum change.** Host runs the scripts; resolve `m_PlayerId`/key 0 to a player list as in area 2. Missions stay campaign-wide on the host (`objectiveDone` for item objectives: "any player has it"). Cinematics: each machine plays the cinematic locally on its own view, host waits for all (plan: coop.md 4 and 8).

**Main risk.** The cinematic manager is a single-slot state machine (`+0x518` the current event, `cinematicCanStart` priority arbitration `0x10288E40`); two cinematics for two players (or one cinematic that must hide the other body) have no original behaviour to copy. Open question already in coop.md section 8.

---

## 7. Gameplay objects that react to the player

**Files:** `Rabbids/Gameplay` (40 instance sites: Doors 7, Loot 6, Scanner 8, MiniMapElements 12, Interactive 3, Hazards 3, Sondra 1), `Rabbids/Player` (10), `Rabbids/Weapons` (5), `Rabbids/Effects` (5), `Rabbids/Camera` (6), `Rabbids/Audio` (1), `Rabbids/Behaviours/Player` (2), `Rabbids/UserInterface/Hud` (3).

| Object | Where | Class |
|---|---|---|
| Interactive objects (doors, loot, beds, workbench, CCTV, shortcuts) | `Interactive/InteractiveObjectsManager.cpp:348 playersCollect`, `:388 managerUpdate` loop `selections_[4]`, `pick(candidate, playerIndex)` | (a) fully per player already (the manager scores per player) |
| Interactive callbacks | `InteractiveCallback::canInteract/startUse/use(Player*)`, `Door::scriptOpen(playerId)` | (a) |
| Door side tests and prompts | `Doors/Door.cpp:141 player0()` used at :649, :872, :1045 (minimap floor, hack prompt, side-of-door) | (b) |
| Door list in the manager | `PlayerManager::doorAdd/doorRemove` | global list, fine |
| Loot | `Rabbids/Gameplay/Loot/RessourcesManager.cpp:78`, `ItemsDropManager.cpp:84`, `LootSpawners.cpp:98`, `AI_InteractiveObjectCallback.cpp:374` (chest put-in `slot(0)`), `:414` (indexed) | (b) x4, (a) x1: items go to player 0's inventory/chest |
| Pickables | `PickableObject.cpp:112` | registry only |
| Hazards | `Traps.cpp:109 playerObject` (`player(0)`: mine trap), `Paffable.cpp:212 RadarJammer` loops 4, `Destructible.cpp:352` type test | (b) / (c) / (a) |
| Explosions | `Weapons/Projectiles/Effect_Explosion.cpp:149 player0()` (:413 the molotov sound), `:764` camera-shake loop over all valid players, `:811` | (b) + (c) |
| Weapons | `Weapons/Weapon_Entity/Weapon_Entity.cpp:168 livePlayer` first valid player | (d) |
| Scanner and map objects | `Scanner/ScannerPickable*.cpp` `:151, :163, :472` (`player(0)` DRC level, world marker) | (b) |
| Sondra (sniper NPC) | `Gameplay/Sondra.cpp:278` explosive safe distance uses `player(0)`; targets are zombies | (b) |
| Torch | `Player/GPE_TorchLight.cpp:53` `player(0)`; the actor's own flash light is per actor (`PlayableActorFlashLight.cpp`) | (b) |
| Weather | `Effects/WeatherManager.cpp:448, 500, 527, 616, 698`: shelter exposure, broadcast, camera placement, lens, all `player(0)` | (b) + (d) per camera |
| Minimap / HUD / DRC | `GamePad/*` 67 UI sites, `MiniMapElements.cpp` 11, `PlayerManagerMiniMap.cpp` (`slotActive(0)`), `DRCManager::instance()` 134 | (b) + (d): one GamePad, one HUD |
| Cameras | `Camera/ViewportManager.cpp`, `ViewportManagerLayout.cpp:240 playersCameras` (first state-1 player, then first TWO state-0 players, `kViewCount = 4`) | (a): the layout already supports 2 players on the TV views |
| Audio | `Audio/SoundPlayers.cpp:62 SND_DistancePlayer` loops 4; `LyN/Sound`'s one listener (`SoundWorld::update(dt, listener)`) | (c) / (d) |

**Counts (hard player 0 in this area):** about 23 of the 61 `(b)` sites live in Gameplay (10), UserInterface (13), Effects (5), Weapons (2), Player (3). Already per-player: interactive selection, interaction callbacks, viewport layout, camera shake, jammer, explosion shake.

**Minimum change.** Replace each hard-wired `player(0)` by "the player this object is dealing with" where the object already knows one (the `Player* user`, the damage sender, the zone's occupant, the nearest player) and by a loop for existence checks (weather exposure per camera is the exception: it follows the camera). The two real design items are the camera/HUD/GamePad/minimap (one set per machine, each guest is local to its machine so `slot(local)` stays the HUD's player) and the shared listener.

**Main risk.** Network co-op as planned keeps the screen local, so most UI "player 0" sites can become `localPlayer()` (one accessor, a rename) rather than loops; the real hazard is mistaking a gameplay `player(0)` (host-side logic: loot, doors, traps) for a UI one and giving the host's player a privilege (the host's inventory receives all loot).

---

## 8. Priority order of work implied by the audit

1. Split `PlayerManager` into the manager plus a `PlayerSlot[4]` (actor, camera, controller/input, `Player`) and make `slot/player/slotActive/playerAdd/Spawn/Place/createPlayer` slot-indexed. Add `localPlayer()` and convert the UI/DRC/HUD sites to it (about 60 sites).
2. Fix the engine-visible singletons: `ActorDetector` slot indexing and target rule, `pivotInBV` key 0, `isOnePlayerAlive`, the seven first-valid idioms.
3. Do NOT use `kFlagMultiplayer`; add a "survivors >= 2" predicate and walk the 31 flag branches and the `playerCount() != 1` gate.
4. Per-player save block, per-player death/rebirth records, the flow's death state gated on "all dead".
5. Area-change gate "all present", placement offsets, camera/cinematic policy, DRC/HUD per machine.

## 9. Exact commands used (for re-running)

```
grep -rn "PlayerManager::instance()" Rabbids | wc -l                       # 251
for d in Rabbids/*/; do grep -rn 'PlayerManager::instance()' $d | wc -l; done
grep -rnE "slot\(0\)|player\(0\)|slotActive\(0\)|slots_\[0\]" Rabbids | wc -l   # 68
grep -rnE "(playerManager|players|manager|controls|pm)->actor\(\)" Rabbids       # 36 actor() callers
grep -rn "kFlagMultiplayer" Rabbids | grep -v GameFlow.h                         # 31
grep -rn "DRCManager::instance()" Rabbids | wc -l                                # 134
grep -rn "kEntityTypePlayer" Rabbids                                             # 21
```
