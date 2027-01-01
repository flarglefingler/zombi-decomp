# Zombies

Research for the zombies milestone: what a zombie is made of, how it comes into the world, how it decides, perceives, finds its way, moves and animates, and what the engine needs for it. The player's side of the fight (the cricket bat, damage, both sides' health, the zombie's hit reactions) is [melee.md](melee.md); the navmesh files are [../formats/nav.md](../formats/nav.md). Sections:

1. Summary
2. The objects: classes, templates, components, the frame
3. Spawning: spawners, managers, where the zombies are
4. The brain
5. Perception and the enemy manager
6. Navigation and movement
7. The body: animation, look-at, outfit, sounds
8. Damage and death
9. What the engine has and lacks
10. Implementation plan
11. Open questions

**Conventions** (as [../player.md](../player.md)):
- Addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`), the others in `ZOMBI.exe`. [V] = read in code or data; [I] = inferred, with the reason.
- `A+0x…` is a field of the zombie's actor (`rabbids::BunnyActor`), `P+0x…` of its puppet (`rabbids::BunnyPuppet`), `C+0x…` of the actor's controller (the brain), `PA+0x…` of the player (`rabbids::PlayableActor`).
- The values are the reflection data's ([../formats/reflection.md](../formats/reflection.md)): the actor's `Zombie_Actor.reflx` (`8AD01D7B`) over `rabbids_BunnyActor.rflxi` (`46D0258E`); the puppet's `Fixed_Part_Puppet_AI.reflx` (`38D0262C`) over `rabbids_BunnyPuppet.rflxi` (`46D025FA`); the spawner's over `rabbids_AI_Spawner_Template.rflxi` (`46D02593`).
- The class names are the Rabbids games' (the engine and gamecode ZombiU was built from): "Bunny" is the zombie [V: the data's only users of these classes are the zombies and two leftover RTS-mode actors].

## 1. Summary

- **Two objects per zombie**, as for the player: an **actor** (`rabbids::BunnyActor`, the brain: perception, decisions, the move command), a copy of `Zombie_Actor.obj`, and a **puppet** (`rabbids::BunnyPuppet`, the body: steering, DYN, animation), a copy of a random outfit template with the zombie fixed part's components inserted. Apply ranks 30 and 31, between the player (10, 11) and the level's templates (32) [V / I, 2.3].
- **Spawning** is data-driven: 1,304 `rabbids::AI_Spawner_Template` objects. A spawner whose object applies spawns by itself after `m_DelaiBeforeActivation`; scripts start the others by applying their object. At most one spawn per frame for the whole level; the entity manager places the zombie on the next frame (3).
- **The brain** is a hierarchical state machine (the player controller's engine) over a table of 42 behaviours: a hub decides between idle, roaming, investigating, reacting to a stimulus, waking up, and **engaging** (chasing, then a prepare-punch or prepare-grab lunge with the player's dodge window, then the punch or the grab-bite). The first attack is always a punch (4).
- **Perception**: vision is a 60° half-angle cone, 15 m, 3 m of height and a clear ray from 1 m above the feet; detection is instant and remembered 1 s, then a "last known position" stimulus. The high beam of the torch is seen within 9 m in its 15° cone. Hearing and smell are stimuli in the interest manager: the player smells within 4 m and, running, is heard within 8 m; footsteps make no noise. Every frame the enemy manager sets **MC_State** to Stress when an aware or attacking zombie is within 30 m of the player (5).
- **Navigation** is Pilot's (middleware in the exe) through `navigation::Interface`: a synchronous A* over the triangles of the level state's master navmesh, layer 0 "ZombieBasic", whose nodes keep the way's turning points, then a funnel to the corners ([../formats/nav.md](../formats/nav.md) 3); links (`rabbids::Crossable_Gen`; the scripts enable one with `Exec_NavLinkEnable`, which switches only the navigation's link and not `m_NavLink_Enable`, and change a link's type with `Exec_ChangeLinkType`, [flow/scripts.md](flow/scripts.md) 3) let zombies vault, climb, drop and bash doors, and evolved and super zombies climb ladders; a zombie crawls through crawl zones (vents, under shutters) and for good once it has lost a leg (6).
- **Movement follows the animation**: the locomotion action (picked from the zombie's speed category and walk style) sets the steering's top speed (its track list's speed), and its root motion gives the direction and speed. The steering curves toward each waypoint along a Bezier, wobbles, avoids other actors and obstacles and is pushed apart by soft collision (6.4, 6.5).
- **Animation**: `ZombieActionKit.ack`, 590 actions, every one a single track list; one action node; a generic-action map per stance category; signal list 1001 marks an attack's hit window (7).
- **Health 350**; the cricket bat does 65 a hit, so six hits, unless a distance-based critical kills at once ([melee.md](melee.md)).
- **First stage**: the roaming zombie of `LD_Spawner_Scripted_Roaming_00` in the Safe House subway, which spawns without any script 0.6 s after `M01M02_SafeHouseSUBtoSafeHouseSAS1` loads (10).

## 2. The objects

### 2.1 Classes [V]

| Class | Hash | Size | Registration | Constructor | Vtable | Base |
|---|---|---|---|---|---|---|
| `rabbids::BunnyActor` | `0xDDE20F06` | `0xEF8` | `0x1009BF30` | `0x100933C0` (factory `0x1009BE70`) | `0x10324760` (+4 `0x10328CEC`, +`0x30` `0x10330DCC`) | `ActorDetector` |
| `rabbids::ActorDetector` | `0xB2130377` | `0x468` | `0x102594A0` | `0x102579E0` | `0x10345F80` | `Actor` |
| `rabbids::Actor` | `0xF3DCCF95` | `0x378` | `0x10256C30` | | | `Entity` |
| `rabbids::Entity` | `0x4C7B0298` | `0x1A8` | `0x1025D000` | `0x1025AEA0` | `0x10346358` | `AIBasic` |
| `rabbids::BunnyPuppet` | `0xC69212B6` | `0xB20` | `0x1008E5E0` | `0x10085A50` | `0x10323A38` (+4 `0x10323BF8`, +`0xA40` its user-manager listener `0x10323C28`) | `BaseEnemy_Puppet` |
| `rabbids::BaseEnemy_Puppet` | `0xCC47DB34` | `0xA40` | `0x100D07F0` (abstract: no constructor) | `0x100CDD80` | `0x10328838` | `Puppet` |
| `rabbids::Puppet` | `0x83535F61` | `0x2B0` | `0x10276CF0` | `0x102708B0` | `0x10347290` | `AIBasic` |
| `rabbids::AI_Spawner_Template` | `0x1AB0B55D` | `0x180` | `0x1023DEF0` | `0x1023C600` | `0x103434C8` | `AIBasic` |

- The player shares these bases: `PlayableActor` is an `Actor` (its health is `Actor::m_Health`, `+0x1B4`; [melee.md](melee.md)), `HumanPuppetFPS` a `HumanPuppet` and so a `Puppet` (the action request `0x10273880`, `PlayAction` `0x10273710`, `PlayGenericAction` `0x10273790`, the signals `0x10271420`, the ground timer `0x10272690`, the steering class, [../formats/animation.md](../formats/animation.md) 5).
- `GenericEnemy_Actor` / `_Puppet`, `BaseEnemy_Actor`, `NemesisActor` / `NemesisPuppet` are registered but no shipped `.ai` uses them; `BunnyActor`'s other users are two RTS-mode actors in `_kit_RTS_Objects` (`Collector_Actor.obj`, `GruntV2_Actor.obj`) [V data].
- The registered fields: `tools.py fields <registration>` lists them; the ones the code below reads are named where they're used.

### 2.2 The templates [V data]

| Object (kit world) | Components (file order) | Use |
|---|---|---|
| `Zombie_Actor.obj` `8AD01D7A` (`_kit_NPC_rabbit` `F6000EF3`), control `0xDD1` | AI `BunnyActor` (`Zombie_Actor.reflx`), AI `AI_InteractiveObjectCallback` (`Zombie_Actor_Loot`, the loot), AI `ScannerPickable` | the actor every spawner copies (`m_ZombiActor`) |
| `Zombie_Puppet_Fixed_Part_Ref.obj` `38D0262B` (`_kit_Zombie_Fixed_Part_Puppet` `38D0261A`) | [0] AI `BunnyPuppet` (`Fixed_Part_Puppet_AI.reflx`, ID 0), [1] SKL `Fixed_Part.skl` → `H_M_reg_Skelet.skn`, [2] ACI `Fixed_Part.aci` → `ZombieActionKit.ack` (`8AD01CA5`), [3] DYN `Fixed_Part.dyn`, [4–7] ZDE IDs 11, 4, 13, 14, [8] TBL → `Trader_Third_Z_M_Reg.grp`, [9] AI `SoundLimit` (ID 1), [10] MTN `Fixed_Part_capsule_6.mtn` (ID 0), [11] MTN `Fixed_Part_skeleton.mtn` (ID 1, the ragdoll), [12] AI `AimingHelper` (ID 2), [13] SKM `Zombie_Puppet_Fixed_Part.skm` (ID 1 → `Zmb_Gen_Sfx_Barrier_Empty.snk`) | the characters manager's `m_ZombiePuppetFixedPart`: its modifiers go into every zombie body |
| outfit templates, e.g. `Casual_Third_Z_M_Reg_TEST.obj` `38D0192D`, `Casual_Third_Z_F_Reg($38D).obj`, `Casual_Third_Z_M_Fat($38D).obj` (`_kit_Zombie_Puppet` `38D018E1`), control `0x400C43` | SKL → `H_M_reg_Skelet.skn`, TBL → the outfit's `.grp` / `.shp`, AI `Shape_Manager` | a family's outfits, listed by an `EnumObjectManager` (`MNG_Casual_Z_Template.obj`, …) |
| `SND_Zombie_Male_Basic_01..03.obj`, `SND_Zombie_Female_Basic.obj` (`_kit_interne`) | SKM ID 0 → `Zmb_Basic_Male_0N.snk` / `Zmb_Basic_Female_01.snk` | the voices (the characters manager's `m_SoundBanks` / `m_FemaleSoundBanks`) |
| `Zombie_puppet.obj` `8AD01CA0` (`_kit_NPC_rabbit`) | a complete older body (`H_M_reg_Skeleton.skn`, 98 bones) | **unused**: nothing references it but its world |

The fixed part's DYN (`zd_dump --dyn`): 5 iterations, wall cosine 0.6971 (overwritten, 6.4), max step 0.30; sphere 0 at (0, 0, 0.50) r 0.50 (flags 3) and sphere 1 at (0, 0, 1.35) r 0.35 (flags 6: walls only), both disabled in the file and enabled by the steering every frame [V].

### 2.3 The puppet's components and the frame

**Component order** of a spawned body [V: `0x102BD620`'s inserts simulated with `0x631F60`'s rule]: 0 the `BunnyPuppet` AI, 1 the skeleton (the outfit's), 2 the action kit, 3 the DYN, 4–7 the ZDEs 11/4/13/14, 8 the table (the outfit's), 9 `SoundLimit`, 10–11 the MTNs, 12 `AimingHelper`, 13 the outfit's `Shape_Manager`, then the voice's sound kit (merged by class order, `0x631E40`: its exact place isn't traced) and the fixed part's `.skm` (appended). The fixed part's own `.skl` and `.tbl` are **not** copied. Unlike the player's puppet (DYN, then AI), **the zombie's AI applies first**.

**Apply ranks.** The actor's reset (`0x1025CE00`, reached from `BunnyActor`'s `0x1009B940`) sets its apply and render rank to its vt+`0xC4`, `0x100A09B0` = **30** (the file's 16 is overwritten) [V]; linking the puppet (`0x1025C7C0` → `0x10274B00`) sets the puppet's to the actor object's current rank + 1 (`OBJ_ApplyRankGet`) [V], so **31** if the duplicate's reset ran inside `OBJ_Duplicate` before the link, as the spawn path needs (3.1) [I]. The spawners are at 32 (1,302) or 31 (2). In the engine (`ZOMBI --headless --zombies`, whose `OBJ_Duplicate` resets and inits the copy's instances) a spawned zombie's actor is at 30 and its body at 31, and the body's components are, by class: AI, SKL, ACT, DYN, ZDE ×4, TBL, AI, MTN ×2, AI ×2, then two sound kits: the order above.

**One frame** [V; [../player.md](../player.md), Objects and frame order, for the shared parts]:

1. The world's `rabbids::AIManager` (before every object): the managers, among them the entity manager (spawns and placements), the enemy manager (5.9) and the interest manager (stimuli decay, 5.8).
2. **The actor** (rank 30; vt+`0x1C` = `0x10251910` → vt+`0x48` / +`0x4C` / +`0x50`):
   - vt+`0x48` `0x10094AC0`: the speed category drawn once when 0, the sleeper switch, the rage, the eye point, the **Entity update** (`0x10253210`: the move command reset, the queued damage, the death chain), the **detector** when the brain asked for it last frame (5.2), the interactive callbacks (the finishing blow's), the proximity sound (`0x100957C0`), the special types' timers;
   - vt+`0x4C` `0x10257C80` → `0x10253CB0`: when the AI may think (vt+`0x130`), the **controller's tick** (the brain, 4.2), then the **behaviour manager** (the same as the player's);
   - vt+`0x50` `0x10094640`: the command resolved into the puppet's target (`0x102531D0`), the special types' sounds and flicker.
3. **The puppet** (rank 31), in its component order:
   - its **AI** (vt+`0x4C` `0x10086180`): the ground timer, the movement step `0x1008DA80` (soft collision, obstacle avoidance, the max speed from the locomotion action, `Steering::update` `0x1027F580`: measure, wobble, Bezier GoTo, clamps), the animation step `0x1008DA20` (the action request `0x10273880`, then the compass rose that picks the locomotion action);
   - its **action kit** applies; right after it `Callback_AfterAnim_Update` (`0x100859C0` → `0x10086720`) pushes the steering, with the root motion, into the DYN (`0x1027FAF0` → `0x1027FB50`; while the actor may not think, vt+`0x130`: a cinematic with `m_LockNPCs`, no speed and the DYN's apply off, [zombie_types.md](zombie_types.md) 10);
   - its **DYN** applies (with this frame's values: the reverse of the player's one-frame lag); right after it `Callback_AfterDyna_Update` (`0x100859F0` → vt+`0x74` = `0x100D0200`) turns the body toward the target's sight.
4. The spawners (32), the camera (50).
5. The world's event 1: the actor's `AfterPhysics_CB` (the actor follows the puppet; the puppet's animation signals, 7.5) and the puppet's own `Callback_AfterPhysics_Update` (`0x10085A20` → `0x100867A0`: anti-penetration on the hips (2.3), the look-at IK, its visual effects, the water ray last, [water.md](water.md) 3). Their relative order isn't traced [I].

### 2.4 Values

| Item | Value | Where |
|---|---|---|
| Health (`m_Health`, Actor) | **350** (× 0.5 Easy, × 1.5 Survivor) | actor |
| Detector type, distance, height, half-angle, memory | 3, **15 m**, 3 m, **60°**, 1 s | actor (ActorDetector block) |
| Torch radius | 9 m | actor |
| Reaction durations: sound / visual / smell / sleeper | 5–5 / 0.1–0.3 / 2–2.2 / 4–6 s | actor |
| `m_AggressiveRadius` / `m_NormalRadius` | 6 / 8 m (speed category 2 inside 6 m, 1 beyond 8 m) | actor |
| Prepare grab: distance, avoid type, avoid distance / angle / height, window, QTE start | 2 m, 3, 1.25 m / 30° / 0.3 m, 0.9 s, 0.2 s | actor |
| Prepare punch: avoid type, distance / angle / height, window, QTE start | 3, 1.65 m / 40° / 1.5 m, 0.75 s, 0.2 s | actor |
| Punch damage / grab-bite damage | **20** (× 0.625 Easy, × 1.5 Survivor) / **110** | actor |
| `m_DistanceToLaunchFirstattack`, `m_MargeToLaunchFirstattack` | 1.5, 0.2 (the back-off distance) | actor |
| `m_RoamingRadiusAfterAttack`, `m_DistanceFarSee` | 2 m, 30 m | actor (class) |
| Rage (speed category 2) | within 30 m for 15 s, or 1 headshot, or 7 missed grabs → runs | actor `m_RageSettings[1]` |
| Steering accel / decel, sight max speed, floor angle, min speed / traction | 8 / 10 m/s², 4 rad/s, 47°, 0.1 / 0.1 | puppet |
| Obstacle avoidance: range, immediate, ray offset | 5 m, 1.5 m, 0.5 m | puppet |
| Soft collision: bits, speed by penetration | 4, `SoftCol_SpeedByPenetrationRatio.crv` (1.5 at 0 → 0 at 1) | puppet |

## 3. Spawning

### 3.1 `rabbids::AI_Spawner_Template` [V]

**Fields** (`0x1023DEF0`): `m_DelaiBeforeActivation` (`+0x30`, s), `zombi_type` (`+0x34`, a `ZombiTunning`, `0x10C` bytes, registration `0x1023EBD0`), `m_Save` (`+0x140`). `ZombiTunning`'s fields (at `+0x34` + their offset), with what the spawn does with them:

| Offset | Field | Default | Use |
|---|---|---|---|
| `+0x00` | `m_SpeedCategory` | 0 | → actor `+0x46C` (4.5) |
| `+0x24` | `m_sleeper_distance_reveil` | 0 | > 0: actor `m_sleeperDetectionDistance` = max(it, the immediate distance) |
| `+0x28` | `m_RoamingRadius` | 0 | → actor `+0xC10` |
| `+0x2C` / `+0x30` / `+0x34` | `Stance` / `Animation` / `m_Ragdoll` | 0 / −1 / 0 | the first scripted phase: the puppet's stance category, an animation, a ragdoll byte |
| `+0x38` / `+0x3C` | `m_ScriptedPhase` / `m_SciptedPhasesList` | 0 / [] | 0: one phase from Stance / Animation; else the list (`SpanwerScriptedPhases`, `0xA0` bytes each). The take empties the actor's list only where it rebuilds it (a stance of −1 leaves the data's own one, `Zombie_Actor.reflx`'s single stance-0 phase; no spawner has −1), so a zombie that takes no tuning, the infected former survivor's, keeps that one and runs it first ([zombie_actor_fields.md](zombie_actor_fields.md) 6) |
| `+0x50` | `Omniscient` | 0 | actor vt+`0x150`(Omniscient, −1) (5.5) |
| `+0x54` | `m_PerceptionCapacity` | 1126675 | **overwritten** at the spawn by the five stimuli flags |
| `+0x58..+0x5C` | `m_Stimulus_vision / _Audition / _Smell / _FlashLight / _LastKnownPosition` | 1 each | capacity bits `0x100` / `0x10` / `0x1` / `0x2` / `0x2000` |
| `+0x60..+0xA0` | special types (`m_Spitter`, `m_Explosif`, `m_Tank` + `m_WeakPoint`, `m_Armored` + `m_Armored_WithHelmet`, `m_Evolved`, `m_SuperZombie`, `m_StuckZombie` + type, `m_Screamer` + list + max, `m_bIsDoctor`) | 0 | each its own health, punch damage, headshot factor and stance category |
| `+0xA4` / `+0xAC` | `m_Constraint` / `m_ConstraintLength` | null / 1 | the hanged zombies' rope |
| `+0xB0` / `+0xB1` | `m_IgnoreSecto` / `m_KeepCadaver` | 0 | `OBJ_ControlSet(0x40000)` on actor and puppet (they update whatever the active sectors) / → actor `+0x234` |
| `+0xB4` | `m_Door` | null | a spawn position next to a door (no data uses it) |
| `+0xBC` | `m_ZombiActor` | null | the actor template (always `8AD01D7A`) |
| `+0xC4` / `+0xC8` / `+0xD0` / `+0xE0` | `m_ZombieType` / `m_Template` / `m_FamilySet` / `m_ZombieSpecialType` | 0 / 0 / [] / 4 | type 0: a family from the set, an outfit (`m_Template`'s id, or random); type 1: `m_SpecialsZombies[special]` |
| `+0xE4` / `+0xE8` | `m_ItemPolicy` / `m_Items` | 0 / [] | the loot |
| `+0xFC` | `m_removeFromMusicSystem` | 0 | not counted by the enemy manager's stress (5.9) |
| `+0x100` | `m_Offset` | 0 | |

Run time: `+0x144` the status (−1 not spawned, 0 alive, 1 its zombie died, 2 gone or saved as done), `+0x148` the zombie object's reference, `+0x14C` its actor, `+0x154` "spawned by a horde", `+0x158` its own object's reference, `+0x15C` the delay timer, `+0x16C` "spawned by a screamer", `+0x170..+0x178` a pending perception change.

**Life cycle** (vtable `0x103434C8`): reset `0x1023DD80` (status −1, the timer 0; a duplicated spawner doesn't save), init `0x1023DC60` (its object's reference; with `m_Save` and the save's `rabbids_save::SpawnerTemplate{dontRespawn}` for its id, status 2), start nothing, update vt+`0x1C` `0x1023DCB0`:

```
t = +0x15C
if m_DelaiBeforeActivation <= t:
    if !EntityManager.+0x30:                    // the frame's spawn lock, cleared by the entity manager's update
        if status == -1: spawn() (0x1023CF20); EntityManager.+0x30 = 1
        +0x15C = -1; post(); return             // stops counting once it tried
if t >= 0: +0x15C = t + dt                      // locked: count on, try again next frame
post()                                          // 0x1023DBF0: zombie object gone → 2; its health <= 0 → 1
```

So **one spawner spawns per frame** across the level, and a spawner runs only while its object applies and is active: applied at load when the file's control flags have `0x4` (`0x632250`), or later by a script; active when one of its sectors is active, or always with control `0x20000` (runtime `0x40000`, "ignore sectors", `0x602FE0`) or a sector mask of 0. The player raises the sectors around itself every frame (`ViD_SectoUpdateApply` in `0x100DB340`) [V].

**The spawn** `0x1023CF20` (through the characters manager, the AI manager's `+0x8C`):

```
type 0: actorObj = ccm.0x102BCBE0(m_ZombiActor, m_FamilySet, m_Template)
type 1: actorObj = ccm.0x102BCC80(m_ZombiActor, m_ZombieSpecialType)
items: BunnyActor+0xEDC = m_ItemPolicy; 1 or 2: each (type, qty) given (0x10095380)
       (0 or 2: the zombie's start registers it with the items' drop, loot.md 6.1)
EntityManager.0x102A70E0(entity, {this, 0x1023D390})      // the ready callback, next frame (3.2)

0x102BCBE0: puppetObj = 0x102BCAB0(familySet, template)
            actorObj  = OBJ_Duplicate(actor template)
            actor.0x1025C7C0(puppetObj)              // actor +0xBC = the puppet; the puppet's ranks = the actor's + 1
            puppet's Shape_Manager: 0x1027B110(-1, -1, 0, 0, 0, 0) (the picks: shape, variant -1, head index 0 so a head
                                    is picked, skin set, skin colour, colours), 0x10278FD0(0, puppetObj, 0, 1) (applied)
0x102BCAB0: family = familySet[LCG() % count]                     // DAT_1035C010 = (x·0xF25 + 0x7385) & 0x1FFFF, ((x>>8)^x)
            mng = ccm+0xC8 [familyToMng(family)]                   // 0x102BCEA0; the outfit managers registered themselves
            outfit = template ? the entry of that id : weighted pick (the random table DAT_10397CA0)
            puppetObj = outfit vt+0x80(0)                          // a copy
            ccm.0x102BD620(fixed part, puppetObj)                  // ZDE 11@1, 4@2, 13@3, 14@4; MTN 0@6, 1@7; DYN@1; ACI@1;
                                                                   // AI 1@8 (SoundLimit), 2@11 (AimingHelper), 0@0 (BunnyPuppet);
                                                                   // OBJ_ControlOldPosSet(1); vt+0xB0 (the new modifiers' init)
            Shape_Manager +0xB4 = familyToMng(family), +0xB8 = the outfit id
            ccm.0x102BD720: the voice: m_SoundBanks[ccm+0xF8++ % 3] (male), m_FemaleSoundBanks[...] for outfit 2
                            (except family 0x1B), an armored bank for armored; its kit merged (OBJ_MdfMergeById)
