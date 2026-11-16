# rabbids::BunnyActor: the field map

What every field of `rabbids::BunnyActor` (`0xDDE20F06`, size `0xEF8`, registration `0x1009BF30`, vtable `0x10324760`) is, who writes it, who reads it, and where ours has it. The code names the fields by their reflection names and by `// +0xNNN` comments; this is the whole region in one place, written for the marker sweep's lane L8 ([marker-sweep.md](../marker-sweep.md), A-24; OT-0325, OT-0350) [V DLL and data, 2026-11-13].

## 1. How it was traced

- **Every access.** Ghidra's disassembly of all 12,188 functions of the DLL (the read-only server) and, independent of its function boundaries, a raw byte sweep of `.text` for each displacement from `0x360` to `0xF40` (its little-endian bytes, then one capstone decode at each plausible start), which also finds code Ghidra has no function for (the factories `LAB_100912C0..`, the state tables' lambdas). A hit is only the displacement: the base register was read from the decompilation wherever the displacement could be another class's (`0x5A0` and `0x590` are `table + id * 0x10` in the behaviour table's lookups; `0xE50` / `0xE54` and `0xEB8` / `0xEBC` in the grab and the jammer's torch are the player's).
- **The classes.** The data's AI classes (`tools/level_scripts.py --classes`): 3 `rabbids::BunnyActor` objects (`Zombie_Actor`, `Collector_Actor`, `GruntV2_Actor`; the last two have no spawner), and **none** of `BunnyActorShield`, `NemesisActor`, `GenericEnemy_Actor`, `GenericAttack`, `AI_WolfTrap`. Code that only those classes reach is dead code in this game.
- **The table.** `BunnyActor::vt+0x104` (`0x10097960`) installs the zombies' behaviour table (`DAT_10366930`, filled by `0x10090620`: 42 ids). The other table (`0x100D2390`, 24 ids, the generic enemies') and the classes in `0x100C3000..0x100C9000` are not reachable from a `BunnyActor`.

## 2. The regions

| Range | What | Where in ours |
|---|---|---|
| `0x000..0x360` | `Entity`, `Actor` | `Rabbids/Entity/entity.h`, `actor.h` |
| `0x360..0x468` | `ActorDetector` (type, distances, memory slots, the attacker, the stimulus) | `Rabbids/Entity/actor_detector.h` |
| `0x468..0xC98` | the reflected fields (3.) | `bunny_actor.h`, `zombi_tunning.h` |
| `0x660..0x8D0`, `0x8D0..0xB40` | the finishing blow's and the serum's `InteractiveCallback` (0x270 bytes each), embedded | `Gameplay/Interactive/interactive_callback.h` |
| `0xC98..0xEF8` | the runtime fields (5.) | `bunny_actor.h` |

## 3. The reflected fields (`0x468..0xC98`)

The 146 fields the registration lists, by offset. **mirrored**: ours reads it by its name; **no reader / unreachable / data only here**: the field is data nothing in the zombie's code reads (the proofs follow the table).