```

Families (`0x102BCEA0` → the manager's `m_MngId`) [V data]: 0 Cop (3 outfits), 1 ScotGuard, 2 Trader (2), 3 Chav (3), 5 **Casual** (1 male regular `Casual_Third_Z_M_Reg_TEST`, 2 female `Casual_Third_Z_F_Reg($38D)`, 3 male fat `Casual_Third_Z_M_Fat($38D)`, weights 1/1/1), 0x18 Military, 0x1A..0x1F Cook, BeefEater, Butler, OmegaGuard, OmegaMedic, Father, 0x20..0x22 RavenOfDee. Outfit ids 1 male regular, 2 female, 3 male fat. Special puppets (`m_SpecialsZombies`): 4 Nurse, 6–9 cadavers, 22 armored, 23 explosive, 25 spitter (`NEMESIS.obj`), 32 rotten, 33 screamer.

**The ready callback** `0x1023D390` (run by the entity manager on the next frame, 3.2):

```
capacity (zombi_type +0x54) = vision?0x100 | audition?0x10 | smell?1 | flashlight?2 | lastKnownPos?0x2000
pos = the spawner object's position, sight = its Y row       (a horde's: the entity's own position, sight (1,0,0))
(a constraint: under its object; a door: +0x160)
entity vt+0x58(1, pos, sight, 0x101)   // 0x1025C850: placed, the puppet with it (0x10255A20), applied and rendered
+0x14C = the actor; status 0; +0x148 = the zombie object
zombie.0x100994A0(&zombi_type)         // takes the tuning, below
the zombie's death hook (actor +0x2E0 list, 0x1023D7B0: status 1, and with m_Save the save's dontRespawn)
```

**What the zombie takes** (`BunnyActor 0x100994A0`; the block copied to `A+0xD30`): `m_SpeedCategory`; the sleeper distance; `m_RoamingRadius`; the special types (each sets the maximum health `+0x2C0`, `m_DamageFirstattack_Punch` `+0xBC8`, the headshot factor `+0x1C0` and a stance category with the puppet's vt+`0x120`); the perception (`+0x3D8` = the capacity; `0x10258BC0(capacity, 1)`; vt+`0x150`(Omniscient, −1)); `m_IgnoreSecto`; `m_KeepCadaver`; the scripted phases (with `m_ScriptedPhase` 0 and `Stance` ≠ −1: one phase {stance, [Animation], ragdoll}); a rope constraint; and last the **health**: vt+`0xE0`(`+0x2C0` × coefficient), 0.5 (`m_Health_EasyCoef`) with the game flow's Easy byte (`+0xAFD`), 1.5 (`m_Health_SurvivorCoef`) with its Survivor byte (`+0xAFE`), else 1 (the bytes are the save manager's current profile's `easyMode` and `survivorMode`, `U+0xA4` + `0xAF8` + 5 / 6: [flow/saves.md](flow/saves.md) 3). So a plain zombie has **350** (175, 525) [V code + data; the bytes' names I].

**Scripts** [V]: there is no "spawn" exec. Sequencers (`rabbids::Sequencer_LD`, 797) start a spawner by applying its object (`Exec_GaoControlFlagSet`, `0x1001B760` → `0x100201C0`: mode 1 apply and render, 0 off) or its AI modifier (`Exec_MdfActive`); the spawner's own script interface is its fifteen registered methods (`0x1023DEF0`; each function, `0x1023C390`…, calls its body on the instance, `+0x1C` back to the class; a body takes its parameters' struct either from the trigger's decoded copy or, when the caller passes the struct itself, class hash `0xA423B612`, directly):

| Method | Body | Parameters | What it does |
|---|---|---|---|
| `Test_SpawnerTemplateStatusGet` | `0x1023D8F0` | `m_Value` | the status brought up to date (`0x1023DBF0`) is `m_Value`, or 2 (gone) for 1 (dead) |
| `Test_ZombieHasTarget` | `0x1023D960` | `m_Invert` | it spawned (status not −1), its zombie's object is there with `+0x14C`, and the zombie's brain holds a target that resolves (`0x10096700`: the brain `+0x2F0`'s `+0x5C`, a new reference released after the test); inverted with `m_Invert` |
| `Exec_ChangeZombiPerception` | `0x1023CA30` | `m_VisionCapacity`, `m_DurationOnlyForOmniscient` | its live zombie (status 0, `0x1023CEF0`) gets vt+`0x150`(capacity, duration) (5.5: 1 every live player detected, 2 blind and deaf, else the saved type and capacity; −1 for good); without one, kept (`+0x178`, `+0x170`, `+0x174`) for the next zombie's ready callback, which gives it after the tuning; 0 |
| `Exec_RemoveSpawnedZombie` | `0x1023CCF0` | – | its zombie's object destroyed (`OBJ_DestroyRequest`); 1, 0 without one |
| `Exec_WakeUpSleeper` | `0x1023CDF0` | – | its zombie's object's first AI instance woken as a scream wakes a sleeper (`0x100963E0`, the brain's part) |
| `Exec_Screamer_ForceScream` | `0x1023CD30` | – | its live zombie, a screamer (`+0xCEC`), given the first live player (`0x102DB660`) as its attacker (`+0x410`: the player's actor's object, none for an actor-less one) and the scream forced (`+0xCED`, which the scream's test takes at once, `0x100B29B0`); 1, 0 without a screamer or a player |
| `Exec_PlayAnimation` | `0x1023CC20` | `m_Anim` | its zombie's object's first AI instance plays the generic action `m_Anim` until it ends: behaviour `0x51` (`0x1023BFD0`: the table's factory, else a generic action of that id, vtable `0x103242A4`) set by `0x10263860(m_Anim, −1, DAT_10389DA0, 0, 1, 0)` (a command as its constructor makes it) and started directly (`0x10253F60`), the handle let go; 1 |
| `Test_ZombieScanState` | `0x1023DAE0` | `m_ScanType` | spawned, its zombie's object resolving, its zombie (`+0x14C`) there and the scanner pickable of the zombie's object in the state `m_ScanType` ([scanner.md](scanner.md) 7) |
| `Test_JammerHasBeenScanned` | `0x1023D8B0` | – | the same, with the zombie's scare by the scanner done (`+0xCC1`, [zombie_types.md](zombie_types.md) 12) |
| `Test_ZombieHealthRatio` | `0x1023DA30` | `m_HealthRatio` | spawned, its zombie's object resolving and its zombie (`+0x14C`): its health over its maximum (`0x10255200(0)`, `0x10255240(0)`) in percent is at most `m_HealthRatio` (the Gatling, the armored one, the QG door and the Bunker hub's grille zombies, [flow/scripts.md](flow/scripts.md) 3, Methods registered late) |
| `Exec_DoHeadShot` | `0x1023CAE0` | – | its zombie's behaviour 7 (`0x10092E50`) initialised as the sniper's forced head hit (`0x102626A0`: 2000 damage, impulse 10) at its eye along its sight reversed and started directly; 1. No trigger of the data names it |
| `Test_JammerDeathIsFinsihed`, `Exec_ZombieInfoGet` | `0x1023D870`, `0x1023CE50` | | [flow/scripts.md](flow/scripts.md) (the raw-stock methods) |

`rabbids::EnemyManager`'s `Exec_RemoveAllPlayerZombies` (`0x102908A0` → `0x10291AB0`) queues every former survivor's zombie (`BunnyActor +0xE7A`) of its alive, dead and cadaver lists for destruction (M14's `SEQ_Mission_14`); `TriggerTest::Test_ZombiSpawnedDead` (`0x10034880`) counts a list of spawners whose zombies are dead or gone (status 1 or 2) against a ratio (the revisit sequencers of M8 and M13, M10's beach and labyrinth clears); `TriggerExec::Exec_ActivatorAddInterestingPointForZombie` (`0x1001E780`) puts a scripted stimulus on the interest manager (5.8) once, and again once its life is over (the Front Underground's broken glass: type 16, 2 s, radius 8 m).
| `BeforeDestroy_CB`, `CB_SpawnedObjDestroyed` | `0x1023C330`, `0x1023C360` | | not traced further |

The first eleven are mirrored (`Rabbids/Bunnies/Spawning/AI_Spawner_Template.cpp`; the first seven the game flow's package 6): the opening's scripts use them (the Nightmare's `SEQ_SpawnsEvent_LD` wakes, removes and sets the perception of its waves; M02's and M03's sequences test the statuses and targets; M06's lab the patient's scan). The last two aren't registered (T84).

**A spawner's own voice** (`0x1023D390`, after the tuning): a spawner whose object has a sound kit (component 22; 5 in the data: `LD_Spawner_seq_1_002` and `_006` in the Nightmare's `N01_EscapePursuers`, `SPW_Zombie_Grille01` / `02` in the Palace's `MBukPaBH_GEN`, `SPW_Zombie_Window($AFD)` in `BrkLnGS_Topo_LD`) gives the items of its kit's bank 0 to the voice kit (the puppet's kit of rank 1, bank 0): `slib::ai` vt+`0xF0` (`0xC33120` -> `0x5D4E80`) with flags 1: every non-empty item of the spawner's bank replaces the zombie's, the bank needing at least as many items as the spawner's [V code]. [I] The exe changes the zombie's bank in place (it is the kit's own); here the sound system makes a merged copy and the kit takes it (deviations.md T308)

### 3.2 The managers [V]

All in the kit world `_kit_interne` (`F6000A09`); the world's AI modifier `rabbids::AIManager` (`0x102850A0`) runs them every frame before the objects, in this order: difficulty `+0x38`, **entity `+0x58`**, game `+0x44`, level `+0x3C`, tracking `+0x48`, SFX `+0x4C`, **enemy `+0x54`**, **interest `+0x50`**, the AI director (`0x1029FF80`), sound `+0x40`, then `+0x68`, `+0x5C`, `+0x64`, `+0x6C`, `+0x78`…`+0x98` (`0x10284E80`). The characters manager is `+0x8C` (not updated there).

- **`rabbids::EntityManager`** (`Mng_Entity.obj`; registration `0x102A7C00`, size `0x70`, update vt+`0x4C` `0x102A7180`): `+0x30` the spawn lock (cleared first thing); `+0x34` a list of requests (`0x40` bytes: the entity, "duplicate it" or "this one", priority, count, the callback); a budget of 5 an update (`0x102A71F0`): making a request's entity ready (itself, or a duplicate; an entity another request holds isn't made again, its count drops) costs 2 and posts its ready notice (`0x1025CC40` → `0x102A6F70`), and the request is visited again at once, so its callbacks (`0x102A7310`, 1 each) run in the same update while the budget lasts; a request goes once its count is done. So about **two requests a frame**. Then the destroy list (`OBJ_DestroyRequest`). Every applied `rabbids::Entity` queues its own spawn at its init (`0x1025CAA0`: out of the world, then `0x1025C2F0` spawns it where it is, applied and rendered): the Safe House's 30 (its doors) take the first 15 updates, ahead of the spawners' requests (3.3).
- **`rabbids::CharactersCyclingManager`** (`MNG_CharactersCycling.obj` `38D00FCD`, reflx `38D00FCF`; `0x102BD9F0`, size `0x100`; attach vt+`0xC` `0x102BD810`: the AI manager's `+0x8C`; **reset** vt+`0x10` `0x102BD840`: `+0xD8`..`+0xEC` and the two maps cleared, the voices' counters 0, and **the gamecode's random generator reseeded with the local time's second** (`0x103019D0`: `_localtime64`'s `tm_sec`), so the zombies' families, outfits, walk styles and looks change with the second the level loaded at [V]): `m_SoundBanks` `+0x30` (the 3 male voices), `m_FemaleSoundBanks` `+0x40`, `m_ArmoredSoundBanks` `+0x50`, `m_ZombieMales` `+0x60` (10 families, null puppets: unread by the spawn), `m_ZombiePuppetFixedPart` `+0x80` = `38D0262B`, `m_PlayerPuppetFixedPartThird` / `First` `+0x88` / `+0x90`, `m_SpecialsZombies` `+0x98`; run time `+0xC8` the outfit managers by id (an `EnumObjectManager`'s init `0x102C7AA0` registers type 1 there, type 4 heads at `+0xD8`, type 2 accessories at `+0xF0`), `+0xD0` the weighted lists by type (an `EnumListEnumManager`'s init `0x102C69C0` → `0x102BC860`, the first of a type wins: 1 `MNG_Heads_List`, 2 `MNG_Material_List`, 3 `MNG_Color_List`, 6 `MNG_Accessories_List`; `0x102BD180(type, list)` → `0x102C6850`, one draw of the random table per pick from a list that exists and isn't empty), `+0xDC` colours, `+0xE0` materials (`EnumMtaManager`, `0x102C70D0`; `0x102C7020`: a material's `m_DependancyId`, its colour list), `+0xE4` skin sets (`EnumSkinSetManager`, `0x102C8040`; `0x102C84E0`), `+0xE8` textile sets (`EnumTextileSetManager`, `MNG_TextileSet_List`, `0x102C8520`; the same lookup `0x102C84E0`: an outfit's skin-set variation reads it, 7.7), `+0xEC` (`0x102C8A30`) [V], `+0xF4` the player's sound bank object, `+0xF8` / `+0xFC` the voices' round-robin counters.
- **`rabbids::EnemyManager`** (`Mng_Enemy.obj`, reflx `6BD0067F`; `0x10293ED0`, size `0x2A0`): `ms_MaxCadaverCount` 8 (class 5), `ms_MaxNonCheapCadaverCount` 2, **`ms_StressMusicZombieDistance` 30**, `m_Intensity` (a curve), `m_EnemyManager_Struct` (13 null "Freaks_Level" references: a Rabbids leftover). A zombie registers on its actor's first apply (vt+`0x18` `0x1009B4D0` → `0x10291350`): {its object, AI modifier, position, state 1} into the alive list (`+0x164`), the count of its Entity type (`m_type` 9 for zombies) + 1. Its update is 5.9. It leaves the lists (alive, dead and cadavers; `0x10292B70`, the type's count − 1 for an alive one) only when its object goes, and the lists' updates read the entries' modifiers raw: `OBJ_DestroyRequest` (`0x6CDCF0`: the apply off, the modifiers' callbacks of `0xCFFFF`, `+0x14` | `0x1000000`) marks the object, whose deletion (`0x6311A0`) then runs its Entity's `BeforeDestroy_CB` (`0x1025B930`, hooked by the reset `0x1025CE00` with `0xEFFFF`): its world callbacks out (vt+`0x58`, `0x6059A0`), its control off (vt+`0x54`), and its teardown (vt+`0xB4`; an actor's `0x1025C270`, a zombie's `0x10097E10`): out of the enemy manager, out of the player manager's list (`+0xEB8` → `0x101F12C0`, not kept here), and the puppet let go (its `Shape_Manager`'s head and accessory, `0x1027AF40`; its stop `0x10274490`: weapon, ragdoll count, sounds; its actor cleared) and destroyed in turn. The interest manager's stimuli and the player's grabber and puncher slots hold object references, which the destruction nulls.
- **`rabbids::InterestManager`** (`Mng_Interest.obj`; `0x10296F70`): the stimuli (5.8).
- **`rabbids::AI_Horde`**: waves of spawns through spawners, at the horde's spawn points (3.4).
- **`rabbids::AIDirector`** (`AIDirector.obj`; `0x102A0AA0`): `m_isActive` 0 and no patterns in the data; it calls no spawn function: nothing in the campaign. **`QuickSpawner`**: no object in the data. **`DifficultyManager`**: only curves; the health and damage coefficients are `BunnyActor` fields.

### 3.3 Where the zombies are [V data]

1,304 spawners in 55 worlds, all with `m_ZombiActor` = `Zombie_Actor.obj`. **296 apply at load** (control flags with `0x4`), 1,008 wait for a script; 149 ignore sectors. 177 have a special body (88 armored, 40 spitters, 33 explosive, 9 nurses, 3 screamers, 4 dead bodies); the types are [zombie_types.md](zombie_types.md). `m_SpeedCategory` 1 ×780, 0 ×400, 3 ×77, 2 ×47; `Omniscient` 0 ×968, 1 ×222, 2 ×114; outfit random ×1,254. Stances (their names [I], from the spawners' names): 0 standing and roaming ×878; 2, 18–23, 29–32, 42 dead bodies; 4 crawlers ×54; 6, 8, 9, 14–17 sleepers; 7 crouching (eating) ×38; 11 the office zombie; 27 scripted ×12.

| Area | Spawners | Applied at load | Roaming | Sleepers | Special |
|---|---|---|---|---|---|
| Buckingham | 335 | 160 | 149 | 26 | 47 |
| Tower | 212 | 17 | 11 | 11 | 29 |
| Church | 202 | 21 | 24 | 2 | 46 |
| Ravens Flat | 190 | 17 | 60 | 0 | 22 |
| Supermarket | 105 | 7 | 58 | 15 | 7 |
| Gas Station | 73 | 26 | 63 | 2 | 10 |
| Front (revisit) | 49 | 0 | 24 | 6 | 2 |
| **Safe House** | 48 | 21 | 16 | 1 | 0 |
| M12, Nightmare, Nursery | 34, 33, 23 | 11, 12, 4 | | | |

**The Safe House.** `SafeHouse_Common` (`ADD09BF6`, in every Safe House level state) has 27 spawners, 21 of them applied at load (control `0x20C55`: applied, sectors ignored): `LD_Spawner_Scripted_Roaming_00` (`DAD023EC`, (3.992, 2.135, 56.021), the subway) and `_01` (`DAD023E9`, (−1.756, −9.298, 55.773)), both roaming radius 6, speed category 1, families [5, 2, 3], delay 0.6 s; `LD_Spawner_Scripted_office` (`DAD02058`, stance 11); 17 `LD_Spawner_Dead_01*` (stance 2, 23 or 42, ragdoll, kept cadavers, omniscient 1, delays 0.2–1 s) and the hanged man. The others wait for scripts: the sleeper, the super zombie, the M13 roamers, `Spawn_Mission_Hanged`. `MSafeHouseRo_M01a_ActivateLights_LD` has 7 more (the tutorial spawners and the horde's templates), all waiting for scripts.

In the engine (`ZOMBI --headless --wog M01M02_SafeHouseSUBtoSafeHouseSAS1 --zombies`, local second 0): the level loads 34 spawners, 21 applied; all 21 spawn, one `spawn()` a frame from the hanged man's (delay 0) on update 1, their requests waiting behind the doors' (above) until update 15; the ready callbacks run from frame 16 (the hanged man), two a frame while requests queue up, then each on the frame after its spawn. `LD_Spawner_Scripted_Roaming_00` takes the lock on update 37 (its timer at 0.6 s; the four 0.5 s dead bodies went on updates 31 to 34), and its zombie's actor is placed on frame 38 at the spawner, (3.992, 2.135, 56.021) facing (−0.34202, 0.93969), health 350, rank 30, registered with the enemy manager, speed category 1; its body (family 5, Trader; outfit 1, `Trader_Third_Z_M_Reg_Test`; shape 9; head 42, `ChGen_Nak_Z_M_Thn_Head00_skA_HeadKit`, linked to `Neck` in place of the shape's default head; accessory 240, the hair `ChCom_Z_M_Reg_Hair00_A1`, linked to `Head`; rank 31; a Casual woman before the textile sets' picks, 7.7) falls the 0.56 m to the subway's floor, z 55.4602, within 0.4 s, and stands (category 12, action 223 at 1 s). Roaming_01 and the office zombie follow on frames 39 and 40.

Scripts that name them: `SEQ_Walkthrough_Mission_01` (M01a world) applies Roaming_00, Roaming_01 and the office one again once an objective is active, the subway is loaded and the player enters the curtain zone `DAD01CCE` (redundant if they already apply), and makes the office zombie play `0x5000004` / `0x5000006` when the player enters its zones; `SEQ_Changeperception` blinds them after 45 s (vision capacity 0); `LD_MissionObj_SEQ` (M16) switches all 24 off once mission 15 is validated [V].

### 3.4 `rabbids::AI_Horde` [V]

A level's horde (hash `0xE28B93D9`, `0x60` bytes; registration `0x10173320`, constructor `0x101703D0`, vtable `0x103330B8`; `Rabbids/Bunnies/Horde/`): a list of waves run in order while its object applies, each spawning its enemies through a spawner (3.1) at the horde's spawn points. 25 in the data, 16 in the opening's states: the Nightmare's `AI_Horde_backPortal` (no object to spawn: it spawns nothing), M01a's `AI_Horde($511)` and `AI_Horde_Revival` (two waves each, the tutorial's), the supermarket's `AI_Horde01` and M03's twelve (`AI_Horde_M03`, `($DAD)_Left` / `_Right`, `_A_01`…`_C_03`). Every enemy of these with an object to spawn spawns a spawner; all have filter 1, type point 0 or 2, no micro waves and no persistence. Census of all 25 hordes (2026-11-10): every object to spawn is an `AI_Spawner_Template` (or none), none is persistent, none has a micro wave; of the 32 waves 28 have filter 1, 3 filter 0 (M12's `AI_Horde_Endure_01..03`) and **one filter 2**, M16's `AI_Horde_Radius` (10 `LD_Spawner_Template_M16_OMNI` zombies from 40 to 100 m away, out of the player's view), mirrored since 2026-11-10.

**Fields.** The horde: `m_Horde_AutomaticStartFirstWave` (`+0x30`), `m_Horde_LoopAtEnd` (`+0x31`), `m_Horde_Save` (`+0x32`), `m_DEBUG_TraceLog` / `m_DEBUG_DisplaySpawnPoint` (`+0x33` / `+0x34`, the debug output), `m_Horde_ListObjectSpawn` (`+0x38`, objects: the spawn points), `m_Horde_ListWave` (`+0x48`, `rabbids::Wave`, `0x168` bytes), `+0x58` the save's mask. A wave: `m_Name` (`+0`), `m_Wave_TrigTest` (`+0x08`, an `ai::Trigger`), `m_Wave_Filter_ValueEnum` (`+0x88`), `m_Wave_Filter_ListSpawnPointIndex` (`+0x8C`), `m_Wave_ThresholdBeforeNextWave` (`+0x9C`), `m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin` / `Max` (`+0xA0` / `+0xA4`), `m_Wave_TrigExec` (`+0xA8`), `m_Wave_ListEnemyInWave` (`+0x128`, `rabbids::EnemyInWave`, `0x98` bytes), and at run time the horde's spawn points and object (`+0x13C`, `+0x14C` `m_Wave_Spawn_HordePoint`), `m_Wave_CanBeRun` (`+0x154`), `m_Wave_IsFinished` (`+0x155`), `m_Wave_Spawn_CurrentCountSpawned` (`+0x158`), `m_Wave_CanActivateNextWave` (`+0x15C`), `m_Wave_Spawn_MaxCountAtInit` (`+0x160`). An enemy: `m_EnemyInWave_Filter_TypeForRandomSpawnPoint` (`+0`), `_Spawn_WaitBeforeSpawn` and its timer (`+0x08`, `+0x0C`), `_ObjectToSpawn` (`+0x10`), `_CountAtStart` (`+0x18`), `_TypePoint` (`+0x1C`), `_IndexPoint` (`+0x20`), `_DEBUG_DisplayPoint` (`+0x24`), `_Radius` (`+0x28`), `_DelayBetweenEachSpawn` and its timer (`+0x2C`, `+0x34`), `_IsPersistent` (`+0x30`), `_CurrentCountSpawned` (`+0x38`: spawns that made a zombie), `_RequestCountSpawned` (`+0x3C`: spawns asked for), `m_EnemyInWave_ListMicroWave` (`+0x40`, `rabbids::MicroWave`, `0x2C` bytes: `m_MicroWave_Treshold` `+4`, `_WaitTime` `+8`, `_SpawnCount` `+0xC`, `_WaitTime_Timer` `+0x24`, `_Done` `+0x28`), the spawn points (`+0x54`), `_HordePoint` (`+0x64`), `_CountTotalToAll` (`+0x6C`), `m_EnemyInWave_ListSpawned` (`+0x70`, the zombies' object references), the filter's indices (`+0x80`) and filter 2's radii (`+0x90` the maximum, `+0x94` the minimum).

**Init** (vt+`0x14`, `0x101731A0`): every wave reset (`0x10171690` → `0x10171410`), the first able to run with `m_Horde_AutomaticStartFirstWave`; the mask 0; with `m_Horde_Save`, the save's record of the finished waves (`0x10171940`: each of the first 32 waves in the mask running, finished, its count its total). The **wave's reset** (`0x10171410`): nothing counted, not finished, not letting the next run; the horde's spawn points and object taken; each enemy by the wave's filter: 0 its own reset (`0x101710C0`: the filter type 0, the spawn points and the horde's object, the total its count at start plus its micro waves' counts, each micro wave's timer and done cleared, the delay at least 0.12 s when 0.06 or less), 1 the wave's indices into the enemy's filter, then the same, the filter type 1, 2 (`0x10171280`) the same with the type 2, the radii and the points the engine's object list 0 (`LST_ObjectNbGet` / `LST_ObjectGet`); the enemy's total added to the wave's, its delay's timer 0.12, nothing spawned or asked for. The wait's timer (`+0x0C`) is never reset.

**Update** (vt+`0x1C` `0x10251910` → vt+`0x48` `0x101709D0`), the waves in order:

```
next = false; lastRunOver = false
for each wave w:
    if w.canBeRun and not w.finished:
        each enemy's update (0x10171B60 -> 0x10171A10)
        w's count (0x10172660)
    if next: w.canBeRun = true
    if not w.canBeRun: w.canBeRun = w.test has a method and its run (0x102FE8D0) != 0
    next = w.canActivateNext or w.finished
    if w.finished and w.exec has a method: run it           // every frame while it's finished
    if w.canBeRun: lastRunOver = w.finished
if lastRunOver: m_Horde_LoopAtEnd ? (every wave reset, the first may run) : OBJ_ControlApplySet(object, 0)
with m_Horde_Save: the first 32 waves running or finished into the mask, the save's record written when it changes (0x101719B0)
```

The **enemy's update** (`0x10171A10`): once the wait's timer reaches the wait, each time the delay's timer is out (≤ 0) while fewer were asked for than the count at start, a spawn at a picked point (below); one that returns true counts as asked for and restarts the delay's timer; the delay's timer then loses dt. The wait's timer gains dt. Once it spawned its count (and at least one), the first micro wave not done: when at most its threshold of the spawned are listed, after its wait (`wait < timer`), done, its count added to the count at start; its timer gains dt. The **wave's count** (`0x10172660`): finished; the count the sum of what the enemies spawned; each enemy's list pruned (`0x10172F40`: a zombie whose object is gone, or whose actor's health is 0 and isn't reviving (vt+`0x180`), dropped; with `_IsPersistent` another spawned for it), the wave finished only while every enemy spawned its total and lists none; once the count reaches the total, the next may run when at most the threshold of them are listed.

**The spawn point** (`0x10170E00`): by `_TypePoint`, 0 the horde's own object, 1 the point of `_IndexPoint` (the horde's object past the list), 2 a random point (the horde's object for an empty list): by the filter type, 0 one of the list drawn by **the engine's seeded generator** (`MTH_IntRandSeed(0, count)`: below), 1 one of the filter's indices drawn by it (the list's own, `0x10046D90(0, count)` on the gamecode's generator, without indices), 2 the filter rebuilt first (`0x10172780`, `Rabbids/Bunnies/Horde/EnemyInWave.cpp` [V]: the points of the engine's object list 0 (the wave's list is replaced by it at the reset, `0x10171280`) without custom bit `0x20000000`, between the radii (`m_Wave_Filter_SearchSpawnerInListScripted_RadiusMin` / `Max`, squared 3D distances from player 0's actor), that the player can't see: the angle between the camera's sight (`CAM_BaseCamera` vt+`0x54`'s object) and the way from the camera to the point beyond `m_ViewDetection_OpeningAngleDegree_Max` (the playable actor's `+0x8F8`), or inside the cone (and the cosine above 0) when both rays from the camera, one to the point (stopping 0.1 m short) and one along its sight as long as the player's distance to the point, hit a static body first) and one of its indices drawn (none when the filter is empty: no spawn); for 0 and 1 a point with custom bit `0x20000000` is passed over for the first of the list without it (none: no point). An index past the list's count becomes −1 but one equal to it doesn't, and either is read outside the list (known-bugs #111).

**The spawn** (`0x10171C00`, the enemy's object to spawn at the point, its radius, once): from the point's position; with a radius, an offset of up to the radius along the point's sight (vt+`0x2C`, the gamecode generator's step × radius / 131071), turned about its banking (vt+`0x34`) by the next step × 2π / 131071 (`0x10301500`); the ground under it (a ray from 0.5 m above to 0.5 m below, `physics::Interface`, world 0, the hit 5 cm up). An entity is copied by the entity manager (`0x102A70A0`, its ready callback `0x10171710` listing and counting the copy); a spawner spawns (`0x1023CF20`), marked a horde's (`+0x154`: its zombie stands where the horde put it, facing (1, 0, 0), 3.1) and not saved (`+0x140` `m_Save` 0), and the zombie's object is placed there (vt+`0x1C`), listed and counted; another object is duplicated there (`OBJ_DuplicatePosSet`), rendered and applied. True for any of them, even when the spawner made no zombie (then nothing is counted and the wave can't finish).

**The methods** (registration `0x10173320`): `Exec_OnOffWave` {`m_On`, `m_WaveIndex`} (`0x101702B0` → `0x10170DA0`): the wave may run or not. `Exec_KillWave` {`m_WaveIndex`} (`0x10170250` → `0x10170B40`): each zombie the wave's enemies listed whose object is there destroyed (an actor through the entity manager's destroy list `0x102A7010`, another object `OBJ_DestroyRequest`), the lists emptied, the wave finished. `Exec_OnOffPersistant` {`m_On`, `m_WaveIndex`} (`0x10170280` → `0x10170D00`): the enemies persistent or not. `Test_WaveIsInProgress` {`m_WaveIndex`} (`0x10170370` → `0x10172460`): it may run and isn't finished. `Test_WaveCountSpawned` {`m_WaveIndex`, `m_CountTest`} (`0x10170310` → `0x10172360`): the count (every wave's for an index below 0) at least `m_CountTest`. `Test_WaveIsFinishSpawned` {`m_WaveIndex`} (`0x10170340` → `0x10172400`): the count at most the total, true from the start (known-bugs #110). `Test_WaveThreshold` {`m_WaveIndex`, `m_CountTest`} (`0x101703A0` → `0x101724C0`): what's left to spawn (the total less the count) at most `m_CountTest`, and with those still standing too (their object there and without an actor, or alive, or reviving). `Test_HordeAllIsDead` {`m_WaveIndex`} (`0x101702E0` → `0x101720A0`): nothing left to spawn and nothing standing, in the wave (every wave below 0). The opening's scripts call `Test_WaveThreshold` (16 times), `Test_HordeAllIsDead` (5), `Exec_KillWave` and `Exec_OnOffWave` (3 each).

**The seeded generator** (`mth::RandomSeedInterface`, the exe's `DAT_00D91EB8`, vtable `0xD0FE0C`; `engine/src/LyN/Math/Float.h`): a Mersenne Twister (624 words, seeded with 1 at its construction `0xB928A0` → `0xB92C10`, a generation then and another at the first draw) whose tempering shifts right arithmetically (`0xB92990`); vt+`0x2C` (`0xB92B70`) draws `next() % (max − min) + min`. `MTH_IntRandSeed` (782) is it for the AI. `0x1029F3C0` is the AI director's vt+`0x48` ([V 2026-11-12: its vtable `0x10349728`, whose vt+`0x0C` `0x102A05D0` stores the director in the AI manager's `+0x60`; the AI manager's init `0x10284DB0` calls vt+`0x48` of `+0x60` between the interest manager's and the sound manager's, at `0x10284DEA`]) and reseeds it with `MTH_IntRand(0, 100000)` (`MTH_RandSeedSet`, 805: its one call), so every world reinit reseeds it from the shared 17-bit generator: `rabbids::AIDirector` is registered for that and the attach (`Rabbids/Bunnies/Horde/AI_Horde.cpp`, `AI_Horde.h`; the rest of the start and the update, inactive in the data (3.2), are not mirrored: docs/deviations.md T87 (6)). `MTH_IntRandSeed`'s eight calls in the gamecode: the horde's three (`0x10170E00`), three in `0x1029D2D0`–`0x1029EF38` (the AI director's range), `0x10246DE0` and `0x102B71C0`.

In the engine (`ZOMBI --headless --wog M03M04_SafeHouseRoomSASS --start -74.01,10.3,57.91,0 --mission activate,3,1,0.1 --mission validate,3,1,0.2 --zpaf 0x100032,1000,6,6,16,1,140 --seq --missions`, the nearest zombie killed every second from 16 s): objective 1 validated at 13 has `SPAWN 3 SCRIPTED` apply the three scripted spawners; in the cinematic's zone, `SPAWN HORDE scripted + Horde A` (3 s) applies the `A` hordes at 196; `A_01` spawns its zombie at 1105 (its 15 s wait), at (−61.574, 27.642, 62.871), `A_02` and `A_03` theirs at 1405 (20 s); the three finished (1141, 1441, 1501), `HORDE B` (`Test_WaveThreshold` ×3) applies the `B` hordes at 1503, then `HORDE C` at 2463; once the `C` hordes are done and the scripted spawners' zombies dead, `END HORDE` validates objective 2 (3063) and mission 3, and mission 4 is active at 4269.

## 4. The brain

### 4.1 The controller [V]

The actor's vt+`0x100` (`0x10095AE0`) makes its controller from `m_WhichController` (`+0x658`): 1 `0x100B92E0`, **0 → `0x100AFAD0`** (`0x170` bytes, vtable `0x103264C0`), 3 / 4 / 5 / 6 other classes (`0x102F7650`…, with the "first attack" box fields `m_Width/Length/HeightFirstattack` and `m_CooldownFirstattack`, which the default controller doesn't read). `m_WhichController` is 0 in every zombie, so the campaign's brain is the default controller. Its vtable: +4 the tick `0x100B2E20`, +8 the init `0x100B0D40` (builds and starts the machine, resets the detector), +`0xC` forget the point, +`0x14` the investigate behaviour, +`0x18` / +`0x1C` / +`0x20` the engage state's enter, update (**the attack decision `0x100B3160`**) and exit, +`0x24` "new stimulus?" (`0x100B4500`), +`0x28` the detector's best target (`0x10258260`).

Its fields: `C+4` the actor, `C+8` the machine, `C+0x4C` home, **`C+0x58` the current state's behaviour handle**, `C+0x5C` the target, `C+0x60..+0x6C` the point to go to and its flag, `C+0x70` the stimulus it came from, `C+0x78` engage/investigate armed, `C+0x79` "don't react next pass", **`C+0x7C` the move command** (`0xC8` bytes, [../player.md](../player.md) The actor's behaviours), `C+0x144` the scripted phase, `C+0x148..+0x150` the idle timers, `C+0x155` "reset the roaming centre", `C+0x156` the roaming voice playing, `C+0x157` / `+0x158` registered as the player's grabber / puncher (`PA+0xE50` / `PA+0xE54`).

**The tick** `0x100B2E20` (in vt+`0x4C`):

```
if no puppet or A+0x2C8: return
target = C.target(alive); dist = |target − actor| or FLT_MAX
if !A+0xE78 (not a stuck zombie, zombie_types.md 10):
    A+0x3CC = active(0x11) || (C+0x148 == 0 && active(7))      // run the detector next frame
    if !active(0x11):
        if C+0x58 && !ended(C+0x58): skip
        elif CanDo(0x17, force) && !active(8): C+0x58 = none; dispatch 0x12      // → 0x11 → 0x19 (decide)
    elif !active(8, 0x15, 0x13, 0x14, 0x1A, 0x1B) && C+0x58 ended:
        aborted → dispatch 0x13 (→ 0x12);  failed → A+0xE54 = 1; dispatch 8 (→ idle)
    jammer / screamer conditions → dispatch 0x1D / 0x20
else: A+0x3CC = 1; dispatch 0xA once
A+0xE44 = dist < m_RageSettings[cat − 1].m_Radius
machine.tick(dt)            // 0x10014800: event 2, which no transition uses
```

### 4.2 The machine [V `0x100B0D40`]

The player's hierarchical machine ([../player.md](../player.md), The actor's behaviours), with one more feature: five transitions carry an **action** (a delegate run between the exits and the enters, `0x10013890`, and run even when the target state is already active). It starts on the root's first child, `0x12`. Every state works the same way: its enter starts one behaviour resumably (`0x10253DA0`) into `C+0x58` and its update returns to the hub (event `0x19`) when that behaviour ends.

| Id | Parent | Enter / exit / update | Role [names I] |
|---|---|---|---|
| 4 | — | | root |
| `0x12` | 4 | `0x100B7D20` (kill the handle) | interrupted: the start, and after a behaviour was aborted (a hit reaction, death…) |
| 7 | 4 | `0x100B8F00` / — / `0x100B6730` | **idle** |
| 8 | 4 | `0x100B7BA0` (behaviour `0x59`) | frozen for the player's finishing blow |
| 9 | 4 | `0x100B8D70` / `0x100B6A50` / `0x100B6080` | the stuck zombie (`A+0xE78`, [zombie_types.md](zombie_types.md) 10) |
| `0x11` | 4 | `0x100B6A60` / `0x100B6A60` / `0x100B4590` | **active** superstate |
| `0x19` | `0x11` | — / — / `0x100B4880` | **decide** (the hub; `0x11`'s default child) |
| 6 | `0x11` | `0x100B8990` (behaviour `0x11`) / `0x100B6960` / `0x100B5C00` | **go to a point** (roam, investigate) |
| 5 | `0x11` | `0x100B6FF0` (behaviour `0x1D`) / `0x100B68A0` / `0x100B4860` → `0x100B3160` | **engage** (chase and decide the attack) |
| `0xC` | `0x11` | `0x100B6AA0` (behaviour `0x11` or `0x17`) / `0x100B6890` / `0x100B4720` | back off to attack distance, or a random taunt |
| `0xB` | `0x11` | | empty (to enter 5 again) |
| `0xE` | `0x11` | `0x100B7000` (behaviour `0x14`) / — / `0x100B4CD0` | **react** to a sight or sound |
| `0xD` | `0x11` | `0x100B7630` (behaviour `0x14`) / — / `0x100B4FC0` | react to a smell |
| `0xF` | `0x11` | `0x100B7460` (behaviour `0x14`) / — / `0x100B4D90` | a sleeper wakes |
| `0x10` | `0x11` | `0x100B6E10` (behaviour `0x31`) / — / `0x100B47F0` | wait (not upright) |
| `0x13` | `0x11` | `0x100B8030` (behaviour `0x3B`) / — / `0x100B54F0` | **prepare grab** |
| `0x14` | `0x11` | `0x100B7C60` / `0x100B68C0` / `0x100B5380` | **grab** (its behaviour comes from the transition's action) |
| `0x1A` | `0x11` | `0x100B8350` (behaviour `0x4D`) / — / `0x100B5620` | **prepare punch** |
| `0x1B` | `0x11` | `0x100B8640` (behaviour `0x4E`) / `0x100B68D0` / `0x100B5740` | **punch** |
| `0xA` | `0x11` | `0x100B8980` / `0x100B6940` / `0x100B58A0` | scripted phases |
| `0x15` (`0x16`, `0x17`, `0x18`) | `0x11` | behaviours `0x40`, `0x41` | wolf trap |
| `0x1C`, `0x1D`, `0x1E` | `0x11` | behaviours `0x50`, `0x55`, `0x5A` | jammer teleport, spitter spit, screamer scream |
| `0x1F` | `0x11` | `0x100B7800` / `0x100B68B0` / `0x100B5150` | unreachable (its event `0x24` is never sent): the cut "go to a dead target and eat it", 4.8 |

Transitions (from → to on event; no guards): `0x11`→5 on 6, →`0xB` on `0xC`, →`0x19` on `0x19`; root → `0x1C` on `0x1D`, → `0x1E` on `0x20`, → 9 on `0xA`, → 8 on 9, → 7 on 8, → `0x12` on `0x13`, → `0x11` on `0x12`; 5 → `0x13` on `0x14`, → `0x14` on `0x1E` / `0x21` / `0x22` / `0x23` (actions `0x100B0640` / `0x100B0BB0` / `0x100B07C0` / `0x100B0A20`: the crouch-area and ladder grabs, behaviours `0x52` / `0x5C`), → `0x1D` on `0x1F`, → `0x1A` on `0x1A`, → `0xC` on `0xD`; `0x13` → `0x14` on `0x15` (action `0x100B0510`: behaviour `0x39`, the grab); `0x1A` → `0x1B` on `0x1B` (connects) and `0x1C` (whiffs); `0x1B` → `0x13` on `0x14`; `0x19` → `0xD` on `0xE`, → `0xE` on `0xF`, → `0xF` on `0x10`, → `0x10` on `0x11`, → `0x15` on `0x16`, → 6 on 7, → `0xA` on `0xB`; `0x16` → `0x17` on `0x17`.

### 4.3 The behaviour table (`0x10090620`, 42 ids; channel mask `0xBF`, set by vt+`0x104` `0x10097960`) [V]

The player's manager and scheduling ([../player.md](../player.md)); the ones the campaign zombie uses:

| Id | Prio, ch, bl | Class (vtable) | Use |
|---|---|---|---|
| 0 | 2, `0xB7`, `0xB7` | generic action + command (`0x1034657C`; configure `0x10263860`, update `0x102636F0`) | idle, waits |
| `0x14` | 2, `0x15`, `0x10` | the same family | the reactions (a generic action for a duration) |
| `0x31` | 2, `0x15`, `0x10` | the same, its own enter `0x10263520` (`0x1032430C`) | wait until upright |
| `0x11` | 2, 3, 2 | path move `0x100A68F0` (`0x10326280`) | go to a point, back off |
| `0x1D` | 3, `0xB`, `0xB` | path move, update `0x100A0B90` (`0x10324514`) | **the chase** (and the speed category, 4.5) |
| `0x17` | 2, `0x13`, `0x12` | generic + move (`0x103262C0`) | the back-off's taunt |
| `0x3B` / `0x4D` | 3, `0x13`, `0x12` | prepare (`0x100AA910`; `0x10326310` / `0x10324680`) | prepare grab / punch |
| `0x4E` | 3, `0x13`, `0x13` | punch (`0x1009FC90`, `0x10326048`) | the punch |
| `0x39` | 4, 0, `0xB7` | grab (`0x100A19C0`, `0x1032611C`) | the grab-bite |
| `0x3D` | 4, 0, `0xB7` | paired action (base `0x1000C9A0`; `0x10324268`) | a grab phase's zombie side (the player's: its own table's `0x3D`, `0x1031ABE0`) |
| `0x3E` | 5, 0, 2 | play action (`0x103241CC`) | the feeding over a dead player |
| `0x52`, `0x5C` | 4, 0, `0xB7` / `0xB4` | `0x100A3660`, `0x100A4680` | the crouch-area and ladder grabs |
| `0x5D` | 4, 0, `0xB7` | eat (factory `0x100910D0`, class `0x100A1350`, `0x103260DC`) | the cut eating of a dead target: made only by the unreachable state `0x1F` (4.8) |
| `0x24` | 2, 0, `0xB7` | (`0x10324234`) | started at the actor's start: action `0x4C` or none after a delay |
| `0x23` | 3, 3, 2 | `0x100AD9F0` | a scripted phase's move |
| `0x59` | 5, `0x12`, `0x12` | (`0x10324200`; `0x100916B0` / `0x100919D0` / `0x10091760`) | the finishing blow's freeze: the action slowed to 0.01 over 0.1 s, never ends ([melee.md](melee.md) 6) |
| `0x3E` | 5, 0, 2 | the play-action base (`0x103241CC`; init `0x10091DB0`) | a generic action once: the finishing blow's reaction (439 `Interaction_FinishHim`), and others' |
| 7, 9, `0xF`; 8 | 5, 6, 6; 5, 0, 0 | the Actor's hit-reaction family (`0x1025FD60`; 7 `0x103464F4`, 8 `0x103243A8`, 9 `0x103243DC`) | **hit reactions; a dead or lying zombie's hits; into the ragdoll** ([melee.md](melee.md) 5.3) |
| 2; 3; 1 | 5, 1, 1; 6, `0xBF`, `0xBF`; 5, 1, `0xB7` | shared Entity classes | **die**; decay and removal; revive |
| `0x10`, `0x40`, `0x41` | 5 | | wolf trap |

A hit reaction (priority 5, channels 6) conflicts with the chase (channels `0xB`), so it aborts the chase and the brain goes through `0x12` back to the hub.

### 4.4 The states [V]

**Idle (7)**, enter: t1 = rand + `A+0xE54` (then `A+0xE54` = 1), t2 = t1 + 5, t3 = t2 + 5 (the random table `DAT_10397CA0`); t1 ≤ 0: no idle behaviour; else stay, face the target or the point, behaviour 0 with generic `0x10000` (mode 1 when alerted, else 4). Update: the timers count down; when t1 is 0 and (t2 is 0 or the puppet can't move): a target that's reachable (`0x100B43F0`: within `m_DistanceThresholdForPrepareGrab`, or a navigation query succeeds), or t3 is 0, or no target and a roaming radius → back to the hub. The detector runs while idle only after t1 reached 0.

**Decide (`0x19`)**, `0x100B4880`:

```
kill the handle if it's still running
upright = puppet category 0 or 4; canReact = not crawling, not lying, not omniscient (detector type 2), and C+0x79 clear
if wolf-trapped: dispatch 0x16; if scripted phases remain: dispatch 0xB
fresh = vt+0x24(0x3113)                                // a new stimulus, or a new target
react = canReact && fresh; ev = 0xE (smell by default)
    stim = A+0x434: 0x2000 (last known position) → no reaction; 0x112 (sight, torch, sound) → ev 0xF
    a sleeper (category 6): audition → no reaction; else ev 0x10