| Offset | Field | Status | Ours / what reads it |
|---|---|---|---|
| `0x468` | `m_displayDebugAttack` | data only here | A debug-draw switch of the attack boxes. Read by `0x1009FDF0` (`0x100A0277`; the attack base's default hit, below), `0x100AE7F0` (`0x100AE952`) and the generic enemies' attacks (`0x100BB785..0x100BC9D3`); no zombie code. Shipped 0. |
| `0x46C` | `m_SpeedCategory` | mirrored | read by name in `bunny_actor.cpp`, `zombi_tunning.cpp` |
| `0x470` | `m_V1ToV2Limit` | unreachable | Speed limits read only by the generic enemies' behaviours `0x100C4C90`, `0x100C5AD0`, `0x100C75D0` (`0x100C4D21`, `0x100C5B62`, `0x100C7669`; vtables `0x103272A4..0x103275F4`) of a closed family: the vtables' only references are constructors in `0x100C3000..0x100C9000`, and none of the zombies' 42 factories makes one. Shipped 1. |
| `0x474` | `m_V2ToV3Limit` | unreachable | As `m_V1ToV2Limit`, at `0x100C4CC2`, `0x100C5B03`, `0x100C760A`. Shipped 3. |
| `0x478` | `m_RadarJammer_Enabled` | mirrored | read by name in `bunny_actor.cpp`, `zombi_tunning.cpp` |
| `0x47C` | `m_JammerType` | mirrored | read by name in `zombi_tunning.cpp` |
| `0x480` | `m_RadarJammer_Radius` | mirrored | Replaced by the tuning's `m_JamRadius` at the take (`m_RadarJammer_Radius`, `bunny_actor_specials.cpp`); read at `0x100982E0`. |
| `0x484` | `m_JammerDamageBeforeTeleport` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x488` | `m_JammerTimeBeforeReappearing` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x48C` | `m_JammerTimeBeforeReappearingMaxRand` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x490` | `m_JammerTimeBeforeReAttaquing` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x494` | `m_JammerTimeBeforeReAttaquingMaxRand` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x498` | `m_JammerTeleportPointsRadiusMin` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x49C` | `m_JammerDamageFirstattack_Punch` | mirrored | read by name in `bunny_actor.cpp`, `bunny_actor_specials.cpp` |
| `0x4A0` | `m_JammerRadiusNotToFlick` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4A4` | `m_JammerTimeBetween2Flick` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4A8` | `m_JammerTimeBetween2FlickMaxRand` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4AC` | `m_JammerHealth` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4B0` | `m_Jammer_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4B4` | `m_JammerFlashLight_OffsetPos` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4C0` | `m_JammerFlashLight_OffsetRotations` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4CC` | `m_Explosif_EffectZoneObj` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4D4` | `m_Explosif_ExplodeOnMembersShoot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4D5` | `m_Explosif_ExplodeOnPush` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4D6` | `m_Explosif_CanGrab` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4D8` | `m_Explosif_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4DC` | `m_Explosif_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4E0` | `m_Explosif_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4E4` | `m_Explosif_DistanceToStopSound` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4E8` | `m_Armored_ArmorFactor` | mirrored | read by name in `bunny_actor.cpp` |
| `0x4EC` | `m_Armored_CanGrab` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x4F0` | `m_Armored_HeadShotDamageMaxBeforeRemoveHelmet` | mirrored | read by name in `bunny_actor.cpp` |
| `0x4F4` | `m_Armored_HeadShotDamage` | mirrored | read by name in `bunny_actor.cpp` |
| `0x4F8` | `m_Armored` | mirrored | read by name in `bunny_actor.cpp`, `zombi_tunning.cpp` |
| `0x4FC` | `m_Armored_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x500` | `m_Armored_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x504` | `m_Armored_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x508` | `m_Armored_BurnDuration` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x50C` | `m_Spitter_TooFarToSpitRadius` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x510` | `m_Spitter_ShootNorm` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x514` | `m_Spitter_LongRangeSpitRadius` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x518` | `m_Spitter_CloseRangeAttackRadius` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x51C` | `m_Spitter_TimeBetweenTwoSpits` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x520` | `m_Spitter_RandomTimeBetweenTwoSpits` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x524` | `m_Spitter_Projectile` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x52C` | `m_Spitter_DamageInYourFace` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x530` | `m_Spitter_DyingEffectZoneObj` | unreachable | The spitter's dying zone: duplicated at the start (`0x1009B4D0`) and the take (`0x100994A0`) into +0xCE8 when the key resolves, used by `0x10095E90` / `0x10098C60` (below). Shipped 0 (no object) in every spitter. |
| `0x538` | `m_Spitter_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x53C` | `m_Spitter_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x540` | `m_Spitter_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x544` | `m_Evolve_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x548` | `m_Evolve_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x54C` | `m_Evolve_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x550` | `m_Evolve_DoorBreakCoeff` | mirrored | read by name in `bunny_actor.cpp` |
| `0x554` | `m_SuperZombie_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x558` | `m_SuperZombie_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x55C` | `m_SuperZombie_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x560` | `m_Screamer_TimerToScream` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x564` | `m_Screamer_TimerToScreamRandMax` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x568` | `m_Screamer_NoScreamRadius` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x56C` | `m_Screamer_NbZombiToSpawn` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x570` | `m_Screamer_AwakeSleepersRadius` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x574` | `m_Screamer_Health` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x578` | `m_Screamer_HeadShot` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x57C` | `m_Screamer_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x580` | `m_Screamer_TimeWithVFX` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x584` | `m_SpawnedFromScreamer_TimeWithVFX` | mirrored | read by name in `bunny_actor_specials.cpp` |
| `0x588` | `m_AggressiveRadius` | mirrored | read by name in `bunny_actor.cpp` |
| `0x58C` | `m_NormalRadius` | mirrored | read by name in `bunny_actor.cpp` |
| `0x590` | `m_ZdeRadius` | no reader | No access in the zombie code. `0x100B7BBB` is the behaviour table's entry 0x59 (`table + 0x590`), not the actor. Shipped 2. |
| `0x594` | `m_ZdeOffset` | no reader | No access in the DLL's zombie or actor code. Shipped 1. |
| `0x598` | `m_MinRadiusToEatDeadPlayer` | no reader | The cut "eat the dead player" feature ([zombies.md](zombies.md) 4.8). Shipped 5. |
| `0x59C` | `m_DamageFirstattack` | mirrored | read by name in `bunny_actor.cpp` |
| `0x5A0` | `m_DamageFirstattack_NonLethal` | no reader | `0x100B88BB` is the behaviour table's entry 0x5A (`table + 0x5A0`), not the actor. Shipped 60. |
| `0x5A4` | `m_WidthFirstattack` | unreachable | The attack base's default hit box (below). Shipped 1. |
| `0x5A8` | `m_LengthFirstattack` | unreachable | As the width (`0x1009FFA8`). Zombie_Actor.reflx has 2, the class 3. |
| `0x5AC` | `m_HeightFirstattack` | unreachable | As the width (`0x1009FFB5`). Shipped 1.5. |
| `0x5B0` | `m_DistanceToLaunchFirstattack` | mirrored | read by name in `bunny_actor.cpp` |
| `0x5B4` | `m_MargeToLaunchFirstattack` | mirrored | read by name in `bunny_actor.cpp` |
| `0x5B8` | `m_CooldownFirstattack` | unreachable | Read by `0x100BA580` (`0x100BA801`) of a class that reads fields past `0xEF8` (`0xF04..0xF20`): a derived actor, no object of which the data has (`BunnyActorShield`, `NemesisActor`). Shipped 1. |
| `0x5BC` | `m_CurveDistanceDurationFirstattack` | unreachable | Read by `0x100AE7F0` (`0x100AE823`) and `0x100BA270` (the shield class's, as the cooldown). Shipped 0. |
| `0x5C4` | `m_ScriptPhases` | mirrored | The data's own list (the reflection fills it at the object's creation: Zombie_Actor.reflx has one entry, Collector_Actor.reflx and GruntV2_Actor.reflx one with the wait animation 0x10000). Read into the constructor (`bunny_actor.cpp`); the take replaces it (`tuningTake`). Until 2026-11-13 the list started empty. |
| `0x5D8` | `m_Trigger_ScriptedPhaseLoop` | mirrored | Read by `0x100B58A0` (the phase loop's test, `bunny_controller_states.cpp`); empty in the three actors ([zombies.md](zombies.md) 11). |
| `0x658` | `m_WhichController` | mirrored | 0 in Zombie_Actor.reflx (the default controller, `0x100AFAD0`), 3 in Collector_Actor, 4 in GruntV2_Actor (`0x102F7650..`: classes of the RTS bunnies, no spawner makes either). `0x10095AE0`, `0x10097A00`, `0x10097A90`. |
| `0x660` | `m_finishHimCallback` | mirrored | read by name in `bunny_actor.cpp` |
| `0x8D0` | `m_takeSerumCallback` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB40` | `m_Text_ExtractDoctorEye` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB54` | `m_AvoidGrabType` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB58` | `m_AvoidDistanceMin` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB5C` | `m_AvoidAngleMin` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB60` | `m_AvoidHeightMin_Grab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB64` | `m_AvoidIsPossibleTime` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB68` | `m_StartQTETime` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB6C` | `m_DistanceThresholdForPrepareGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB70` | `m_DebugPrepareGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB74` | `m_PrepareGrabCoolDownTime` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB78` | `m_PrepareGrab_RepelCooldown` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB7C` | `m_AvoidDistance1MMin` | no reader | No access in the DLL's zombie code. Shipped 2. |
| `0xB80` | `m_DistanceThresholdForCrouchGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB84` | `m_DistanceThresholdForLadderUpGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB88` | `m_DistanceThresholdForPlayerToLadderUpGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB8C` | `m_DistanceThresholdForLadderDownGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB90` | `m_DistanceThresholdForPlayerToLadderDownGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB94` | `m_DistanceThresholdForLadderGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB98` | `m_DistanceThresholdForPlayerToLadderDownForMidGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xB9C` | `m_DistanceThresholdForPlayerToLadderUpForMidGrab` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBA0` | `m_PrepareGrab_RotationSpeedCoeffCurve` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBA8` | `m_ForbiddenGrabAngle` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBAC` | `m_AvoidPunchType` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBB0` | `m_AvoidDistanceMin_Punch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBB4` | `m_AvoidAngleMin_Punch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBBC` | `m_AvoidIsPossibleTime_Punch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBC0` | `m_StartQTETime_Punch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBC4` | `m_DebugPreparePunch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBC8` | `m_DamageFirstattack_Punch` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBCC` | `m_PercentToPunch` | no reader | No access in the DLL's zombie code. Zombie_Actor.reflx has 60, the class 50 ([zombies.md](zombies.md) 4.5). |
| `0xBD0` | `m_CurveToPunchFromPlayerHealth` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBD8` | `m_CurveToPunchFromPlayerHealth_Easy` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBE0` | `m_Health_EasyCoef` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBE4` | `m_DamageFirstAttack_Punch_EasyCoef` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBE8` | `m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBEC` | `m_CurveToPunchFromPlayerHealth_Survivor` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBF4` | `m_Health_SurvivorCoef` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBF8` | `m_DamageFirstAttack_Punch_SurvivorCoef` | mirrored | read by name in `bunny_actor.cpp` |
| `0xBFC` | `m_ForceFirstPunch_Survivor` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC00` | `m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC04` | `m_TimeToExitFromWolfTrap` | unreachable | Read by `0x100B8BA0` (`0x100B8BB1`, the wolf-trap state's enter) and the generic enemies; the wolf trap needs a `rabbids::AI_WolfTrap` object (`A+0xE45`, set by `0x100A12D0`), of which the data has none. Shipped 5. |
| `0xC08` | `m_Melee_HitCombo_PercentLife` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC10` | `m_RoamingRadius` | mirrored | read by name in `bunny_actor.cpp`, `zombi_tunning.cpp` |
| `0xC14` | `m_RoamingRadiusAfterAttack` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC18` | `m_DisplayRoamingRadius` | no reader | A debug switch; no access in the DLL's zombie code. Shipped 0. |
| `0xC1C` | `m_RoamingCenter` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC28` | `m_DistanceFarSee` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC2C` | `m_TimeBeforeDecrementProba` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC30` | `m_ProbaDecrementation` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC34` | `m_sleeperDetectionDistance` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC38` | `m_sleeperImmediateDetectionDistance` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC3C` | `m_sleeperPlayerAngleMax` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC40` | `m_SleeeperDetection_TargetLifeTime` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC44` | `m_SleeperDetection_MinDuration` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC48` | `m_SleeeperDetection_MaxDuration` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC4C` | `m_RageSettings` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC88` | `m_SmellDistanceOffset` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC8C` | `m_StartProbaIfAutoInjectorFull` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC90` | `m_StartProbaIfAutoInjectorEmpty` | mirrored | read by name in `bunny_actor.cpp` |
| `0xC94` | `m_StartProbaByZombie` | mirrored | read by name in `bunny_actor.cpp` |

### The proofs behind "no reader", "unreachable" and "data only here"

- **The attack base's default hit** (`0x1009FDF0`, vt+0x3C of the base `0x1009FBE0`, vtable `0x10325FC8`): the physics box (`m_WidthFirstattack` × `m_LengthFirstattack` × `m_HeightFirstattack`, in front of the zombie) that hits what it finds with type `0x1008001`, with `m_displayDebugAttack`'s debug draw. The zombies' punch (behaviour `0x4E`, `0x1009FC90`, vtable `0x10326048`) overrides it with `0x100A0500`. The base's other subclass is behaviour `0x1F`'s (constructor `0x1009FCB0`, vtable `0x10326008`, factory `0x100912C0`, registered in the zombies' table): **nothing makes behaviour `0x1F`**: the table's make-by-id (`0x1025D300`, 151 call sites) is never given `0x1F` (no push or move of `0x1F` precedes any of its calls in the 12,188 functions), and the only other `0x1F` the zombie code pushes is the dispatch of the brain's event `0x1F` (`0x100B3976`) and the state's registration (`0x100B0D40`). So `0x1F`'s hit, the three box dimensions and `m_displayDebugAttack` never run for a zombie.
- **The shield, nemesis and generic enemies.** `0x100BA580` (the cooldown, `0xF04..0xF20`), `0x100BA270` and `0x1009EA40..0x1009F550` (`rabbids::BunnyActorShield`), `0x100BB000..0x100C9000` (`GenericEnemy_Actor`, `GenericAttack`, `AttackData`, their behaviours): classes of which the data has no object (the census, 1.).
- **The spitter's dying zone** (`+0xCD9`, `+0xCE8`, `+0xE8C`, `m_Spitter_DyingEffectZoneObj`): the start (`0x1009B4D0`) and the take duplicate the zone when its key resolves; `0x10095E90` (vt+0x1AC, the corpse at rest) and `0x10098C60` fire it once. Every spitter's key is 0 in the data ([zombie_types.md](zombie_types.md) 5). Not mirrored.
- **The tank's weak point** (`+0xE94`, `+0xE98`, the tuning's `m_WeakPoint`): `0x100994A0` sets it for `m_Tank` spawners (none of 1,304) and `0x10097F20` / `0x10094AC0` use it only under `0x101E0570` (a `ScannerPickable`'s `+0xC8` being 4 or 5) to mark the hit bone and set the paf's damage to the health maximum. Not mirrored, no object reaches it.
- **The wolf trap** (`+0xE45`, `m_TimeToExitFromWolfTrap`, behaviours `0x10`, `0x40`, `0x41`): `0x100A12D0` sets the flag, from the trap's own class (`rabbids::AI_WolfTrap`, no object in the data).
- **The network identity** (`+0xC98..+0xCA4`): see the runtime table; every reader is guarded by "not -1", and the offline game never stores anything else (T93).
- **The optional zombie object** (`+0xEE8`): `0x1009B940`'s last block duplicates the level object `0xA60016E4` into it **only when `+0xEE8` already holds an object** (`0x1009BD3B..0x1009BD4F` test it valid before the duplicate): nothing else writes `+0xEE8` (the sweep finds the constructor, the destructor, the reset and `0x10093C00` only), so it is never made, and its update in `0x10094AC0` (the object kept at the zombie's matrix) and its destruction in `0x10097E10` never run.
- **`vt+0x190`** (`0x10095D00`: the Actor's test and the finishing blow's and the loot's "in use"): the only two virtual calls of slot `0x190` in the DLL (`0x1019CC80`, `0x102713A1`) are on puppets; nothing calls it on an actor.
- **`BeforeDestroy_InteractiveTemplate_CB`** (`0x10093330` -> `0x100956F0`: the two callbacks' `vt+0xF4`): registered as a script callback of the class; no object of the data names it ([zombies.md](zombies.md) 11 Audit B2).
- **`m_V1ToV2Limit` and `m_V2ToV3Limit`** and the other zero-reader fields: the sweep's hits are all in code of other classes or the same displacement of another class (`0x590` and `0x5A0` are the behaviour table's rows; `0x598`..`0x5A8` in `0x1004F...` / `0x1007...` are reflection registrations and the player's fields).

## 4. The embedded callbacks (`0x660..0xB54`)

`m_finishHimCallback` (`0x660`) and `m_takeSerumCallback` (`0x8D0`) are `rabbids::InteractiveCallback` instances of `0x270` bytes; their members are the class's own offsets plus the base (`Gameplay/Interactive/interactive_callback.h`). The offsets the old scan listed as unnamed are theirs: `0x680` and `0x8F0` the modifier (`+0x20`, `= +0x20` of the actor), `0x7C8..0x814` the finishing blow's five delegates (`+0x168` test `0x10095720`, `+0x178` last test `0x10097AE0`, `+0x188` begin `0x10098AD0`, `+0x198` use `0x10099080`, `+0x1A8` end `0x100991A0`; each {object, cookie, function, 0}), `0xA48..0xA60` the serum's two (last test `0x10097AE0`, begin check `0x10098B50`), `0x701` / `0x700` the offer and in-use flags, `0x838`, `0x87C`, `0x884`, `0x888`, `0x890` its point height, base direction and base point (`finishHimRefresh`), `0x944`, `0x971`, `0x978`, `0x9A0`, `0xA0C..0xA1C`, `0xAA8`, `0xAEC..0xB00` the serum callback's text, button, action and timed-message fields. `0xB40..0xB54` is `m_Text_ExtractDoctorEye`, a `StringStruct` (0x14 bytes). All mirrored, in the callback class and `bunny_actor_finish_him.cpp` / `bunny_actor_virucide.cpp`.

## 5. The runtime fields (`0xC98..0xEF8`)

| Offset | What | Who | Status |
|---|---|---|---|
| `0xC98..0xCA4` | former survivor's network identity (3 words and a name, `-1` when offline) | ctor, `0x10093820` set -1; `0x10097250` copies it out, `0x10097A70` tests it, `0x10098600` and `0x100A1BD0` (the grab's enter) report to the network through `0x102CD020` only when it's set; the PlayerZombieSpawner's other branch (`0x102373B0`) is the network's | unreachable offline: nothing in the DLL stores a value but -1 for an offline survivor (T93) |
| `0xCA8` | jammer teleporting | brain tick `0x100B2E20` | mirrored (`jammerTeleporting_`) |
| `0xCAC..0xCB8` | jammer teleport points (a container tag, then begin, size, capacity) | take, reset, `0x100A5E40` | mirrored (`jammerPoints_`) |
| `0xCBC` | jammer damage since the last teleport | `0x10097500`, `0x100B2540` | mirrored |
| `0xCC0` | a byte before the jammer's three flags | written by the constructor, the take and the reset (0), read by no code of the DLL | dead |
| `0xCC1..0xCC3` | jammer death finished / searched / handled | `0x10095C40`, `0x10094640`, `0x10098320` | mirrored |
| `0xCC4..0xCD4` | m_Jammer_NeedBooh, her reappearance / re-attack / flicker times | take, reset, `0x100A5EA0`, `0x100B4590` | mirrored |
| `0xCD8` | spitter |  | mirrored |
| `0xCD9` | the spitter's dying zone fired | read by `0x10095E90`, set by `0x10098C60`, cleared by the reset | unreachable (below) |
| `0xCDC..0xCE4` | spit clock, its next time, close-range latch | `0x10094AC0`, `0x10098DB0`, `0x10098FF0`, `0x100B8A30` | mirrored |
| `0xCE8` | the spitter's dying zone's copy | start, take, reset, `0x10093820`, `0x10093C00` | unreachable (below) |
| `0xCEC..0xCF4` | screamer, forced scream, clock, next time |  | mirrored |
| `0xCF8..0xD04` | screamer's spawner list (tag, begin, size, capacity) | `0x100AD8C0` | mirrored (`screamerList_`) |
| `0xD08..0xD14` | screamer's copies (tag, begin, size, capacity) | `0x10094AC0`, `0x100AD230`, `0x100AD830` | mirrored (`screamerCopies_`) |
| `0xD18..0xD20` | screamer's spawn flag, aura time, maximum |  | mirrored |
| `0xD24..0xD27` | super zombie, evolved, explosive, exploded | the reset clears the four with one word | mirrored |
| `0xD28` | the explosive's zone copy |  | mirrored |
| `0xD2C..0xD2E` | first attack, lethal punch, doctor |  | mirrored |
| `0xD30..0xE3C` | the spawner's tuning copy (`ZombiTunning`, 0x10C bytes) | `0x10094350` copies, `0x100994A0` reads | mirrored (`tuning_`, offsets in `zombi_tunning.h`) |
| `0xE40..0xE44` | rage, in the rage radius |  | mirrored |
| `0xE45` | the wolf trap's flag | set by `0x100A12D0`, read by the hub (`0x100B4A05`) | unreachable: no `AI_WolfTrap` object |
| `0xE46` | a byte the start clears | written by `0x1009B4D0`, read by no code of the DLL | dead |
| `0xE54, 0xE58` | idle extra, a missed grab's cool-down over |  | mirrored |
| `0xE5C` | its object's loot callback |  | mirrored (`loot_`) |
| `0xE60` | the climb's variant | `0x10097020` | mirrored |
| `0xE64..0xE70` | the pushed list (tag, begin, size, capacity) | `0x10094AC0`, `0x100953D0` | mirrored (`pushed_`) |
| `0xE74..0xE79` | stuck type, stuck, fake player zombie |  | mirrored |
| `0xE7A, 0xE7B` | former survivor's zombie, killed |  | mirrored |
| `0xE7C..0xE88` | the former survivor's tag: id, score, name, latch | the constructor (`0x100933C0`: id -1, score 0, latch 0; `0x10093820` the name 0), `0x102373B0` sets id, score and name, `0x10094640` (vt+0x50's tail) makes and shows the tag | mirrored (`gamerTagId_`, `gamerTagScore_`, `gamerTagName_`, `gamerTagShown_`, `bunny_actor_gamer_tag.cpp`); nothing is drawn (6.7) |
| `0xE89, 0xE8A, 0xE8B` | sleeper, dead stance, decaying |  | mirrored |
| `0xE8C` | the dying zone's flag | `0x10095E90` | unreachable (below) |
| `0xE90` | bolts in the loot |  | mirrored |
| `0xE94` | the tank's weak point | `0x10094AC0` (the debug marks), `0x10097F20` | unreachable: no `m_Tank` spawner |
| `0xE98` | the object's ScannerPickable (cache) | `0x10094AC0`, `0x10097F20`, gated by `0x101E0570` (the scanner's mode 4 or 5) | unreachable with the weak point |
| `0xE9C` | the puppet's skeleton (cache) | `0x10094AC0`, `0x1009A930` | mirrored (looked up per use) |
| `0xEA4` | the constant 16.0 | written by the constructor and the reset | dead: no code of the DLL reads it |
| `0xEA8` | hit received | `0x10095BF0`, `0x10098720` | mirrored |
| `0xEAC` | the roam's interest point | `0x10096480` | mirrored |
| `0xEB0..0xEB4` | virucide; the tag's HUD element | `0xEB4`: `0x10094640` makes it, `0x10097E10` and the HUD's `0x1012FBC0` clear it | mirrored (`virucide_`; `gamerTag_`, which the HUD owns) |
| `0xEB8..0xED4` | sonar entry (`SonarActor`) |  | mirrored (`sonar_`) |
| `0xEDC..0xEE4` | item policy, virucide rolled, policy |  | mirrored |
| `0xEE8` | the optional zombie object | `0x10094AC0`, `0x10097E10` | unreachable (below) |
| `0xEEC..0xEF4` | rope: skeleton, object, joint |  | mirrored |