if fresh or no point: take the detector's point (C+0x60, its stimulus C+0x70)
target = the detector's best target (alive)
if no target and no point and m_RoamingRadius > 0: ROAM: the roaming centre reset after a reaction or a fight;
    0x10096480 picks a point (below); take it as the point
if react: dispatch ev            // → 0xD smell, 0xE sight/sound, 0xF sleeper
elif !upright: dispatch 0x11     // → wait
elif no target: point and not passive ? 7 (→ go to point) : 8 (→ idle)   // passive: the life-end state (11.3)
elif the point is an interest point (0x1000) and the target is of type 0x22: 7
else: dispatch 6                 // → ENGAGE
```

**Roaming** (`0x10096480`): a random point in the disc `m_RoamingRadius` around `m_RoamingCenter` (radius rand × R, angle rand × 2π − π, the random table); kept if a path to it computes (6.3); an `InterestPoint` near it with tickets replaces it (`0x10295C80`, 5.11: go there and wait its `m_WaitingTime` facing its sight). The engage state sets `m_RoamingRadius` = `m_RoamingRadiusAfterAttack` (2 m) for good.

**Go to a point (6)**: behaviour `0x11` to the point within 0.2 m, arriving at 0, running (the move's variant 1) when the stimulus has `0x113113`; with no stimulus (plain roaming) the roaming growl (puppet voice item 3) plays until arrival. On arrival a 5 s look-around (behaviour 0 with `0x10000`, or the interest point's wait), then the hub; a new stimulus on the way sends it back to the hub.

**Reactions.** `0xE` (sight, torch, sound): stay facing the point; a generic detection action (`0x100972A0`: `0x6000001` turn, or `0x5000002` detect when the stimulus has `0x102`; +1 / +3 for a turn of ±90° (60°–150°), +2 / +4 for ±180°) for a random [`m_SoundDetection_Min`, `Max`] (5–5 s), or [`m_VisualDetection_Min`, `Max`] (0.1–0.3 s) only when the stimulus has `0x102` and the target is alive and **farther than `m_DistanceFarSee` (30 m)**; then the hub [V; I: it looks inverted, a quirk to keep]. The generic-action behaviour ends with its action when that ends first (`0x102636F0`): the subway roamer's detect action (`0x5000002`) lasts 1.35 s, so its sight, sound and torch reactions last 1.35 s (the 5 s are never reached), and its sniff (`0x5000001`) the drawn 2–2.2 s [V: the headless mode, 10]. `0xD` (smell): `0x5000001` for 2–2.2 s, cut short by a sight or sound. `0xF` (a sleeper): behaviour `0x14` with `0x10000` for 4–6 s; wakes at once (→ hub) when the target is within `m_sleeperImmediateDetectionDistance` (2 m) or isn't facing it within `m_sleeperPlayerAngleMax` (90°).

**Engage (5)**: enter: `m_RoamingRadius` = 2 m; go to the target object (within 1e-4) facing it, behaviour `0x1D` (the chase, variant 1, flag 1). Update (unless crossing a link), `0x100B3160`:

```
target lost or changed → kill the handle; → hub
d = |target − actor|; dz = target.z − actor.z; facing = cos2D(actor sight, direction to the target)
the player: hitOK = alive; canGrab = PA.0x100DCF70(me): nobody else grabs (PA+0xE4F, PA+0xE50/E54 free or me), …
            crouch / ladder grabs from their geometry (events 0x1E, 0x21, 0x22, 0x23)
            0x100B2DA0: PA+0xCC4 (the anxious voice) when within m_Stimuli_EnemyAttackFeedbackDistance (30 m)