## 6. What this sweep changed in the code [V DLL]

Each item is a branch of the DLL that ours did not have, with the case it changes.

1. **The reset** (`0x1009B940`, `BunnyActor::reset`). Ours cleared only some of the fields the DLL clears (the helmet, the armour, the pushed list, the interest point, the virucide, +0xE54, +0xD2C, the bolt count, the finishing blow's callback); it now clears all: the radar jammer's (points `+0xCB0..`, damage `+0xCBC`, flags `+0xCC1..+0xCC3`, `+0xCC4`, times `+0xCC8..+0xCD4`, lethal punch `+0xD2D`), the death flags (`+0xE8A`, `+0xE8B`), the aura (`+0xD18`, `+0xD1C` = -1), the spitter's (`+0xCD8`, clock `+0xCDC`, next time `+0xCE0`, latch `+0xCE4`), the four bytes `+0xD24..+0xD27` (super, evolved, explosive, exploded), the screamer's (`+0xCEC`, `+0xCED`, `+0xCF0`, `+0xCF4`, `+0xD20`), the doctor (`+0xD2E`), the climb's variant (`+0xE60`), the rage (`+0xE40`), the sleeper (`+0xE89`), the hit flag (`+0xEA8`), the sonar entry (`0x101F12E0`), the rope's skeleton and object (`+0xEEC`, `+0xEF0`) and the phases' loop mode (`+0xD7C`). In a run nothing shows it: the DLL resets a zombie when its object is made (before the spawner's take) and on a world reinitialisation (`Modifier::reinit`), never on a zombie that is playing. Checked by `ZOMBI --headless --zreset` (`tools/check_zombie_actor_fields.py`, regress `zombie_actor_fields`). Output change: none.
2. **`m_ScriptPhases` from the data** (the constructor). The reflection fills the vector at the object's creation: Zombie_Actor.reflx carries one phase (no destination, stance 0, speed 1.5, checked at the destination, cut on a hit). The spawner's take (`0x100994A0`) empties it only where it rebuilds it (`m_ScriptedPhase` 0 with a stance but -1, or 1); no spawner has stance -1 (the 1,304 have 0 and up), so every spawned zombie has the take's list. The **previous survivor's infected zombie takes no tuning** (`PlayerZombieSpawner` mode 3, `0x10236ED0`), so it keeps the data's phase: at its first update the hub (`0x100B4880`) starts the scripted move (behaviour `0x23`, the brain's counter `phase 0` -> `1`) before it reacts to anything. Ours started with no phase. Output change: the infected former survivor's first active frames; the regress case `infected_survivor` (`tools/check_infected_survivor.py`) runs the return to it and keeps it under a baseline (the survivor cases leave it asleep in its sector).
3. **The take's hanged-body and offset blocks** (`0x100994A0`): the loot callback's enter and exit saved actions set to the water search's `0x1000027` / `0x1000028` for a zombie with a rope (`+0xE5C`'s `+0x68` / `+0x2D8`, vt+0xFC; the head's cut, `0x10096850`, gives `0x1000008` / `0x1000009` back, `bodyDetached`), and `m_Offset` (the copy's `+0xE30..+0xE38`) into the callbacks' `m_PositionGlobal` (`+0x17C`, `+0x3EC`; `0x100986E0` writes the same two) when any of its three is above 1e-7 (`SPW_ZombieDeadScreen`, 1.25 up). Output change: none in the shipped scenes (a hung corpse is searched only after the cut; the dead-screen zombie is not searched).
4. **The start** (`0x1009B4D0`): the loot callback's modifier off (`MDF_ControlApplySet(+0xE5C's +0x20, 0)`) until the first update decides. Output change: none.
5. **vt+0xBC, `BunnyActor::deactivated`** (`0x10097D80`). A zombie with no health whose death clock counts (`deathCounting`: not `m_KeepCadaver`, a jammer's finished, a former survivor's killed with no loot left) is taken out of the enemy manager's lists (`0x10292B70`) and its sonar entry (`0x101F12C0`) and put on the entity manager's destroy list (`0x102A7010`) when its object stops applying (`Entity::activeUpdate`, `callbackApplyOff`, the reset). The death clears the object's run-time bit `0x40000` (`OBJ_ControlSet`, `deathStart`), so a zombie that dies where the sector system holds its object inactive is destroyed at once; ours left it as a husk the spawner never heard of. Output changes: **`zombie_type_stuck`** (the stuck zombie killed at 10 s is destroyed three frames later: its spawner's status 2 at frame 604, the zombie row's `st 2` from 660, where the baseline kept 1) and **`horde_m03`** (the wave's spawn point z 62.030 -> 62.181 at frame 2110 and the finishing wave's order: the horde kills by `--zpaf` zombies its sector system has inactive, which are now destroyed). `+0x18`'s optional lifetime gate is null in this game (6.8).
6. **Stale comments**: `bunny_actor.cpp` (OT-1057: the armour is set by the take, `armouredTake`), `bunny_actor.h` and `bunny_actor.cpp` (OT-1058: the loot and serum callbacks and the auto-injector are mirrored).

7. **The former survivor's name tag** (`0x10094640`'s tail, `0x1012D2F0`, `0x1012FBC0`, `0x10097E10`; OT-0326 / OT-0351 / OT-0354, A-25) [V DLL, data]. Mirrored whole: `rabbids::Hud`'s tag list (`+0x90`, `UserInterface/Hud/hud_gamertag.cpp`: `gamerTagAdd` sends `gamerTagAdderEvent("gamertag_<id>", name, "<text 7/0x31> <score>", "<identity>")` to FIRe's player 4 and keeps a `HudElement` of that `_fireDPSId` with a reference to the zombie; `gamerTagRemove` sends `gamerTagRemoverEvent` and deletes the element, the HUD's own parts deletion (`0x1012E190`) doing it for every entry and making the zombie forget the element), the actor's fields `+0xE7C..+0xE88` and `+0xEB4`, the spawner's store (`0x102373B0`: the request index 0, the record's score, the name `0x102DA810` of the record's DNA), the per-frame part (`bunny_actor_gamer_tag.cpp`: the tag made once while the HUD's FIRe player is drawn, `vt+0x2C`; the zombie in front of the player along the player's sight, in its line of sight with no angle limit and with the player's view known; its eye 0.2 up through `CAM_View3Dto2D` (view 0, or 2 with the HUD on the GamePad's screen), shown, put at `(1280 x, 720 y)` (`0x10125570`) and its first frame played (`0x10096440(2, 1)`) when inside the screen, hidden otherwise; the element's update every frame) and the teardown's removal. **What it shows: nothing.** None of the nine HUD movies (`tools/zombi/feu.py`, every constant pool and name; FIRe's player 4 plays `HUD.feu`) holds a listener of `gamerTagAdderEvent` / `gamerTagRemoverEvent` or a display object with a `_fireDPSId` of `gamertag_<id>` (nor does any contain the string "gamer"): `zd_fire --run HUD --event gamerTagAdderEvent ...` says "no listener", the element's movie element is never made, and its update sends nothing while FIRe holds none. The tag is a leftover of the Wii U's network games (the survivor's gamertag over a player's zombie), so the live game draws no name over the infected former survivor, as ours. No render case: there is nothing to render. Checked by `ZOMBI --headless --hud --gamertag` (`tools/check_infected_survivor.py`, regress `infected_survivor`): the event with the name, the label and score and the identity flag once at the zombie's first frame, no element property, the removal when the area is left. Output change: none (the headless `--hud` log gains the two events for the infected survivor only).
8. **`+0x18`'s lifetime gate** (T203; `0x1006D370`, `0x10097D80`, `0x10254C90`, `0x10253DA0`) [V DLL, I exe]. AIBasic's `+0x18` (the constructor `0x10251ED0` clears it, the Entity's `0x1025AEA0` after it) is an optional object whose `vt+8` answers "may it go on" and whose `vt+0x48` rewrites a behaviour request: the network replica of an entity. Its four readers (the destruction after the decay, `0x1006D370`; the dead zombie's destruction, `0x10097D80`; the death's start, `0x10254C90`, which calls it and ignores the answer; the behaviour request, `0x10253DA0`) test it for null first. Nothing found stores a non-null into an AIBasic's `+0x18`: a byte sweep of `.text` finds 358 stores of a non-zero value to a `[reg+0x18]` in the DLL; those in the entity base's code (`0x10250000..0x102B0000`) are other structures' fields (the behaviour request's, the entity manager's lists', `0x1025A570`'s command copy, ...), and the two tiny setters, `0x1018E8E0` (called from the game flow, `0x101A9DE5` / `0x101A9E00`) and `0x1026FE80` (from the puppet, `0x100D072B`), are their own classes'; the sites outside that range were not each read [I]. The replica is made by the entity manager's request (`0x102A6A60`), which hands the new entity to gamenet (`vt+0x58`) only when `rabbids::NetworkManager`'s `m_NetworkEnabled` (`+0x39`, read through `DAT_1039526C`) is set; `Mng_Network.reflx` does not set it (its only own field is a base's, `0x40383F62`, 0) and the class's constructor (`0x102D5200`) never writes it (the allocation's zero, [I]), and every other network test (`0x102D5830`, `0x102D5860`, the spawner's, the entity manager's) is behind the same byte. So the gate is null in every offline run and the null-gate path is the path the DLL takes: nothing to represent. [I] only that the exe's gamenet implementation (`gamenet::Implementation`, `0xC9D6B0`) is not read: it would be the writer, and it is not reached without `m_NetworkEnabled`.
9. **Sector activity at the dead zombie's destruction** (item 5's two output changes) [V DLL, exe, measured]. A zombie's object is "active whatever its sectors" while it lives (the data's control flag `0x20000` gives it the run-time bit `0x40000`; every `Zombie_Actor.obj` has it); `deathStart` (`0x10095D50`) clears the bit on the actor's object and its puppet's (`OBJ_ControlSet(object, 0, 0, 0x40000, 0)` twice), so from the death on the object pass's test (`0x602FE0`, mirrored in `World/objects.cpp`) is the sectors': one of the object's sectors raised by `ViD_SectoUpdateApply` (`0x602340`, the player's landing `0x100DB340` with its position, the sector and its `au32_Actif` links), else the object goes inactive (`0x632E70` sets `+0x10000`, `0x630A10` hands the change to the applied modifiers, vt+`0x9C`, whose AI callbacks `0x15FFFF` reach `Entity::callbackApplyOff`, `0x1025AD80` -> `0x1025B8E0` -> vt+`0xBC`). So the DLL itself lets a dead zombie be destroyed once it is out of the active sectors; the exe's rule is what the host mirrors, nothing else deactivates an object. `ZOMBI --headless --object-activity NAME` prints, per frame, an object's run-time bit `0x40000`, `+0x10000` and its sectors with their counters. `zombie_type_stuck`: the stuck zombie's object is in sector 19, whose counter nothing raises (the player stands 10 m away); alive it keeps `0x40000` (frame 601: `keep-active 1`); the lethal paf lands at frame 601, the bit is clear at 602, the object inactive at 603, the spawner's status 2 at 604. `horde_m03`: of the 7,959 rows of `Zombie_Actor` objects (one every 10 frames) 4,009 are `keep-active 0 inactive 1`: the horde's dead zombies in sectors the player's position does not raise, destroyed by the same chain. In both runs the kills are the test harness's `--zpaf` (a paf sent to the zombie nearest the player wherever it stands, through walls and sectors); in play such a zombie would be killed by a thrown explosive, a fire or a shot where the player's sectors reach it, which keeps it active until the player leaves. Not a divergence: the diffs follow from the exe's activity rule and the DLL's clearing of `0x40000`; nothing to change.

## 7. What isn't mirrored

(The former survivor's name tag is mirrored, 6.7; the `+0x18` gate is proved null, 6.8.)

- **Everything in 3.'s proofs**: the attack base's default hit and `0x1F`, the generic enemies, the shield and nemesis classes, the spitter's dying zone, the tank's weak point, the wolf trap, the network identity, the optional object `+0xEE8`, `vt+0x190`, `BeforeDestroy_InteractiveTemplate_CB`: unreachable with the shipped data, so documented, not stubbed.

## 8. Checks

`tools/check_zombie_actor_fields.py` (regress `zombie_actor_fields`): the reset on five types of zombie (`--zreset`), the stuck zombie's destruction after its death, the hanged corpse's loot callbacks' saved actions (`0x1000027` / `0x1000028`, then `0x1000008` / `0x1000009` after the head's cut) and the Bunker's `SPW_ZombieDeadScreen` zombies' `m_Offset` (0, 0, 1.25) in both callbacks' `m_PositionGlobal` (`ZOMBI --headless --loot-callbacks NAME`: a `lootcb` row per change, the enter's and the exit's saved action and point). `tools/check_infected_survivor.py` (regress `infected_survivor`): the infected former survivor's zombie from its sleep to its first active frames: the data's phase and the name tag (6.7). The cases `zombie_type_stuck` and `horde_m03` carry the deactivation in their baselines (`--object-activity NAME` shows the sectors, 6.9).