if canGrab:
    if d >= m_DistanceThresholdForPrepareGrab (2 m) or !hitOK or facing <= 0.7 or |dz| >= m_AvoidHeightMin_Punch (1.5):
        keep chasing (if the chase ended: dispatch 0xC then 6); return
    sweep (r 0.2) from actor + (0, 0, 0.5 | 1) to target + the same, both puppets and the player's weapon ignored
    blocked → keep chasing
    behind   = dot2D(normalize(actor − target), the target's forward) < m_ForbiddenGrabAngle (0.7)
    lethal   = the target's health <= the punch damage (0x10096730: 20 × the difficulty's coefficient)
    curve    = m_CurveToPunchFromPlayerHealth (Easy / Survivor variants)
    punch    = forcePunch || behind || rand × 100 <= curve(the target's health)
    forcePunch = the first attack (A+0xD2C, set at reset, cleared by the punch's exit), unless Survivor
                 with m_ForceFirstPunch_Survivor 0; and the jammer / explosive / armored rules
    if punch or |dz| >= m_AvoidHeightMin_Grab (0.3): dispatch 0x1A (→ prepare punch)
    else dispatch 0x14 (→ prepare grab)
else (someone else grabs the player, or not a player): within 2 m wait in place (generic 0x2000003)
```

**Back off (`0xC`)**: closer than `m_DistanceToLaunchFirstattack` − `m_MargeToLaunchFirstattack` (1.3 m): move to 1.5 m from the target, always facing it (`m_IsAlwaysLookingAtTarget`); else a 20 % chance of a taunt (behaviour `0x17`, generic `0x400000`).

**Who may attack the player: one attacker at a time [V DLL, headless `grab_exclusive`].** The engage hub (`0x100B3160`, `engageDecide`) calls `0x100DCF70` with the zombie before it decides **any** attack: the punch, the grab, the crouch-area grab (`0x1E`) and the ladder grabs (`0x21`–`0x23`) all sit inside that test (its result is the hub's `local_9`). The player may be attacked only when it isn't held (`PA+0xE4F`: signal list 6002 is live, written by the human puppets' signals `0x10071D10`; the shove, the melee swing's loose part, the weapon's select-out and the throwables' shot carry it, 22 first-person animations [V data]), its grabber slot (`+0xE50`) and puncher slot (`+0xE54`) are both free or **this zombie's own** (a zombie that holds either slot may go on; any other, whoever holds the other slot, may not), the time since the last grab (`+0xE60`) has passed `m_TimeAfterGrab_Invicibility` (0.9 s) and its first-person puppet takes pafs (`0x10273FC0`). A zombie that cannot attack falls to the hub's other branch: wait in place within `m_PrepareGrab_Distance`, facing the player. So while one zombie prepares a punch, punches, prepares a grab or grabs and feeds, no other starts a prepare; a second punch or grab never lands in the middle of a grab's paired actions, and the pafs the grab's phases send are the only damage. Nothing in the grab's own states or the player's paired action (behaviour `0x3D`, enter `0x100F7E40`) makes the player immune; the puppet's immunity (`0x10273FC0`) is signal list 1014 (`0x3F6`), authored only in `MC1_ACT_W00_UseManhole_Exit` among the animations [V data]. The old port took the test as always true in the hub ("the slots aren't mirrored") although it already used it for the end of a prepare and the environment grabs; two roamers placed 4 m from a standing player punched and grabbed together, and the second one's punch (`Roaming_01`, behaviour `0x4E` from frame 407) landed in the middle of the first one's grab (`Roaming_00`, `[39 3D]` from frame 392): the paf at frame 418 took the health 60 → 40. `grab_exclusive` walks three placements of the second roamer (the zombies' punch-or-grab choice depends on the random draws, so a layout may end in punches alone): in each, no paf lands inside a grab episode and no two zombies grab together; with the old hub the first layout fails (a paf at frame 411 inside the grab seen from 385). Crawlers (category 4) and the counter/stomp states use the same hub and slots; the spitter's spit and other ranged damage are separate paths and not gated by it.

**Prepare punch / grab** (behaviours `0x4D` / `0x3B`, class `0x100AA910`): the lunge's generic action (`0x2000006` punch, `0x2000001` grab) is played at the rate that makes it last the avoid window (`m_AvoidIsPossibleTime_Punch` 0.75 s / `m_AvoidIsPossibleTime` 0.9 s); the player's dodge prompt starts at `m_StartQTETime` (0.2 s) (`PA.0x100E3130`); at the window's end the result is decided by the **avoid type** (3 for both: the player moved beyond the avoid distance (1.65 m / 1.25 m) or out of the angle (40° / 30°); 4–7 also count a push): avoided → the miss (generic `0x2000002`), rage + 1 / `m_MissedGrabsToEnrage`, a cooldown; else connected. Every frame the zombie faces the player, its turn rate scaled by `m_PrepareGrab_RotationSpeedCoeffCurve`. The puncher or grabber slot on the player (`PA+0xE54` / `+0xE50`) is held meanwhile; the grabber's is what makes the enemy manager count the zombie as attacking (5.9).

**The attack states** [V]. Prepare punch (`0x1A`): enter `0x100B8350` takes the puncher slot (`0x100B2BB0`: with a live player target, this zombie in `PA+0xE54`) and starts `0x4D` with the generic `0x2000006` and the punch's dodge settings (types 2 and 5 test no distance, 100; 1 and 6 no angle, 180; 4 neither), resumable; its update (`0x100B5620`), once the prepare ended: connected and still the puncher (`0x100B2420`) → event `0x1B`; else the slot given back and, aborted → `0x13`, otherwise event `0x1C` (the punch that misses). Punch (`0x1B`): enter `0x100B8640` reads its event (`0x1B` connected, `0x1C` missed), holds the slot accordingly, and starts `0x4E` with `0x20001A` and the damage (a jammer's `m_JammerDamageFirstattack_Punch`, else `0x10096730`); update `0x100B5740`: the punch over → the hub, the missed grab's cool-down flag (`A+0xE58`) cleared; a jammer's lethal punch (`A+0xD2D`) → its handle killed, event `0x14`; exit `0x100B68D0`: the slot back, the first attack done (`A+0xD2C`). Prepare grab (`0x13`): enter `0x100B8030` takes the grabber slot (`0x100B2AC0`, `PA+0xE50`), arms the brain (`C+0x78`) and starts `0x3B` with `0x2000001` (variant 3 and dodge type 1 for a player on a ladder, 2 in a crouch area); update `0x100B54F0`: connected and still the grabber → event `0x15`, whose transition's action (`0x100B0510`) starts `0x39` with the target (none when its actor is dead) before the grab state's enter; else the slot back and the hub when the cool-down flag is set (cleared), idle (8) otherwise. Grab (`0x14`): enter `0x100B7C60` the slot again, update `0x100B5380` the hub or idle as the prepare's, exit `0x100B68C0` the slot back.

**Punch (`0x1B`, behaviour `0x4E`, generic `0x20001A`)** (`0x1009FC90`; configure `0x100A11D0`, enter `0x100A0B30`, update `0x100A0F20`, exit `0x100A0B70`): the speed category 2 and the punch played; every frame the command faces the target (the sight only outside the hit window) and, once the zombie's soft collision has met the player's zone (bit 2 of the bits met), the root motion stops (the steering's `+0x21C`, cleared after each after-animation step); while the hit window is live (signal list 1001, `P+0x144`, 7.5; `0x100A0500`), once: a connected punch sends its damage through the paf `0x10010780` to the rank-0 modifier of the player's puppet (`+0xBC` vt+`0x94(0)`: the first person's, or the third person's while the swap has it in) (type `0x1008001`, the zombie's sight, **20**, the zombie's position) ([melee.md](melee.md)); a jammer re-tests the dodge there with the punch's settings and its line of sight (with known-bugs.md #60) and turns a punch the player's health can't take into the grab's kill (`A+0xD2D`). Done with the action. In the subway (the player standing at (3.99, 5), facing the spawn): seen at 0.667 s (the scream, 4.6), the chase at 2.05 s, prepare punch at 3.017 s, the punch at 3.783 s and its paf at 3.967 s (100 → 80), a second at 5.417 s (→ 60, 5.633 s), then prepare grab at 6.483 s and the grab at 7.4 s [V: the headless mode, regression case `zombie_grab`].

**Grab-bite (`0x14`, behaviour `0x39`)** (`0x100A19C0`; configure `0x100AE6F0`, enter `0x100A1BD0`, update `0x100A20A0`, exit `0x100A1E80`) [V]: a phase machine whose phases are **paired actions** (behaviour `0x3D`, below) started on both actors on the same update, the zombie's handle kept (`+0x10`), each phase waiting for the zombie's to end (and failing when it didn't succeed). Enter: the player in a crouch area (`PA` vt+`0x134`) noted; **the struggle** (`+0x1A`) for a crawler (puppet category 4) outside a crouch area, or the GamePad's (application `0xC` and its element `0x1FB`), never for a jammer; **lethal** (`+0x1C`) unless the player is protected (`0x101242B0`: the game flow's `+0x106B`, or its first-person puppet ignoring pafs) or the game flow's `+0x106C`; without the struggle the bite lands (`+0x1B`), and a lethal one calls the game flow's death sequence (`0x101A03E0(0, 1)`: the rebirth); both puppets' soft collisions exclude bits 6 (the player and the zombies, `0x100130C0`) until the exit. The zombie's exclusion of the other zombies doesn't hold: its puppet's movement step (`0x1008DA80`, every frame from `0x10086180`) sets bit 4 of its excluded bits while its command's root-motion blend (`+0xAC`, the command's `+0xC0`, which only the path move sets) is above 0 and clears it otherwise, so through the grab and the feeding (blend 0) the other zombies' zones push it; the push is cancelled only in category 3 or with the custom flag `0x800` (`0x1027F950`), and the grab's and the feeding's actions (430 to 433) carry `0x7000`. During the paired phases the alignment (`0x10091EB0`, a dt × 8 share a frame) pulls it back onto the player; the feeding (behaviour `0x3E`, a generic play) isn't aligned, so a zombie that walks into the feeder moves it off the body (known-bugs.md #152; the old check `zombie_grab_pushed` had `Roaming_01`, placed at (3.6, 9.2), come within 0.79 to 0.9 m of the grabber during the bite, frames 500 to 540, and push it 7.8 cm away from itself; since the hub asks `0x100DCF70` first (4.4, Who may attack the player) that second roamer waits at (4.03, 5.87), 1.4 m from the feeder, and no longer reaches it, so the case now documents the waiting bystander and the push needs a zombie whose own path crosses the feeder [retail check]). Phases (the zombie's generic action first, the player's after; a crawler's, deep water's and a crouch area's variants in brackets):

1. once the player's weapon isn't being lowered (`0x100E6D30`): the grab `0x200001` (aiming `0x200009`; a crawler `0x200005` / `0x20000A`; crouch area `0x200022`), then phase 2 with the struggle (a crawler, a crouch area), else 4;
2. `0x200018` (struggle `0x200044`; a crawler `0x200019` / `0x200046`; crouch area `0x200023` / `0x200045`) and the struggle's prompt (the localised text `0x9B` / `0x9C`, the icon of action 4 or `0x16`) → 3;
3. the struggle: a press of the action in its window (the controller's handlers) or the GamePad's stick past 0.5 throws the zombie off (`+0x19`); at the phase's end the prompt is cleared (`0x1012E530(0, "", −1)`); thrown off: `0x200014` (`0x200015` / `0x200047`; `0x200024`) → 5, the bite then killing the zombie; else `0x200016` (`0x200017` / `0x200048`; `0x200025`), the bite lands → 4;
4. the bite: `0x20000C` lethal, `0x20000B` not (the player's `0x20000C`, or the jammer's `0x20001B`, with the camera's mode 2, `0x10193630`; a crawler `0x20000E` / `0x200049` or `0x20000D`, always with the camera's mode 2; crouch area `0x200026` / `0x200024`, mode 2 when lethal; the mode leaves the first-person view and its field of view as they are, [player.md](../player.md), Camera, The modes), the player's done with the zombie's unless lethal; meanwhile the zombie's signal list 1012 puts the player's weapon away at once (`0x100E5A40(−1)`) → 5;
5. **the bite** (`0x100A3440`, once) on the zombie's hit window (signal list 1001) or at the phase's end: the player's health − `m_DamageFirstattack` (**110**), at least 0, or **0 when lethal** (vt+`0xE0` with the hurt feedback), killed by `0x1008001` at 0; the zombie's idle extra time (`A+0xE54`) = `m_PrepareGrab_RepelCooldown` and its cool-down flag (`A+0xE58`) = that ≤ 0; thrown off: the zombie's health 0 and the statistics; then with the player dead (and the game flags' bit 6 clear) behaviour `0x3E`, the feeding (`0x20000F`, `0x200027` in a crouch area; b2 set) → 6, else done;
6. done when the feeding ends (it loops: the zombie feeds over the body).

Exit: the zombie's paired action killed unless it ended; the prompt cleared; a bite that was due and didn't come lands now; aborted with the player alive, a paired action with no partner is started on the player, which displaces its own and fails at once so that its exit lets the grab go; the soft collisions' bits back. In the subway run above: the grab's pair starts on update 445 (7.417 s, the player's struggle sounds and the zombie's grab), the bite's at 7.833 s, the bite at 10.0 s (60 → 0: the player's death behaviour 2 with its action 3, the death of 238 `0xEE`), the feeding from 12.03 s [V: the headless mode].

**PC counter inputs** [V DLL + headless]. `0x100A1BD0` enables a counter for a crawler outside a crouch area or when the inventory has a dose of item 507, with the jammer excluded. `0x100A20A0` displays file 5 rank `0x9B` or `0x9C`, reads action 4 or `0x16` in gameplay set 0, and consumes a dose only on the successful injector branch (`0x101F4450`). The `grab_counter` check enters both paired sequences with the subway roamer, confirms the prompt, counter kill, and the distinct dose counts. The separate `+0x2D20` input is the GamePad's motion read, which is skipped on PC (`io::Interface` vt+`0x18`, `0xBA0A00`, returns -1): it stays 0 and the port reads nothing [V exe, 2026-11-30, OT-0352].

**Crouch-area grab (`0x52`)**. In `0x100B3160`, a live target in a crouch area can be grabbed by a standing zombie within `m_DistanceThresholdForCrouchGrab` (2 m in `46D0258E`) on the approach side, unless the area has `m_NoZombieGrab`. Event `0x1E` starts the behaviour (`0x100B0640`). Enter and stop (`0x100A3810`, `0x100A39F0`) shrink ZDM 0 to 80% and place its centre at `(0, 0, reduced radius)` and restore its size and centre. Update `0x100A3C50` selects the entry by the actors' facing and approach side, and aligns both reference bones to the area matrix. The player's crouch suppresses weapon raise (`0x100F64F0`), then the pairs play the struggle and the bite or push-off. The bite (`0x100A4570`) uses `m_DamageFirstattack`. The lethal branch records the death at `0x100A4217` before the hit signal.
The completed-struggle byte `+0x5D` is set before phase 4. At `0x100A40EB–0x100A411C`, that byte **and** the no-bite latch `+0x5C` spare the player, independent of the facing byte `+0x5F`. The latter selects only the animation family. Both initial struggles therefore push the player off; the lethal branch remains for a cleared no-bite latch. The previous same-facing interpretation was wrong and made the Tower encounter lethal.

**Tower/Palace correction (2026-11-05) [V].** The Tower's authored `LD_SPW_SleeperTraitor_002_Grab` activates on the approach to `PFB_GPE_CrouchArea_EntreeDouve_0`, at the reported `(-211.809, -66.940, -20)`. `check_grab_counter.py` now checks actions 400 → 401 → 402, full player health, restored control and the zombie root staying at floor height (within 2 cm of −20 m). It kills the attacker after the push-off to isolate the grab from subsequent combat. The Palace's other facing still plays 405 → 406 → 407 and releases at full health; killing the attacker switches fear entry 26 to outro 27 (`live_encounters`).

The floating body's separate error was the centre passed to `DYN_ZDMLocalPosSet` in `0x100A3810`: Ghidra's adjacent stack locals `local_20`, `local_1C`, `local_18` form **(0, 0, 0.8 × radius)**. We had passed zero for all three. DYN then pushed the embedded sphere and the puppet up by exactly its reduced radius (0.4 m). Restoring the centre removes that lift without altering the paired reference bones, authored animation or alignment frame.

**The two frames between the first and second pair (2026-11-13) [V trace, data and a debug print of the crouch test; the retail frames are unverified, known-bugs.md #248].** Each phase's pair starts on the next manager update (`pair()`: `updates + 1`, `inc eax` at `0x100A3E8E`, `0x100A3EDB`, `0x100A4018`, `0x100A4069`, `0x100A4174`), and the zombie's action reports finished a frame after the player's clip ends, so an action holds its last pose for three samples before the next one plays (Palace: 405 at frames 254 to 256 of the headless run `check_live_encounters` drives, 406 from 257; 406 at 337 to 339, 407 from 340). The crouch's hips curves (`0x10077E10`, player.md Crouch) are behind `0x10075D00` (crouch allowed), false while signal list 6009 (`0x1779`) is live, while the puppet's custom flags have `0x40` (`0x10271EC0`: the action's item flags, **0 once its node is finished** unless it was played with the second bool) or while its action is `0x10B`. The Palace's 405 plays with flags `0x7150` and one 6009 signal; the signal is in its clip (`.trl` `0A1044BE`, 2.7 s: **one signal of list 6009 from 0 to the clip's end**; the Tower's 400 `0A1044AE` and 401 `0A1044B6`, 1.5 s each, the same), it ends at the clip's last advance (`0x776F90`: `time + length <= to + 1e-7`) and leaves the list at the render pass after it (`0x7878D0`). On the next frame the node is finished (flags 0) and the signal gone, so the crouched puppet (still crouched: the vent's low ceiling blocks standing until the pull is over) gets its Down_Hips curve, **-0.80143 m on Z**; on the one after, the crouch is released (`req 0`, standing) and the Up_Hips curve's first sample at t = 0 is -0.79963: the eye 0.17 above the feet, then -0.63 and -0.63, under the room's floor (the Palace's frames 255 and 256; the Tower's 168 and 169: -0.40), and from the third frame 406's flags `0x7150` keep the curves off. 406 and 407 hold their last poses too (flags 0 when finished), but by then the stand-up's rise is over (`standTest_` clear), so no curve adds anything: no dip in their gaps; the Tower's 401 holds three frames (260 to 262) with its eye at 0.35 to 0.37, no dip either. From -0.63 the camera is outside the building and in a sector that reaches none of the room (`ZD_NO_SECTORS=1` draws it: the room from below, the sky under it), so the frame is the zombie, the arms and the HUD over the sky's pale teal (mean luminance 52 against 8 on the frames either side, `vent_grab_gap`): the maintainer's "two frames with no level" report. The renderer isn't involved: frames 1 to 512 of the grab (480 x 270, `--front-end-play-shots 1`) are pixel-identical before the P2-B encoder cache (`out/perf/base_app`), with it, and with `ZD_NO_STATE_CACHE=1`, and the live loop's own commit (`--bench`, three frames in flight) draws the same sky on the 256th frame. `--anim-signals 6009` (with `--anim`) prints the list's live count each frame; `tools/check_vent_grab_gap.py` (`vent_grab_gap`) pins the headless run and the rendered frames. Not changed: every link of the chain is the DLL's or the data's, so the original most probably has the same two frames (33 ms of sky at the pull, which a frame-by-frame retail recording settles: 11.1 item 15).


**Ladder grab (`0x5C`)**. `0x100B3160` tests the ladder's endpoint distances, height and facing. A zombie below a player in mid-climb can grab when their separation meets the authored limits at `+0xB94..+0xB9C`. The top, bottom and middle events (`0x21`, `0x22`, `0x23`) configure the behaviour at `0x100B0BB0`, `0x100B07C0`, and `0x100B0A20`. Update `0x100A4D90` waits for the enter action's ratio, hands the player off from the climb (`0x100F6500`), and starts its three pairs. The top uses the ladder's last rung frame (`0x101750D0`) and reference 1. Bottom and middle use the player's paired reference. The middle release scales the actions' vertical MagicBox travel by their authored endpoints (`0x10273190`) and uses the player's fall damage curve (`0x100E77D0`). The pair or exit (`0x100A4B30`) restores the player collision and removes the ladder from the actors' exclusion lists. The headless `grab_counter` case exercises the crouch-area bite and top, bottom and middle ladder grabs through the real interaction prompts. The two existing counter checks still use the ordinary grab.

**Paired actions** (behaviour `0x3D`; base `0x1000C9A0`, configure `0x100A3360`; the zombie's class `0x10324268` (update `0x10091A60`, exit `0x10091790`), the player's `0x1031ABE0` (enter `0x100F7E40`, update `0x10101880`, exit `0x100F9B20`); the zombie's table's factory `0x10091270`, the player's `0x1000DAC0`, the grab's defaults `0x100A1920` / `0x100A1970`): each waits for the managers' update count (`DAT_1038D7B4 +0x34`) to reach its start (the next update) and for its partner's `0x3D` of the same start (`0x1025D940`: pending, running or suspended), then plays its generic action (`0x1025BF90(g, 0, 0)`), lets its puppet drive the actor (`+0x1A4` = 2) and hooks the placement on the puppet's update delegate (`0x10090BA0`); done once played when configured so (the zombie's always, the player's for the throw-offs and the non-lethal bite). **The alignment** (vt+`0x34` `0x1025EC20`, from two updates after the start while both actors still ask for their generic actions, until signal list 8000 turns both off): each side's reference is a bone of its own animation (vt+`0x38` `0x10091530` / `0x100F66D0`: the generic action's kit action through the puppet's map, its length × the node's ratio, `ACT_ActionItemBonePosGet` of `SnapBox1` `0x9BD6CFAB` for the grabs (`+0x58` 0; 1–3 `0x02DF9E11`, `0x75D8AE87`, `0x9D9EEAFF`)), the bone's own channels taken as the object's frame; both object matrices made upright; mode 4 (the zombie's) aims its reference at the player's (turned to face from the player when the two face apart), mode 5 (the player's) turns the player where it stands to face the zombie, both then tilted to the ground under the puppet (signal list 8001, its last ground report's normal, `+0x238`) or, without signal list 8002, by the slope between them. **The placement** (the zombie's `0x10091EB0`, the player's `0x101061E0`): the object is moved so that its reference turns toward the aim by 8·dt (`0x102FEFB0`) and moves toward it by 8·dt kept to 0..1, and given to the puppet as a target block (vt+`0xD8`); the player's move is first cut short of the level: a ray from each of its DYN's shapes that are on (`DYN_ZDM*`), from its centre before the move to after, lengthened by its size, against world 0 (query mask `0x1002`, the objects the DYN doesn't collide with ignored), the move taking the nearest hit's share of its ray (none when a hit lies within the shape). The grabs' animations are authored round the zombie's `SnapBox1`: the grab's (430) starts 0.77 m ahead of the zombie and ends at its root, the bite's (432) starts at its root and ends 1.25 m behind as the zombie lunges through, so the zombie ends the bite past the player [V: the bone's channels]; the player's first-person ones have no `SnapBox1` channel (its bind pose, the origin). The player's exit: the soft collision's bits back and, after the throw-offs, the bites and the deaths (`0x200003`..., or without a live partner), the weapon raised when the player lives outside a crouch area and deep water, and the grab let go: its grabber slot released, **the grab's level** (`PA+0xE5C`) up by one, at most `m_grabBiteParams`' last, and the time since the last grab (`PA+0xE60`) 0; the player's update (`0x100DB340`) takes the level back down once that time passes the level's `m_timeToReturnToPreviousLevel` while attackable, and holds the hit screen's time at 10 at a level with `m_displayBloodScreen`.

**Wait until upright (`0x10`, behaviour `0x31`)**: enter `0x100B6E10` stays facing the target or the point and starts `0x31` with the generic `0x10000`, which its enter (`0x10263520`) turns into the puppet's get-up (`0x100CEF30`: 0 standing up, 1 from a crawl, the lying puppet's category picked by the way its ragdoll lies, `0x10276320`), before the generic action's enter; then the puppet's `+0x283` cleared and its category 2.

**Death** (the Entity, not the brain) [V]: the Entity update (`0x10253210`, while `+0x2F8`, which `BunnyActor`'s constructor `0x100933C0` sets) sees health 0 (vt+`0x114`, `0x1006D5A0`: the health or the head health at 0) and starts **behaviour 2** (die; class `0x1031A388`, factory `0x1000D9D0`) directly when it may (`0x1025DA60` forced), the time dead `+0x2F4` at 0; its enter (`0x10262980`) sets the health 0, calls the actor's vt+`0x1A8` (the zombie's `0x10095D50`: the stimuli meant for it dropped, `0x102959F0`; run-time control bit `0x40000` cleared on both objects) and switches the puppet's soft collision off (6.5), and it runs until aborted. The subway's dead bodies get there from their scripted phase (health 0 with a dead stance, 4.4 Specials): the death aborts the phase's behaviour, the brain goes to `0x12` and stays (`CanDo(0x17)` fails while the death holds channel 1), so the detector no longer runs; after `m_DeathDuration` (6 s) behaviour 3 (decay, `m_DecayDuration`) unless the cadaver is kept; the enemy manager moves dead zombies to its cadaver list (at most 8, 2 "non-cheap"). The death behaviours abort the brain's handle.

**M11 window phases (2026-11-05) [V].** `AI_Spawner_Template::SpanwerScriptedPhases`
(`0x1023EA20`, 0xA0 bytes) contains a destination reference, stance, one wait-animation scalar,
destination/trigger gate, cut-on-hit byte and ragdoll byte. `BunnyActor::tuningTake` (`0x100994A0`)
converts every entry to the actor's 0xB0-byte phase, retaining the destination/trigger and supplying
move speed 2.0 and a one-element animation list. Previously only the list's count was read, so
spawners using it lost their entire sequence. The single-stance path is unchanged.
`0x100ADD30` tests the dispatched-hit latch and the phase trigger before the move, or in wait
state 3 after the move. These paths now run too (the cut at a landing on custom bit 8 is in 11.3; the loop trigger
is unreachable: `m_Trigger_ScriptedPhaseLoop` is empty in the three `BunnyActor` objects).

`M11_GasStationSAS2toGasStation`'s `SPW_Zombie_Window($AFD)` starts at
(−92.5713, 100.3718, 3.1506). Its two stance-0 entries name `0x07000001` and `0x07000002`,
which the existing generic map resolves to actions 624 and 625. `SEQ_Window($AFD)` applies the
spawner, stops the chill/scream sound, breaks the glass after 0.5 s, and requests fear music 66
after another second ([sound.md](../formats/sound.md), M11 window chill). From the reported alley
approach, `spitalfields_window_encounter` checks the airborne arc above z=4, landing below z=0.5,
action 625's pause/get-up and pursuit after both phases, with 350 health throughout. The render
`spitalfields_window_jump` captures action 624 among the bursting glass. General uncommanded
falls are a separate Actor/behaviour path; these two authored animations do not replace it.
Against main `e12d954c`, the jump render changes 8,687 pixels by more than 2 (maximum 235),
showing the previously idle zombie in its jump. All nine surrounding cases are identical:
four `zombie_sleeper_` checks, two `zombie_ragdoll_` checks and both ragdoll renders, plus `tower_tomb`.

**Uncommanded falls (2026-11-05) [V].** Actor's common update (`0x10253210`,
`0x1025395C..0x10253B40`) reads the wall and ground reports, starts behaviour `0x15` for
standing/crawling/lying actors without ground contact once downward speed reaches `MIN_FALL_SPEED`,
and starts landing `0xE` on contact after `IGNORE_IMPACT_TIMER`. These reflected fields are
registered by `0x10256C30`. Water deeper than 0.1 m, climbs and protected actions suppress the
fall start (`0x10273F90`, `0x10272BA0`). Both factories must exist and have all their channels in
the actor's mask (`0x102527F0`, `0x10252830`). The player's table has neither slot; its landing
sound/damage code is unchanged, with reference-height maintenance now in the common update.

The zombie factory `0x10090E80` creates vtable `0x103244E0`. Its enter `0x10091670` only sets
category 1: it does **not** start an extra airborne clip. Update `0x100917D0` keeps that category
and commands a horizontal sight/up frame. Landing factory `0x10090CE0`, configure `0x102627C0`
and enter `0x10261630` apply the supplied damage/impulse (both zero from this update), choose
front/back generic `0x8002C/0x8002D` from surface velocity against sight, and use the common hit
completion. Fully ragdolled puppets remain lying instead; dead enemies also emit the normal's
blood splash. No new damage curve or invented fall clip is supplied.

`zombie_high_fall` drops the regular subway roamer 6.5 m: falling `0x15`, landing `0xE` / action
163, then get-up 421, with 350 health throughout. Compared with main `e12d954c`, the four sleeper
checks, two ragdoll checks/two renders, Tower tomb and player landing check remain identical;
the authored M11 window encounter still passes. Moving-platform navigation is a separate engine
path ([nav.md](../formats/nav.md) 4), not a special case of these reactions.

**Specials**: wolf traps; the jammer, screamer, spitter, explosive, armored, evolved, super and stuck zombies and the doctor are [zombie_types.md](zombie_types.md); the scripted phases (`m_ScriptPhases`: move to `m_Move_DestObj` at `m_Move_Speed`, play a wait animation, loop by a trigger).

### 4.5 Speed category, rage and running [V]

- **The speed category** (`P+0x944`, `0x100D01D0`) picks the locomotion animation (7.4): 0 roaming, 1 walking, 2 close range. The move behaviour's enter sets it from its variant (investigating 0 or 1, chasing 1); the chase's update (`0x100A0B90`): d < `m_AggressiveRadius` (6 m) → 2, d > `m_NormalRadius` (8 m) → 1, otherwise unchanged; the first switch to 2 (`0x100D01D0`) plays voice item 7 (`Zmb_Bsc_*_Vox_Attack_Scr_Near_Zone_IA`) when the target's third-person puppet is in or the zombie is off the player's screen (`CAM_View3Dto2D` at its position: behind the camera or past the left or right edge, the height isn't tested), and not in versus play with an owner of type `0x23` [V `0x100A0B90`; `tools/check_chase_voice.py`: one shout with the player facing away, none facing the zombie]. The prepares and the punch set 2.
- **`m_SpeedCategory`** (actor `+0x46C`; 0 → drawn once 1..3 with the LCG in vt+`0x48`) indexes `m_RageSettings`: `rage` (`A+0xE40`) for category 1 stays 0, for 3 is 1, for 2 grows by dt / 15 s while the target is within 30 m (else falls by dt / 20 s), + 1 per headshot, + 1/7 per missed grab. At rage 1 a standing zombie switches its stance category to `0x1B` (27, running: the Rage walk styles, 7.3). So the Safe House roamers (category 1) **always walk**.
- `m_V1ToV2Limit`, `m_V2ToV3Limit` and `m_PercentToPunch` have no reader on the default controller's paths [V, a sweep of every displacement in the DLL, 2026-11-13: no access at their offsets in `BunnyActor` and its behaviours; `0x100C4C90`, `0x100C5AD0`, `0x100C75D0` read the first two in the generic enemies' states, a closed family no zombie factory makes; [gameplay/zombie_actor_fields.md](zombie_actor_fields.md)].

### 4.6 Sounds the brain plays [V]

Through the puppet's sound helper (`0x10274E90`(item, list, …), [../player.md](../player.md) How the player plays a sound) on the voice kit the spawn merged: item 3 the roaming growl (stopped on arrival, `0x10274FF0`), item 7 turning aggressive, `0x37` / `0x38` / `0x3A` the jammer; behaviour `0x17`'s configured item; the hit and death sounds of [melee.md](melee.md). Which kit rank they use isn't traced [I].

**The scream when a zombie sees the player** isn't the brain's: the reaction's detect actions (generic `0x5000002`..., 7.4: 223 `DETECT` for walk style C) carry a list-2000 signal on their first frame, the voice bank's `ZMB_DTCT_STD_*` items (350 `ZMB_DTCT_STD_NeutC_Ft_M1`, 351–366 the turns' and the Rage styles'), a sound that stops when its signal is left. The signal begins on the action's first frame, inside its crossfade, and the puppet starts it only when its anim weighs more than 0 (`0x10271420`); it does because the blend's goForward hands the moved shares down before its sides go forward ([../formats/animation.md](../formats/animation.md) 3.6), so the scream plays once per reaction: each new detection (a reaction state `0xE`) screams again, the chase and the attacks don't [V: `ZOMBI --headless --sound`, regression cases `zombie_voices`, `zombie_grab`]. The grab's sounds (`Zmb_Bsc_Gen_Attack_Grab_Struggle_Effect`, `ZMB_GRB_STD_*`, the player's `ONO_STRUGGLE_START`) are the paired actions' signals too.

### 4.7 State diagram

```
start → [0x12 interrupted] ─(CanDo 0x17)→ [0x11 ▸ 0x19 DECIDE] ◄────────────── every behaviour's end
                                              │
          wolf-trapped / phases left ─────────┼→ 0x15 / 0xA
          fresh stimulus, can react ──────────┼→ 0xE sight-sound (5 s) | 0xD smell (2 s) | 0xF sleeper (4–6 s)
          not upright ────────────────────────┼→ 0x10 wait
          no target, a point (roam/investigate)┼→ 6 GO TO POINT (0.2 m, look around 5 s)
          no target, no point ────────────────┼→ 7 IDLE (rand + 5 + 5 s) → 0x12
          a live target ──────────────────────┴→ 5 ENGAGE (chase; category 1/2 at 8 m / 6 m)
5 ENGAGE: d ≥ 2 m, facing ≤ 0.7, |dz| ≥ 1.5 or blocked → keep chasing
          punch (first attack, from behind, or the health curve's roll) → 0x1A PREPARE PUNCH (0.75 s) → 0x1B PUNCH → hub
          grab → 0x13 PREPARE GRAB (0.9 s, dodge from 0.2 s) → 0x14 GRAB-BITE (lethal, or 110) → feed | hub | idle
          no behaviour → 0xC BACK OFF (to 1.5 m, or a taunt) → hub
any time: hit reaction or death aborts the handle → 0x12
```

### 4.8 The cut "eat the dead player" feature: `m_MinRadiusToEatDeadPlayer`, state `0x1F`, behaviour `0x5D` [V DLL and data, 2026-11-11; NAV-07]

The shipped zombie never runs to a dead player and eats it. The code for it is in the DLL but cannot be reached, and the field that was to tune it has no reader. Everything below was traced, none of it is guessed except where marked [I].

**The field.** `m_MinRadiusToEatDeadPlayer` is `rabbids::BunnyActor`'s `A+0x598` (f32; `BunnyActor` `0xDDE20F06`, size `0xEF8`, registered by `0x1009BF30` with the name at `0x1032514C` and the reflection call at `0x1009CF46..0x1009CF63`; between `m_ZdeOffset` `+0x594` and `m_DamageFirstattack` `+0x59C`). `rabbids_BunnyActor.rflxi` (`46D0258E`) holds **5.0**, as do `rabbids_BunnyActorShield.rflxi` (`46D025F9`) and `rabbids_NemesisActor.rflxi` (`46D02601`), which inherit it. No `.reflx` of the 8,145 in the data carries the name's hash (`0x2886ED02`), `Zombie_Actor.reflx` (`8AD01D7B`) included, so every zombie has 5.0 and it is data nobody reads.

**No reader.** Every encoding of the displacement `0x598` in the DLL's `.text` (a byte sweep for `98 05 00 00` plus a disassembly of every memory operand: 21 places) is one of: the three reflection registrations that push `0x598` (`0x1007BEC0`, `0x10084425` and ours at `0x1009CF50`); the player/puppet-side classes' own `+0x598` (`0x1004F3B6`, `0x1004F80A`, `0x1004FDE0`, `0x10055E46`, `0x10073CE5`, `0x10076CDA`, `0x10078D5F`, `0x1007CFAB`, `0x1007F9CC` (the puppet's init copies it to `P+0x718`), `0x10081A86`, `0x101002F4`, `0x10105DB5`, `0x10176929`, `0x10176BDD`, `0x10178429`); and the game's function table slot `+0x598` (`0x1029CA3D`). **None is in the zombie brain's or the actor's code** (`0x10090000..0x100C0000`, `0x10250000..0x102C0000`), where the neighbouring fields do have readers (`m_AggressiveRadius` / `m_NormalRadius` at `0x100A0C93` / `0x100A0C9E`, `m_DamageFirstattack` at `0x100A345F`, `0x100A4586`, `0x100A5D26`, `0x100BA824`). Nor does the constructor `0x100933C0` set it, no `lea` / `add` reaches it, and neither the DLL nor the exe holds the name's hash as a literal (the registration hashes the string at run time), so no lookup by name exists either. The lethal bite (`0x100A3440`) and the feeding (`0x100A20A0` phase 5) do not test a radius.

**What the field was for: a whole path whose only entry was removed.** It is a chain of five pieces, four of which still ship:

| Piece | Where | State in the shipped game |
|---|---|---|
| The trigger: dispatch event `0x24` to the brain's machine | none | **Not sent.** The transition `0x11 → 0x1F` on `0x24` is added at `0x100B1EED` (machine setup `0x100B0D40`), but no `push 0x24` / `mov …, 0x24` feeds the machine's dispatch (`0x100144F0` and `0x100144C0`: every one of their 321 call sites (197 and 124) pushes another immediate, or a stored event that no `0x24` store reaches) |
| State `0x1F` (child of `0x11`) | enter `0x100B7800`, exit `0x100B68B0`, update `0x100B5150` | Exists, unreachable. Ours registers it empty (`BunnyController.cpp`) |
| Behaviour `0x5D` (priority 4, channels 0, blocked by `0xB7`) | table entry (`0x10090620`), factory `0x100910D0`, class `0x100A1350` (vtable `0x103260DC`, `0x14` bytes), start `0x100A1550`, update `0x100A1750` | Registered, made only by `0x100AFA50`, whose only caller is the state's update. Ours has the entry with no factory (`Behaviour.cpp`) |
| The actions | `ZombieActionKit.ack` 648 `STD_PREPARE_EAT`, 649 `STD_PREPARE_EAT_2`, 650 `PRN_PREPARE_EAT` (crawler), 651 `STD_EAT`, 652 `STD_EAT_2`; generic ids `0x20003C` / `0x20003E` (prepare), `0x20003D` / `0x20003F` (eat) | In the generic map (`0x1008C6E7..0x1008C7C0`; ours: `BunnyPuppetActions.cpp`) and in no other code: the immediates `0x20003C..3F` occur only there and in the behaviour (`0x100A15E5`, `0x100A180C`), and the scripted `m_Anim` values of the whole data are `0xD`, `0x100024`, `0x5000004` and `0x5000006` |
| The tuning | `m_MinRadiusToEatDeadPlayer` 5 m | Shipped, never read |

**What the state does** (read, never run). Enter (`0x100B7800`): the same command as the engage state's, with the difference that matters: it commands a move to the **target object's actor** (MDF `0x45` of the controller's target handle, `C+0x5C`) to **within 1.5 m** (`0x1025A380`, `0x3FC00000`; the engage uses 0.0001) with no test of the target's health, facing it, or else to the stored point (`C+0x60`, 0.2 m); it sets the scripted move's latch (`C+0x15A`) and the engage's armed flag (`C+0x78`, which the update reads as "the chase is pending") and starts the chase behaviour `0x1D` (`0x100A1160`, variant 1). Update (`0x100B5150`), while the flag is set and the chase's handle ended: a chase that succeeded fetches the target with `0x100B0480(…, 0)`, **the only decision code that accepts a dead target**: with 1 a target whose health (`+0x1B4`) is 0 gives none, and the engage, the hub, the reactions and the attacks all pass 1 (the other 0s are the grab and punch slot-release wrappers `0x100B2AC0` / `0x100B2BB0`, which only give a slot back); it makes behaviour `0x5D` for it (`0x100AFA50`, `0x100A18D0`), starts it resumably into `C+0x58` and clears the flag; a chase that failed sends event 8 (idle).

**What behaviour `0x5D` does.** Start (`0x100A1550`): the variant is the parity of one draw of the random table (`DAT_1035C010`), and it plays the generic `0x20003C` or `0x20003E` (the prepare: `ZMB_MOV_STD_To_PRN_Eat` or `…_Var02`, standing to kneeling over the body; a crawler plays `ZMB_MOV_PRN_To_PRN_Eat`), keeping the zombie facing the target while it plays. Update (`0x100A1750`): when the prepare ended it plays `0x20003D` or `0x20003F` once (`ZMB_MOV_STD_To_PRN_Eat_Cy` or `…_Var02_Cy`, the `_Cy` looping eating cycle) and then simply runs until the target's actor is gone (it then finishes) or the prepare failed (it finishes). The behaviour plays no sound of its own [the actions' signal lists were not read].

**Reading it together** [I for the intent, V for each piece]: when the target was a dead actor within `m_MinRadiusToEatDeadPlayer` (5 m) of the zombie, a trigger that was removed sent event `0x24`; the zombie ran to within 1.5 m of the body, knelt and ate until the body went. This is the E3 behaviour the maintainer remembers. The condition that sent the event is not in the DLL; the hub (`0x100B4880`) and the detector's forgetting of a dead player (5.2: "if the player is dead: forget") are where it would have sat, and today the hub takes only live targets, so a zombie that did not bite the player loses it the moment it dies.

**Not this feature, live and implemented:**
- The **biting zombie's** feeding over the body after a lethal grab-bite (4.4, phase 5: behaviour `0x3E`, generic `0x20000F`, `0x200027` in a crouch area; actions 433 `CRUNCH_DEATH` / 551 `CRUNCH_PRONE_DEATH`). Only that zombie ever feeds, and it needs no radius.
- Ambient **crouched-eating zombies** (the `SPW_ZombieEating` spawners and `LD_ZDE_ZombiEatingDog`; actions 379 `CROUCH_EAT`, 380 `CROUCH_EAT_DETECT`, 381 `CROUCH_DETECT_TO_STANDUP`, stance category 7): level dressing that never reacts to a death.
- The voice bank `Zmb_Bsc_Mgen_Vox_Roam_Eat_01..08` (`C2D01C1F..C49`) and `Zmb_Bsc_F1_Vox_Roam_Eat_01` (`C2D05160`) is the roaming growl, item 3 (role 3) of `Zmb_Basic_Male_01..03.snk` and `Zmb_Basic_Female_01.snk` (4.6); the name's "Eat" is the bank's, not a feeding line of the cut path. No sound in the data names a feeding over the player beyond the grab's own `ZMB_GRB_*_FirstCrunch*`.

**Verdict.** Cut content, not a defect of a live path, so it is **not enabled** (fidelity: the retail zombie never does it; known-bugs.md #233). The engine mirrors the dead ends. Restoring it is listed in [../after-finishing/enhancements.md](../after-finishing/enhancements.md) ("Zombies eating the dead player").

## 5. Perception and the enemy manager

### 5.1 `rabbids::ActorDetector` [V]

| Offset | Field | Zombie | Default |
|---|---|---|---|
| `+0x378` | `m_DetectorType` | 3 | 0 |
| `+0x37C` / `+0x380` | `m_detectionDistance` / `m_detectionHeight` | 15 / 3 | 100 / 3 |
| `+0x384` | `m_DistancebyDotProductCurve` | none | none |
| `+0x38C` | `m_SightAngle` (degrees, a **half** angle) | 60 | 0 |
| `+0x390` | `m_targetLifeTime` (the memory) | 1 | 0 |
| `+0x398` | `m_detectFlashLight_Radius` | 9 | 50 |
| `+0x39C..+0x3B0` | `m_Visual/Sound/SmellDetection_Min/MaxDuration` | 0.1 / 0.3, 5 / 5, 2 / 2.2 | |
| `+0x3B8` | `m_PerceptionCapacity` (bits, 5.7) | 12563 = `0x3113` (replaced at the spawn by `0x2113`) | `0x113113` |

`m_detectFlashLight`, `m_SmellCoefficient` and `m_AuditionCoefficient` are registered and never read [V: offset scan]. Run time: `+0x3CC` "run this frame" (written by the brain's tick), `+0x3E0` + 0xC·i per player {distance, memory timer, flags: 8 detected}, `+0x410` an attacker that isn't a player, `+0x414` the perceived stimulus' emitter entity, `+0x41C` the perceived position, `+0x428` the roaming point (`+0x463` its flag), **`+0x434` the perceived type** (0, `0x100` seen, 2 the torch, or the stimulus' type), `+0x438` its priority, `+0x43C` the habituation list, `+0x45C` the recheck delay = min(lifetime / 2, 1), `+0x462` "a stimulus this frame".

### 5.2 The update (`0x10258C60`, vt+`0x204`, from vt+`0x48` when `+0x3CC`) [V]

```
omniscience timer (5.5)
heard = 0; perceived = 0; stimulus entity = 0
if alive: bits = InterestManager.mask by inhibition zones(capacity, pos)      // 0x10295AD0
          InterestManager.select stimulus(bits, …)                             // 0x102955A0, 5.8
for each valid player (at most 4; 0x102DB660):
    if !(bits & 0x100) and !(bits & 2): forget everyone; continue
    s = the player's slot
    if s detected:
        if the player is dead: forget
        elif has a memory (lifetime >= 0):
            s.timer += dt
            if s.timer > lifetime: forget; post a stimulus {at the player's position now, life 5 s,
                                    priority 1, type 0x2000, emitter and "only for" = this zombie}
            elif s.timer > recheck: types 0–2: s.timer = 0; types 3, 4: if LOS(no cone): s.timer = 0
        perceived = bits & 0x100 ? 0x100 : 2
    if alive and not detected:
        d = horizontal distance between the objects; dz = |Δz|
        if bits & 0x100:
            type 0: d < D and dz < H        1: d < curve(dot(dir, sight)) × D        2: always
            type 3: d < D and dz < H and LOS(half-angle)       4: LOS(half-angle)
            → detected: s.timer = 0; perceived = 0x100
        if still not and bits & 2 and the torch test (5.4): detected; perceived = 2
```

**Detection is instant**: the first frame the test passes. Once detected, the cone and the distance no longer matter; after 0.5 s (the recheck) the ray is cast every frame, and after **1 s without a clear ray** the player is forgotten and a last-known-position stimulus is posted where the player is at that moment (a second loss within its 5 s keeps the first position, `0x10296000`). The cone's axis is the **Head** bone's horizontal sight (`0x100CF040`: `SKL_GlobalSightGet(Head 0x07C159A2)`, z dropped when |z| < 0.8, else the object's sight) [V]. While the memory lasts the slot stays detected, so the brain's target is the player itself: a chase started in that second goes to where the player is, not where it was seen. On the frame of the loss the detector still reports `0x100` (the slot's branch sets it before the stimulus exists) and the stimulus is selected on the next update, so the enemy manager counts the zombie out for one frame (MC_State Normal for a frame, then Stress again) [V: `ZOMBI --headless --breath`].

**Losing the player, the whole chain** [V, verified 2026-10-07 against `0x10258C60`, `0x102584A0`, `0x10258600`, `0x10295490`, `0x10296000`, `0x10296070`, `0x102955A0`, `0x10258260`, `0x100B2E20`, `0x100B4880`, `0x100B4500`, `0x100B0390`, `0x100B3160`, `0x100B00A0`, `0x100B5C00`, `0x100A9B60`, `0x100E1020`, `0x100DC590`, `0x10296360`, `0x10098430`; the data's values: `Zombie_Actor.reflx` type 3, 15 m, 3 m, 60°, lifetime 1, capacity `0x3113`; `PC_Actor.reflx` smell 4 m, nemesis smell 4 m, running noise 8 m]:

1. **The memory is a confirmation clock, not a grace period.** `+0x45C` = min(lifetime / 2, 1) = 0.5 s and `+0x460` = lifetime ≥ 0 (`0x102584A0`). While the slot is detected its timer runs; once past 0.5 s the ray (no cone, `0x10097AB0` with π) is cast every frame and a clear one resets the timer. So a visible player is re-confirmed every half second, and a player out of sight is forgotten 0.5–1 s after the last clear ray, at exactly 1 s on the timer. Until then the target stays the player itself, so the chase follows the player's real position round the corner.
2. **The hand-off** (`0x10295490`): a stimulus `0x2000` at the player's position at the moment of forgetting (so 0.5–1 s of the player's travel ahead of where it was last seen), life 5 s, radii 0, priority 1, emitter and addressee the zombie; nothing when the zombie's previous one is still alive (`0x10296000`), so a second loss within 5 s keeps the first point. Its selection needs no ray and no path (type `0x2000`). The zombie's own entity becomes the stimulus' entity (`0x10258A50`), which the brain's target ignores (`0x10258260` with players only: type 9 isn't `0x15`).
3. **The brain**: the engage update (`0x100B3160`) sees its target change and returns to the hub, which takes the point (`0x100B0390`: the heard point), finds no target (the reaction is skipped for `0x2000`) and goes to it (state 6, path behaviour `0x11` at speed category 1, "run" = `0x2000 & 0x113113`, `+0x79` set). On the way a fresh stimulus (`0x100B4500`: the player seen in the 60° cone within 15 m with a clear ray, smelled, heard) sends it back to the hub, which `+0x79` keeps from playing a reaction: straight to the chase. On arrival it looks around 5 s (behaviour 0, generic `0x10000`); the hub then takes the same point again while the 5 s stimulus lives (another arrival, another 5 s look), then roams within `m_RoamingRadiusAfterAttack` (2 m) of where it stands (the roaming centre reset, `0x10097810`). There's no search pattern, no prediction beyond (1)'s, no shared alert between zombies and no "hunting" memory in the enemy manager (5.9: it only counts aware zombies for the music).
4. **What else keeps a zombie on the trail**, each a stimulus of the player's (`0x100E1020`, following it): the **smell**, priority 2 (above the hand-off's 1), within 4 m with a clear ray from the zombie's feet to 0.1 m above the player's, or a navmesh path shorter than 4 m (so it smells round a corner at close range), tested again every 0.45–0.55 s (a ray's result) or 1.8–2.2 s (a path's); the **noise**, priority 2, only while running (8 m, the path radius 2.4 m; eased 20 % a frame, `0x100DC590`, `0x10296360`) or walking on broken glass (GMat 20's curve, the manager's only entry); footsteps and landings make none. A smelled or heard player is the zombie's target (its stimulus' entity, type `0x15`).
5. **Speed**: the subway's roamers are speed category 1 (rage 0 for good, 4.5): they walk at 1.45 m/s (category 1) or 1.85 m/s (category 2, within 6 m), where the player walks at 3 m/s and runs at 4.9 m/s, so a walking player outpaces them and gets out of smell range within a couple of seconds. Category 2 and 3 zombies (and those whose 0 is drawn as 2 or 3) run once enraged (4.5).

Measured (the headless mode, `Roaming_00` moved by `--zplace`, regression case `zombie_lose_corner`): the player at (−3, −10) is seen at 0.75 s, waits for the chase (2.25 s), walks west along the hall and turns south into the corridor at x −11.1 (6.0 s); the last clear sight line is at 6.67 s, after which the slot's timer climbs (0.08 at 6.75 s, 0.33 at 7.0 s) and the player is forgotten at 7.68 s, the hand-off at (−11.15, −16.12) where the player then was; the zombie walks there (state 6, `0x11`, category 1), sees the player again from the corridor's mouth (8.65 s: −8.31, −11.24), chases and punches (11.83 s). (Until 2026-10-07 the rays stopped on the corridor's LD collision, which the sight's mask passes in the game: the last clear line was at 6.17 s, the player forgotten at 7.18 s, seen again at 8.85 s and punched at 11.88 s; deviations.md T8.) The same chain on a pillar, without the corner's walk, is `zombie_lose` (above). None of it differs from the DLL; what the player sees in play is the original's: a walking roamer that loses sight for a second goes to where the player was a second later and gives up 5–10 s after arriving.

### 5.3 The line of sight (`0x10258600`) [V]

```
eyes: zombie object position + (0, 0, 1) → player object position + (0, 0, 1)
if the half-angle isn't π and the angle to the player exceeds it: false
physics::Interface ray (vt+0xBC, set (origin, delta)), params vt+0xF4 with query mask 0x801,
    the player's first puppet object ignored; world 0 (vt+0x1C), vt+0x84 with maxHits 0, vt+0xFC
visible = no result, or its vt+0x10 says no hit
```
The zombie's own bodies aren't ignored [V].

### 5.4 The torch (`0x10257F20`) [V; refines [../player.md](../player.md), Zombie stimulus]

The horizontal distance between the objects below `m_detectFlashLight_Radius` (9 m); the torch on with the **high beam** (`0x10180670`); the vector from the light to the zombie's **head** (the puppet's cached Head translation `P+0x99C`) inside the 15° cone (0.2618 rad, `0x10300CD0`); a ray from the light (default mask `0x52801`) ignoring the zombie's puppet and the player's puppets 1 and 2 must hit nothing.

### 5.5 Omniscience and sleepers [V]

- `SetOmniscient(mode, duration)` (vt+`0x150` `0x10257E80`): mode 1 → detector type 2 and capacity `0x113113`, every live player detected; mode 2 → blind and deaf (type −1, capacity 0); else the saved type and capacity, everyone forgotten. With a duration (scripts) only the type comes back when it runs out: the capacity stays `0x113113` (known-bugs.md #43).
- A **sleeper** (puppet stance category 6 or 2; `0x10098940` on each change): detector type 0 at `m_sleeperDetectionDistance` (6 m, or the spawner's `m_sleeper_distance_reveil`), capacity vision and audition only (`0x110`), no ray, no cone, no torch; waking is the brain's state `0xF` (4.4).

### 5.6 Who the zombie targets (`0x10258260`, the brain's vt+`0x28`) [V]

The first detected player; else an attacker (`+0x410`); else the perceived stimulus' emitter entity (`+0x414`); **but none when the perceived stimulus has a priority above 4** (a flare's 5 beats a seen player). Damage makes its attacker detected at once when the zombie has no target (vt+`0x160` → `0x10258810`, after the paf's dispatch): a living player sender's slot gets the detected flag (8, the "forgotten" 4 cleared), its timer 0 and a distance (with known-bugs.md #61); with a target, a sender that isn't a player becomes the attacker (`+0x410`).

### 5.7 Capacity bits [V `0x1023D390`, `0x1010EF10`]

| Bit | Stimulus |
|---|---|
| `0x1` | smell |
| `0x2` | the torch |
| `0x10` | hearing |
| `0x100` | sight |
| `0x1000` | interest points (dropped at the start of a zombie that doesn't roam, `0x1009B4D0`) |
| `0x2000` | last known position (always valid: no ray, no path) |
| `0x10000` | the player's "nemesis smell" (zombies don't have it) |
| `0x100000` | unknown: no emitter or reader found |

### 5.8 Stimuli: `rabbids::InterestManager` [V]

**Storage** (managers `+0x50`): a tree by **descending priority** (`+0x34`); a node: position, lifetime (−1 permanent), radius (for the ray), path radius, priority, "follow the emitter", the emitter, the type bits, "only for" (one zombie), tickets, a per-zombie cache. Inhibition zones (`+0x40`) take capacity bits away from zombies inside them (scripts). Interest points (`+0x50`, type `0x1000`, from `rabbids::InterestPoint` objects) are a separate list for roaming: the selection never reads it, so no zombie ever perceives one (5.11).

**Emit** `0x10295490(pos, life, radius, pathRadius, priority, follow, emitter, type, onlyFor)`: nothing when the same emitter (or, without one, the same position) already has a stimulus of that type.

**Decay** (vt+`0x4C` `0x10296070`, after the enemy manager): a stimulus whose emitter object is gone or dead is dropped; one that follows takes its emitter's position; the lifetime falls by dt, dropped at 0; the caches' timers fall too. No intensity falloff.

**Selection** (`0x102955A0`, per zombie per frame, in the detector):

```
for each stimulus, by descending priority:
    skip: not in the zombie's bits; priority below the chosen one; "only for" someone else; its own emitter
          (unless only for it); no tickets; habituated (the ignore list's probability)
    d = |zombie − stimulus| (3D);  w = smell ? 0.9 : 1
    skip unless d <= radius, or d <= path radius, or type 0x2000; skip when d / w > the best's d
    ok = the cache, else: 0x2000 → yes; within the radius: a ray from the zombie's feet to the stimulus + 0.1 z
         (mask 0x801, the emitter ignored) is clear; else within the path radius: a navmesh path shorter than it
         cached 0.45–0.55 s, or 1.8–2.2 s after a path test
    ok → best = it
best → detector: +0x41C position, +0x434 type, +0x438 priority, heard; an emitter entity → +0x414
```

**Who emits** [V code + data]:

| Source | Type | Life | Radius / path | Priority |
|---|---|---|---|---|
| the player's smell (follows the player, `0x100E1020`) | 1 | permanent | `m_Stimuli_SmellDistance` 4 / 4 | 2 |
| the player's nemesis smell | `0x10000` | permanent | 4 / 4 | 4 |
| **the player's noise** (follows; radius driven every frame, below) | `0x10` | permanent | r / 0.3 r | 2 |
| a zombie's last known position | `0x2000` | 5 | 0 | 1 |
| a door bashed open ([../gpe/doors.md](../gpe/doors.md)) | `0x10` | 5 | 20 / 20 | 2 |
| firearms (most) / MP5, P226, crossbow | `0x10` | 2 / 1 | 35 / 10; 1 / 1 | 0 |
| **melee swings** (bat, nailed bat, shovel) | `0x10` | 2 | 10 / 0 | 0 |
| a bullet's impact / start (`Projectile_Bullet`'s lists: never emitted, [firearms.md](firearms.md) 8.5) | `0x10` | 1 / 5 | 8 / 5; 15 / 10 | 0 |
| explosions (grenade, C4, claymore, gas tanks, the explosive zombie); a molotov; a red barrel (`0x110`) | `0x10` | 3–5; 3; 5 | 35 / 0; 15 / 0; 20 / 0 | 1; 0; 1 |
| a flare | `0x110` | 10 | 40 / 22 | **5** |
| a mounted gun | `0x110` | 2 | 40 / 50 | 0 |
| broken glass (sequencers) | `0x10` | 2 | 8 | 0 |

**The player's noise** (`0x100DC590`, every frame on the ground from `0x100DB340`): target r = `m_Stimuli_AudioDistanceOnRun` (8 m) while the gait is running; else the `GMatManager`'s `m_AudioStimulusData` for the game material under the actor (`Actor+0x2B8`, the ray down of 5.10, refreshed every 0.5 s): only GMat 20 "Glasses" (broken glass) has one, `Verre Brisé.crv` of speed / max speed (up to 13 m); 0 elsewhere. The stimulus' radius moves 20 % of the way to r each frame (path radius to 0.3 r; frame-rate dependent). **So walking and crouching make no noise except on broken glass, running is heard within 8 m, and footsteps and landings emit nothing.**

**Smell** works through the same selection (radius 4: a clear ray within 4 m, or a path under 4 m). The separate `0x100957C0` routine makes no animation request: with nothing perceived (or when dead), it starts kit 0 item 6 while within a living player's `m_Stimuli_SmellDistance`, keeping it until outside that radius plus `m_SmellDistanceOffset` (3 m). `0x1008D8B0` / `0x1008D9F0` start/stop the puppet's list `+0xA84` and latch `+0xAAC`; `0x10095FD0` also stops it when made cheap. The shipped basic kits' item 6 is `Zmb_Gen_Sfx_Flys_X05.set` (corpse flies), not a sniff pose or the Tower prison's placed breathing source. Mirrored and checked by `corpse_lifecycle`: approach, leave and return [V].

### 5.9 The enemy manager's update (`0x10292D70`) [V; replaces the summary in [../player.md](../player.md), Stamina and breathing]

```
pp = player 0's actor position (0x102DB610; no health test); zones (+0x13C) tested for it
maxState = 0; nearest = 100; threats = 0
for each registered enemy e:
    gone → erase; dead (health <= 0, not reviving, not an active jammer) → state 3, to the dead list
    else state = 1 if its detector has a detected player or a stimulus entity, or perceives 0x2000, else 0
         state = 2 if its controller holds the player's grabber slot (C+0x157, 0x10097A00; m_WhichController != 3)
    if not m_removeFromMusicSystem:
        d = |e − pp| (3D)
        if d < ms_StressMusicZombieDistance (30) and state is 1 or 2:
            threats += 1; maxState = max; tracked = e; if d < nearest and |Δz| <= 2: nearest = d
nearest < 100: global 1 (slib::ai vt+0x88(0, 0x97)) = nearest; else after 3 s it eases to 100 at k = clamp(0.8·dt)
global 2 (0x98) = the registered alive count; global 3 (0x99) = threats
MC_State (slib::ai vt+0x4C(0, 7)) = threats != 0          // 1 Stress, 0 Normal
Weapon_Level (switch 9) = player 0's level with the weapon in hand (the game manager's curve, 0..4), or 0 [mirrored; `--switches`, `tools/check_weapon_level_switch.py`: 0 until the Browning's fourth kill, then 1]
the dead whose death is over (vt+0x18C: m_DeathDuration within the time dead) become cadavers
the cadavers: sorted by the nearest player's distance (a cheap one's × 1.1); past ms_MaxCadaverCount (8)
    made full (vt+0x1A0(0)) and released (+0x2C5: the decay may start); the others made cheap
    (vt+0x1A0(1): frozen, their modifiers but the MTNs off) when they may, once
    ms_MaxNonCheapCadaverCount (2) of them aren't, else full (the ragdoll's 0x35 every frame until
    it's fully ragdolled); ../formats/motion.md 5.3
```

**Corpse/ragdoll audit (2026-11-05) [V].** Campaign bodies do not all expire on a timer. The death clock (`0x10254E90`, Bunny override `0x10096010`) waits for `m_DeathDuration` (normally 6 s); `m_KeepCadaver` prevents it. A former survivor additionally needs its killed latch and empty loot. `0x10098600` sets that latch and, for an offline former survivor while the current life is active, clears the saved location, inventory, score and zombified map/state (`0x101BDE40`) and the macro-map zombie marker (`0x10215980(1)`). DNA, backpack level and infection/fake flags remain. This override and clear were missing and are now mirrored.

The manager's additional automatic release (`0x10293864`, predicate `0x10254BE0`) is **multiplayer-only** (GameFlow bit 6), using `m_AutoDeathTimer` (`0x10254C00`). The campaign release is the eight-cadaver overflow above. Once released, behaviour 3 waits for idle loot/finish/serum callbacks (`0x10095C40`), then runs the existing seven-second decay and deferred destruction (`0x10262B30`, `0x10263440`, `0x10262D50`, `0x1006D370`, `0x102A7010` / `0x102A71A0`).

The awake-ragdoll counter (`0x10275F30`) counts enabled, awake bodies in modes 0/2 (its measured holds, the quick-kill numbers and the retail test that settles the cap against the hold: [../formats/motion.md](../formats/motion.md) 5.4; `check_ragdoll_slots.py`); its transitions and stop (`0x10274490`) balance the counter. The cap of five (`0x10276530`) gates **new** ragdolls; a used puppet bypasses it, so temporary counts over five are permitted. No extra hard clamp is added. `check_corpses.py` follows live actor objects after their spawners drop the pointers: overflow runs putrefaction and removes bodies, eight eligible cadavers and authored keep-cadaver bodies remain, and the awake count returns to 0/5. A former survivor holds its clock at zero until loot is emptied; a fresh-process continue checks the cleared death record. Exact retail removal timing and material appearance remain a visual comparison, rather than a new expiry policy.

So **Stress needs an aware or attacking zombie within 30 m**; `m_AggressiveRadius` and `m_NormalRadius` aren't the stress radius (4.5). Global 1 isn't written until the first threat or 3 s. The music players and sequencers read the same fields through `EnemiesZombiSeePlayer` (24 objects), `EnemiesZombiGrabPlayer` (3) and `EnemiesZombiLastOneIsDead` (11), mirrored in `Rabbids/Bunnies/EnemyManager.cpp`: `EnemiesZombiSeePlayer` {`m_Inverse`, `m_Delai`} (`0x10290870` → `0x10291A30`) is `+0x274` not 0, inverted `+0x274` 0 with `m_Delai` at most `+0x234` (the time without a threat); `EnemiesZombiGrabPlayer` (`0x10290810` → `0x102919A0`) the same with `+0x274` 2; `EnemiesZombiLastOneIsDead` (`0x10290840` → `0x10291A20`) the followed threat's state `+0x160` 3 ([../formats/sound.md](../formats/sound.md), Music). The followed threat (`+0x12C`, its actor) is the last aware or attacking zombie in range the update met, and `+0x160` takes its state each update while it's the one followed (two such zombies take turns, so `+0x160` then stays as it was); out of range it's dropped and `+0x160` is 0. The manager's start (`0x10292110`, vt+`0x18`: its first apply, and the first after each world reinit, an area's commit or a rebirth) clears both with the alive, dead and cadaver lists, the types' counts, the registrations, the weather channels, the ragdolls' count (and reads their cap) and the eased distance (100), then makes the zones' list again; before it was mirrored (2026-10-15) the followed zombie and `+0x160` carried over into the next area, so a dead one followed in M00 started the Safe House's anxiety outro on the commit. [I] A followed zombie destroyed since doesn't match a new zombie made at its address (deviations.md T178).

**The anxious voice** (`PA+0xCC4`): set by `0x100B2DA0` from the engage decision (4.4) on every frame a chasing zombie is within `m_Stimuli_EnemyAttackFeedbackDistance` (30 m) of the player; the player's vt+`0x48` plays voice item 4 and clears it ([../player.md](../player.md)).

### 5.10 The surface under the player: the game materials' damage records and noise [V code + data, 2026-11-10]

`rabbids::Actor::m_GMat_Check` (`+0x274`, default 0 in `rabbids_Actor.rflxi`) makes an actor sample the game material (layer 0, the `.gml`'s id) around it. **Only `PC_Actor.obj` sets it** (a scan of every AI instance in the data: `PlayableActor` 1, three `rabbids::Crystal` 0); no zombie samples. The frame (`0x10255B50`, from the Actor update `0x10253210` right after the Entity's, while the actor takes damage, so before the queued pafs are dispatched) runs three samples, each with its timer (all 1 s at construction, `0x10252AC0`) counted down by dt and sampled when it has run out:

| Sample | Timer | Result | How |
|---|---|---|---|
| up (`0x10255CC0`) | `+0x2A4` | `+0x2B0` | `GMatManager` ray (`0x102A8CF0`) from the puppet's object's position along (0, 0, 1), the puppet's object ignored; the record of the material (`0x102A8EB0`) |
| **down** | `+0x2A0` | **`+0x2B8`** | the same along (0, 0, -1): the surface under the actor, which the player's noise reads (5.8) |
| DYN contact (`0x10255D80`) | `+0x2A8` | `+0x2B4` | the material of the puppet's DYN's newest wall report (`DYN_ReportGetI(dyn, 0, 1, 201)`, ABI 425, `0x7B46E0` -> `0x7BA2E0`; field 206 the report's COB modifier, whose object is the hit object), looked up in the list only (`0x102A8F30`) |

The ray (`0x102A8CF0`) is `0x102A9050`'s (origin = start - dir x 0.5, length `m_Direction_CoefAdd`) with the query mask **`0x801`** (not `0x52801`) and the hit's **game material** (hit vt+`0x10`), where the footsteps read the sound id (vt+`0xC`). It meets MOTION bodies only (the level's collision objects aren't in the physics library): a mesh shape's triangle's id in its `.geo`, another shape's own id. The record (`0x102A8EB0`) is the first of `m_Materials` with that id, else, for any id but -1, a default one (the id, no damage, 0.5 s); none for -1 (no hit), and then the timer isn't reloaded, so the ray runs again the next frame. A record gives the damage to the actor's kind (`m_Damages_Humans` for `m_type` 0x15, the player's, `m_Damages_Freaks` for any other) into `+0x2AC`, the timer `m_Timer_Damages` into the sample's timer and, with damage above 0, **a paf of type `0x4000`** (`0x10254FF0`): the damage, no direction or impulse, from the entity of the object the sample hit (none for one without), at the actor's position, weapon type -1, an empty body-part record, to the rank-0 modifier of the puppet's object (the actor's own Callback_Paf queues it). The player's receiver (`0x100E16D0`) starts its hit behaviour for every type but `0x200000`, so a `0x4000` paf hurts the player as any hit (the hit screen, the shake; 10,000 kills: the death flow runs, checked with `--paf 0x4000,10000,1`). The base dispatch (`0x10255510`) for another actor calls vt+`0x124` (`0x10254890`): behaviour **`0xD`** (priority 5, channels 2 and 4; the zombie's table's factory, or the default class), whose enter (`0x10261830`) is the hit base's (`0x10260620`: the action's, the death's generic, the damage `0x1025FDE0`), then, for a standing actor with an enemy puppet, the generic `0x80019` and the `CharacterVFX` hit effect at level 1 on `Spine`; the base's update. Mirrored (`Rabbids/Behaviours/HitBehaviours.cpp`), never run in the shipped game: no zombie checks.

**The data.** `Mng_GMat.obj`: `m_Materials` = one record, **game material 18** ("Paffable Surface" in `GMat_LD_Basic.gml`): 10,000 to humans, 1e9 to freaks, every 1 s; `m_AudioStimulusData` = one, **material 20** ("Glasses"): `m_DistanceBySpeed` `Verre Brisé.crv`. The census (`zd_physics <Data> --wog <state> --gmat-census 18,20`, `Host/Tools/Physics/Censuses.cpp`: the collision meshes' triangles whose `.gml` holds the id, and the MOTION shapes, for the ray's mask), over **all 669 level states** (`.wog`):

- **Game material 18 is on no collision geometry at all** (0 triangles or shapes, COB and MOTION, in every state). The record never applies: **it is not the missing zombie kill plane** (a zombie never samples, whatever the material), and it is no kill plane for the player either: nothing in the shipped data makes a player's feet meet material 18.
- **Game material 20** is on no collision mesh's triangle a DYN could report (0 in COB), and on MOTION meshes in 221 states: windows (`G_AppartmentWindow`, `G_VitreBuro`, `Nursery_Windows_vitre_1E0`, the front doors `porteRam009` / `RAM01`), the vehicles' glass (taxis, vans, ambulances, police cars: 15 to 466 triangles each), the stores' refrigerators, two street lamps, and **`G_BrokenGlass_Small_Graph`** (three copies, 746 to 786 triangles, flat on the floor of Raven's Flat in M08 and its revisits; the first at x 103.2 to 105.1, y 48.7 to 50.3, z 15.0), the only one a player walks on. A player walking over it makes noise by speed: the ray down finds 20, the stimulus' radius eases (a fifth of the way a frame) towards `Verre Brisé.crv` at speed / maximum speed, up to about 11.5 m at the walking speed here (13 m is the curve's top), and back to 0 on other floors; standing still makes none. The check `player_surface_noise` (`check_surface_noise.py`; the headless mode's `--surface`) walks over the first copy.
- The first sample comes after the timers' first second (the player's material is -1 until then); a ray that meets nothing re-samples every frame.

Retail check: walk (do not run) slowly across the glass in Raven's Flat's flat with a zombie 8 to 12 m away behind a wall or round a corner: it should turn to the noise (an investigate) only while you are on the glass and walking, and the noise should fade within a second of stepping off. Standing on the glass should be silent.

### 5.11 Interest points: `rabbids::InterestPoint` [V code + data, 2026-11-10]

76 objects (`AI_InterestPoint($95D)...` and `WP_Roaming_Seq0x_...`: 21 in `MBukPaBFS_Topo_LD`, 18 in `MBukPaBF_Topo_GEN`, 31 in `MBukPaOut_A_Topo_LD`, 6 in `MBukPa_M04M05_LD`: Buckingham Palace's front). Class hash `0xDD155AE9`, size `0x1C8`, base `Entity`, vtable `0x103491F8` (registration `0x10297050`). Fields: `m_Type` (`+0x1A8`, 0), `m_AttractiveRadius` (`+0x1AC`: 1 to 10 m, 3 in 32 of them), `m_NbTickets` (`+0x1B0`, 1: no object sets it), `m_WaitingTime` (`+0x1B4`, -1 when unset: 1 to 9 s in the 55 that set it), `Stance` (`+0x1B8`: 7 in three, 12 in one), `Animation` (`+0x1BC`: two with `0x2000003`, one `0x5000001`), `m_DebugRadius` (`+0x1C0`, a debug draw in vt+`0x48`); the files' `m_Radius` is no field of the class. **Nothing traced reads `m_Type`, `Stance` or `Animation`** (the init, the pick, the arrival and the detector's wait don't): a zombie waits facing the point's sight for `m_WaitingTime`.

- **Init** (vt+`0x14` `0x102965E0`, replacing the Entity's): `m_type` 0x22, the tickets (`+0x1C4`) = `m_NbTickets`, and the object listed with the interest manager (`0x102953D0`): a record of the same 0x38 bytes as a stimulus (position, life -1, **both radii the attractive radius**, priority 0, no follow, the emitter the object's reference, type `0x1000`, no addressee, the tickets) in the manager's separate list (`+0x50`, count `+0x54`), unless that object is listed (`0x10295B80`). The tree's selection (5.8) never reads this list. The manager's reset (vt+`0x10`, `0x10296EB0`) empties the tree, the list and the zones. Deactivation (vt+`0xB4`, `0x10295E60`) takes the tree's stimuli of its object and type `0x1000` out (there are none: the list's entry stays, and its object's reference stops resolving).
- **The pick** (`0x10096480`, from the hub when the zombie has no target and no point, and a roaming radius): the random point of 4.4; its path computed (a failure: no point, `+0x463` clear). Then `0x10295C80(the random point, out, +0xEAC)`: of the list's entries whose object still exists, isn't the one in `+0xEAC` (the point the last roam took), has an InterestPoint instance (`0x10093290`) with tickets above 0 and lies within **its radius** of the random point (the entry's position, not the object's now), the **nearest** (`<=` on ties: the later); none for none. The previous point's ticket is given back (`0x10295B60`; `+0xEAC` cleared, also when it no longer resolves); a new one takes one (`0x10295B70`), the roaming point (`+0x428`) is **its object's position**, the detector's wait (`0x10258BE0(1, m_WaitingTime, the object's sight)`: `+0x465`, `+0x44C`, `+0x450`) is set and `+0xEAC` holds the object's reference; none: the random point itself. There is no weighting, no inhibition test and no custom-bit path: the zombies' other uses of `0x1000` (the capacity bit, 5.1; the hub's lure test, 4.4; `0x100B5C00`'s habituation) need a perceived stimulus of that type, which the tree never holds [I: no emitter of type `0x1000` found in the tree], so they don't run.
- **On arrival** (`0x100B5C00`, 4.4): the go-to's `+0x16C` (the detector's wait time when `+0x465` is set) is the look-around's duration when not negative, else 5 s: the zombie stands for `m_WaitingTime` (5 s for the -1 default) facing the wait sight (`0x100B00A0` takes it from the detector); then the hub. **Quirks kept** (known-bugs #227, #228): `+0x465` is only cleared by the detector's reset, so after one interest point every later roam's arrival, random points included, waits that point's time facing its sight; and a zombie that dies or is removed never gives its ticket back (`+0xEAC` is only read by the next roam and zeroed by the reset, `0x1009B940`): a point with one ticket then stays taken for the level state.
- The roam goes to the points' **own positions** (checked: `zombie_interest_points`, `check_interest_points.py`: the Front Swamp / Front Gates state, `AI_SpawnT_Seq04_BuckDoor_B_0` (roaming radius 7) among the six points of `MBukPa_M04M05_LD`: 5 visits to 2 points in 6,000 frames, never one point twice in a row; before the merge with main, `SPW_SuperZombie` of `MBukPaBF_Topo_GEN` among its seven points made 10 visits to 6 and waited 3 s at `AI_InterestPoint($95D)_7`). Retail check: stand where the front's zombies roam and watch one pass between the same few spots, stopping at each for a few seconds, none visited twice in a row.

**The Super zombie that stands still, and the patient that walks off (2026-11-10, traced) [V code and data, I: retail behaviour at the wall].** Two reports blamed the interest points; one is theirs, one isn't.

- **M06's patient is not an interest-point case.** No `InterestPoint` object is in any M06 world (the run's `ZD_INTEREST_TRACE` is empty, and the commit before their merge, `5db7c4bb`, gives the identical run). `SPW_ZombieAScanner` has `m_RoamingRadius` 0.5, `Omniscient` 2 (blind and deaf), `m_ScriptedPhaseMode` 1 and the default `Stance` 0: it spawns into its one scripted phase (state `0xA`), which hands over to the hub on the next frames (`0x100B58A0`: the last phase, the idle generic `0x10000`, the puppet in neither category 6 nor 7, a roaming radius not under 1e-7), and the hub roams it (`0x100B4880` → `0x10096480`; with no point in the list the target is the random point of the disc). So the patient shuffles inside a 0.5 m disc in the DLL too, exactly as ours; no gate on the spawner, the kit or the scan excludes a zombie from roaming (the hub tests the target, the point, the wolf trap, the phases and `+0xC10` only; a zombie being scanned isn't treated differently). What changed is which way the random table sends it: the roam point is the table's next two draws, so every draw added before the spawn moves it. The scanner case pins it with `--zroam` (scanner.md 7).
- **The stall is the interest point's route, not the navigation.** `SPW_SuperZombie` (`95D01940`, spawn (-97.14, -51.06, -6.74), roaming radius 10) in the Front Swamp / Front Gates state, the player at (-97.1, -47.0): its first roam draws a floor point (-98.247, -47.034) and the pick takes the interest point at (-99.283, -44.466, **-5.987**) within its attractive radius (2.88 m in 3D); with the pick switched off (a local test) the zombie roams the floor for the 50 s run. The route to that point (`zd_nav --path -97.1,-47,-6.73:-99.283,-44.466,-5.987`, complete, 12 triangles) goes up a bank: its first corner (-98.446, -46.750, -6.55) lies 0.05 m inside the bank's wall (`TOPO_Col_Swamp_ALL` triangle 936: x -98.392, a vertical face 0 to 0.735 m high from y -46.935 to -45.19, so 7 to 13 cm at the corner), and the zombie's DYN stops at x -98.100 (0.29 m of radius from the face, the player's DYN stops at -98.08 on the same face in `zd_physics`). The follower's reached test (`0x102564B0`: within 0.3 m, or past the bisector plane of the two segments) is never met from there (0.32 to 0.35 m, behind the plane), the measured speed is far above a fifth of the maximum, so the 2 s stuck counter (`0x100A9B60`) never runs, and neither avoidance ray pair reports a wall (`blocked` 0). The DLL does not test the interest point's reachability (`0x10096480` computes the path of the random point only and takes the point's own position), so retail would send the zombie to the same point over the same navmesh and DYN.

**Does the exe step over the lip? No (2026-11-11, checked against the exe's code) [V code, emulator].** The questions and what answers them:
- *Is there a step-up the engine lacks?* The only one is DYN's MaxStep (the steering sets 0.3 every frame for the player and the zombies, the fixed part's `.dyn` has 0.30 too): `0x7BBF60` walks the COB's surface up from a wall contact (`COB_b_LaFaucheuse_StartOnDynCol`, `0x6B87A0`) and drops the contact when the walk's end point is under 0.3 m above the sphere's bottom ([../formats/physics.md](../formats/physics.md) 2.4). The engine has all of it. Its walk, adjacency and sphere-against-triangle sweep were run against the exe's own code under the emulator (`tools/reaper_golden.py`, `zd_physics --reaper-check`, regress `reaper_golden`): 1,780 walks, 6,384 edges and 5,000 sweeps agree to the bit. The exe's walk on the real mesh (the Swamp's triangles, the lip's contact points from y -46.9 to -45.3, the zombie's sphere radius 0.5 and the player's 0.4) goes from triangle 936 across its top edge to triangle 752, a 23° slope (normal z 0.9215, under the floor threshold √(1 − 0.3²) = 0.954), and on up the slope: it ends 1.2 to 2.0 m above the ground, so the contact stays a wall. A lip at a slope's side is not stepped on by the player either; the Safe House's 0.19 m curb (a flat top) is.
- *Does the speed stay high when the move is cancelled?* Yes, in the exe's loop too. `0x7BBF60` cancels a contact whose new centre is under 1 mm from the old one (flag `0x40000000`, the position kept) and `0x7BEC80` goes on: the pass's speed is the attempted displacement over the time left (`0x7BEC80` after `0x7BE260`), `0x7C1B30` removes the normal part, and only a reversal against the first displacement (`0x200`) zeroes it; nothing else touches the speed at the end of the frame (re-read from the decompile). The steering's measure (`0x10280C60`) reads the DYN's speed at the start of the next update, and the puppet's `+0x264` is that (`0x100539F0` → vt+`0xAC`; the follower's `vt+0x6C`, compared at `0x100A9B60` with a fifth of vt+`0x64`, the maximum). In the engine the pinned zombie's DYN speed is 2.4 to 2.6 m/s, heading (-1.6, -1.9) (the lip's top edge slopes down to the south, and the sphere never moves), with the wall report set, every frame.
- *Reproduced*, with the player standing at the interest point (-99.283, -44.466, -5.987) and the Super zombie placed east of the lip (`ZOMBI --headless --wog M04M05_FrontSwamptoFrontGates --start -99.283,-44.466,-5.987,0 --zapply SPW_SuperZombie --zplace SPW_SuperZombie,-97.1,-47.2,-6.735,180 --zombie SPW_SuperZombie`): it walks to the lip and stands at (-98.147, -46.870) for the whole 15 s run, 0.32 m from the first corner. Placed to the south (its spawn), the same zombie walks around the slope's tip at y -46.935 and up.

Nothing is changed: the route, the follower and the DYN are each mirrored with their addresses and the DYN's contact generation is the exe's to the bit. What isn't known is whether retail's inputs are the same at the lip (the margin to the corner's 0.3 m reached radius is 2 to 5 cm, and the contact's exact height and the tilt of the lip's edge decide how the sphere settles), so the stall stays a retail check. Retail check: in the Front Swamp / Front Gates state, stand at the bank (-97, -47) and watch whether the Super zombie of the front walks up to the walkway behind the low wall or stands against it.

## 6. Navigation and movement

### 6.1 `navigation::Interface` [V]

The DLL's global `0x1039A0BC` (from `rabbids_Library_start`, `0x1000C584`); the exe's `navigation::Implementation` (constructor `0xB99A30`, vtable `0xD1242C`), over **Pilot 3.18.01** (the exe's strings `0xD21800`..). Methods the DLL calls (and no others):

| Slot | Exe | Signature: what | DLL users |
|---|---|---|---|
| +`0xC` | `0xB9C500` | `path* ()`: a new path object (`0x5C` bytes, vtable `0xD1964C`) | 13 sites |
| +`0x10` | `0xB9A580` | `bool (const descriptor*)`: create a link from a descriptor (`0x68` bytes: u64 id, kind, type, one-way, u8 layer, two ends of {surface, position, position2, normal}; → Pilot vt+`0x7C`) | `Crossable_Gen` `0x1014BAA0` |
| +`0x18` | `0xB9D4C0` | `bool (u64 id)`: remove a link | `0x1014BF20` |
| +`0x1C` | `0xB9C380` | `bool (u64 id, info*)`: a link's info (`0x1C` bytes): id, the Pilot link's +`0x18`, type (+`0xC`), its +`0x25` bit 0, enabled (+`0x14`), layer (byte +`0x18`, 0xFF none) | the path follower, `Crossable_Gen` |
| +`0x20` | `0xB9AEB0` | `bool (u64 id, bool)`: enable a link (its state's bit 0) | `Crossable_Gen` |
| +`0x28` / +`0x2C` | `0xB9D600` / `0xB9C580` | `bool (u64 id, u16)` / `bool (u64 id, u16*)`: set / get the link state's high 16 bits | `Crossable_Gen`, the follower |
| +`0x34` | `0xB9B7F0` | `u64 ()`: the next link id (from 1; a u32 counter, zero-extended) | `Crossable_Gen`'s constructor |

**The path object** (`0x5C` bytes, constructor `0xBC3DE0`, vtable `0xD1964C`): +0 release (`0xBC5380`), **+8 compute(request) → 0 for a complete path** (`0xBC4820`; 1 none, or a partial one with the request's partial flag; 3 / 4 the start / destination not on a navmesh; 7 out of nodes), +`0x18` the length (f32), +`0x1C` has a path (bool), +`0x20` / +`0x24` first / next point (into a point, bool), +`0x28` the count, +`0x2C` point i (bool), +`0x30` project a position onto the navmesh (projection request, out vec3; bool). Compute is **synchronous**: the request is turned into Pilot's (`0xBC4D90`), the Pathfinder (`DAT_00DF8318`) vt+0 (`0x4166F0`) locates both ends (`0x416900`), runs its A\* over the navmesh triangles (`AStarWithFanning`, `0x418FB0`), and pulls the corridor's corners into the points (`0x4142C0`); the last path's first and last triangles are the next request's hints. [../formats/nav.md](../formats/nav.md) 3.2 to 3.5 has all of it. Pilot's asynchronous request exists but nothing reaches it.

**The request** (`0x58` bytes, constructor `0x10093AF0`, vtable `0x10324758`): `+4` start (the actor's position), `+0x1C` destination, `+0x10` / `+0x28` up (0, 0, 1: the ends are searched for down from 1 m above to 2 m below), `+0x34` Pilot's `Radius`, how far off the navmesh an end may be (5 by default, 0.5 from the behaviours), `+0x38` the surface (1, against the meshes' kind), `+0x3C` the area mask (the actor's vt+`0xF4`) the triangles' mask byte must share, **`+0x3D` the layer = `m_PathFindLayer`** (`Actor+0x220`: 0, the zombies' "ZombieBasic"), `+0x3E` "partial": with no path, one to the reached triangle nearest the goal, `+0x40` / `+0x44` the navlink types the path may use (vt+`0xF0` | 1), `+0x48` the link state bits a link needs, `+0x50` / `+0x54` cost entries: the path behaviour adds {any link, state bit 8, cost 1000} and {any link, state bit 4, cost 1000}, which **never apply**: the request's vt+4 (`0x1000B910`) tells the exe not to build a filter from them ([../known-bugs.md](../known-bugs.md) #44) [V].

**A point** (`0x38` bytes kept by the DLL, filled by `0xBC40E0`): the position, the up (0, 0, 1; turned by a moving navmesh's frame), the navmesh's kind (+`0x18`, 1), "a link point" (+`0x1C`), the link's side (+`0x20`), **the link's client id** (+`0x28`: the `Crossable_Gen`'s), its index (+`0x30`), whether the navmesh rides no actor (+`0x34`) [V].

**The projection request** (`0x24` bytes, `0x100A6BC0`): the position, the up (0, 0, 1), the surface (callers −1), the area mask (0xFF), the layer, the radius (5) [V]. The engine's interface is `engine/src/Abi/Navigation.h` (implementation `engine/src/LyN/Navigation`, over `engine/src/LyN/Pilot`).

The navmesh data, layers and which file a level state keeps: [../formats/nav.md](../formats/nav.md). In the Safe House states it's `5111458B`'s layer 0 (3,216 triangles over the room, the hub and the subway).

### 6.2 Links: `rabbids::Crossable_Gen` (`0x1014CA40`, `0x108` bytes; 1,019 in the data) [V]

Fields: `m_NavLink_Type` (`+0x30`), `m_NavLink_IsUniDirectional` (`+0x34`), `m_NavLink_LayerVal` (`+0x38`: 0 the zombies' layer, 7 the sound layer), `m_NavLink_Surface` (`+0x3C`, one per end), `m_NavLink_CanEditDistance` (`+0x44`), `m_NavLink_Distance` (`+0x48`), `m_NavLink_CrossOverHorizon` (`+0x4C`), `m_NavLink_InvertDirection` (`+0x4D`), `m_NavLink_Enable` (`+0x4E`). Run time: `+0x50` the client id (vt+`0x34`), `+0x102` the state flags, `+0x104` the object crossing it.

**Building** (`0x1014BAA0`, at the start `0x1014C8F0` unless it's built, and again on each change of type `0x1014BA20`, one-way flag `0x1014C760` or place `0x1014C120`): the old link removed (`0x1014BF20`); p = the object's position, dir = its right axis (its sight with `m_NavLink_CrossOverHorizon`), or a door's place and sight; h = dir × `m_NavLink_Distance`, or dir itself unless `m_NavLink_CanEditDistance` or the sound layer (7); the ends p ∓ h (swapped by `m_NavLink_InvertDirection`), each snapped to the ground by a ray from 1 m above down to 100 m below (`0x1014C220`: world 0, query mask 2; the point itself without a hit); the descriptor {id, kind 0, type, one-way, layer, two ends {surface, position, normal (0, 0, 1)}} to vt+`0x10`; once made, vt+`0x20`(`m_NavLink_Enable`) and the link registered by its client id (`0x1014C1B0`, which the path follower reads, `0x1014C170`). Pilot's side ([../formats/nav.md](../formats/nav.md) 3.7): both ends located on the link's layer or nothing is made ("Source not found"). The reset (`0x1014C970`) removes it and clears the object's control bit `0x40000`.

**Switched by its object's apply** [V]: the start (`0x1014C8F0`) hooks `ApplyOn_CB` and `ApplyOff_CB` on its own AI modifier's apply events (`0x14FFFF` / `0x15FFFF`, `0x1000B280`). `ApplyOff_CB` (`0x1014B560` → `0x1014B9F0`) removes the link; `ApplyOn_CB` (`0x1014B590` → `0x1014BA00`) builds it unless it's built. 52 shipped links start unapplied (control `0xC51`) and exist only once a script applies their object. The Circus arena (M14, `MBrkLnCh_Topo_LD`) works this way: `SEQ_ActivateAllNavlinks` (`53D0624A`, applied at load, `Test_PivotInBV` on its own zone with `m_state` 2) applies the arena's 23 links when the player is in the arena, among them the four one-way drops (type 8) of the raised spawn rooms: `CrossableGen_Generic($53D)` and `_12` (the central room at z 6, (92, 11.2 / 13.1) down to z 0.05) and `_0` / `_1` (the side rooms at z 4, behind the metal plates `AI_Mover_Grilles_ZombiHauts_*_Down` lowers). The same sequencer switches the four arena doors off and on again, which rebuilds their links. `SEQSAV_ActNavLinks` / `SEQSAV_DesactNavLinks` apply and unapply the five type-1 links `_36`..`_40` by the final cage.

**After a death in the arena** [V]: the rebirth keeps the level state, so the worlds are re-initialised, not loaded (`WOR_Reinit`, [flow/streaming.md](flow/streaming.md)). The object's init (`0x632250`) puts every link's object back at its file's apply bit (off) and its modifiers' init runs: the link's reset removes it. The AI modifier's init (`0x7032B0`) begins with the modifier's own (`0x63EBC0`): its apply flag back at the file's. So `SEQ_ActivateAllNavlinks`, which switched its own AI modifier off when its sequences completed (`0x10248A70`, [flow/scripts.md](flow/scripts.md) 3), runs again and applies the links again. Until 2026-11-09 the host left an AI modifier's apply flag as the last life left it: the sequencer stayed off after the rebirth, no drop link existed, and the wave zombies of the raised rooms (the armoured `Church_7` / `Church_8` in the side rooms; `Church_5`, `Church_5($53D)`, `Church_Explosif_0` / `_1`, `Final($53D)_0` / `_1` in the central room) had no path out: in the headless replay the side rooms' two stayed in their rooms for good, and the central room's left only by walking off its edge toward the player, with no drop action. The wave sequencers (`Test_SpawnerTemplateStatusGet`) wait for every one of them. `circus_drop_rooms` (`tools/check_circus_drop.py`) covers the first visit and the rebirth.

**A door's link** ([../gpe/doors.md](../gpe/doors.md) 11.5): the door's init (`0x101574C0`) writes the type `0x200` directly (no rebuild) and places it (`0x1014C120`) at `m_NavlinkOffset` through the door from its initial position, along its initial sight; then the door's update (`0x10156DF0`) keeps it type 1 with flag 1 while open, `0x200` with flag 2 while closed, flag 4 while the zombies are held off, and one-way while a commode holds the door (`0x1014C760`). Its sound navigation (ID 6, layer 7) is placed the same way.

**The crosser is a weak reference** [V DLL, 2026-11-12]. The object crossing a link (`+0x104`) is a handle, not a pointer: `0x1014C670` (is `o` the crosser; null asks whether nobody is), `0x1014C780` (set it, bit 8 of the state flags with it) and `0x1014BA40` all read it as valid only while the object lives (the handle's count above 0 and an object in it), and an invalid handle counts as nobody. So a zombie destroyed while it holds a link lets the link go with it, whatever its behaviour did. The host kept a bare pointer: an **explosive zombie** shot on its drop link (it explodes and its object is destroyed on the spot, its spawner reporting it gone 18 frames later) left the link claimed for good, the link keeping it as its crosser; the later zombies of that room walked up to the link point, were refused (`claim`, 6.3: the path fails), idled and tried again, in a circle at the ledge, and the same came from a player's death in the arena while a zombie held a link (`WOR_Reinit` destroys the zombies and the links are rebuilt, the pointer dangling). Since 2026-11-12 `Crossable_Gen` holds the crosser's `OBJ_ObjRefGet` reference and resolves it each time (`circus_drop_rooms`: the third wave after the second wave is killed on its links, and after a death while it crosses). A zombie that walks off a ledge without a link (pushed, staggered) falls as any uncommanded fall (Uncommanded falls, 4.4): no `NAVLINK_*` action plays, and the generic fall and landing do.

**State flags** (vt+`0x28`): the door's 1 open / 2 closed / 4 the zombies held off (`+0x688`, [../gpe/doors.md](../gpe/doors.md) 11.5), bit 8 while a zombie crosses it (`0x1014C780`).

**Types** (single bits; the survey of the data's names) [V data; meanings I]: 1 default, 2 an obstacle 1 m (vault), 4 climb 1 m, 8 drop down, **`0x10` / `0x20` ladders** [V: their actions are the kit's `LADDER_ENTER_CLIMB_UP` / `LADDER_EXIT_CLIMB_UP`, below], `0x40` / `0x80` other climbs, **`0x200` a door** (every door's link at run time). The data's `Crossable_Gen` instances (`.reflx` survey, 2026-10-07): on the zombies' layer 0, 325 drops (8), 81 obstacles (2), 66 climbs (4), 34 of `0x80`, 10 of `0x40`, **39 ladders (`0x20`)** (`CrossableGen_Generic3m`, `_4m_trap`, `Generic4mFoldUpOnly`, `Generic6m`, `Generic6m_Trap`…) and 203 of the class's default type; on the sound layer 7, 153 doors' and a few others.

**Ladders** [V code and data]: only an **evolved** or **super** zombie offers the ladder types with its path requests (`0x100975C0`: `0x10` and `0x20` added when `+0xD25` (`m_Evolved`) or `+0xD24` (`m_SuperZombie`); evolved also sets speed category 3, so it runs from the start, 4.5): 88 spawners have `m_Evolved`, 12 `m_SuperZombie`; the campaign's other zombies never path over a ladder. Every ladder link carries a **NET** (its object's class-5 modifier, `.net`, 42 files: a node list, each node an object, with its directed links; the Safe House's has two nodes, `GPE_Ladder_4m($DAD)` and the link's own object). At its build (`0x1014BAA0`) the `Crossable_Gen` lists the nodes whose object has custom bit 1 (or all of them, with fewer than 3) at the nearer end (`+0xCC` / `+0xDC`, by `NET_NodeGetPos`); at a ladder's point the follower asks `0x1014C3D0` for the node path between the two ends' first nodes (`NET_ShortPathDijkstra`, exe `0x7E4250` → `0x7E5B90`, then `NET_NodeGetObj`) into `+0x2C0`, and crosses it node by node in its crossing state 4 (`0x100A7E40`: `+0x298` / `+0x2A0` the current and next nodes' objects; step 1 when the next node is higher, the link's action `0x1EA` `LADDER_ENTER_CLIMB_UP`; between nodes the steps 5 / 7 have no action; at the end step 3 `0x1EB` `LADDER_EXIT_CLIMB_UP` when it ends higher, 4 none), the puppet in category 3 (its compass rose's ladder locomotion `0x20059`, `LADDER_MOVE_CLIMB_UP` 0x1EC; the steering's climbing GoTo `0x10281FF0`), and the follow fails while the link is disabled (`0x100A9B60`'s category-3 branch). `0x100A8BA0` shifts the NET go-to by the current action's `ACT_MBFinalPosGet` to account for entry and exit root motion. The kit has no climb-down action and the data's ladder links are one-way, so zombies climb ladders up only. The Safe House has one in the subway's level state: `CrossableGen_Generic($DAD)` at (−38.48, −35.52, 64.92) (`MSafeHouse_Topo_LD`), a 4 m ladder from the navmesh at z 61 up to z 65 west of it; no evolved or super zombie spawns there at load (its super zombie's spawner, `LD_Spawner_Scripted_SUPER_ZOMBIE`, waits for a script). The engine now loads the NET class-5 modifier, exposes the four `NET_*` natives at the traced AI-table indices and follows the two-node ladder through crossing state 4. The 39 shipped ladder NETs all have two nodes and one directed route. The three larger NETs are not traversed until the exe's A* is ported (deviations.md T72).

**Checks, Safe House ladder** (`tools/regress.sh`): `zombie_ladder_evolved` places an evolved `Roaming_00` at (−38.48, −35.52, 61), with the player above. Its path takes the link, crossing state 4 plays actions 490, 492 and 491, and it reaches the upper floor around z 65.7. `zombie_ladder_plain` uses the same placement without `m_Evolved`: it stays below z 61 and never enters state 4. `zombie_ladder_mid` draws the evolved zombie halfway up at frame 400 in the albedo diagnostic view, with the ladder and pose visible. The `--zevolved` / `--play-zevolved` switches change only the named spawner's `m_Evolved` before it spawns (tools only). The exit animation's root motion lifts the zombie above the upper floor temporarily before it settles; the action's final position is 1.913 m up in the shipped kit. A retail view of that settling is still useful if its exact timing matters.

**In the path**: the actor offers its link types with each request (vt+`0xF0` `0x10255110`, the OR of its list `+0x284`: a zombie's 1, 2, 4, 8, `0x40`, `0x80` and `0x200`, with `0x10` and `0x20` only for an evolved or super zombie, `0x100975C0`) and its area mask (vt+`0xF4`, `0xFF`); Pilot searches the links of those types ([../formats/nav.md](../formats/nav.md) 3.7), a one-way link from its first end to its second only. A link is two points: its near end, a link point carrying the `Crossable_Gen`'s client id (6.1), and its far end, a plain point.

**Crossing** (the path behaviours `0x11` go-to and `0x1D` chase, their base `0x100A68F0`; `Rabbids/Behaviours/Zombies/ZombiePathMoveLinks.cpp`):

```
advance (0x100A7E40), leaving the current point:
    a link point: claimed (0x100A8720) or failed (state 2); then crossed (below)
    else (or walked on): the next point taken; a new current point that starts a link (0x100A77A0):
        type 1, or a door whose state has bit 0 (open): walked on as a plain point, and skipped when the
            way in runs along the link (the previous point within 0.5 m of its line)
        another: a link to cross once reached (+0x2BC)
claim (0x100A8720): the link of the point's client id (0x1014C170); its object (+0x2A8), its door (the
    object's rabbids::Door, +0x2B0); refused when the door holds the zombies off (+0x688) or another
    object crosses it; else the actor is its crosser (0x1014C780: state bit 8). Within 3 m of the
    point the follow claims it too (a refusal fails the path), and its approach blend there isn't
    scaled by 0.7 as at a plain point
reaching a link point: within the radius and also facing the link's way within 0.5° (vt+0xEC,
    0x102566B0); the command's sight there is the link's way in the plane (0x100A75A0)
crossed: the link's info (vt+0x1C) and, a door, its state (vt+0x2C):
    walked on (above): nothing
    0x200, a closed door: the door's steps (0x100A7C70), crossing state 5, the bash
    2, 4, 8, 0x40, 0x80: the type's steps, crossing state 3, the puppet climbing (category 3, vt+0x120)
    others (0x10, 0x20: 0x100A7780 leaves them out): nothing
the steps (0x100A7C70): from the current step, the first the actor has an action for (vt+0xF8), played
    (0x1025BF60); the crossing flags (0x102559D0: the first while an action plays, the second unless
    it's a door's step 0 or 1) hold the engage state's update off (4.4)
state 3 (0x100A9860): when the step's action has ended, or ended early (vt+0xFC 0x1009AF80: custom
    flag 8, signal list 1008 live and on the ground: a fall that has landed), the next step; none
    left: the path asked for again from where the zombie is
state 5, the bash (0x100A9900): the door's needed damage (0x10152ED0, its locks') read; while the door
    holds: the door's opener position set to the zombie's (+0x64C), its hits taken (0x101524B0: the
    rate × dt, the rate m_Evolve_DoorBreakCoeff for an evolved zombie else 1, vt+0xE4 0x100967B0;
    the hit window: the puppet's signal list 1001), DOOR_LOOP_2 once the damage is past
    m_breaking1PartTime and the locks' strength; failed (state 2) without a path or when the door
    holds the zombies off; once it gave way (broken, open or hidden): DOOR_LOOP_END played to its
    end, then the path asked for again
the exit and every new request let the link go (0x100A7D10)
```

**The actions** (vt+`0xF8` `0x10096F80` → `0x10097020`; 7.2's kit, `Rabbids/Bunnies/BunnyActor/BunnyActorLoot.cpp`): a door `0x20F`, `0x210`, `0x211` (`DOOR_LOOP_1`, `_2`, `_END`) for steps 0, 1, 2; an obstacle (2) or a window (`0x40`): up `0x1EE`+v (`0x1F2`+v for `0x40`; v a random 0..3 drawn at step 0), fall `0x1F6`+v, landing `0x1FA`+v; a climb (4, `0x80`): `0x1FE` (`0x1FF`), one step; a drop (8): enter `0x204`+v (v 0..2), fall `0x200`+v, landing `0x203`, or, crawling (category 4), `0x275`, `0x272`, `0x274` (`0x273` with a leg missing); `0x10` / `0x20`: `0x1EA` at step 1, `0x1EB` at step 3. While it climbs (category 3, from the crossing's start until the path move exits) the steering turns gravity and the feet sphere off, unless signal list 1008 is live (the fall's landing: `0x1027FB50`), so the climb's root motion carries the zombie over; the follow fails a climb whose current link is a disabled `0x10` / `0x20`.

**Checks** (the subway's roamer made omniscient, `ZOMBI --headless --omniscient`, regression cases `zombie_vault`, `zombie_door_bash`, `subway_vault`, `subway_door_bash`): from (−10.5, −1.5) behind the ticket hall's counter, the zombie runs at the counter's link 37 (type 2, (−5.35, −1.52) to (−7.35, −1.52)), turns to face it and climbs (category 3) with the variants the generator draws: `0x1EF` (up, 8.12 s, its 1.33 s: onto the counter at z 56.5), `0x1F7` (fall, 9.45 s) and `0x1FB` (landing, 10.38 s, back at z 55.46), then attacks (11.35 s); before gore package 3 moved the random sequences it drew `0x1F0` (8.12 s), `0x1F8` (9.58 s: its 3.7 s cut short at the landing, 12.25 s, by vt+`0xFC`) and `0x1FC` (1.8 s), and attacked at 14.08 s. From (−11, −14.28) in the bathroom behind `GPE_Door_WoodSafehouse($DAD)_0`, it comes round to the door and bashes it: `DOOR_LOOP_1` (26.03 s) with Boom and Shake at each hit (26.57 s, 27.58 s) and its voices, `DOOR_LOOP_2` past the first part (28.55 s) with Crac at its hits, and at 29.57 s the door bursts open away from it (Explo, the swing at 3° a frame, Open_Stop at 90°) as `DOOR_LOOP_END` plays; it walks in and attacks (32.37 s) (2.5 s earlier than before gore package 3 moved the random sequences, the bash itself as long); the door shakes 1 cm (slight) to 5 cm (heavy) along its sight. A metal or locked door only booms: past 7 s of hits the zombies give up on it for 10 s (`+0x688`), and the zombie's path fails there.

### 6.3 Following a path [V]

The path-move behaviours (base `0x100A68F0`: enter `0x100A77E0`, update `0x100A7970`, exit `0x100A78A0`; `0x11` and the chase `0x1D`):

```
request (0x100A6E50, on enter and on each recompute):
    start = the actor's position; destination = the command's target (a point, or the entity's position)
    layer = m_PathFindLayer; radius 0.5; the two cost entries
    compute; with no complete path: again with radius = the full distance and "partial" set
    no path at all: walk straight at the destination
    the first points taken; points nearer than 0.3 m to the previous one skipped (non-link); a link point
        claimed and crossed (6.2)
each frame (0x100A7970):
    the command (0x100A8BA0): go to the current waypoint within 0.3 m (0.05 near a link; the last point: 0.01,
        arriving at speed 0) at the behaviour's speed (a factor 1 of the maximum); the sight = the halfway
        blend of the current and next segments' directions (toward the target with m_IsAlwaysLookingAtTarget)
    follow (0x100A9B60): reached (0x102564B0) = within the radius, or past the bisector plane at the waypoint
        (at a link: also facing its way) → next point, a link (6.2), done, or (a partial path) failed
    crossing a link: its states 3 / 5 run instead (6.2)
    stuck: += dt while the speed is under 0.2 × the maximum (or pushed by an actor right ahead), else −= dt;
        both avoidance rays hitting a wall in front → failed; stuck over 2 s → aborted
    recompute after 1 s with the target moved beyond the arrival radius from the requested destination
        (or while stuck)
    submit the command
```

**`m_PathFindRecomputeCoef`** (`Rejoin_PathFindComputing.crv`, x 1..30 m → 0.3..8) is evaluated there and its result thrown away (`0x100AA0C2`: `fstp st(0)`), so the recompute is a fixed 1 s; only another follower (`0x100C3790`, vtable `0x103271F4`) uses it (known-bugs.md #42) [V].

Between frames the command reaches the puppet's target as the player's does (`0x1025B880`, `0x1025B300`; [../player.md](../player.md)).

### 6.4 The body's movement [V]

`BunnyPuppet`'s movement step (vt+`0x6C` `0x1008DA80`, in its AI update):

```
push = the soft collision's push (0x10012D00) × the max speed, when its zone overlaps another (6.5)
avoid = (1 − command blend) × ObstacleAvoidance(dt, |target − pos|, …) when the DYN's sphere 0 is on (6.5)
s = the compass rose's speed (the locomotion action's, 7.4); if s > 0: the current mode's STEERING_SPEED_MAX_* = s (0x1027E570)
Steering::update(dt, push, avoid)                         // 0x1027F580
P+0x264 = the measured speed
```

`Steering::update` (the player's class, `0x10282F80`; the zombie exercises more of it):
1. The five `CruisingSpeedVariation` blocks tick (`0x102824B0`): timer, a random coefficient in [`CoeffMin`, `CoeffMax`] and a sine of random period; the zombie's normal and run blocks have a `RotationAngleMaxCurve` (`RotationAngleMaxByDistance.crv`: 0 → 0, 4.64 s → 0.18 rad, 30 s → 0.40 rad).
2. Measure (`0x10280C60`, as the player) and a 0.5 s **disturbance timer** (`+0x230`) whenever pushed, off the commanded speed by 0.05, or against a wall.
3. With a command: the **wobble** (`0x10282610`): the target and its sight turned about Z by `curve(|d| / max speed) × sin × 1/√max + avoid` (so the avoidance reaches the steering only through it, and a puppet without the curve, the player, ignores it); then **GoTo** (`0x10280FE0`) with the **Bezier branch** (`m_bSteering_UseBezier`, on for zombies):

   ```
   if dist > 0.3 × max speed:
       tc = BezierTangentCurrentPointCurve(dist) (else min(dist/2, 2)) × ForwardSpeedCurve(dot(d/dist, heading))
            (0 while disturbed); td = BezierTangentDestinationPointCurve(dist)
       P0 = pos, P1 = P0 + heading × tc, P2 = target − target.sight × td, P3 = target
       the point and tangent at t = max speed × dt / dist (de Casteljau, 0x10011120)
       direction = target.sight = normalize(tangent)
   then the player's GoTo with that direction (the speed profile still on |d|)
   ```

   So a zombie walks a cubic curve from its heading to each waypoint and arrives along the path. Without a command the speed decays.
4. The soft collision's push added (unless category 3); the strafe clamp (max speed × `m_StrafeSpeedCurve`(dot(direction, sight))); the error correction (as the player).

Then the action kit applies and `Callback_AfterAnim_Update` runs the **root motion** (`0x10280320`): `BunnyPuppet`'s vt+`0x118` adds `0x16000` to the action's custom flags while the puppet has a command (not on a ladder), so the horizontal direction (`0x2000`) and speed (`0x4000`) come from the magic box's move of the **action node** (vt+`0x11C`: `ACT_NodeMBMoveGet` on the root node through the compass rose, crossfades included), blended with the steering's own speed by the command's weight (`+0x1C4` → `+0x44`, the command's `+0xC0`: the steering keeps that share; the path following writes it, `0x100A9B60`: 1 − (d − 1)/2 kept to 0..1 within 3 m of a go-to's target or of the next waypoint (× 0.7 for a waypoint that isn't a link's start, which is claimed first), when no other enemy is nearer to it; else 0), so near waypoints the steering's speed, capped at the category's maximum below, takes most of the move; hits, deaths, turns and detections (custom flags `0x7000`) move by the magic box too. Then the push into the DYN (`0x1027FB50`, the player's [../formats/physics.md](../formats/physics.md) 2.6): friction (10, 10, 1), min speed and traction 0.1, max step 0.3, the wall cosine of 47° (0.682, over the file's 0.6971), gravity × `SlopeGravityCurve`(the slope / 47°) (no gravity on slopes of about 12° to 43° unless walking downhill), sphere 1 (the head, walls only) enabled except in the special states and the puppet's categories 7 (crouched) and 4 (crawling) (a `rabbids::BunnyPuppet`'s, the steering's `+0x23E` from its class test at init, `0x102827D0`), so a crawler goes under what its head would hit; no ground snap (`+0x23C` is the first-person puppet's). Then the DYN applies, and `Callback_AfterDyna_Update` (`0x100D0200`) turns the body toward the target's sight at the sight steering's rates (`SIGHT_SPEED_MAX` 4 × `SightSpeedMaxCurve`).

**The maximum speed** (`0x1027E370`, vt+`0xA4`) is the puppet's category's (`0x102720B0` on the steering's `+0x1B0`, as `0x1027E010` picks the block whose variation coefficient applies): 3 → `_WALL_CLIMBING`, 4 → `_CRAWLING`, 5 → `_AIMING` (× the playable actor's weapon's `m_AimMoveCoef`), else `_RUN` when running, else `_NORMAL`; × the coefficient and the scale. The compass rose's write goes to the same block, so a crawler's maximum is the crawl's track-list speed (`MOVEMENT_CRAWL_V1_N` 0.498 m/s), a walker's its walk's. (Until 2026-10-07 the engine took the block from a mode nothing set: every zombie's maximum was its walk's, and the aimed walk was the walk's 3 m/s.)

**The steering values** (the live body's, `38D0262C`): `STEERING_SPEED_MAX_NORMAL` / `_RUN` 1.0 (overwritten by the compass rose), `_CRAWLING` 0.8, `_WALL_CLIMBING` 1.0, `_AIMING` 2; accel 8, decel 10 m/s²; curves `BezierTangentCurrentPointCurve` (0 → 0, 3 → 1, 16 → 3 m), `BezierTangentDestinationPointCurve` (0 → 0, 3 → 1.5 m), `m_ForwardSpeedCurve` `speedcoef_by_dot_Zombie` (−1 → 0.1, 0.863 → 0.107, 1 → 1), `m_StrafeSpeedCurve` (−1 → 0.40, 0 → 0.50, 1 → 1), `SightSpeedMaxCurve` (0 → 0, 1.27 → 3.83, 2 → 3.85), `SlopeGravityCurve` (0 → 1, 0.247 → 0, 0.913 → 0, 1 → 1); speed variation timers 6..6 s (normal) and 4..6 s (run), coefficients 1..1.

### 6.5 The other actors and the walls [V]

- **`rabbids::ObstacleAvoidance`** (`P+0x52C`, `0x1026FF60`; compute `0x1026FAE0`): range = clamp(|target − pos|, 1.1 × 1.5, 5); every `rabbids::Actor` of the entity manager within it, and two rays (left and right of 0.5 m above the feet, ± `m_StaticGeometryRaycastOffset` 0.5 m sideways, along the sight × range, mask `0x1002`, read a frame late) each add, when in front (|a| < π/2, a = atan2 in the puppet's frame), `w × (π/2 − |a|) × sign(a)` with w = `AvoidanceCoeffByDistance`(distance) (1 up to 1.5 m, 0.5 at 2.5, 0 at 5) × clamp(1 − k·sign(a), 0.2, 1); the result is the weighted mean, the wobble's extra yaw. Without a curve (the class default) nothing is added. An obstacle on the left (a > 0) gives a positive yaw, which the wobble's turn about Z (`0x10301500`) applies clockwise: the target turns away from it [V].
- **`sharedLib::SoftCol`** (`P+0x508`; `0x10012D00`): the zones overlapping the puppet's (`ZDE_OverlapSnPBvBvGetAllMdf`), except those with the excluded bits (bit 4 excluded while it moves by root motion): each pushes it away horizontally by `SoftCol_SpeedByPenetrationRatio`((d − its size) / mine) (1.5 at contact), the total clamped to 1.5; × the max speed it's added to the velocity (6.4) and keeps the disturbance timer up. The zone is bound at init (`0x100130E0`: `OBJ_MDFGetByID(object, 0x13, 0xB)`, its custom bits set to `i_CBits`, layer 3); the overlap takes zones of ID 11 only (filters `(0x10001, 0x13)`, `(0x90001, 0xB)`), so the player's zone (the first-person puppet's, `+0x548`, the same class) and every zombie's push each other: the DYN plays no part ([../formats/physics.md](../formats/physics.md), What this means for the player). A zone with custom bit 8 within 45° in front makes the push straight up (2) instead. The player's interactions exclude bits 6 while they run (crouch-in, slide, obstacle, templates, commodes: vt+`0xE0` → `0x100130C0`). **A dead body pushes no one**: the death behaviour (behaviour 2, 4.4) switches its puppet's soft collision off in its enter and again every update (`0x10012C80(0)`: `MDF_ControlApplySet` on the zone, whose vt+`0x9C` takes its body out of the Zde world, `0x752A30` → `0x75CA50`; then `0x10012CC0(8, 0)`, custom bit 8), so the overlaps no longer find it [V]. The DYN ignores characters (formats/physics.md 2.3), so nothing else collides with a body.
- **The soft collision by the zombie's state** [V: every caller of `0x10012C80` (apply), `0x10012CC0` (bits) and `0x100130C0` (excluded bits)]: the zone is switched only by the death (off in its enter, then off and bit 8 every frame), the decay (behaviour 3, `0x10262B30`: every zone of class `0x13` off, and the MOTION bodies' collisions), the revive (behaviour 1, `0x102639D0`: back on, bit 8 and the excluded bits cleared), the finishing blow's begin (off: the frozen zombie is walked into, [melee.md](melee.md) 6), a special zombie's behaviour (`0x100A5FE0`, off after its generic `0x8002F`) and the grabs (bits 6 excluded on both sides while they run); the movement step excludes bit 4 by the command's blend (6.4). So a living zombie pushes the player and is pushed in every other state: standing, chasing, attacking (the punch also stops its root motion once its zone meets the player's bit 2), staggered, crawling, lying after a knock-down, limp in its ragdoll, getting up, sleeping. The zone is the 0.5 m sphere half a metre above the object's origin: a lying zombie's object stays where its feet were (or follows the hips once fully ragdolled), so the player bumps into that sphere, not into the body. An action with custom flag `0x800` (the sleeping poses `SLEEPING_*`, `0x8820`) takes no push itself (the steering's `0x1027F950`), so the player slides off a sleeper and the sleeper doesn't budge. A dead body, the subway's scripted ones included, has no zone: the player walks through it, its MOTION repulsive zone pushing the ragdoll aside ([../formats/motion.md](../formats/motion.md) 4.8). [V: the headless mode: `zombie_sleeper_walk` (the Palace sleeper, woken at 2 m, deflects the player 0.7 m sideways), `zombie_shove_lying` (the player stopped 1.05 m from a knocked-down zombie's object), `zombie_dead_body` and `player_corpse_push` (walked through).]

### 6.6 Crawling: crawl zones and a lost leg [V]

A zombie crawls (puppet category 4, the compass rose's crawl locomotion `0x20057`) where there's no room to stand or once it has lost a leg. Nothing in the brain decides it: **the puppet's default category** (vt+`0x124`, `0x10086570`: `+0xAC8` ? 0 : 4) follows a test its movement step makes every frame (`0x1008DA80`, while its actor is alive):

```
+0xAC8 = no leg cut off (0x10266E60: LeftLeg 0x060DF401 or RightLeg 0x863D09FC in the effects' cut set, CV+0x2CC)
p = the object's position, plus its sight × m_ShouldCrawl_Factor (0.5) when +0xAC8
SCR_AddFilter(0x10001, 0x13); the zones overlapping its soft collision's zone (ID 11, layer 3), at most 4
+0xAC9 = one of ID 14 (a crawl zone) contains p
+0xAC8 &= !+0xAC9
```

The path follower does the rest (`0x100A7970`): out of its default category (and not climbing) it plays the puppet's generic 1 (from standing to crawling) or 0 (back up), locked, as its crossing state 1, then follows on; the steering's push into the DYN switches the head's sphere off in categories 4 and 7 (6.4), so the crawler goes under what a standing zombie's head would hit. The get-up after a fall (behaviour `0x31`, `0x100CEF30`) picks "from a crawl" by the same default category.

- **Crawl zones**: zones of ID 14 on layer 3 (91 `.zde` in the data, 86 of them alone on their objects): the vents' `LD_ZDE_Canalisation Area` (six in `MSafeHouse_Topo_LD`, one in `SafeHouse_Common`, at (−1.46, 18.42, 55.74) over the vent north of the subway hall) and `LD_ZDE_ZombieCrouchAreaShutter` under the hub's metal shutter (−35.02, −1.21, 60.93). The zombies' navmesh (layer 0, agent height 0.95 m) passes under both. The zone pairs with the soft collision's because both are layer 3 (the Zde world pairs a zone only with zones of its own layer, [../formats/physics.md](../formats/physics.md) 3.3); the zombie's own zones (IDs 4 and 13 on layer 2, its ID-14 one on layer 1) don't pair with it.
- **A lost leg** (gore's `CUT` on a shin, [gore.md](gore.md) 5.3): the default category is 4 for good, the link types its paths may use only the default and the drops (9, `0x10097450`), a crawler's drop lands with `0x273` (`Spawn_Pipe_Roof_end_PRONE`, `0x10097020`), and a scripted phase that starts crawling (stance 4) cuts a leg off itself, the right one when the generator's next value is even (`0x100ADA60`).

Measured (the headless mode): `Roaming_00` placed at (−6, 17) and made omniscient, the player at (2, 17) east of the vent: the chase reaches the crawl zone at 2.25 s, gets down (crossing state 1, categories 7 then 4 by 3.0 s), crawls the vent's 4.66 m from 3.75 s to 13.5 s, **0.48 m/s** on average (`MOVEMENT_CRAWL_V1_N`'s own 0.498 m/s: 1.428 m per 2.867 s cycle; near the waypoints the steering's share, up to 0.7, is capped at the crawl's maximum, 6.4), and stands up past it at 13.75 s (category 28). Until 2026-10-07 the steering's maximum was the walk's 1.452 m/s in every category, so near the waypoints the crawler slid at a walk's pace: 0.80 m/s on average, through in 5.75 s, up at 9.75 s and attacking at 12.75 s (regression case `zombie_crawl_vent`). Shot in the right shin at 3.0 s (`--zpaf 0x100,150,1,1,3,1,1`, regression cases `zombie_cut_shin`, `zombie_crawl_shin`): the hit reaction knocks it down (category 21), the get-up makes it a crawler (category 4 at 4.5 s) and it crawls to the player (0.497 m/s on average, all root motion: no waypoint near enough for the steering's share; unchanged by the maximum's fix) and punches from the ground (14 s). Under the hub's shutter the zombie gets down at the zone's edge and crawls on, but the shutter is a closed door at the level's start (`PFB_GPE_MetalShutterDoor($ADD)`, its collision from 0.3 m above the floor up), so its path fails there; the game raises it with the story. Before this pass none of it ran: the crawl zones' objects (no gamecode instance) weren't in the engine's world and the Zde world paired every layer, so the 4 overlaps were the zombie's own zones; the leg test always answered "no leg missing"; and the head's sphere stayed off from the steering's init on, crawling or not (docs/deviations.md T22, T32).

## 7. The body: animation, look-at, outfit, sounds

### 7.1 `rabbids::BunnyPuppet` [V]

Fields: `Puppet` (`0x10276CF0`): `m_Weapon_AttachmentBoneIndexes`, `m_bAuthorizeRagdoll` (`+0x44`), `m_bAuthorizeForcefield`, `m_Footstep_*_SFXTemplate`, `m_Footstep_ProbabilityCurve`; `BaseEnemy_Puppet` (`0x100D07F0`): `m_Steering` `+0x2B0`, `m_CompassRose` `+0x4F4`, `m_SoftCol` `+0x508`, `m_ObstacleAvoidance` `+0x52C`, `m_CharacterVFX` `+0x5D4` (the effects and the gore: [gore.md](gore.md)), `m_bLookAt_Enabled` `+0x930` and its two curves; `BunnyPuppet`: `m_Type`, `bZombie` (1), `m_needToUsedPushedAnim`, `m_HatEjection_ImpulsionFactor`, `m_ShouldCrawl_Factor` (0.5), the Wii U pointer's scale factors. Run time: `+0xE4` the action kit, `+0x110` the root action node, **`+0x130` the stance category** (7.3), `+0x144` / `+0x145` "signal list 1001 / 1008 live", `+0x1F8` the DYN, `+0x1FC` the skeleton, `+0x200` the table, `+0x218` the generic map, `+0x21C` the current generic action, `+0x264` the speed, **`+0x944` the speed category**, `+0x94C` the hit map, `+0x950..` the look-at, `+0xA64` the pushed id (list 5005), `+0xB1C` the ragdoll MTN.

- **Init** (vt+`0x14` `0x1008E180`): the Puppet's (`0x10275DC0`: the kit, the table, the generic maps (vt+`0x144` = `0x100872F0`), the tree (vt+`0x114` = `0x100864C0`: `ACT_TreeClear`, one action node, `ACT_NodeActionSet(0)`), the sound helpers, the DYN), the look-at and caches, the steering, effects, avoidance and soft collision inits, the skeleton, the anti-penetration bone lists (Neck 0.4; hands, forearms 0.2; legs 0.3; mirrored, see **Anti-penetration** below).
- **Start** (vt+`0x18` `0x1008DEB0`): the ragdoll MTN; the target at its position; the callbacks: `Callback_AfterAnim_Update` on the action kit (id `0x2FFFF`), `Callback_AfterDyna_Update` on the DYN (`0x2FFFF`), `Callback_AfterPhysics_Update` (world event 1), `BeforeDestroy_CB`, its user-manager listener (event `0x2000`); the ragdoll's start command (`0xE`).
- **Update** (vt+`0x1C` → vt+`0x48` `0x10086160`, vt+`0x4C` `0x10086180`): vt+`0x48` a pending callback and the sound mute; vt+`0x4C` the ground timer, the movement step (6.4), the animation step (vt+`0x78` `0x1008DA20`: the action request, then the compass rose). No kit merge (zombies hold nothing).

Mirrored (stage 1, package 4; `Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.cpp`, `BaseEnemy_Puppet.cpp`): the reset (the category tree, a walk style drawn), the init (the Puppet's parts, action 0 on the node, Neck for the sounds, the steering's init with its DYN switches and its ten table draws, the skeleton, ZDE 4), the start (the target, the three callbacks, the listener, the sound helper), the update's split, the movement step's steering (its speed variations' ticks, the measure, the command or the slowing down, the clamp), the root motion and the push into the DYN after the kit, the sight steering after the DYN, the category's set (`0x100865C0`) and the generic map (`0x100872F0`, 576 adds). Not yet at the time: the compass rose, soft collision, obstacle avoidance, look-at, effects, anti-penetration, ragdoll (deviations.md T32; all but the anti-penetration since, the look-at on 2026-10-07).

### 7.2 `ZombieActionKit.ack` (`8AD01CA5`) [V data]

590 slots (0..683), **every item a single track list** (no blend trees, so no tree variables), 512 one-item actions, 71 two-item ones (turns: the turn then the walk; door and crash loops), up to 6; slot 4 names `C40130CB`, which no archive holds. Transitions: hits `(any, none, 3 frames)`, moves `(any, none, 20 frames, flag 1)` (0.333 s, the two advancing in step by ratio: [../formats/animation.md](../formats/animation.md) 3.4), turns 12, attacks 6. Item custom flags: `0x0000` locomotion, `0x0020` idles, `0x7000` hits, deaths, turns, grabs (the magic box's turn, direction and speed), `0x7010` detections (+ `0x10`, which also turns the look-at's frame), `0x6000` prepares, `0xF000` / `0xF800` / `0xF808` links, stuck, doors (+ vertical), `+0x80` variations.

| Actions | Group |
|---|---|
| 0 | `DEFAULT_EMPTY_ACTION` (`ZMB_WAIT_STD_Neutr`, 1.667 s) |
| 1–88 | `HIT_{Front,Back}_{Light,Medium,Heavy}_{LeftForeArm,RightForeArm,LeftLeg,RightLeg,Spine,Head}` (+ `_var2/3`, `_NoFall`, `_CRS`, `_Jammer`) |
| 89–116 | `HIT_CRAWL`, `HIT_KICK_*` (pushed), `HIT_Melee_{Front,Back}_Combo_01..04` |
| 120–153 | `DEATH_{Front,Back}_{Light,Heavy}_<bone>`, explode, crawl, burn |
| 160–173 | explosion impacts; `ATTACK` (`ZMB_ATK_STD_Walk_Multi`, 1.667 s), `ATTACK_CRAWL`, `IDLE_AFTER_ATTACK`, `ATTACK_LOOP` |
| 180–308 | per walk style A, B, C, E, F, G: `WAIT`, `WAIT_Aggress`, `DETECT_*`, `TURN_*`, `MOV`, `MOV_CloseRange`, `MOV_Roaming`, `MOV_Water*` |
| 310–368 | the same for `RageA`, `RageB`, `RageC` |
| 373–426 | cadavers; stand up, crawl, crouched eating, sleeping and lying poses with their hits and get-ups |
| 428–444 | electrified; `GRABBITE_ENTER`, `CRUNCH*`, `PREPARE_GRAB*`, `Interaction_FinishHim`, wolf trap |
| 450–479 | an older 8-direction move set (`MOVEMENT_NORMAL_V0/V1/V2`, unused by the compass rose); spawns; burning; crawling |
| 490–529 | ladders; `NAVLINK_*` (windows, falls, climbs); spit; scream; `DOOR_LOOP_1/2/_END` (the door bash) |
| 538–683 | the grab family (ladders, prone, crouch), `PREPARE_PUNCH`, `ATTACK_PUNCH` (+ `_var2`, `_PRONE`), the jammer, the super zombie's rush, stuck zombies, crash-door, window and pipe spawns, scripted ones, palisades and grilles |

### 7.3 Stance categories and walk styles [V `0x10276570`, `0x100865C0`]

The puppet's category (`+0x130`) is a node of a 45-entry tree (`+0x134`: {parent, random-pick, has-children}) built by the reset: 0 standing, with the **random** children 10, 11, 12, 24, 25, 26 (walk styles A, B, C, E, F, G); 13 var4; 27 Rage with random children 38, 39, 40 (RageA/B/C); 34, 35, 37 melee-combo states; 1 knocked by an explosion; 2 lying (18–23, 42, 44 poses; 29–32 cadavers); 3 ladder; 4 crawling; 5 aiming; 6 sleeping (8, 9, 14, 15 random; 16, 17, 41, 43 front, back, left, right, chair, floor, metro); 7 crouched eating (28).

Setting a category (vt+`0x120`): 13 → 0; a category with children keeps the current descendant when it's a random leaf, or takes the forced one (`+0xACC`), or draws a random child (the LCG). So **each zombie gets one walk style at reset**, kept while it stands; rage picks a Rage style. Signal list 1007 and the ragdoll commands change the category (falls → 2, …).

### 7.4 Generic actions and locomotion [V `0x100872F0`, `0x1026CD60`]

The generic map (`+0x218`, 570 entries over 42 categories) is looked up by (generic id, category), then (id & `0xFFFF0000`, category), then up the parent categories; adding an entry also takes the action's following variations (custom bit `0x80`). Main ids (for style A; each style has its own actions):

| Generic | Actions | Use |
|---|---|---|
| `0x10000` / `0x10001` | 180 `WAIT` / 181 `WAIT_Aggress` | idle / alerted |
| **`0x20058` / `0x20057` / `0x2004F`** | 196 `MOV_Roaming` / 194 `MOV` / 195 `MOV_CloseRange` | the compass rose: speed category 0 / 1 / 2 |
| `0x20050` / `0x20051`, `0x20059` | water moves, the ladder climb | |
| `0x5000000..6` / `0x6000000..5` | 182–187 detections / 188–193 turns | reactions |
| `0x200000` | 170 `ATTACK` | |
| `0x2000006` / `0x20001A` | 567 `PREPARE_PUNCH` / 569 `ATTACK_PUNCH` (+ variations) | the punch |
| `0x2000001..7`, `0x200001..` | 434–438, 538: prepare grab; grabs, bites, crunch | the grab |
| `0x400000` | 172 `IDLE_AFTER_ATTACK` | the taunt |
| `0x80001..0x80051`, `0x100001..0x100020` | hit reactions, deaths | [melee.md](melee.md) |
| `0x1000003` | 439 `Interaction_FinishHim` | the finishing blow |

A second map (`+0x94C`, `0x10086020`) keys the hit reactions by {severity 1/2/3, front/back, bone, death, variant (normal, "NoFall", "CRS", jammer)} (90 entries).

**The compass rose** (`P+0x4F4`, `0x1026CD60`, after the action request each frame): with a command, the locomotion generic = `0x20059` on a ladder (category 3), `0x20057` crawling (4), the water ones (`0x20050`, `0x20051` at close range) in deep water (`0x10273F60`: deeper than 1.2 m, [water.md](water.md) 5), else by speed category: 0 → `0x20058`, 1 → `0x20057`, 2 → `0x2004F`; when it changes it's played (`PlayGenericAction(g, 1, 1, 0)`, unless a crossfade is in progress, `ACT_CurIsBlending`) and its **speed** = `ACT_ItemSpeedGet` (the track list's `m_speed` × the item's `f32_FreqMul`, exe `0x7FB660`) goes into the steering's max speed every frame. Its registered fields are only two debug flags; the tables the reflection files carry under it are dead data.

**The speeds** (`m_speed`, m/s) [V data]:

| Style | Roaming (0) | Walk (1) | Close range (2) | Idle / alerted |
|---|---|---|---|---|
| A (10) | 196: **0.532** (4.867 s) | 194: **1.958** (1.667 s) | 195: **2.519** (2.067 s) | 180 / 181 |
| B (11) | 216: 0.484 | 214: 1.105 | 215: 1.759 | 200 / 201 |
| C (12) | 236: 0.484 | 234: 1.452 | 235: 1.851 | 220 / 221 |
| E (24) | 266: 0.532 | 264: 1.527 | 265: 1.513 | 250 / 251 |
| F (25) | 286: 0.484 | 284: 1.661 | 285: 2.123 | 270 / 271 |
| G (26) | 306: 0.532 | 304: 1.590 | 305: 1.862 | 290 / 291 |
| RageA / B / C (38–40) | 0.849 | 3.174 / 2.934 / 2.924 (rush) | 3.177 / 3.108 / 2.924 | |
| crawling (4) | | 473: 0.498 | | 471 |

**Tower prison [V, shipped M10 data; checked 2026-11-05].** `SEQ_Zombis_Geole.reflx` (`11000683`) tests the player's pivot in `LD_ZDE_Zombis_Geole` (`11000680`, centre `−214.75,−59.8,−23.05`) and applies five spawners (`Prison_000`, `001`, `003`, `005`, `Prison_Door`); its saved bypass repeats that apply list. The seated `Prison_005` starts on action 415 and wakes through normal perception (`0x10098940`, `0x100B4D90`) when approached: action 417, then the chase. No extra guessed wake trigger was added. The standing `Prison_001` has a separate placed breathing kit; its apparent silence came from scene mixes losing their distance weighting ([../formats/sound.md](../formats/sound.md), Snapshots). `tower_tomb` checks the activation, wake, breathing and death stop.

### 7.5 Signals [V `0x10271420`, `0x10086420`]

The Puppet's handling ([../formats/animation.md](../formats/animation.md) 3.6), with the lists the zombie kit has: **1001 the attack's hit window** (`P+0x144` set while any record of it exists this frame: `ATTACK` 0.300 + 0.133 s, `ATTACK_PUNCH` 0.167 + 0.200 s, the door loops, the spit, the scream, the crunch), 2000 sounds, **1002 footsteps** (type-0 ids 0/1 and 4/5 the feet, 2/3 the hands), 1007 a category change (each frame the puppet's kit action's signal is live, unless `+0x282` or the ragdoll went limp, `+0x285`: the hits' stances, the kicks', the get-ups'), 1003 a random stop timer, 1008 `P+0x145` [I: in the air], 3000 ragdoll commands (on a signal's beginning: `0x10276080` with its length, and lying for 0x33 / 0x35 / 0x3C; [melee.md](melee.md) 5.3), 4000 / 5000 effects (5000 through vt+`0x5C`: the zombie's id 1, the head's blow, `0x100861D0`), 5005 the pushed id (`P+0xA64`, BunnyPuppet's vt+`0x54` `0x10086420` with `m_needToUsedPushedAnim`; read by the actor's update, which pushes the zombies its body overlaps, `0x100953D0`: [melee.md](melee.md) 5.4).

### 7.6 The look-at, footsteps, ragdoll [V]

- **Anti-penetration** [V code, 2026-11-11] (`0x1008CD50(dt)`, the after-physics callback's first step; `Rabbids/Bunnies/BunnyPuppet/BunnyPuppetActions.cpp`, `zombie_anti_penetration`). With the DYN's flag 2 clear, each bone of a list (+0xAD0 on its feet: Neck 0.4 m, the four hand and forearm bones `0xB675F36C`, `0x75F94D30`, `0x89B93A80`, `0x7257A1AA` 0.2 m, the legs `0x060DF401`, `0x863D09FC` 0.3 m; +0xAE0 in category 7 or 4: without the legs; with flag 2 set the second list stands but no bone is measured) is taken at its horizontal offset from the object, stretched out to its radius, and scored by its dot with the direction the animation's magic box ends in (`PuppetActions` +0x124; when that is under 0.01 on every axis, by its length). The best bone over 1e-4 gives the wanted reach (its horizontal offset, its height above the object, at least 0.2 m); the reach (+0xAF0) moves toward it at 6 m/s and a ray is cast from the object's position at the reach's height along the reach (the original takes that height for the ray's world height, so above ground level the cast meets nothing: the subway is at z 55), world 0, mask `0x1002`, three hits, context 1, read a frame late. The first hit on a keyframed body gives a wanted shift (the reach times how far short of it the hit lies); the shift (+0xAFC) moves toward it at 0.5 m/s, or with a direction at the larger of 3 m/s and twice the maximum speed, and is added to the translation of the hips bone `0xDED10611`. A look; nothing reads it. Checked: `zombie_anti_penetration` (the reach moves, within 1.5 m and between 0.2 and 1.6 m high, and the shift stays zero for want of a keyframed body at that height; no shipped level puts one at the reach's height with a zombie by it, so the shift's own branch is transcribed and unreached).

- **Look-at** [V] (`0x100CF1F0`, the after-physics callback's (`0x100867A0`), after its anti-penetration and before the head's cache): `m_bLookAt_Enabled` (`+0x930`, on in the class's defaults), the head on (`0x10266DA0`: Head not in the effects' cut set) and the target's look type (`+0xB4` = the actor's `+0x14C`: its command's (`+0xC0`) look type, `+0x8C`, before the command's resolve, `0x1025B300`) 1, 2 or 3, i.e. the brain's command looks somewhere (its states look at the target, 3, or a point, 2; a behaviour that resolves its command first, the path move's, hands on a direction, 1): the weight (`+0x950`) slews toward 1 at 2/s and the target's look (`+0x8C`, a unit direction from the eye) is kept (`+0x954`); otherwise toward 0, the last look kept. While the weight isn't 0 (and the head is on):
  - **Head and neck** (`0x100CF7C0`, Head `07C159A2`, Neck `8023796D`, Spine2 `1630ABF4`): N = Neck's local × Spine2's owner matrix and H = Head's local × N (`0x10012790`); the animation's own angles of the two locals' sights (`0x102FF0C0`: A = pitchH + pitchN, B = −yawH − yawN). A frame F: the identity at H's position, slerped (`0x102FEFB0`) toward `CamBox`'s owner matrix (`9AB57F8A`, kept at `+0x9EC`) while the body's custom flags have `0x10` (the detections' items, `0x7010`), its share (`+0xA2C`, 1 from the init) slewing to 1 at 2/s, and back toward 0 after (once `+0xA30` is set). The kept look in the object's axes (`OBJ_VecGlobalToLocal`), then F's (`0x100247F0`; F's sight for a null look), gives a yaw (from the object's Y about Z) and a pitch (`0x102FF0C0`'s code; the pitch negated when |yaw| > π/2); both × the weight, the **yaw kept to ±1.5 rad and the pitch to ±1.3**, each slewed at 8/s (`+0xA34`, `+0xA38`); then the yaw × `m_LookAt_HorizontalAngleFactor`(A) (`+0x93C`, `LookAt_HorizontalAngleFactor.crv`) when it has A's sign, the pitch × `m_LookAt_VerticalAngleFactor`(B) (`+0x934`) when it has B's. **0.4 of each to the neck and 0.4 more to the head**: N turned about the object's Z by −0.4 yaw (`0x102FF2B0`, its position kept) and about its own Z by 0.4 pitch (`0x10024BE0`'s rows), H rebuilt from the turned N and turned the same way, so the head turns 0.8 of the yaw; the locals N·Spine2⁻¹ and H·N⁻¹ (`0x1005F560`) are set back (`SKL_LocalSet`) for this frame's pose (the animation writes them again next frame).
  - **Eyes** (`0x100CF3A0`, `LeftEye_FACE` `F6BB36C7` and `RightEye_FACE` `2DFB118A` under Head): the point is the head's position (vt+`0xF0`: the head's matrix cached at the previous frame's end) plus the kept look. The unit direction from the eye's world position to it (none within 1e−7) kept within 50° (π/4 × 1.1111112, `0x10300CD0`) of the Head's world sight, the eye's backward axis (−its world sight) blended toward it by the weight (`MTH_VecBlendRotate`), and the eye's world rotation (`SKL_GlobalRotationGet`) turned about (blend × backward), normalised (nothing when within 1e−4), by 0.9 × the weight × the angle from the backward axis to the clamped direction (`MTH_M44FromRotation`), set back with `SKL_GlobalRotationSet` (its local 3x3 against its parent's world matrix).
  - **The look** (vt+`0xFC`, `0x100CF040`) is the Head bone's world sight made horizontal (`SKL_GlobalSightGet`, kept at `+0x960`; its z dropped and normalised when |z| < 0.8 and a component is above 1e−4, else the object's sight): the detector's cone (5.2) and the commands' default look, so the cone follows the head, look-at included.

  Mirrored since 2026-10-07 (`Rabbids/Bunnies/BaseEnemy_Puppet.cpp`; the natives `SKL_GlobalRotationGet` / `Set` (1473, 1474, exe `0x715C70` / `0x715EA0`) and `MTH_VecBlendRotate` (812, `0xB6BE70`) added; until then the head played the animation alone and the look was the object's sight). Measured (`ZOMBI --headless --look`, the vent case below): the weight stays 0 while the brain's command has no look (the roaming, the get-down), reaches 1 in 0.5 s once the chase looks at the player, and the Head's sight in the body's space follows the player's bearing on top of the animation's sway: at a bearing of −45° the head at −33° to −48°, at −27° between −15° and −20°, at +16° between +18° and +21°; the weight falls back to 0 within 0.5 s whenever the command has no look: the get-down (2.25 s) and the get-up (13.75 s) here; in the grab scene (`zombie_grab`'s) it stays on through the detection, the prepares and the punches (look type 3, the player) and goes at the grab (behaviour `0x39`). Its regression changes: the head's position moves the scripted pafs, the shots' and rays' hits on the head by millimetres; the cone that follows the head brings the second subway roamer in sooner, which moves the random draws, so the first bat hit throws the zombie 3.6 m back (it was 2.7 m) in a longer stagger (action 109, was 106); four inputs moved to keep what they show: `zombie_finish`'s and `zombie_finish_blow`'s walk 90 frames (100), which ended in a shove; `zombie_half_head`'s last wait 120 frames (60), `zombie_in_splatter`'s held bat 40 frames (98) then the walk 75 (45) ([gore.md](gore.md) 13). Since the rays meet the render meshes (2026-10-07, deviations.md T8) the second roamer's sight line, 1 m up, meets the low wall `LT_Muret`'s render mesh at 0.93 s (it has no collision object, so the stand-in's rays used to pass it), so it no longer detects the player then: its detection voice goes, the draws move back and the first bat hit's stagger is 106 again, the zombie stopping 2.5 m back; `zombie_half_head` now waits 80 frames and `zombie_in_splatter` walks 30, to show what they did. `bat_blood_on_cam` keeps its input: its arms, bat and camera film are unchanged (the arms' region within 6 of the baseline, the film identical); only the zombie behind differs.
- **Footsteps** (list 1002, `0x102745D0`'s branch for an actor that isn't the player): the foot's bone in the world (`SKL_GlobalTranslationGet`: types 0 / 4 bone `0x58988870`, 1 / 5 `0x9B14362C`, 2 `0xB675F36C`, 3 `0x75F94D30` the hands for the crawl) and item 5 `Zmb_Bsc_Sfx_Fs_Wlk_SWITCH` (types 0, 1), `0x13` `Zmb_Bsc_Sfx_Fs_Prn_SWITCH` (2, 3) or 4 `Zmb_Bsc_Sfx_Fs_Scf_Concrete` (4, 5) of kit 0, the merged voice kit (`Zmb_Basic_Male_01.snk` holds them), on the surface under the bone (`0x10274760`, the player's); then a dust puff or splash effect (`VFX_Zombies_Generic_FootStep_Puff`, `_Water`: the normal one below material `0x12`, above `0x13` but `0x16`) with the probability `SFXProbability_Footstep.crv` of the nearest player's distance from the zombie's object (`0x102DB110`; 1 at 0 m, 0 at 30 m), a draw of the generator `DAT_1035C010` each step when the template is loaded, the effect made when the draw is at most the curve's value: the Puppet's effect spawn (`0x102728D0`, [gore.md](gore.md) 2.3) on the ground under the foot (the surface ray's hit), the identity's axes, no bone, can be destroyed [V] (made since 2026-10-01, gore.md 13 package 1). (Until 2026-10-01 the engine took the player's branch for the zombies too: items 0 and 1 of their voice bank, `ZMB_GRB_STD_Enter_Counter` and `ZMB_ACT_PRN_BoohExpire_Nurse`, a grab yell on every step.)
- **Ragdoll**: `Fixed_Part_skeleton.mtn` (11 bone-linked bodies, joints and effectors: [../formats/motion.md](../formats/motion.md) 5); commands (`0x10276080`: the `.mtn`'s effectors 50–62) from list 3000 and code, at most 5 awake ragdolls (the enemy manager's count), with `m_bAuthorizeRagdoll`; the start's command 0xE does nothing (no effector of the file may be used at spawn), and effectors 15–21 are never sent. Deaths, knock-downs, get-ups, corpses and hanged zombies use it (in the engine since MOTION package 5, [../formats/motion.md](../formats/motion.md) 5.3, 11). The other MTN (rank 0, `Fixed_Part_capsule_6.mtn`) is the zombie's repulsive zone, which pushes props and is switched off while fully ragdolled (`0x10276F90`).
- **`SoundLimit`** registers only `m_distance`: its id list stays empty and no limit applies [I]. **`AimingHelper`** is the player's aim assist's target shape; nothing in the zombie reads it.

### 7.7 The outfit [V]

- Every part is a skinned mesh (Skin v9) on **`H_M_reg_Skelet.skn`** (`05D190B2`, the player's 101 bones): the outfit's skeleton and the fixed part's both name it; `zd_dump --skin` reproduces the parts' bind pose within 2.4e-7 m.
- `Casual_Third_Z_M_Fat($38D).tbl`: group `Casual_Third_Z_M_Fat.grp` (eyes, backpack, the default head, three lower and six upper bodies), 18 shapes, each two eyes (`LeftEye_FACE`, `RightEye_FACE`), the default head on `Neck`, a lower and an upper body on `Hips` (identity offsets).
- **The random numbers.** The gamecode's generator (`DAT_1035C010`, 0x2A in `.data`, G below) is stepped 4,096 times at the library's start: its table of 2,048 floats (`DAT_10397CA0`, `(s >> 8 ^ s) × 1/131071`, T below, read at the cursor `DAT_10399CA0` from 0) is filled by `0x102FDE30` and again by `0x102FDE80`'s end. Every steering's init (`0x102827D0`) takes ten T (each speed block's variation phase × 2π and timer × its period, 10 from `0x10282C30`), the player's and every zombie's. The characters manager's reset (`0x102BD840`) reseeds G with the local time's second (`0x103019D0`: `_localtime64`'s `tm_sec`); the table's cursor is never reset, so the picks that read the table depend on every draw since the library started [V]. The weighted picks: `0x102C78B0` (the outfits) and the shapes' (`0x1027B110`) sum the weights over four lanes, `(s0 + s2) + (s1 + s3)` (addps, movhlps, shufps `0xF5`), then the rest in order, and take the first entry whose running remainder of T × the sum falls to 0.0001 (outfits) or 0 (shapes) or below; `0x102C6850` (a list's pick, `0x102BD180`) sums in order and takes the first at 0 or below; a missing or empty list returns 0 without a draw [V].

**The pick chain** of one zombie, in order (a spawner of `m_ZombieType` 0: `0x102BCBE0(actor, m_FamilySet, m_Template, −1, −1, 0)`; the special bodies, `0x102BCC80`, skip step 1 and take the same steps 2 and 3, [zombie_types.md](zombie_types.md) 2.2) [V]:

1. `0x102BCAB0`: the family `m_FamilySet[G % count]` (no weights: a family listed twice is twice as likely); its outfit manager (the characters manager's `+0xC8`, by `0x102BCEA0`'s id; **none registered, no zombie**); the outfit: `m_Template`'s id when not 0 (`0x102C7850`; that id missing, no zombie), else by weight (one T, even with a single outfit); the copy; the fixed part's modifiers (`0x102BD620`; the `BunnyPuppet`'s init: its steering's ten T); the voice (`0x102BD720`: no draw; an armored special's one G).
2. `0x1027B110(−1, −1, 0, 0, 0, 0)` (after the copy's reset, `0x1027C7F0` → `0x1026E790`: shape −1, the head, skin set, both materials, accessory and hat 0; the three colours keep the template's `m_SpawnData`, 0 in every outfit): with `m_HeadsListId`, a head from `MNG_Heads_List` (one T); the skin set and skin colour set to the arguments (0); a shape by weight (one T when there are two or more); then, with no material or colour picked yet, a variant (`0x10046D90(0, n)`: one G) and, for each of its textile variations in order: a **skin-set variation** (enum key `0x38D01994`): a material set from `MNG_Material_List` (one T) and its textile set (`MNG_TextileSet_List`, `rabbids::EnumTextileSetManager`, the manager's `+0xE8`, `0x102BD1F0` → `0x102C84E0`), whose `m_LowBodyId` becomes the lower body's material (`+0x84`) for a variation of body part 2 and whose `m_UpBodyId` the upper body's (`+0x74`) for body part 4 (`0x102FE270`); a **textile variation** (`0x38D01995`): a colour from `MNG_Color_List` (one T), the lower body's colour (`+0x8C`) for body part 2, the upper's (`+0x7C`) for 4.
3. `0x10278FD0(0, body, 0, 1)`: the table wears the shape (`TBL_SetShape`); then only when `m_ShapesTab` has as many shapes as the table (`+0x50`; every zombie outfit does but `Ch_Gen_MedOmega_Z_M_Reg_Third`, 0 against 1, which keeps the table's shape and its default head): with no material and no colour picked, each variation's colours and materials (`0x10278F60`, no draw); else the bodies' materials (`0x10279D90(+0x74, +0x84)`: for the upper then the lower body, a material with no colour yet takes one from its `MNG_Material_Definition` entry's colour list, `0x102BCE70` → `0x102BD180(3, …)`, one T each) and colours (`0x102794E0`, no draw); then the head (`MNG_Heads`, `0x102C7850`): the shape's default head (`Neck`, id 1) stops rendering, the head is copied, its skin set from its `m_DependancyId` list (one T) and the skin colour from that set's head material's colour list (one T); unless the family is `0x44` (the armored), a hair or accessory from the head's `m_HeadAccessoryList` (`MNG_Accessories_List`, one T; an entry of id 0, or an id `MNG_HeadAccessories` has no object for, leaves the head bare), linked to `Head`; the outfit's part of body part `0x40` (its hat, `m_bHasHat`) shown half the time (`0x10046D90(0, 100) < 50`: one G) when the head has no accessory list or drew id 0, hidden otherwise; the head linked to `Neck`. The application of the skin sets, materials and colours (`0x10279880`, `0x10279D90`'s, `0x102794E0`, `0x1027A0C0`: `MATANIM_CreateInstanceAnimSpec` with the `MNG_Material_Definition` entry's `.mta` on the part's visual, and the colours) is mirrored: the head and bodies use the selected materials rather than their own defaults, so a head shows its kit's selected skin (an Asian, a rotten or a doctor's face: `ChGen_Nak_Z_M_Reg_Head03_skA_HeadKit` wears `ChCom_M_Head00_Skin_AS_Z1_AsiatMale_D`, `Head00_HeadKit` `ChCom_M_Head00_Skin_Com_Z2_Rotten`) over the bodies' default Caucasian skin (`ChCom_M_Body00_Skin_CA_Z1_`), where the game gives the head and the bodies the skin set's matching pair (`0x10279880`: the set's head material on the head's part of body part 1, its upper and lower bodies' on body parts 4 and 2). Each goes on the sub-material the part definition's `m_SubTab` names (`0x1027AA10`): the skin on entry 0's (0 without one), the garment on entry 1's (none without one); the garment comes first and the first instance of a sub-material stays (`0x4EB170`), so the male traders' lower bodies, whose garment entry is 0 and which have no skin entry, show the trousers' material on sub-material 0.

There is no queue and no "not twice in a row" rule anywhere in the chain: the characters manager's only round robin is the voices' (`+0xF8`, `+0xFC`). The other callers of `0x102BCBE0` (`0x10115312`, `0x10237233`, which pass a shape and a variant) belong to classes no shipped object uses.

**The families' tables** [V data: the `EnumObjectManager`s of the `_kit_Zombie_*` worlds and their outfits' `Shape_Manager`s; *looks* are the distinct (outfit, shape, head, hair or hat) the chain can make, counting only entries of weight above 0; *with colours* multiplies in the skin sets, skin colours, material sets and textile colours, which the engine picks and applies]:

| Family (spawner value → manager) | Outfits (id, shapes, variants, heads list) | Looks | With colours |
|---|---|---|---|
| Casual (5 → 1) | 1 `Casual_Third_Z_M_Reg_TEST`, 24 shapes (6 at 0.1), 2 variants, list 1 (9 heads); 2 female, 50 shapes, 2 variants, list 12 (30 heads); 3 fat, 18 shapes, 1 variant, list 3 (one head, no hair) | 12,978 | 86 million |
| Chav (3 → 2) | 1 male, 2 shapes, list 8 (7 heads); 3 fat, 2 shapes, list 3; 2 female, 5 shapes (2, 1, 2, 1, 2), list 13 (30 heads) | 1,225 | 4.6 × 10¹¹ |
| Cop (0 → 3) | 2 female, 4 shapes, list 2 (15 heads); 1 male, 2 shapes, list 1; 3 fat, 2 shapes, list 3; no variants | 320 | 11,192 |
| Trader (2 → 5) | 1 male, 16 shapes (two at 1.4), list 1; 2 female, 2 shapes, list 2 | 1,506 | 1.7 × 10⁸ |
| **ScotGuard** (1 → 4) | 1 `ScotGuard_Third_Z_Test` only: 6 shapes, two of weight 0.001, list 8 (7 heads: 48 at 0.5, 41 at 0.1, 44 at 0) | 408 (272 with the four usual shapes) | 22,032 |
| **Military** (0x18 → 7) | 1 `Ch_Gen_Mil_Z_M_Reg_Third` only: 2 shapes, list 8 | 136 | 7,344 |
| BeefEater (0x1B → 16) | 1 Red, 2 Blue (the Palace's M06 and M15 spawners force Blue, the Tower's Red; the revisited Palace's leave it to chance), 2 shapes each, list 9 (3 heads) | 48 each | 2,592 each |
| Butler (0x1C → 17), Cook (0x1A → 18) | one outfit, 2 shapes, list 1 | 162, 180 | 8,748, 9,720 |
| OmegaGuard (0x1D → 19) | one outfit, 2 shapes (the second keeps its own head under the picked one, known-bugs.md #94), list 8 | 136 | 7,344 |
| OmegaMedic (0x1E → 20), Father (0x1F → 21) | one outfit, no head list (the default head) | 1 | 1 |
| RavenOfDee (0x22 → 56) | 1 male, 5 shapes, list 1; 2 female, 5 shapes, no head list | 410 | 21,875 |

So the guards and the soldiers really have one uniform each, two bodies (the ScotGuard four), seven heads and their hair or hat: their variety in the original is mostly the skin sets (list 4: six head skins, four Caucasian, one African and one Asian, `ChCom_M_Head0n_Skin_CA` / `_AF` / `_AS`, each with its body skin) and skin tints, which the engine now applies (the live visual check above). The special bodies: only the armored's outfit has a heads list (8), so it takes a head and no hair; the others keep their default head [V data].

**Per level.** A level state loads one zombie kit, `_kit_ZombiePuppet_<area>.wog` (through its common wog: `SafeHouse_Common`, `Buckingham_CommonFront`, …), and only that kit's managers register, so a family without its kit there makes no zombie (step 1) [V data, `0x102BD3A0`]: the Safe House has Casual, Chav and Trader; Victoria Memorial (Buckingham's front) Casual, Chav, Cop, Military, ScotGuard, Trader; the Palace BeefEater, Butler, Cook, Cop, Military, OmegaMedic, ScotGuard, Trader; its bunker Butler, Cook, Military, OmegaGuard, OmegaMedic, Trader; the Tower BeefEater, Casual, Cop, RavenOfDee, ScotGuard, Trader; the Church Casual, Chav, Cop, Trader; Bacon Fields and Brick Lane's flats Casual, Chav, RavenOfDee, Trader; its markets those and Cop; Spitalfields those, Cop and Father; the nightmare Casual, Chav, Cop, Trader. Ten spawners ask for a family their area lacks: in the bunker `SPW_ZombieCanalisation($E6D)` (ScotGuard), `WP($E6D)_19`, `_20` and `WP($E6D)_0` (Cop); in the Church `AI_ZombSpawner_Circus_DeadOnGrill _1` and `AI_ZombSpawner_DamePipi($53D)` (ScotGuard), and four revisit spawners whose sets add RavenOfDee to Casual, Trader and Cop. The engine takes in the managers of the state's own kit with each level state (deviations.md T10; `wor::zombieKitWorlds`, `tools/check_zombie_kit_families.py`), so it makes no zombie for them either (11.1, 10). Data census (2026-11-10): of the 1,127 family spawners these ten are the only ones whose set holds a family that the kit of any state containing their world lacks, and every state containing those worlds lacks it. The per-spawner restrictions are the family set and `m_Template`: 50 of the 1,127 family spawners force an outfit id (the BeefEaters' Red or Blue, a few others the female, 2, or the male, 1), the other 1,077 leave it to chance (3.3).

**Measured** (`ZOMBI --headless --outfits --zapply .obj`, the nine level states of the Front, the Palace, the bunker, the revisited Palace, the Tower, the Church, Ravens Flat, the gas station and the Safe House at the seconds 0 to 19, 600 frames each; 2026-10-07): 9,680 zombies. The picks follow their weights where the zombies are independent: the Military's bodies 47 / 53 %, its heads 52 28 %, 51 20 %, 42 16 %, 43 13 %, 50 11 %, 48 7 %, 41 4 % (weights 1 each, 48 at 0.5, 41 at 0.1, 44 never), no hair 42 %, the hat on 20 %, the six skin sets 13 to 21 % each; the ScotGuard's four usual bodies 22 to 29 % each and the two of weight 0.001 never. Distinct (outfit, shape, head, hair, hat) seen: Casual 847, Trader 376, Chav 221, Cop 191, ScotGuard 157 (of 408), Military 102 (of 136), Butler 57, Cook 51, BeefEater 18 blue (the Palace) and 33 red (the Tower), OmegaGuard 18. **Across the seconds a spawner with one family makes the same zombie every time** but for its hat and its variant (the generator's): the outfit, shape, head, skins and hair read the table, whose cursor at that spawn doesn't depend on the second when the draws before it don't. In the Palace and the bunker every spawner has one family, so their zombies (the ScotGuards, BeefEaters, Butlers, soldiers, OmegaGuards) look the same at every launch of the engine: all 31 of the Palace's spawners and 28 of the bunker's 36 made one look in 20 launches; elsewhere a spawner's family set varies the draws before it (the Front's 86 spawners: 5 to 20 looks in 20 launches, 18 at the median). In the game the cursor also carries every draw of the session before the level (11.1, 11).

**Rendered material and tint verification (Codex, 2026-10-09) [V data and exe].** `tools/check_zombie_outfits.py` starts the shipped spawners in nine fixed-second level states (Safe House, Buckingham Front, Palace M06 and M15, bunker, Tower, Church, Spitalfields and Ravens Flat), and with the player next to four spawners of rarer families (a spawner makes its zombie only once the player is near: the Tower's prison and grille, the revisited Palace's kitchen, Spitalfields' Father), then compares the live visual modifiers' material-animation entries and tints with independently read `MNG_SkinSet_List.reflx`, `MNG_Material_Definition.reflx` and `MNG_Color_Definition.reflx`. It checks the first matching enum entry, as the DLL's `0x102C84E0`, `0x102C7070` and `0x102C60A0` do; the colour table has duplicate IDs, so taking its last entry would give the wrong expected tint. In this run 393 defined skin-set selections matched the head and upper body's `.mta`, 226 picked clothing materials matched the upper/lower submaterial 1, and 1,607 skin and clothing tint applications matched. The 59 lower skin entries absent on armored and Beefeater bodies correspond to covered lower meshes for which `0x4D0C90` cannot create an animation on submaterial 0; their uniform material is retained. A zero skin set on the no-head-list special bodies is left to their outfit default, as the DLL path specifies. The ScotGuard and Military Front screenshots (`/tmp/zd-outfit-guard.png`, `/tmp/zd-outfit-soldier2.png`) were inspected with `ZD_DEBUG_VIEW=3`; they show the selected face, tinted exposed skin and the shipped uniform. These screenshots and the check's saves are outside the repository.

Two **shipped-data fallbacks** are visible in the same check: 22 head-list selections resolve to skin-set ID 557, absent from the 24-entry `MNG_SkinSet_List`, so `0x102C84E0` returns no set and those visuals keep their default materials; garment colour ID 408 is absent from the 172-entry colour manager, whose `0x102C60A0` returns `0x7F000000` for an unknown ID. The port follows those lookup results. The exact retail checks remain the Palace guard and bunker soldier skin variety (11.1, 12), and whether a female civilian with selected set 557 visibly keeps her defaults; a different retail result would require tracing a later material override or another loaded manager, not assigning an arbitrary replacement.

### 7.8 Sounds [V data]

The voice kit the spawn merges: `SND_Zombie_Male_Basic_IA_01..03.skm` → `Zmb_Basic_Male_01..03.snk` (round robin), `SND_Zombie_Female_Basic.skm` → `Zmb_Basic_Female_01.snk` for the female outfit; the fixed part's `Zombie_Puppet_Fixed_Part.skm` → `Zmb_Gen_Sfx_Barrier_Empty.snk`; the ragdoll's body-fall and slide sounds are in its `.mtn`. The animations' list 2000 signals play the moans and efforts; the brain's items are in 4.6.

## 8. Damage and death

[melee.md](melee.md) specifies the paf queue/dispatch, hit reactions (behaviors
7/8/9), combo meter, knock-down/get-up and finishing blow. A normal bat's 65 damage
is a medium hit; the standing combo can force stronger reactions and crawling.
A hit can abort the brain's current behavior (§4.3).

Death starts Entity behavior 2, with the puppet's authored ragdoll commands and
EnemyManager accounting. Campaign cadavers are retained until released, normally
by the eight-cadaver overflow policy; `m_KeepCadaver` and in-use loot/finish/serum
callbacks can prevent removal. Released bodies run the literal seven-second decay
before deferred destruction (§5.9, [gore.md](gore.md) §7.4). This is not a universal
six-second corpse-expiry timer. `corpse_lifecycle` checks those gates and effects.

## 9. Implementation

[V] The spawn/lifecycle, brain, perception, path following, animation, attacks,
paired grabs, damage, ragdoll and decay paths described in §§2–8 are implemented.
Special types and burning are in [zombie_types.md](zombie_types.md), the former
survivor in [flow/death.md](flow/death.md), and weapon damage in
[melee.md](melee.md), [firearms.md](firearms.md) and [gore.md](gore.md).
Navigation includes links, ladders, moving meshes and delayed obstacle carving
([../formats/nav.md](../formats/nav.md)); MOTION supplies the live bodies and
queries ([../formats/motion.md](../formats/motion.md)).

The implementation remains subject to the specific host representations and
unverified paths in [../deviations.md](../deviations.md), including kit loading,
perception and navigation.

Specific unfinished scope is retained in the owning deviations: base/spawner
and steering details (T32), perception/interest and brain branches (T40),
other actors' traversal methods (T46), spatial ordering (T31),
and the three multi-node NETs (T72: nothing shipped queries them; the helicopter
is script-flown). Implemented ladder traversal does not establish a generalized
route follower.

## 10. Checks

The `zombie_`, `subway_`, `grab_counter`, `survivor_`, `horde_` and `nav_`
cases cover the corresponding paths. The ladder and horde follow-ups below
identify specific live reproducers and their limits. A passing fixture does
not establish every mission's encounter or a retail animation comparison.

## 11. Open questions

- Whether the Safe House room's scripts or streaming suppress any of
  `SafeHouse_Common`'s 21 spawners at the first arrival: the engine's sequencers
  suppress none (21 applied at frame 0, 11 zombies in that frame and all 21 by
  1 s, none switched off in the next 5 s: `zombie_spawn`); whether retail holds
  the same 21 is a retail count (open-traces c.md, OT-0404).
- The merged voice kit's exact component-sort index and ordering of its two
  event-1 callbacks (`0x631E40`).
- The obstacle-avoidance sign convention, unnamed stance/state values and
  stimulus mask `0x100000`.
- ~~Readers of `m_DamageFirstattack_NonLethal` and the remaining unnamed
  `Zombie_Actor.reflx` fields.~~ Swept 2026-11-13: every offset of the actor
  has its readers in [zombie_actor_fields.md](zombie_actor_fields.md);
  `m_DamageFirstattack_NonLethal` has none (`0x100B88BB` is the behaviour
  table's entry `0x5A`), `m_MinRadiusToEatDeadPlayer` is the cut "eat the dead
  player" feature (4.8).

Outfit material/colour selection and the manager's `EnumListEnumManager`
initialisation are implemented (§7.7); they are not outstanding tasks.

### 11.1 Retail checks (2026-10-07)

What only the real game can settle about losing the player, the crawl, the ladders and the head tracking (5.2, 6.2, 6.4, 6.6, 7.6), and the looks (7.7, items 10 to 13). The code is traced; these check whether the active scripts and area data change what a player sees.

1. **Around a corner, walking.** In the Safe House subway, let the roaming zombie see you, wait until it walks after you, then walk (don't run) round a pillar or into the south corridor so it can't see you. Expected: it keeps coming for about a second after you vanish, then walks to where you were about a second later (not where it last saw you), stands and looks around for about 5 s (up to 10 s), then wanders within about 2 m. If it comes round the corner and finds you when you're out of its view and more than 4 m away by path, something else is at work (a script, a sound we don't emit).
2. **Around a corner, close.** Same, but turn the corner with the zombie 1–3 m behind you and stop just past it. Expected: it follows you round without stopping (it smells you within 4 m by path).
3. **Running.** Run past a zombie's back 6–8 m away in the open: it should turn toward you (the running noise, 8 m). Walk past it the same way: it shouldn't.
4. **A slow zombie.** Do the Safe House's subway roamers ever run? Expected: never (speed category 1). Zombies elsewhere that start walking may break into a run after chasing you for about 15 s within 30 m (speed category 2), and some run from the start.
5. **Crawl spaces.** Lead a zombie to the vent north of the subway hall (about 3 m long, at the height of a crouch). Expected: it gets down on its stomach at the vent's mouth, crawls through and stands up once clear. Once the hub's metal shutter is half open (later in the story), the same under it.
6. **A lost leg.** Shoot a zombie in the shin until the leg comes off. Expected: it falls, gets up as a crawler and crawls after you for good, and attacks from the ground.
7. **Ladders.** Only evolved and super zombies (the fast ones that run from the start) should ever climb a ladder after you, and only upward. A normal zombie should stop at the foot of a ladder. Where one climbs, note the level, the ladder and whether it climbs straight up or reaches for each rung.
8. **Head tracking** (7.6). Let a zombie see you and come after you, then walk sideways across its path 3–5 m ahead of it. Expected: its head turns toward you ahead of its body, easing in over about half a second, by up to about 70° (0.8 of 1.5 rad) sideways and 60° up or down, neck and head sharing the turn, and its eyes follow within 50° of where the head points. While it only roams or stands, its head plays the animation alone; it keeps looking at you through its lunges and punches and lets go within half a second when it grabs you. A zombie whose head is gone does none of it. Note whether the head ever turns the wrong way when you're behind it (past 90° the pitch flips sign, which looks right only if the bones' axes are as traced).
9. **Crawl speed** (6.4, 6.6). Time a zombie through the vent north of the subway hall (about 4.7 m crawled). Expected: about 10 s on its stomach, as slow as a lost-leg crawler (about 0.5 m/s), not a walking pace (about 6 s). A zombie that has lost a leg should crawl at the same pace on open floor.
10. **A family the area's kit lacks** (7.7, per level). In M15's bunker (under the Palace), four spawners apply at load and ask for a family the bunker's kit doesn't have: `SPW_ZombieCanalisation($E6D)` (a ScotGuard, at (−52.1, −30.0, 0.0)), `WP($E6D)_19` and `_20` (Cops, at (13.0, 27.0) and (5.3, 25.2), floor 0.04) and `WP($E6D)_0` (a Cop, at (−2.6, 8.0, −4.6)). Expected by the trace (and now what the engine does): no zombie at those places, and no red-tunic guard or policeman anywhere in the bunker. If they're there in the game, the Palace's kit stays registered from earlier play (the loader keeps a world only while some state's tree names it, so this should not happen); note whether it depends on arriving from the Palace or loading the bunker's checkpoint. The same for the Church: the scripted `AI_ZombSpawner_DamePipi` (a ScotGuard, at (75.6, 29.1, −6.0)) and the circus' dead body on the grill (`AI_ZombSpawner_Circus_DeadOnGrill _1`, a ScotGuard).
11. **The same zombies every time?** The picks that read the gamecode's table (the outfit, the shape, the head, the skins, the hair) depend on every draw since the game started, and only the families, variants and hats change with the clock's second (7.7). In the Palace and the bunker every spawner has one family, so the engine gives each of their zombies the same look at every launch (`ZOMBI --headless --outfits`, the seconds 0 to 19: one look per spawner). In the game: quit to the desktop, start, load the Palace checkpoint (M06) and note the first guards' heads and hair (the red-tunic ScotGuards in the hall, the blue BeefEaters); do it again; then die and reload without quitting. Expected by the trace: the same after each fresh start (if nothing before the level draws differently), different after a reload in the same session.
12. **Skin tones.** Look at a dozen of the Palace's guards and the bunker's soldiers: the game should show different skins (pale, African, Asian, a thin face) and tints on the same uniform (7.7, the skin sets). The engine now applies the shipped material and tint picks (7.7, the live visual check); note how varied they are, and whether the civilians' clothes change colour within one outfit (the textile colours).
13. **The OmegaGuards' heads.** In the bunker, look closely at the OmegaGuards (`Ch_Gen_Ome_Z_M_Reg_Third`): half of them (the second body, `Ch_Gen_Ome_Z0_M_Reg`) keep their body's own head under the picked one, since that body hangs it on `Head` and the set-up hides the one on `Neck` (known-bugs.md #94). Note any flickering face or doubled features.
14. **One attacker at a time** (4.4). Let two zombies reach you together in the open (the subway roamers will do). Expected: one punches or grabs and the other waits within reach until the first is done; no second punch lands while you are grabbed, struggling or being bitten, including a crawler's grab.

14. **M16's scripted horde** (3.4). `AI_Horde_Radius` (10 `LD_Spawner_Template_M16_OMNI` zombies 40 to 100 m from the camera, out of its view, looping) is applied by the finished wave of `AI_Horde_Radius($DAD)` (7 `LD_Spawner_Template_M16_Classic`); no script was found that applies `$DAD` (headless runs of the M16 states with `--obj-apply` never ran the hordes' update, so the filter 2 search, mirrored from `0x10172780`, hasn't been exercised live). In the escape from the Safe House, note whether zombies appear around the player at the end of the first wave, out of sight and not through walls, and keep coming.
15. **The Palace vent's pull** (4.4, the two frames between the first and second pair; known-bugs.md #248). In the Palace (`M06_PalaceSAS1toPalace`), crouch into the vent at (-321.5, -12.6, 6.0) ("CROUCH IN", E) with the zombie beside it (`SPW_Zombie_Chambre01`, at (-320.4, -9.7)) and crawl on until it grabs you; record the screen at 60 fps (or 120) and step through the frame where you are pulled out of the vent. Expected by the trace: two frames (at 60 fps) with no room at all, the zombie, your arms and the HUD over a pale teal sky, then the view back in the room 0.17 m above the floor. If the retail view stays in the room on those frames (a dip of the camera that isn't there), the port's pairs start a frame late or the hold of the last pose differs: report the frame count between the pull's end and the second animation's start. The same in the Tower's catacombs (the first grab there, `LD_SPW_SleeperTraitor_002_Grab`, two frames of -0.40).

### Audit B2 follow-ups (2026-11-10)

Traced and still open (all [V] unless marked), with the data census (`tools/level_scripts.py`, the spawners' reflection read in Python):

- **Surface under the actor (`0x10255B50`, the audit's ZOM-02).** Only `PC_Actor` sets `m_GMat_Check` (`Actor+0x274`); zombies don't. The routine keeps three samples, each a record of `GMatManager` (`+0xF4`, 16 bytes {id, damage to humans, to freaks, timer}; an id outside it a zero record with a 0.5 s timer): `+0x2B0` a ray along +Z, `+0x2B8` along −Z (the ground: the game material of the first hit, `0x102A8CF0`, mask `0x801`, length `m_Direction_CoefAdd`), `+0x2B4` the DYN contact report (`0xC9` / `0xCE`, `0x10255D80`), their timers `+0x2A4` / `+0x2A0` / `+0x2A8`. A record with a positive damage for the actor's type (`0x15` the player) sends the actor a paf of type `0x4000` with that damage (`0x10254FF0`), which starts the Actor's behaviour `0xD` (`0x10254890`). (Mirrored since: 5.10.) The shipped manager has one such record, game material **18** (10,000 to humans, 1e9 to freaks, every 1 s; layer 0 `GMat_LD_Basic.gml`: "Paffable Surface") and one audio record, material **20** ("Glasses", `Verre Brisé.crv`) that the player's noise reads from `+0x2B8` (`0x100DC590`).
- **Interest points (ZOM-05).** 76 `rabbids::InterestPoint` objects, all in Buckingham's front (`MBukPa*_Topo` worlds: `m_Radius`, `m_AttractiveRadius`, `m_WaitingTime`, some `Stance` 7), used by a roaming zombie through `0x10096480`: after the random point and a path test, `0x10295C80` looks for a point of the `InterestManager` list (`+0x50`, capability `0x1000`) near it (excluding the last one, `A+0xEAC`), and the zombie goes to that point, waiting `m_WaitingTime` there (`0x10258BE0`). Mirrored since: the roam goes to the interest points (5.11). No `InhibitionZone`, lure or passive-AI object is in the data; `m_Trigger_ScriptedPhaseLoop` is empty in the three `BunnyActor` objects (the loop's test is then true: faithful); no scripted phase waits on `0x4000008` (the 68 phases use 0x0, 0x2, 0x4000000..0x400000D, 0x10001, 0x10002, 0x100022, 0x100024, 0x2000001, 0x7000001/2).
- **Population and loot (ZOM-07).** 118 of the 1,304 spawners carry an item policy (97 with 1, 21 with 2) and 5 a rope constraint; the loot callbacks and the hanged rope are mirrored in part (`loot.md`); the pushed list (`0x100953D0`) and the special timers were audited 2026-11-13 ([zombie_actor_fields.md](zombie_actor_fields.md)).
- **Other actors (ZOM-09, ZOM-10).** All 1,304 spawners use `Zombie_Actor`; `Collector_Actor` and `GruntV2_Actor` (the other `BunnyActor` objects) have no spawner, so the non-zombie path-follower branches are unreached. No `rabbids::AI_WolfTrap` object exists (only its reflection file): the wolf trap (`A+0xE45`, behaviours `0x40` / `0x41`) is unreachable. No spawner has `m_Tank`.
- **Spawner methods (ZOM-15).** `Test_ZombieHealthRatio` is called 7 times in the data and `Exec_DoHeadShot` never; the door's `CallbackPaf` and `BeforeDestroy_InteractiveTemplate_CB` never. The health ratio is `0x10255200(0) / 0x10255240(0)`, the health over the *raw* maximum (`+0x2C0`), so a spawner's zombie reads 50 % at full health in Easy and 150 % in Survivor (the difficulty's coefficient is applied to the health, not to the maximum).

### Ladder traversal follow-up (2026-11-04)

Gravity and the feet sphere already follow the category-3 gate in
`0x1027FB50`. The NET frame is separate. In crossing state 4,
`0x100A8BA0` uses the incoming segment as sight for type `0x10`
and as up for type `0x20`. The other axis is the planar link direction
from `0x100A75A0`. The signs follow the NET direction bit written at
`0x100A84D1` / `0x100A84E9`. `0x100A831E–0x100A8359` stores the
previous NET node as the origin of the incoming segment. The host holds
the link's planar direction when it discovers the link [I, T280], before
its path points advance onto the destination floor.

The `zombie_ladder_evolved` case reaches the same climb positions but
holds sight at (−1, 0) from about frame 400. The previous sight's
horizontal component was −0.75927 while the zombie climbed. The
`zombie_ladder_mid` render changes around the body as the climb stays
upright. The plain zombie cannot take the same ladder in
`zombie_ladder_plain`, whose only text change was the three additional
AI movers in the startup count. The current exit still needs a
comparison with retail. The climb orientation change does not cover
the player's ladder-grab behaviours.

#### Tower dock ladder

The two-node NET follower queues the action for the current node at
`0x100A86EC`. Leaving that node plays the queued action (`+0x2EC` to
`+0x2F4`, `0x100A7E40`) and installs the next node with its own queued
action. `0x100A8BA0` uses the queued action's MagicBox displacement to
position the next approach. For the upper node of a type `0x20` ladder
it uses the exit action's vertical displacement, bounded by the
projection onto the incoming segment and the segment's length
(`0x100A68A0`). Leaving the upper node clears state 4 before playing
out the exit. `0x100A9B60` requests a fresh path once the exit action
ends.

The previous host played the entry while still approaching the bottom
node, then climbed to the full top height before playing the exit.
On the Tower dock beside the Remington, `zombie_ladder_tower_dock`
reproduces both failures. While action 492 plays, the fixed climb holds
the authored horizontal sight (−0.96059, 0.27798). Action 491 brings the
zombie onto the dock at about Z −18.3 instead of rising to −16.3.
The Safe House evolved climb and its mid-climb render change for the
same approach and exit timing. The plain zombie case is identical.

### Front Gates lockpick horde replay (2026-11-05)

[V data/runtime] `LD_SPT_Seq_Gatling_A1/A2/A3` initially spawn without player detection.
`SEQ_Gatling1stSpawn` (`95D019E1`) and `SEQSAV_LD_Seq_Gatling` (`95D00D5B`)
hand off to `Exec_ChangeZombiPerception` (`0x1023CA30`, actor `0x10257E80`).
The first three remain blind until the player enters the next zone, one takes damage,
or the authored 45-second timer expires. This is distinct from just taking the lockpick.
`horde_trigger` follows the lockpick/first-spawn/next-zone route and checks that all
three switch from no target/detection to the player, detection `0x100` and walking
behaviour `0x1D`. The route completes those transitions without a code change. Later
waves and a live encounter that stays inactive after that handoff remain separate
reproduction checks; no unconditional horde wake-up was added.


### 11.2 What the audit follow-ups above resolved (2026-11-10)

The items of "Audit B2 follow-ups" that were then implemented or settled (ZOM-02, 05, 07, 08), each *implemented*, *faithful already*, *retail check* or *not done*.

- **The surface under the player (ZOM-02): implemented** (5.10). The census over all 669 level states: game material 18 (the only damage record, 10,000 to humans) is on no collision geometry, so it is **not** the zombie kill plane (no zombie samples; `m_GMat_Check` is the player's alone) and nothing makes it kill the player; material 20 (the audio record) is on MOTION glass, among it the broken glass of Raven's Flat, and walking on it makes the noise of `Verre Brisé.crv`. Behaviour `0xD`, the DYN-contact sample and the damage paf are mirrored but nothing shipped exercises them (T307). **Retail check** in 5.10.
- **Interest points (ZOM-05): implemented** (5.11): the class, the manager's list, the pick (nearest within its attractive radius, with a ticket, not the one just left), the wait, the ticket's give-back. No weights, inhibition or custom-bit path exist in the pick: the *custom-bit-8 item path* the audit lists is the scripted phases' (T40 (4): a phase's cut by a hit, `0x100ADD30`), a separate item that stays open with `m_Trigger_ScriptedPhaseLoop` and the phase's punch `0x4000008`; nothing in the interest points reads `Stance` / `Animation`. **Retail check** in 5.11.
- **Spawner items and the rope (ZOM-07): faithful already.** `0x10095380` (the loot callback's vt+`0x54` on the zombie's object's first `AI_InteractiveObjectCallback`), the policy loop of `0x1023CF20` (policy 1 or 2: each item but -1 and `0x219` with its quantity), and the zombie's start (`0x1009B63C`: policy 0 or 2 registers it with the items' drop) match ours: the data has 97 spawners with policy 1 and 21 with policy 2 (the counts of the audit), no `m_Door`, five ropes (`GPE_cable_pendu` x4, `Spawn_Mission_Hanged`) whose joint, offset (`m_ConstraintLength + 1.5` below the rope's object), skeleton and sleep thresholds are mirrored. `+0xEDC` (the policy) has no other BunnyActor reader. The **voice bank** is implemented (3.1, T308); the spawner's `m_Offset` (one spawner, `SPW_ZombieDeadScreen`, 1.25 up) is read nowhere in `0x1023D390`. **Traced since (2026-11-13, OT-0325 / OT-0350)**: `m_Offset` is read by the take (`0x100994A0`: into the loot callbacks' points, mirrored), the pushed list's and the special timers' readers are the ones mirrored (`0x100953D0`, `0x10094AC0`, `0x10098DB0`, `0x100B29B0`), and the class has no damage-type list; the whole map is [zombie_actor_fields.md](zombie_actor_fields.md).
- **The puppet (ZOM-08): classified.** The **effects' init** `0x1026B410` is `CharacterVFX`'s own (its state cleared, the skeleton and the visual of the puppet's object resolved): mirrored in `Effects/CharacterVFX.cpp`. **The after-physics callback** `0x100867A0` runs, in this order: the anti-penetration `0x1008CD50`, the look-at `0x100CF1F0`, the rope's follow, the head's and spine's cached matrices, the effects' update `0x1026AC20`, the water ray `0x102754D0`; ours matches, the first included (T309, mirrored 2026-11-11: the bones' push-out, a look the game reads nowhere). The Wii U's head scales and the class-field branches on the game flags' bits 6 and 12 (the versus modes) are taken clear, as for the player. The listener `0x2000` (`userAdd`) and the effect activation vt+`0x18C` (`effectsReset`) are mirrored in `Bunnies/BunnyPuppet/BunnyPuppet.cpp`.
- **Difficulty and the late spawner methods** are on main (profile difficulty on health, punch and stamina; `Test_ZombiSpawnedDead`, `Test_ZombieHealthRatio`, `Exec_DoHeadShot`: `Triggers/TriggerTest.cpp`). The Chicken profile's `easyMode` persists through the bed save and the continue (`chicken_profile`, with `--chicken`).
- **Horde filter 2** (`AI_Horde_Radius`, M16; main has the non-empty-case code, `Bunnies/Horde/EnemyInWave.cpp`): nothing in the data applies either `AI_Horde_Radius` or `AI_Horde_Radius($DAD)` (no sequencer, no trigger list in the 669 states; the `$DAD` copy's wave exec, on finishing, applies the other). Applied by hand (`--obj-apply`) from the Safe House's start, every spawn point is within 40 m of the camera, so the wave spawned at the horde's own object (the empty list's fallback); the non-empty case was not reached live (the horde's sector isn't active far from it).

### 11.3 The brain's not-traced and not-mirrored items, audited (2026-11-11)

Each item the specs and deviations listed as not traced or not mirrored that could change what a zombie does, traced from the DLL and censused in the data (`tools/level_scripts.py`, the spawners', hordes' and effects' reflection read in Python, a byte scan of the DLL's code for the callers of a vtable slot or a field).

**Implemented** (the checks fail without them):

- **Passive AI** (`0x100B4880`, `0x100B8F00`; `tools/check_zombie_passive_ai.py`, regress `zombie_passive_ai`). The hub sends a zombie with no target to idle (event 8, state 7) not only when it has no point but also when bit 3 without bit 6 of the game flow's word (`[DAT_10379E8C+0x10CC]+0x84`) is set, and the idle state's enter then plays generic action `0x10001` (action 201) looking nowhere, with the three idle timers at -1, so it stays until something interrupts it. Bit 3 is the game flow's life-end state's (`0x1019E860`, the only write of that bit in the DLL, T12), set from the player's death: while the death screen shows, the zombies that lost their target and hold a roaming point stand still. Bit 6 is the versus modes' and never set. The earlier port took the option as off, so they walked on to their points.
- **Scripted phases: the cut at a landing, and the advance on the ground** (`0x100B58A0`; `check_window_encounter.py` extended). A phase whose behaviour is still running ends early when the puppet's current item has custom bit 8 (vt+`0x118`, `ACT_ActionCustomBitGet`), its signal list 1008 is live (`P+0x145`), the actor isn't crossing a link (`0x10255390(0)`) and the puppet is on the ground (vt+`0x164`: the ground timer `+0x234` > 0); and an ended phase goes on to the next when its behaviour succeeded **or the puppet is on the ground** or the phase is `m_Phase_CutAnimOnHit` (only the last was mirrored: a phase whose behaviour a hit reaction aborted stayed on it). Reachable: 43 spawners' phases are cut on a hit, and the jump of M11's window zombie (`SPW_Zombie_Window`, action 624 `Spawn_Window`, custom flags `0xF008`) is cut at the landing: phase 625 now starts at the first frame on the ground, where the jump's item played 0.43 s more. Ten actions have an item with custom bit 8 (502 to 505, 512 to 514, 624, 626, 630: the falls and the window).

**Unreachable in the shipped game** (traced, not implemented; the evidence):

- **A scripted phase's punch** (`m_Wait_Anim` `0x4000008`, `0x100B2570` logs): the 68 phases' wait animations in the data are 0, `0x10001`, `0x10002`, `0x100022`, `0x100024`, `0x2000001`, `0x4000000`, `0x4000002`, `0x4000009`, `0x400000A`, `0x400000C`, `0x400000D`, `0x7000001`, `0x7000002` and -1; none is `0x4000008` or in `0x5xxxxxx`.
- **`m_Trigger_ScriptedPhaseLoop`** (`0x1001D070` / `0x102FE8D0` after the last phase): empty in the three `BunnyActor` objects, so its test is true and the phase index is left past the end (faithful as it stands).
- **The wolf trap** (the hub's `A+0xE45` / `C+0x154`, states `0x15` to `0x18`, behaviours `0x10`, `0x40`, `0x41`, paf `0x40000`): sent only by `AI_WolfTrap`, which no object of the 533 level states instances (`level_scripts.py --classes`).
- **State `0x1F` / event `0x24`**: the event is dispatched nowhere.
- **The lure** (the hub's `0x1006E130` branch: stimulus `0x1000` with a target of entity type `0x22`, an interest point's): the spawn overwrites the capacity with the five stimulus flags (`0x2113` at most, 3.1) and the detector's target is a perceived emitter, so an interest point is never a zombie's target; the roam picks its point directly (5.11). The branch returns without dispatching.
- **The start's behaviour `0x24` with `+0x2EC` = 1** (action `0x4C`): the setter (vt+`0xD8`, `0x10255A10`) is called from `0x1023A040` only, reached from `0x10239E30`, `AI_Spawner_Multiple`'s spawn (the RTS mode's `GST_Spawner`, no campaign copy: census.md); a zombie's stays 0. The network replica gate (`+0x18`) is null offline.
- **The enemy manager's many-enemies latch** (`+0x128`, set above 7 alive, cleared once all are dead) is written and read only by the update itself (a byte scan of the DLL finds no other reader in that class): no effect. The **Freaks' preload** (`+0x23C` / `+0x294`) loads the 13 null `Freaks_Level` references. The versus modes' flag bits 6 and 12 (the noise skipped at `0x100E1020`, `PA+0x101C` / `+0x1020`, the Wii U head scales) are never set in single play.
- **Paf type `0x400`** (`0x10255510`: the electrified handle `+0x318`, vt+`0x11C`): no `m_EffectsType` in the data carries it (only `0x200`), `Exec_SendPaf` sends 512 and 524288 only, and the DLL stores no `0x400` paf type (a scan finds the constant only as buffer sizes).
- **A horde entity spawn** (`0x10171C00` with an entity to copy): every enemy of the 25 hordes spawns a spawner.

**Already implemented, the older notes stale** (T40 (1c), (2), (5), (7)): the chase's voice item 7 (`check_chase_voice.py`), the first-person puppet's `+0x2ED` (`syringeHold`), the crouch-area and ladder grabs' four transitions (`environmentGrabStart`), the spawner's and horde's save records (`m_Horde_Save` is set in 15 of the 25 hordes), the enemy manager's Weapon_Level; the player's `OnSectoReinit` hook (`0x100D91E0` -> `0x100E1660` clears `PA+0xD9C`, the applied-sector count, so the next `ViD_SectoUpdateApply` re-applies the sectors) is the host's `sectorRefresh_` when the sector table is replaced.

**Left open** (not implemented): the optional zombie object `+0xEE8` (unreachable, [zombie_actor_fields](zombie_actor_fields.md) 3; the former survivor's name tag, the HUD part of `+0xE7A`, is mirrored since 2026-11-13: 6.7 there, nothing is drawn), the tank's weak-point draw (no tank in the data), the spitter's dying zone (`+0xCE8`; none in the data). Retail check: after the player's death on a level with a roaming zombie, it should stand idle once it reaches its point while the death screen shows.
