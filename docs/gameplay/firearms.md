# Firearms: the Browning HP pistol

Research for the first fire-arm, the Browning HP pistol: the objects and values, how the player has it, aiming down the sights, the shot (its rays, dispersion, penetration, the bullet and its impact), the damage to a zombie, the reload and the ammunition, the recoil, the feedback (muzzle flash, casing, sounds, impacts, the noise), the HUD and the animations, then a staged plan. The melee weapons, the paf system, `Weapon_Entity` / `Weapon_Entity_HandToHand`, the crosshairs and the zombie's damage are [melee.md](melee.md); the zombie is [zombies.md](zombies.md); the player's actor, behaviours and camera are [../player.md](../player.md). Sections:

1. Summary
2. The pistol
3. Input and behaviours
4. The shot
5. Damage
6. Reload and ammunition
7. Aiming, recoil and the camera
8. Feedback: flash, casing, sounds, impacts, noise
9. The HUD
10. Animations
11. What the engine has and lacks
12. Implementation plan
13. Open questions

**Conventions** as [melee.md](melee.md): `0x10…` the DLL, others the exe; [V] / [I]; `PA+0x…` the player's actor (`rabbids::PlayableActor`), `WE+0x…` the pistol (`rabbids::Weapon_Entity`), `WP+0x…` its weapon puppet (`rabbids::Weapon_Puppet`), `FP+0x…` the player's first-person puppet (`rabbids::HumanPuppetFPS`). The pistol's values are `WPN_HandGunBrowningMP_Entity.reflx` (`A8D00486`) over `rabbids_Weapon_Entity.rflxi` (`46D02623`); the player's `PC_Actor.reflx` (`A8D00068`).

## 1. Summary

- **The pistol** is `WPN_HandGunBrowningMP_Entity.obj`, a plain `rabbids::Weapon_Entity` (no fire-arm subclass), with its first-person puppet `WPN_HandGunBrowningHP_PuppetFirst.obj` on `RightProp1`; in hand its kit `HumanFPSActionKit_WP01_Pistol.ack` replaces the arms' actions 20–100, as the bat's does. **13 rounds**, 77 damage, a semi-automatic shot every 0.3 s, a 1° cone standing (2° moving), weapon type 1 [V data].
- **Nobody starts a new game with it**: the first survivor loots it in M01 from "John Doe" (8 rounds, 9 spare, after the bat); every reborn survivor starts with the bat out and the pistol holding 6 rounds. The clip lives in the inventory's slot, so holstering keeps it (2.3).
- **On PC it fires only while aiming** (right mouse held, then the left; the left alone shoves). The press is kept 0.3 s, waits out the first 0.2 s of the raise, and starts behaviour `0x20`; the shot's hits are found **at the press**: a ray from the camera along the view, the direction tilted at random inside the cone, then the bullet's ray (100 m, at most 3 hits) that **only grids, glass and water let through** (4.2).
- **The bullet** is a real object (`Projectile_Bullet`, 400 m/s) launched from the muzzle per hit, but it **impacts on its first update**: the impact effect (`Effect_BulletImpact`) sends the paf **`0x101`**, damage 77 × the distance curve (1 to 12 m, 0.468 past 40 m), impulse 10, the hit body part; the zombie's hit multiplies a head hit by 3 (231), so **two headshots or five body shots** kill within 12 m, and a head hit within 3 m has a 14 % chance of an instant kill (4.3–5).
- **Each shot** also costs a round (hit or miss), plays the shot sound (a reverb variant by the room), a muzzle flash with a 0.15 s light, a casing, sparks and a bullet hole by material, kicks the view up about 5° (never sideways; quick shots climb to 11.5°, and the next shot follows the kicked view), and **alerts the zombies within 35 m** for 2 s (8).
- **Aiming** zooms the FOV from 60° to 52.2° over 0.375 s and shows the `viseur1` crosshair (three marks, opening with movement and on each shot); the speeds come from the handling level (0 in a new game: the take-out 1.08 s, the reload 0.93×) (7, 9).
- **The reload** is R held (or automatic 0.5 s after a dry click), behaviour `0x22` (34 `Reload`, 3.48 s at level 0), the rounds moved from the backpack's handgun ammunition on its signal list 1010; the HUD shows RELOAD at 3 rounds or fewer (6, 9).
- **The engine** already takes the pistol out, aims it and shows its ammunition; it lacks the multi-hit rays against the zombies' bodies, the shot, the bullet and impact classes, the zoom and recoil, the reload, the inventory and the effects: seven packages (12).

## 2. The pistol

### 2.1 Objects (`_kit_PC_weapons.wor`, `F6000AAC`) [V data]

| Object | Key | AI | Components |
|---|---|---|---|
| `WPN_HandGunBrowningMP_Entity.obj` | `A8D00485` | **`rabbids::Weapon_Entity`** itself (`A8D00486`; the base class, no fire-arm subclass) | ACI `_FPS` ID 5 → **`HumanFPSActionKit_WP01_Pistol.ack`** (`5AD048DF`); `_TPS` ID 6 → `HumanThirdActionKit_Pistol.ack`; `_MP` ID 7 → `HumanFPSActionKit_WP01_Pistol_MP.ack` (the Wii Remote's, game flag bit 12) |
| `WPN_HandGunBrowningHP_PuppetFirst.obj` | `5AD0431C` | `rabbids::Weapon_Puppet` (`5AD04321`) | visual `m_weaponBrowningHP.PC.geo`; skeleton `weapon_BrowningHP.skn` (`C5D00171`); ACI → **`WEAPON_01_HandGun.ack`** (`5AD02B7C`); sound kit `Wea_HandGun.snk` (`94D0157C`); particles `.par` `06D10E67` (`BrowningHighPower_{Light,Heavy}_{Weapon,Hand}_1.pam`); apply rank 13, control `0x400C43` |
| `WPN_HandGunBrowningHP_PuppetThird.obj` | `5AD0431F` | `rabbids::Weapon_Puppet` | the third-person copy (the entity's `m_PuppetsContext.puppets[1]`, taken while its holder's puppet is the third person's: [player.md](../player.md), The swap) |
| `Projectile_Bullet.obj` (`_kit_projectiles_effects.wor`, `5AD02962`) | `5AD02985` | `rabbids::Projectile_Bullet` (`5AD02986`) | visual `m_weaponHandGunBullet.PC.geo`; a trail (`.trg`, `VFX_Trail.mat`); rank 32 |
| `Effect_BulletImpact.obj` | `5AD02966` | `rabbids::Effect_BulletImpact` (`5AD02967`) | |

The entity name says "MP" and the puppets "HP"; there's no other Browning entity in the data. The skeleton's bones: `MagicBox`, `B_weaponBrowningHP` and its children `…bullet`, `…cartridge`, `…charger`, **`…fxGun`** (`0x862F0AC5`, the muzzle: weapon type 1's bone in the table `0x1004D870`, so the weapon's matrix, 4.3), `…hammer`, `…slide`, `…trigger`, and `…fxEject` (under the slide). The puppet's `m_CompPart_Charger` names bone hash `0x2C8D7844`, which isn't in this skeleton (and its template is null).

**Weapon puppet kit** `WEAPON_01_HandGun.ack` [V]: 0 `Wait` (0.333 s, loops), 1 `Shoot` (0.2 s), 3 `Reload` (3.233 s), 4 `ReloadEnd` (no item), 5 `WaitEmpty` (0.333 s, the slide back), 6 `LastShoot` (0.2 s), 13 `HandGun_Reload_Expert` (2.867 s).

### 2.2 Values [V]

`rabbids::Weapon_Entity` (hash `0x43C9E1AA`, size `0x6C0`, registration `0x1005AD70`, constructor `0x1004F100`, vtable `0x1031F898`); its `m_Attack_Primary` is a `rabbids::AttackType` (`0x1004D5C0`). Offsets are the registration's. Fields the Browning's `.reflx` doesn't set keep the class defaults (marked *d*); the `.reflx` also carries about 40 hashes the class doesn't register (stale fields, ignored).

| Field | Offset | Browning | Notes |
|---|---|---|---|
| `m_Attack_Primary.m_Damage_Normal` / `_Perk` | `+0x1D4` / `+0x1D8` | **77** / 88 | the firepower perk's (a workbench upgrade) |
| `.m_Damage_CoefByDistance` | `+0x1CC` | `crv_dmg_L9A1 Browning` (`600043BC`) | distance (m) → factor: 1 to 12 m, then linear to 0.468 at 40 m, 0.468 beyond (15 m 0.943, 20 m 0.848, 30 m 0.658) |
| `.m_Damage_PenetrationPercentReductionAfterFirst` | `+0x1DC` | 0.3 | × (1 − 0.3 n) for the n-th object a bullet reaches (4.2) |
| `.m_PhysicsImpulse` | `+0x1E0` | 10 | |
| `.m_ShootAnimTimer_BeforeSkip` / `_WithPerk` | `+0x1B0` / `+0x1B4` | **0.3** / 0.24 s | the shot's length: the fire rate (4.1) |
| `.m_Reloading_Duration`, `.m_Firing_AnimationSpeed`, `.m_Reloading_AnimationSpeed` | `+0x1BC`, `+0x1B8`, `+0x1C0` | 0.3, 1 *d*, 1 *d* | 6 |
| `.m_Charging_Duration`, `.m_ShootIsContinue` | `+0x1C4`, `+0x1C8` | 0 *d*, 0 *d* | semi-automatic |
| `m_Projectile_ClipCapacity` / `_Perk` | `+0x254` / `+0x258` | **13** / 16 | |
| `m_Projectile_ReserveCapacity` / `BeginningReserveCapacity` | `+0x25C` / `+0x260` | 0 / 0 *d* | the reserve is the inventory's (6) |
| `m_Projectile_Type` | `+0x264` | 0 *d* | copied to the bullet, unused by its paf (the paf type comes from the weapon type, 4.5) |
| `m_ProjectileCount_ByShot`, `m_Projectile_RateOfFire` | `+0x268`, `+0x26C` | 1 *d*, null *d* | |
| `m_Projectile_PenetratingPower` / `_Perk` | `+0x270` / `+0x274` | 0.5 / 0.5 | 4.2 |
| `m_Projectile_Obj` / `m_Effect_Obj` | `+0x244` / `+0x24C` | `Projectile_Bullet.obj` / `Effect_BulletImpact.obj` | |
| `m_WeaponType` / `m_Weapon_AttachType` | `+0x278` / `+0x27C` | **1** / **1** (`RightProp1`) | type 1 = handgun (the HUD's icon 3, the paf type `0x101`) |
| `m_ComputePafOnShoot` | `+0x280` | **1** | the hits are found at the press (3.1, 4.2) |
| `m_HaveAutoReload_Allowed` / `_WhenClipCapacityEmpty`, `m_HaveReload_AfterShoot`, `m_AutoReload_AfterShoot`, `m_Reload_OneByOne`, `m_Reload_BlankShotBeforeForced` | `+0x281`..`+0x28D` | all 0 *d* | 6 |
| `m_SignalAnimation_HaveShootSignal`, `m_DRC_HaveAimApplication` | `+0x285`, `+0x286` | 0 *d* | the shot at the press, no GamePad aiming |
| `m_Reload_PercentRemainingForWarning` | `+0x288` | 0.3 *d* | 9 |
| `m_Prescision_OpeningAngle_Idle` / `_Perk` | `+0x290` / `+0x294` | **1°** *d* / 0.75° | the dispersion cone, standing (4.2) |
| `m_Prescision_OpeningAngle_Move` / `_Perk` | `+0x298` / `+0x29C` | **2°** / 1.75° | moving |
| `m_Precision_Automatic_ShootContinue` | `+0x2A0` | `crv_weaponprecision_Automatic_Browning` (flat 1) | |
| `m_Dispersion_HitPoint_Offset`, `m_Dispersion_Factor` / `_WithPerk`, `m_Dispersion_Offset` | `+0x2A8`, `+0x2AC` / `+0x2B0`, `+0x2B4` | 0, 0 / 1 *d*, [] *d* | the shotguns' per-pellet offsets: none |
| `m_HeadShot_Proba` | `+0x1A8` | `wpn_critcalproba_handgun` (14 % flat, 0–3 m) | the critical, 4.2 |
| `m_Crosshair_Id`, `_FrameScaleMin` / `Max` (`_WithPerk`) | `+0x200`, `+0x224` / `+0x228` | **1** (`viseur1`), 30 / 60 (22 / 55) | 9 |
| `m_Crosshair_Dispersion_SpeedBlendDown` / `_ShootBlend` / `_SpeedBlendUp` | `+0x238` / `+0x234` / `+0x23C` | 0.3 / 1 / `crv_Crosshair_BlendUpBySpeedPercentPlayer` | |
| `m_Crosshair_Shoot` / `_Idle` | `+0x214` / `+0x21C` | `Crosshair_Shoot.crv` (0..0.28 s) / `Crosshair_Idle.crv` *d* | `Shoot` keeps its last x (0.28) at `+0x5E8` |
| `m_AimInCurve` / `m_AimOutCurve` | `+0x2D8` / `+0x2E0` | `PadControl_View_AimingZoomIn` (1 → 1.15 over 0.3 s) / `…ZoomOut` (1.142 → 1 over 0.4 s) | the aim's zoom, 7 |
| `m_AimRotationCoef` / `m_AimMoveCoef` | `+0x2E8` / `+0x2EC` | 1 *d* / 1 *d* | |
| `m_IKRotationCoef_Default` / `_Aiming`, `m_IKStrafeCoef_Default` / `_Aiming` | `+0x2C8`.. `+0x2D4` | 1 *d* / 1.5, 1.5 / 2.5 | the arms' lag (7) |
| `m_Recoil_VerticalOffsetCurve`, `_GaugeCurve`, `_VerticalAnimCurve`, `_VerticalAnimGaugeFactor`, `_VerticalRestoreSpeedCurve` | `+0x3AC`..`+0x3CC` | `ShootRecoil_BrowningMP_*` | 7 |
| `m_HandlingUpgrade[5]` | `+0x35C` | vertical offset factor 1 / 0.8 / 0.6 / 0.4 / 0.25, horizontal 1, gauge 0.1, vertical anim 1 / 0.9 / 0.9 / 0.8 / 0.75 | by handling level, 7 |
| `m_ListStimulus_AtShoot` | `+0x46C` | {type 16, 2 s, radius **35**, priority 0, path radius 10} | 8.5 |
| `m_Footkick_AnimSpeedRatioCurve` | `+0x300` | `PushBack_AnimSpeedRatio_Browning`: 1 to 0.35, 0.694 at 0.44, 0.616 at 0.6, 0.497 at 0.84, 0.94 at 1 | the shove with the pistol in hand ([melee.md](melee.md) 3.4) |
| `m_Rumble_Shoot` / `_Reload` / `_Paf` | `+0x308` / `+0x324` / `+0x340` | {2, 0.7, 0.2 s} / {1, 0.4, 0.2 s} / *d* | the pad only |

The weapon's init (`0x10059B80`) copies the attack's values (`0x1004D570`: the damage into `+0x1EC`, the timer into `+0x1E8`) and then the data into the runtime values: `+0x4B0` = the clip's capacity (`m_Projectile_ClipCapacity`), `+0x5D0` / `+0x5D4` = the idle / move opening angles, `+0x6B8` = `m_Projectile_PenetratingPower`, `+0x5FC` / `+0x600` = the crosshair's frames, `+0x694` = the shot's stimuli; then the perks' pass (`0x10054F80`, [workbench.md](workbench.md) 2: the perks the data and the game player give) and `+0x4B4` the clip = full, before the game player's perks; `+0x4AC` = the damage curve's last x (**100 m**, the rays' length); and `+0x4B8` (the "automatic re-fire" flag, 3.1) = 1 only for weapon types 2, `0x11` and `0x12`: 0 for the Browning [V].

The puppet (`Weapon_Puppet`, `5AD04321`): `m_VFX_MuzzleFlash` `VFX_MuzzleFlash_Gun_1st_Level1.obj` (`06D010F3`), `m_Cartridge_VFX_Template` `VFX_Cartridge_Handgun.obj` (`5800B1A9`), `m_Cartridge_Template` null *d*, `m_Cartridge_DelayBeforeEjecting` (`WP+0x308`) 0 *d*, **`m_HaveLastShootAnimation` (`WP+0x32C`) 1**, `m_Weapon_AttachType` −1 *d*, `IGNORE_IMPACT_TIMER` 0.3.

The bullet (`Projectile_Bullet`, hash `0xC93950D9`, size `0x240`, registration `0x1004C250`, vtable `0x1031F4B8`; bases `Projectile_Ray` (`0xC0A42534`, `0x1004D190`: `m_Trail_Sfx_Template` `+0x228`, `m_TimerPenetratingNextImpactBeforeDead` `+0x230`), `Projectile_Base` (`0x10045C80`: `m_ProjectileSpeed_ByLifeTime` `+0x60`, `m_ProjectileVisual` `+0x68`, `m_AutomaticDesactivateAtSpawnEffect` `+0x70`, `m_AutoDeleteByEffect` `+0x71`, `m_ListStimulus_Impact` `+0x74`, `m_ListStimulus_Start` `+0x84`), `AIBasicWithFSM`): speed `crv_speedbylifetime_bullet` (**400 m/s**, flat), `m_TimerPenetratingNextImpactBeforeDead` 0.1 s *d*, `m_AutomaticDesactivateAtSpawnEffect` 0, `m_AutoDeleteByEffect` 1 *d*, `m_ListStimulus_Impact` {16, 1 s, 8 m, 0, 5 m}, `m_ListStimulus_Start` {16, 5 s, 15 m, 0, 10 m}. (The `.reflx`'s `m_Cartridge_*` fields aren't registered by the class: stale.)

The impact (`Effect_BulletImpact`, hash `0x7FD9CC58`, size `0x130`, registration `0x1003CBA0`, vtable `0x1031E158`; base `Effect_Base`): `m_BulletImpact_LifeTimeMax` 0.1 s, `m_Effect_ShootImpulse` 30 (not read by the bullet's path), `m_EffectsType` [], `m_ListStimulus_Effect` {16, 5 s, radius 0, 0, 0}.

### 2.3 Getting it [V data and code]

**A new game doesn't start with the pistol, and no script gives it.** The first survivor loots it in M01 from the previous one, "John Doe"; **every reborn survivor** (after a death) starts with it.

- **The new game** (`0x101BB750`: the save manager's current profile = `m_DefaultProfile`, `rabbids_Universe.reflx` `2DD0068A`, `rabbids::SaveManager` `0x81459685` at the universe's `+0xA4`, the profile at `+0x340`): the player's `inventoryLayout` is {10 slots, 6 holsters, items [503 (the torch, on) count 0]}, `currentItem` 0: **no weapon** (only the boots' shove). `SEQ_Walkthrough_Mission_01`'s init (0.5 s) runs `Exec_ResetPlayerHealthAndFlashLight` (`0x10021F30`: health to the maximum, the battery `PA+0xEC0` and the torch item's count 99), which makes up for the profile's battery of 0.
- **John Doe**: the profile's `lastZombie` is a fake player zombie (`m_IsInfected` 1, `fakePlayerZombie` 1) in world 1 at (−43.947, −10.136, 58.024), next to the bat's pickup, with the inventory **{1 × 8} {101 × 9} {202 × 1}**: the Browning with 8 rounds, 9 handgun rounds, a first-aid kit. `rabbids::PlayerZombieSpawner` (`PlayerZombieSpawner.obj`, `_kit_interne`; update `0x10237C10`) spawns him when the save's `lastZombie.world` is the map's id (the session's `+0xA8` = the `MapOverwriter`'s `m_MapId`, 1 in M01a): a `Zombie_Actor` copy (`0x10236ED0`), infected so walking; on spawn (`0x102373B0`) a fake one gets 100 health × the difficulty's factor (`0x10098870`) and his body's `AI_InteractiveObjectCallback` the loot type 9 with `m_itemsToLoot` (`+0x570`) filled from that inventory ({type, count, 100 %}, `0x10178170`); the loot screen moves an item with `0x101F3720` → `0x101F31E0(type, pos, count, countMax)`.
- **M01's objectives** (`LD_MissionObj_SEQ_M01`, `DAD02312`): so04 "FIND PREVIOUS" → so05 "PICK UP BAT" (`Test_IsItemInInventory` 6) → so06 "KILL INFECTED" → **so07 "PICK UP BuG_OUT BAG"** (`Test_IsItemInInventory` 1: the Browning) → so08 "SECURE AREA". `SEQ_Default_TUTO_BaCKPACK` shows tutorial 8 4.5 s after item 1 is in the inventory; `SEQ_Default_TUTO_HANDGUN` (`DAD0280B`) shows tutorial 3 while the pistol is in hand (`Test_HasWeaponInHand`, `AppInventory::WeaponParam` 1), hides it on the aim (`Test_CheckInputs` action 7), shows it again when zombies target the player and hides it 8 s later.
- **The rebirth** (`0x101A03E0` → `0x101BB790`): the player state is `m_RebirthState` (`+0xA30`): [503 count 1, **6** (the bat) count 1, **1 count 6**], whose torch `0x101BDDF0` then fills (count and maximum 99, [inventory.md](inventory.md) 3.3) (the default flow `+0xE0` = `0x6F`; a `MapOverwriter`'s `m_RebirthRule` 2 makes it `0xA3`, bit 7: the default profile's state instead). So a reborn survivor has the bat out and **the Browning with 6 rounds and no spare ammunition**.
- **The leftover fake save**: `MSafeHouseRo_M01a_ActivateLights_LD`'s `rabbids::MapOverwriter` (`511147CA`) has `m_HasFakeSave` 1 and a `m_FakeSave` ([502], John Doe {1 × 7, 101 × 10, 202}), which nothing reads besides its constructor, copy and destructor (`0x10242D70`, `0x10242EA0`, `0x102432E0`) [V by absence].
- **The pickups**: `PFB_Pick_Weapon_Handgun` (`Pick_Weapon_Handgun.reflx` `5AD03F75`: `m_Pickable_InventoryType` 1, template `A8D00485`, count 13; 2.5 m, 30°) exists only as the kit template and once in M14 (`0A101F5A`, `MBrkLnCh_M14_SaveYourArse_LD`, after `Exec_InventorySetNaked`); M01 places none. Handgun ammunition: `PFB_Pick_Ammo_Handgun` (`5AD03F81`: type **101**, count 15, `m_Pickable_CapacityMax` 20, the stack's size); `SafeHouse_Common`'s four give 5 each.

**The inventory** (`PlayerInventory.reflx` `6D0025CE`): `rabbids::Inventory` (`0xC8BAFFAE`, size `0x590`, **`PA+0xDB0`**; made at the actor's init `0x100E2BD0` from `m_BackPack_Inventory_Template`, `PlayerInventory.obj`, by `0x100D8D80`): `m_InventoryItemsTemplate` (`+0x30`, 112 × {`m_ItemType`, `m_ItemTemplate`: the pickup prefab}), `m_InventoryItems` (`+0x570`: one entry per type, {type, a duplicated pickup prefab}); every count lives in `rabbids::AppInventory` (`0x45260722`, size `0xA10`, the Inventory's `+0x580`, the GamePad's application 0xC; `0x1024A5F0`): 30 slots of `0x1C` at `+0x144` ({type, count `+4`, countMax `+8`}), `m_NbSlot` `+0xD8`, `m_NbHolster` `+0xDC`, the equipped slot `+0x8EC`. Item types: 1 the Browning, 2 / 3 / 4 shotgun / sniper / crossbow, 6 the bat, 11–20 the other guns (13 Desert Eagle, 14 P226), 21 / 22 nailed bat / shovel, 81 / 82 / 85 grenade / molotov / flare, **101** handgun rounds (weapon types 1 and 14 → 101, `0x10053670`), 102–110 the other rounds, 202 first-aid kit, 502 / 503 the torch off / on (its count the battery), 507 auto-injector, 520 / 521 the Prepper Pad. The load (`0x101F9610`) clamps each slot: a weapon's countMax is its instance's clip capacity (13), its count the rounds in it (or 13 when negative or too many); ammunition's countMax the pickup's `m_Pickable_CapacityMax`. `PickableObject` (`0xFBF0AB1A`, size `0x648`, `0x1016A100`): `m_Pickable_InventoryType` `+0x430`, `_CapacityCount` `+0x434`, `_CapacityMax` `+0x438`, `m_TemplateItem_Reference` `+0x450`, the item's instance `+0x4A8` (`OBJ_Duplicate`d on demand, `0x10169600`, whose init fills the clip). **Correction for [melee.md](melee.md) 2.3** and `PlayableActor::weaponInHand`: `PA+0xDB8` / `+0xDC4` is a weapon list only the respawn fills (`0x100E13A0` → `0x100E5E90`; versus, `m_WeaponInventory_Size` 2), empty in the campaign; the campaign's inventory is `PA+0xDB0` and its `AppInventory`.

**Picking up and selecting** [V]: a pickup (`0x101698D0` → `0x100DC1D0` → `Inventory::Add` `0x1024A110` → the application's add `0x101F31E0` / `0x101F77A0`) **starts behaviour `0x25` (mode 2) for a weapon when nothing is equipped** (`+0x8EC` −1): the bat comes out when picked up; the looted pistol doesn't, the bat being out [I: that the loot takes the same branch]. The selection (`0x100E6BE0(type)`): the item's instance (`WE`), the application's current slot, **the clip (`WE+0x4B4`) = the slot's count** (`0x101F7030`; so a selected pistol has the rounds the slot remembers, not a full clip), the perks from the save (`0x1019A240` → `0x10054460`), `PA+0xDD8` = it, then the switch (`0x100E6890`). The slot follows the clip: each shot takes one from the slot too (`0x10058F90` → `0x1024A2E0`), the reload moves rounds from the ammunition stacks into it (6), the arming makes it the equipped slot (`0x1024A7E0`). **Holstering keeps the rounds.** The tools' `zd_WeaponGive` puts the weapon in the inventory with a full clip unless told otherwise (deviations.md #7).

### 2.4 In hand [V]

The take-out, the re-equip, the lowering and the switch are the bat's ([melee.md](melee.md) 2.3; `playable_actor_weapon.cpp`): `0x100E6890` → `0x100E6170` → `0x100E5E00`, `Puppet::SetWeapon` (`0x10275AF0`) hangs the weapon puppet on `m_Weapon_AttachmentBoneIndexes[1]` = **`RightProp1`** (`m_Weapon_AttachType` 1) with a table link, and the puppet's AI update merges the kit (`0x10074960`): `ACT_KitMerge(kit, the entity's ACI ID 5, flags 0, 20, 100)`, the same call and range as the bat's, so the pistol kit replaces slots 20–100 and the ones it lacks are empty (10). A plain `Weapon_Entity` is held by `vt+0x12C` = `0x10059480` (follow mode 2: its object copies its puppet's, the hand's), not the hand-to-hand's father link.

The arming (state 7's enter, `0x10052CC0`) also: the reload's state reset (`0x10059200`), `+0x4B9` = 0, the HUD reload state (`0x10053DB0`), the crosshair (frame at its minimum, one update, crosshair 0 current and hidden), the **draw sound** (`vt+0x94(4, …, 3, the sound area at the weapon)`: the weapon puppet kit's item 4), and **`WE+0x4D0` = a reference to the holder's first-person puppet object** (the object every ray of the weapon ignores, 4.2). The ready state's enter (`0x10053F50`) plays the weapon puppet's 0 `Wait`, or 5 `WaitEmpty` with an empty clip; its update (`0x10053F10`) asks for the reload's wait (event `0xE`) only with an empty clip and both `m_HaveAutoReload_*` set (never for the Browning).

**Speeds** [V]: the lowering plays at the handling level's `m_speedRatio_Switch_In` (`+4`) and the take-out at `m_speedRatio_Switch_Out` (`+8`) (7.1): handguns **0.8** at level 0 (levels 1–4: 0.9, 0.97, 1.03, 1.1), so 30 `TakeOut` lasts 0.867 / 0.8 = **1.083 s**, 49 `TakeIn` 0.541 s, 54 0.5 s. The bat belongs to no category: 1, as the engine has it.

**The weapon cycle on PC** (the controller's end, `0x100F30F4`..; not while action 5, the scope, is held) [V]: a press of action **23** (the wheel up; mask `0x800000`, condition `+0x88`) arms `m_SpoolableActions[1]`'s timer `PA+0xB88` with its delay `PA+0xB84` (0.3 s); else a press of action **30** (the wheel down) arms `PA+0xB90` with `PA+0xB8C` (0.3 s); the actor's update (`0x100DB340`) counts them down. While one runs, out of a crouch area and deep water, `CanDo(0x25)` and the puppet's flag list `0x177C` not live: **behaviour `0x25`** (vtable `0x1031A938`, `0x14` bytes: `+8` aim afterwards, `+0xC` the mode, `+0x10` a type; made by `0x100D8920` with mode 0 for 23, 1 for 30, type −1), its timer cleared. (Mirrored since the inventory's package 2: [inventory.md](inventory.md) 4.2.)

```
enter 0x100F83A0: PA+0xDF8 = the type in use; a type: select it (mode 2); mode 0: 0x100E6B20 → 0x1024A3E0 → 0x101F70A0, the next
    melee slot (types 6, 0x15, 0x16) after the equipped one, wrapping, never the current one; mode 1: 0x100E6B80 → 0x1024A4C0 →
    0x101F74B0, the previous non-melee weapon (0..0x56, 0x12E, 0x12F; duplicate throwable stacks skipped, 0x101F69E0); nothing
    found: no switch (the boots and "no weapon" are never picked); the selection 0x100E6BE0
update 0x10104290: done once the switch is over (0x100E6AC0: 49 / 54 not playing, 30 neither pending nor playing); aim wanted
    during 30: +8 = 1, done
stop 0x100F8F40: +8: the aim (0x32) started
```

So with the bat and the pistol, **the wheel down takes the pistol out and the wheel up the bat**. The keys 1–4 (actions 11–14: the application's hotkeys `+0x894`..`+0x8A0`, its use-slot `0x101F8B30`) aren't traced [I]. After an empty clip with no rounds left, the controller's last part (types `0x51`, `0x52`, `0x55`, `0x12E`, `0x12F` only, `0x100EC270`) switches to a holstered gun with rounds, a throwable, the bat, then the pistol (`0x101FA530`, `0x101FA4A0`, `0x101FA630`, `0x101FA670`): never for the Browning.

## 3. Input and behaviours

### 3.1 The weapon controller's fire-arm path (`0x100F1A90`) [V]

The press is read as for the bat ([melee.md](melee.md) 3.1): **only while action 7 (aim, the right mouse) is held**, action 6 (attack, the left mouse) just pressed (or held, for a continuous attack with rounds) is kept 0.3 s (`+0x8C`, `TIME_Elapsed`). Without the aim the left mouse is the push (action 9), with the pistol in hand as with anything else; so **on PC the pistol fires only while aiming** (no hip fire) [V `0x100F1F8C`..`0x100F2334`; the user's retail check, 2026-10-01]. With a press waiting, not in deep water (`0x10273F60`) and the weapon in use (`PA+0xDE0`) not hand-to-hand (vt+`0x120` null):

```
fire = no shot handle (+0x88) and CanDo(0x20)
    (else, a continuous weapon in use (0x100F3890) whose release, behaviour 0x21, runs: 0x21 killed, not to be resumed,
     and fire (0x100F2496..0x100F2510, 8.6): not the Browning)
chain = the last shot's handle (+0x88) not released and its behaviour 0x20's vt+0x34 (0x1025E470 → PA vt+0x1F8 → WE vt+0x134
        0x100510A0: the holder's signal list 6003 live, or the shot's timer WE+0x6A4 ≥ m_ShootAnimTimer_BeforeSkip)
if (fire or chain) and !isRunning(0x20) and the puppet's signal list 6007 isn't live:
    hits = [] (room for 10)
    if m_ComputePafOnShoot (WE+0x280, 1):
        WE+0x5C8 = actor speed (vt+0x6C) > 1e-7                         // moving: the wider cone
        WE+0x5E0 = FP(kind 1)+0x768, or FP+0x764 × 0.5 when +0x768 is 0  // the automatic precision curve's x
        WE vt+0x144(0, hits)                                              // 0x100576E0: the rays, 4.2
    action = 0x100E5C30(0): the weapon in hand's vt+0x118(0) (−1 for a Weapon_Entity, 0x1008F4E0) → 40,
             41 when the clip is empty (0x100542C0)
    b2 = the puppet has a kind-2 puppet
    controller+0x1F4 = the weapon's ammunition (0x100533B0)
    if WE+0x4B8 and WE+0x4B9 and the clip isn't empty:    behaviour 0x5F (0x100EB560) started directly  // not the Browning
    else: behaviour 0x20 (0x100EB5A0, vtable 0x1031A2AC), init 0x1025EBF0(attack 0, hits, action, b2),
          started resumably into +0x88
    PA vt+0x12C → 0x100E22D0: PA+0xBC0 (u16) = 0, PA+0xBC2 = 0
    +0x8C = +0x98 = −1                                    // both presses consumed
+0x5C = −1.35                                             // the push locked out 0.35 s
```

So a shot's hits are found **in the controller, at the press**, from the aim matrix the actor's vt+`0x48` copied from the camera this frame (`0x100E6DF0`: the camera's object, last frame's, rank 50), before the behaviour runs. Signal list 6007 is the start of the raise (47 `NeutreToAim` 0–0.167 s, 62 `RushToAim`, 51's `NeutreToAim` leaf): **a press in the first 0.208 s of the aim waits** in the 0.3 s buffer (47's 0.167 s at the handling level's 0.8, 7.3).

The rest of the controller's gun paths: the reload (action 20, `0x100E6880`, behaviour `0x22`: 6), the aim (behaviour `0x32`, with mode 1 when a one-by-one reload is interrupted: 7), the weapon cycle (actions 23 / 30, behaviour `0x25`: 2.4) and the reload prompt (`PA+0xDE8`, `0x100E6330`: 9).

### 3.2 The behaviours (the player's table `0x1000CF80`) [V]

| Id | Prio, ch, bl | Class / functions | What |
|---|---|---|---|
| `0x20` | 4, `0x41`, `0x40` | vtable `0x1031A2AC` (made by `0x100EB5A0`): init `0x1025EBF0`, enter `0x1025E4C0`, update `0x1025E900`, stop `0x1025E690` | **the shot** (the shared shoot base the swing `0x3F` uses too) |
| `0x13` | 2, `0x40`, `0x40` | vtable `0x1031A458` (made by `0x100D84B0`): update `0x1000E7D0` | **the arms while aiming**: 43 / 42 (3.4) |
| `0x32` / `0x33` | 3, `0x31`, `0x30` / 3, 0, `0x50` | `0x100F6AD0` / `0x100FA8F0` / `0x100F8C10`; `0x100EB660` | the aim and its end ([melee.md](melee.md) 3.2; 7) |
| `0x21` | 5, 1, `0x40` | vtable `0x1031A2E4` (made by `0x1000DAA0` / `0x100D8570`): enter `0x1000E6F0`, update `0x1000E980` | a continuous attack's release (8.6) |
| `0x22` | 3, `0x11`, `0x10` | `0x100EB500` | the reload (6) |
| `0x25` | 4, `0x11`, `0x10` | `0x100D8920` | the weapon switch (2.4) |
| `0x5F` | 4, `0x41`, `0x40` | vtable `0x1031A278` (`0x100EB560`): enter `0x1025E4A0`, update `0x1025E8A0` | the chambering of the manual-action guns (weapon types 2, `0x11`, `0x12`), 3.5; not the Browning |

### 3.3 The shot, behaviour `0x20` [V]

```
enter 0x1025E4C0:
    +0x22 = 0; +0x24 = the weapon in hand's clip (WE+0x4B4; with the unlimited ammunition: max(capacity − 1, 1))
    shot done (+0x20) = !m_SignalAnimation_HaveShootSignal          // 1 for the Browning
    unless continuous (PA vt+0x1FC: m_ShootIsContinue and a clip):
        if shot done: PA vt+0x1D8(attack, hits, 0)                  // 0x100E6760 → 0x10255FD0: the Shoot, 4.1
        PlayAction(action, b1 = 1, b2); speed 1 (m_Firing_AnimationSpeed with the firing perk, 0x10054CB0(1))
update 0x1025E900:
    (the signal's wait, list 1011, for a weapon with m_SignalAnimation_HaveShootSignal)
    continuous now (PA vt+0x1FC = 0x10255E20): the burst's pass, 8.6; else (a continuous gun with an empty clip too):
    a fire-arm (vt+0x120 null) not of types 0x12E, 0x12F, 0x51..0x55:
        done once the weapon isn't shooting (PA vt+0x1F4 → WE vt+0x138: state 10 inactive) and the shot is done
    aborted → 3
stop 0x1025E690:
    (continuous: 0x100550F0(0), the loop stopped; types 0xB, 0xC, 0x13, 0x14 with fewer rounds than at the enter: the
     weapon's vt+0x94(3), the burst's tail, 8.6)
    the weapon's shot ended (0x10256110 → vt+0x158 0x10051430: event 9)
    aborted: the action stopped (0x1025BFC0) unless 0x21 runs, then 2
```

The player's shot (`0x100E6760`) after `0x10255FD0` (`WE+0x5C8` = moving; the weapon's matrix `0x10057500`, the `…fxGun` bone; `Shoot` (vt+`0x154`) from its translation along its Y; the hits into paf records, `0x100508F0`): `PA+0xDEF` = the clip is empty; with rounds the first-person puppet's vt+`0x184` (the recoil, 7); empty, `PA+0xDE4` (a counter) − 1 when not 0.

**So the fire rate**: the behaviour lasts as long as the weapon's shot (state 10), which ends 0.3 s (`m_ShootAnimTimer_BeforeSkip`) after the shooting enter (4.1); the controller can't start a new `0x20` meanwhile, and the 0.3 s buffer keeps a press made during the last 0.3 s of it. At most one shot every 0.3 s plus a frame or two (about 3.2 a second) [V; I: the frame count, from the order of the actor's and the weapon's updates].

### 3.4 The arms while aiming, behaviour `0x13` (`0x1000E7D0`) [V]

The actor starts `0x13` every frame it may, before `0x12` ([../player.md](../player.md), The actor's behaviours; `playable_actor_behaviours.cpp`). It needs channel `0x40`, which only the aim sets (`0x100DC1F0`), so it runs **while aiming**, beside the aim behaviour:

```
update: aborted → 3
    a = speed (vt+0x6C) > 0.05 and on the ground (vt+0xCC) ? 43 IronSight_Move : 42 IronSight_Wait
    c = the puppet's current action (FP+0xE8)
    while c is 47, 62, 93, 94, 51 or 40 and is still playing (0x1025BE80) or pending (0x1025BEC0): nothing   // the raise, a shot
    if c == a and still playing: nothing
    else PlayAction(a, b1 = 1, b2 = 0) (0x1000EBC0)
```

The pistol kit's 42 (`FPS_Aim_WAIT_W01`, 4 s loop) and 43 (a tree of the aim wait and `FPS_Aim_MOV_W01`, weighted by speed from 0.2 m/s to the maximum: `PuppetActions::variablesSet`, already mirrored) take over after 47. The kit's transitions: 38 → 43 through 47 (5 frames), 43 → 38 through 48. **Correction**: the melee kit has a 42 and a 43 too (`Weapon_Pickaxe_IronSight_Wait` / `_Move`: `FPS_Aim_WAIT_M01`, a 4 s loop, and a tree with `FPS_Aim_MOV_M01`), so with the bat raised the arms leave 47's last frame for the aim's wait as well, and after a swing (40 or 41 played, `0x3F` ended) go back to 42 [V `kit 5AD048E5`]. Nothing in `0x1000E7D0` tests the weapon. The dry click's 41 isn't among the actions it keeps: [../known-bugs.md](../known-bugs.md) #70. **In the engine** (`behaviour_arms_aim.cpp`, firearms package 2): the pistol's arms go 47 → 42 on the frame after the raise (`pistol_shot`), the bat's too (`player_bat_swing`, `melee_miss`, `melee_zombie`, the render `bat_raised`).

### 3.5 The manual-action guns: the chambering, behaviour `0x5F` [V]

The pump shotgun (the Remington 870, `WPN_ShotGun01_Entity`, type 2) and the bolt-action rifles (the Lee-Enfield, type `0x11`; the Remington 770, `0x12`) are armed for a **re-fire** at the init (`WE+0x4B8`), and each shot's shooting enter (`0x10055620`) sets `WE+0x4B9`. The arms' shot action works the pump or the bolt after the blast, and its signal list **6013** (`0x177D`; the 870's 40 from 0.833 s of 1.167 s, the rifles' from 1.5 s of 1.867 s) disarms it: the first-person puppet's `0x10071D10`, after its sound signals, while the actor plays its attack action (`0x100E0690`: the puppet's action is `0x100E5C30(0)`'s, 40, or 41 with an empty clip) sets `+0x4B9` = `+0x4B8` and not 6013 live. While it's armed with a round in the clip:

- the aim's update (`0x100FA8F0`, once the zoom has run) starts behaviour **`0x5F`** directly (`0x10253F60`), every frame;
- a press starts `0x5F` instead of the shot (`0x100F1A90`): the press's hits are found and dropped.

`0x5F`'s enter (`0x1025E4A0` → the actor's `0x100E19E0`): unless the attack action already plays, it plays again from **0.3** of it for type 2, **0.15** for `0x11` / `0x12` (the puppet's pending ratio, `0x10273610`), and the weapon in use's puppet's 1 `Shoot` from the same ratio: the chambering without the blast. Its update (`0x1025E8A0`): done once the attack action has played; at once aborted (3) when aborted or when the weapon may chain into its next shot (the actor's vt+`0x1F8`). With the same priority and channels as the shot `0x20`, a `0x5F` started while the shot runs aborts it (`0x1025E900` returns 3, `0x1025E690` ends the weapon's shot, event 9, and stops 40): so the frame after a shot of these guns, the aim's `0x5F` cuts the shot's 40 and replays it from 0.3 / 0.15, the weapon ready again while its puppet works the pump or the bolt; 6013 then disarms it, and the next press shoots. Measured (`shotgun_shots`, `rifle_shots`, `rifle_lee_shots`): four presses in a row fire four shots with each gun (the 870's clip 4 → 0, the rifles' 5 → 1); the frame after each shot the aim's `0x5F` replays 40 from 0.3 (0.15) with the weapon puppet's 1 (the 870's slide 52 mm back at 0.7 of it). **Before**: neither the 6013 disarm nor `0x5F` was mirrored, so after the first shot the flag stayed set and every press did nothing (the shotgun and the rifles fired once).

## 4. The shot

### 4.1 The weapon's machine for a gun [V]

The states are [melee.md](melee.md) 4.1's (`0x100514A0`); a pistol shot goes:

```
Shoot (vt+0x154, 0x10051190): the attack (vt+0x110(0): m_Attack_Primary) into +0x570 / +0x574, +0x4AC = its distance curve's
    last x (100), the shot's position and direction (+0x554, +0x560: the …fxGun bone's translation and Y), +0x5E8 =
    m_Crosshair_Shoot's last x (0.28), WE+0x4D0 = a reference to the holder's first-person puppet object, the aim matrix
    copied when it's still the identity (0x10044650), event 10 at once            → 10 (shot) → its default child 0xB
state 10's update (0x10059050), once after the enter (+0x4CD):
    rounds left: event 0xB with a charge (m_Charging_Duration > 0), else 0xC      → 0xC (shooting)
    clip empty:  the weapon puppet kit's item 6 (vt+0x98(6): the dry click); event 9 (0xE with m_HaveAutoReload_Allowed)
shooting enter (vt+0xE4 = 0x10055620):
    +0x610 = 0, +0x4C0 = 0; the shot's timer +0x6A4 = fmod(…) of m_ShootAnimTimer_BeforeSkip, + dt ([I] the operands, as melee)
    unless m_ShootIsContinue: the weapon's sound item 0, the shot (vt+0x98(0, …): 8)
    the pad's rumble m_Rumble_Shoot (0x102BE6B0 at 0x100557AF), after that test: every shot, continuous or not (8.6)
    the weapon puppet's action: 6 LastShoot when the clip is 1 and WP+0x32C (m_HaveLastShootAnimation), else 1 Shoot
        (+0x47C); played when the kit has it (vt+0x128); the cartridge's timer +0x4BC = 0, +0x4C0 = 0
    (types 0x12E / 0x12F: a ray of their own; not the Browning)
    each paf record (+0x580, made at the press, 4.2): vt+0x10C(&+0x554, &its position, record, dt) (0x10051F40: the bullet,
        4.3); the first record's true counts the shot (0x10058F90: +0x58C + 1, the clip − 1, the HUD, 9)
    WE+0x4B8 (types 2, 0x11, 0x12): +0x4B9 = 1
    +0x598 = 0 (the entities reached); the crosshair's kick (+0x5F8 = 0, +0x5F9 = 1)
    the weapon puppet's vt+0x1A0(0): the muzzle flash (8.1)
    m_ListStimulus_AtShoot: each emitted at the weapon object's position (0x10295490(pos, 2 s, 35 m, 10 m, prio 0, follow 1, …))
    the shots' statistics (0x102E1170 / 0x102E1280(0x23, …))
shooting update (vt+0xE8 = 0x10055320, each tick):
    vt+0x164(dt) (nothing); the cartridge: the first update with the timer ≥ WP+0x308 (0) and type ≠ 0xF ejects it
        (0x1005D7C0, +0x4C0 = 1), the later ones 0x1005D8F0 (8.2); the timer + dt
    vt+0x148: none for a Weapon_Entity (0x10059040)
    m_ShootAnimTimer_BeforeSkip ≥ 0: +0x6A4 += dt; past 0.3 s: +0x610 = 1, event 9 (0xD with m_HaveReload_AfterShoot)
```

A shot is therefore one 0.3 s pass through 10 → 0xC: the dry click with an empty clip, else one bullet per paf record, the sound, the flash, the noise and one round. Every press finds at least one record (a miss leaves one at 100 m, 4.2), so **every shot costs a round**, hit or miss [V].

### 4.2 The hits at the press (WE vt+`0x144`, `0x100576E0`) [V]

```
WE+0x1F0 = 0                                     // the critical's bonus (it's m_Attack_Primary + 0x40)
hits = []
O = the aim matrix's T (WE+0x544: the camera), F = its Y (+0x524), U = its Z (+0x534), R = its X (+0x514)
the aim ray: O → O + F × 100 (WE+0x4AC), mask 0x50801, ignoring WE+0x4D0 (the first-person puppet object),
    one hit (physics::Interface vt+0x84(0, world 0, ray, 1, params)) → P = its point, or O + F × 100
    WE+0x61C = P
dir = F; 0x10057530(P, &dir, &U):                // the dispersion
    k = m_Precision_Automatic_ShootContinue ? curve(WE+0x5E0) : 1        // the Browning's: 1
    a = (WE+0x5C8 moving ? WE+0x5D4 (2°) : WE+0x5D0 (1°)) × k → WE+0x5CC, in degrees
    WE+0x628 = tan(a) × |F ⊙ (P − O)| (component-wise; its reader isn't traced)
    dir = rotate(dir, about U, by u1 × a)        // u1, u2: the gamecode's random table (DAT_10397CA0[DAT_10399CA0++ & 0x7FF])
    dir = rotate(dir, about F, by u2 × 2π)       // 0x103016D0 → 0x10301500: Rodrigues
for each projectile (m_ProjectileCount_ByShot, 1):
    (index < m_Dispersion_Offset's count: that pellet's offset, ± m_Dispersion_HitPoint_Offset, × m_Dispersion_Factor; none)
    the bullet ray: O → O + dir × 100, mask 0x50801, ignoring WE+0x4D0, at most round(WE+0x6B8) × 3 hits (0.5 → 1 × 3)
    no hit: a "miss": an environment record {material 0xFF, O + dir × 100, normal (0, 0, 1) (DAT_1035C0E8), order 1} for the
        first hit entry without an entity, or a new one
    else, nearest first, cost = 0, objects = []:
        skip a hit on an object already met (one record per object)
        n = objects met before it (its order); c = Mng_GMat's m_ListPenetratingCoefByGMat[the hit's game material]
            (0x102A9020 on the managers' +0x70: hit vt+0x10 = the shape's GMat id, or the mesh triangle's; 100 past 23);
            c < 0 → 1;  cost += c;  hits left −= round(|c|);  cost ≥ WE+0x6B8 (0.5) → no more hits after this one
        the hit's object: none, or dying (OBJ_IsDying) → an environment record {0xFF, point, normal, n}
        else its entity (0x1001AF10, or 0x10140E70's +0xBC for a puppet's object):
            kind = the hit body's MOTION component index (hit+4 vt+0xC), part = its body index (hit+8 vt+8),
            material = the surface's sound id (hit vt+0xC); offset = the point − the body's position (vt+0x84)
            a plain zombie (BunnyActor 0xDDE20F06 without +0xD26, +0x478, +0x4F8, +0xCD8, +0xCEC, +0xD24) hit on part 6
                (the head): the critical, 0x10053AA0: |point − O| ≤ m_HeadShot_Proba's last x (3 m) and
                0 < u × 100 ≤ curve (14): WE+0x1F0 = 99999.9
            the entity's hit entry (new, or the one already listed) gets a body-part record
                (0x10050600: flags 1 | kind << 1 | part << 3, the offset, the material, the normal, n);
                an empty one {flags 0, material −1, n} when a new entry's object has no MOTION component of that kind, or a
                listed entry's object no skeleton (OBJ_MDFGet class 6, index 0: the DLL tests another class there);
                no entity: an environment record {material, point, normal, n}
the statistics: an entity hit → the game manager's +0x60 +0x204 + 1, else +0x208 + 1
```

**Penetration in practice** [V data, `Mng_GMat.reflx` `5AD02DE9`]: the coefficients by GMat id are 40 (0 Beton), 1 (1–4, 6–8, 14–19: the crossables, slide, metal, rubber, wood, death, climb, paffables, the ragdolls' 19), 40 (5 Slide), **0** (9 Grid, 20 Glasses, 21 Grenade, 22 Water), 10 (10 Metal Heavy), 5 (11 Metal Light), 3 (12 Rubber, 13 Wood), 30 (23 ScannerOpacity, `m_LookThrough` 0). With a power of 0.5 any coefficient of 1 or more stops the bullet at that hit, so **a Browning bullet passes only grids, glass and water**, and never goes through a zombie: the ragdoll's shapes (`Fixed_Part_skeleton.mtn`, `38D02628`, 11 bodies of two shapes each) are game material 19 (coefficient 1) or 27 (past the list: 100), with the sound ids 37–40 (`Zombie_Head` / `_Body` / `_Arm` / `_Leg` of `GMat_Sound.gms`; body 6, `0x07C159A2`, is the head's 37). The three-hit budget and `m_Damage_PenetrationPercentReductionAfterFirst` only matter through grids, glass and water [V code and data]. One record per object also means **one body part per zombie per bullet**, the nearest the ray meets.

A hit's records reach the weapon's paf records (`+0x580`, `0x100508F0`): environment records first, then the entity's body parts (each at its body's position + the offset, `0x1025C0A0`), with **`+0x48` the order `n`** and the distance from the weapon entity's object (the hand), as for the bat. (The engine's `zd_WeaponPafRecord` lacks `+0x48` and `+0x4C`.)

### 4.3 The bullet (WE vt+`0x10C` = `0x10051F40`, per record) [V]

```
from = WE+0x554 (the shot's position), to = the record's position
close = |to − from|² ≤ 1
S = close ? the aim origin (WE+0x544) : the weapon puppet's bone matrix for the type (0x1005ED50: …fxGun)'s translation
WE+0x5BC = normalize(to − S) (or the object's sight when shorter than 1e-3)
with m_Projectile_Obj: B = OBJ_DuplicatePosSet(Projectile_Bullet.obj, S), its sight set along WE+0x5BC,
    applied (OBJ_ControlApplySet 1), rendered unless close, then its AI's vt+0x80(the weapon, the record) (0x10045260)
return 1
```

The bullet's launch (`0x10045260`) copies: the weapon type (`+0x14C`, `+0x1F4`), the owner (`+0x190`), the damage curve (`+0x19C`) and its last x (`+0x148`), **`+0x210` = `+0x218` = `m_Damage_Normal` + `WE+0x1F0`** (the critical), `+0x214` = the penetration reduction, `+0x21C` = the impulse, `+0x194` = `m_Projectile_Type`, the ignore reference (`WE+0x4D0`), the direction (`+0x114`, `+0x120`), `m_Effect_Obj` when it has no effect of its own (`+0x104`), its position (`+0x12C`), the record (`+0x1A4`, a copy; `0x1003BDE0`), the speed at life time 0 (`+0x108`, 400 m/s). Its machine (`0x10044AD0`; the root's transitions: event 6 → state 7, event 7 → state 8):

| State | Enter / update | What |
|---|---|---|
| 6 | `0x1004C1F0` → `0x1004CE40` | event 6; timers 0; the speed; its sight; the trail (`m_Trail_Sfx_Template`) duplicated, applied and rendered (`+0x238`) |
| 7 | vt+`0x6C` `0x10044970` / vt+`0x70` `0x1004CB70` | the visual (`m_ProjectileVisual`, none) and its sound kit; each update moves it by its direction × speed × dt (and the trail); **posts event 7 once the record has an entity, a distance above 0 or a material ≥ 0** (any real record: at once), and the order `n` is 0 or `n` × 0.1 s (`m_TimerPenetratingNextImpactBeforeDead`) have passed |
| 8 | vt+`0x64` `0x1004CD50` | the impact: with an effect object, `0x1004CFE0` when the record has an entity, a distance or a material, else vt+`0x84`; the sound kit's item 2; the trail released |

So the bullet object is only a visual: **the impact happens on its first update**, wherever it is, delayed 0.1 s per object for hits after the first. **Its first update is in the shot's frame** [V]: the exe's object pass (`0x601010`) runs the ranks' lists (`world+0x423C + rank × 0xC`) in rank order, reading each list's count anew at every step, and a duplicate goes into its rank's list at once (`0x6108D0` → `0x614290`), so the bullet (rank 32), made during the weapon's update (rank 12), runs later in the same pass: launch, impact and paf in the press's frame, and the zombie (ranks 30 / 31, already past) reads the paf on the next frame. The engine's pass does the same (`wor::Objects::pass`, since MOTION package 6; before, the bullet's first update came a frame late, deviations.md T48 (4)).

### 4.4 The impact and the paf (`Effect_BulletImpact`) [V]

`0x1004CFE0`: `OBJ_DuplicatePosSet(m_Effect_Obj, the record's position)`; for the impact classes with a radius (`0xAFDED677`) its vt+`0x7C` / `0x84`(the distance flown); then **vt+`0x58`** (`0x1003C820`) with (the point − the bullet's start, the record, `m_AutoDeleteByEffect`, the owner, the weapon type, the bullet's object, 0, 1):

```
base apply 0x1003BA50: the offset (+0xD4), the owner (+0x78), the weapon type (+0x60), +0x7C = m_AutoDeleteByEffect, the
    bullet's reference (+0x6C); (with m_AutomaticDesactivateAtSpawnEffect the bullet stopped and hidden: 0 for it);
    applied and rendered; m_ListStimulus_Effect emitted (radius 0); the record copied (+0x84); vt+0x54 (0x1003BBE0:
    m_EffectBase_SFX_Template / m_EffectsType's objects duplicated: none for the bullet impact)
damage  (+0x11C) = bullet+0x210 × (1 − bullet+0x214 × n)                     // n the record's order
+0x124 = bullet+0x19C's curve(the record's distance) (0x100447F0), 1 without a curve
type    (+0x68)  = the weapon type 2 ? 0x104 : 0x101                         // the Browning: 0x101
the record's entity: its object (or its owner) → the impact's visual and sound (0x1028E1F0(object, point, normal, the record's
    material, the weapon type): the SFX manager, 8.4)
0x1003C2E0(offset, impulse = bullet+0x21C):
    the target: the record's entity's object (its puppet's, or its owner) → rank-0 modifier, and its body (the record's kind
        and part, MOTION); no entity: a ray from the point − 0.6 d to + 2 d (mask 0x50801, ignoring the owner's puppet) for one
    0x1003B9E0(&type, &damage): m_EffectsType's bits and bonuses (none)
    a body that isn't kinematic, not a zombie's: an impulse d × impulse at the point (body vt+0x34)
    the paf: 0x10010780(mdf, type 0x101, d, damage × +0x124, impulse 10, sender = the owner, the point, weapon type 1,
             the record's body part)
the effect's update (0x1003C290): destroyed after m_BulletImpact_LifeTimeMax (0.1 s)
```

**So a Browning hit is a paf of type `0x101`, weapon type 1, impulse 10, damage (77 + 99999.9 on a critical) × (1 − 0.3 n) × `crv_dmg_L9A1`(the distance from the hand), carrying the hit body part** [V]. Nothing in `0x1003B9E0` or the effects list changes it for the Browning [V data]. A record without an entity (a wall) sends its paf to the object the short ray finds, through that object's rank-0 modifier; here a level surface's stand-in object (deviations.md T16) has none, so nothing receives it [I].

**In the engine** (`rabbids/projectiles/projectile_base.cpp`, `projectile_ray.cpp`, `projectile_bullet.h`, `effect_base.cpp`, `effect_bullet_impact.cpp`; `OBJ_DuplicatePosSet` and `OBJ_OwnerGet` added to the AI function table): the classes as above, each function at its address. The impact's call to the SFX manager (`0x1028E1F0`) is gore package 2's `rabbids::SFXManager::impact` ([gore.md](gore.md) 6.2): the template by the record's material (its surface's sound id) and weapon type 1, `ZOMBI --headless --gore` prints it (the Safe House room's wall: `VFX_Impact_Generic_Wood` and a wood decal, material 10; the zombie's head: `VFX_Impact_Gun_Default`, material 37). A body's impulse isn't applied (deviations.md T48 (4)). `ZOMBI --headless --melee` prints the `bullet launch` (the muzzle, the direction, 400 m/s) and `bullet impact` (where its first update left it) lines; from 4.2 m at the subway's roaming zombie's head (`pistol_zombie`): the launch at the muzzle, 0.64 m before the eye, at the press's frame 101, the impact 6.7 m along at frame 102 (400 m/s × 1/60 s), the paf `0x101` {77, impulse 10, weapon type 1, body part {1, 6}} the same frame, the zombie's hit at frame 103.

## 5. Damage

### 5.1 On a zombie [V]

The paf reaches the zombie through its puppet's rank-0 modifier and its queue, as the bat's ([melee.md](melee.md) 5.2, 5.3):

- **The receiver** (`BunnyActor` vt+`0x160`, `0x10097F20`): the special types' branches (the explosive's trigger, the tank's weak point: [zombie_types.md](zombie_types.md) 6.2, 11.1; the armour is the hit's enter, 4.4), then `0x10258810`: the dispatch (`0x10255510`: type `0x101` has bit `0x100` → vt+`0x120` → behaviour 7 (hit, standing), 8 (the death reaction) or 9 (down, [melee.md](melee.md) 5.5)), then the detector learns the attacker (**a zombie shot from behind with no target detects the player at once**).
- **The hit's enter** (`0x10260650`): the bone from the records' body part (`0x102668E0`: 6 → Head, 0 / 5 → Spine, 1–4 the legs, 7–10 the forearms); a head hit is a headshot and **the damage × `m_Damage_HeadshotMultiplier` (3)**: type `0x101` lacks `0x100000`, the bat's exemption; rage + 1 / headshots ([zombies.md](zombies.md) 4.5); the apply (`0x1025FDE0`) and the combo meter (`0x10254900`: above 120 heavy, above 50 medium, **of the damage before the head's × 3**: `0x10260650` grades its copy of the paf's damage, so a headshot of 231 grades as 77, medium); a leg hit may make the leg fall (`m_DamageHitLegFallProbability` 0.5); the melee-only stance categories (`0x22` / `0x23`) don't apply.
- **The reaction** (`0x10096850`): a fire-arm (weapon type 1) on a standing zombie isn't the push's or melee's case, so the generic is the puppet's hit map's (`P+0x94C`, `0x100CEEF0` keyed by {level, bone, from the front, alive, leg}; `0x80000` when absent); its sounds on the zombie's kit: a headshot item **`0x50`** (melee's is `0x53`), killed `0x28`, else `0x14` (each + 4 with the paf's bit `0x200`), with a weapon category 0 for bullets (1 type 4, 2 melee, 3 type 8, 4 the push): a headshot plays `Wea_Imp_Bullet_Zmb_Gen_Head_Hit` with `Zmb_Bsc_F1_Vox_HeadShot_Hit_Bullet`, a killing one `Wea_Imp_Bullet_Zmb_Gen_Head_Explo` (`pistol_headshots`). The engine plays the reactions and deaths of round 3 ([melee.md](melee.md) 5.3; deviations.md T38): a headshot from the front at 4 m is `0x80020` (level 2, the head, alive: action 38), a body shot `0x8001A`, one from behind `0x8001D`; the zombie staggers back with each hit (`pistol_body`), so a quick second shot at the head misses it (`pistol_headshots` waits for it to come back).

### 5.2 Numbers [V code + data; checked in the engine]

| Zombie (350 health; Easy 175, Survivor 525) | Within 12 m | At 20 m (× 0.848) | At 40 m or more (× 0.468) |
|---|---|---|---|
| Body (Spine, legs, arms) | **77**: 5 shots (Easy 3, Survivor 7) | 65.3: 6 | 36.0: 10 |
| Head (× 3) | **231**: 2 shots (Easy 1, Survivor 3) | 195.9: 2 | 108.1: 4 |
| Head within 3 m of the camera | a 14 % chance per shot of + 99,999.9: dead | | |
| Combo level of a first hit (the damage before × 3) | 2 (medium), the head's too | 2 | 1 (light) |

The distance in the curve is the record's, from the weapon entity's object (the hand), while the critical's is from the camera (`WE+0x544`). The curve is linear between its keys: a body shot 13.99 m from the hand takes 77 × 0.9622 = 74.09 (`pistol_far`; 13.87 m and 74.26 before gore package 3's draws moved the cone's). The meter's level climbs with hits in a row (`m_ComboNumber`, its timers), and a kill's medium level is drawn light or heavy, so later hits differ from the first's. Checked (`pistol_zombie`, `pistol_headshots`, `pistol_body`, `pistol_critical`, `pistol_far`): a headshot 231 (350 → 119, level 2), a second one kills; four body shots leave 42, the fifth kills; a critical 1.58 m from the camera sends 100,076.9 (× 3: 300,230.7, dead at once, level 3). The critical's roll and the cone's draws read the gamecode's shared random table (`DAT_10397CA0`), whose cursor every reader moves (the zombies' builds and picks, gore's effects), so the cases' inputs are tuned to what the table gives at their presses: since gore package 3 (a table draw per zombie built) `pistol_critical` starts at 3.99, 5.8 with `--local-second 1` and fires 140 frames into the aim (it was 3.99, 4.8, seed 8, 34 frames: 2.7 m), `pistol_headshots` waits 262 frames for its second (260 until the rays met the render meshes, 2026-10-07: the zombie now also plays a detection voice at the first hit, the table's draws moved and at 260 the second shot is a critical; 228 before gore package 3), `pistol_body` 28 before its third (32: a third shot later knocks the zombie down under the next two), and `pistol_far` looks down 8 frames (3). Since the textile sets' picks (2026-10-07, [zombies.md](zombies.md) 7.7: up to two more table draws per Casual, Chav or Trader body) `pistol_critical` takes `--local-second 14`, `pistol_headshots` 8 and `pistol_body` 0, which give their critical, their two headshots and their four body shots again; with the rays on the render meshes merged in, `pistol_zombie` takes 8 too (4 until then, whose shot now meets the body, `0x8001A`, 77: its first shot is `pistol_headshots`' first, 231, `0x80020`).

## 6. Reload and ammunition

### 6.1 The ammunition [V]

- **The clip** `WE+0x4B4`, its capacity `WE+0x4B0` (`m_Projectile_ClipCapacity` 13; 16 with the clip perk, `0x10054F80`); `0x100533B0` the figure the HUD shows (the clip); `0x10053A70` an endless clip (capacity −1, or the unlimited ammunition); `0x100542C0` empty (clip 0, capacity not −1, no unlimited ammunition); `0x100541A0` full.
- **The reserve** (`0x100533F0`): −1 with the unlimited ammunition or an endless clip, 0 without an owner, else the inventory's count of the weapon's ammunition (`Inventory 0x1024A590(type)` → `AppInventory 0x101F6CD0(0x10053670(type))`: type 1 → item **101**): the sum of the backpack's slots of that type (`+0x144` type, `+0x148` count) and of its holster list (`+0x48C`) [I: the second list's meaning]. `m_Projectile_ReserveCapacity` (0 for the Browning, −1 the class's default) is only tested for −1 (an infinite reserve).
- **The unlimited ammunition** needs the debug menu's object (`DAT_10379DEC +0x40`, `0x10124160`, its "Unlimited Ammo" item `0x10124FE0`) **and** `rabbids::Universe`'s `m_CheatMode_AmmoUnlimited` (`+0x1070`), 0 in `rabbids_Universe.rflxi`: **off in retail**, as the engine has it.
- **Each shot takes a round** (4.1): `0x10058F90`: `+0x58C` + 1; the clip − 1 (kept ≥ −1); the equipped slot's count − 1 (`0x1024A2E0`); the HUD's reload state (`0x10053DB0`). The engine's `shotCounted` mirrors the clip only.

### 6.2 The trigger (the controller's end, `0x100F3507`..`0x100F388A`) [V]

**R** is action 20 (keyboard slot 65, virtual key `0x52`, bound to actions `0x14`, `0x10C`, `0x101` in `Mng_Player.reflx`, table `0x10355000`), a **held** action: holding R reloads as soon as a reload can start.

```
every frame, the reload's blocking flags PA+0xDE8 (6.5): bit 8 = the puppet in deep water, bit 0x100 = no weapon in hand;
    the prompt (0x100E6330) refreshed when they go between 0 and not 0
req = Inv+0x584 (the GamePad inventory's "reload" pick: 0x101F8B30, when the slot picked is the weapon's ammunition)
      or the GamePad aim application's action 0x10C
if !req: rHeld = action 20 held (page 0, mask 0x100000, condition +0x7C);  if !rHeld and !PA+0xDF4 (the automatic request,
         0x100E6880): return
force = !isRunning(0x20) and !isRunning(0x22);  running (action 2 held): force &= rHeld and action 20 just pressed
if !PA vt+0x1F0 (0x100E5CB0: false while 40 / 41 still play; else no weapon, or the weapon ready, state 9): return
if !CanDo(0x22, force): return
0x100E6AB0: PA+0xDF4 = 0, PA+0xDEF = 0
if PA vt+0x1E4 (0x100E5980: PA+0xDE8 == 0): behaviour 0x22 (0x100EB500) started resumably, handle released; Inv+0x584 = 0
elif PA+0xDE8 == 1 (only "no reserve") and the weapon is a throwable (0x100EC270): the fallback switch (2.4)
```

The reload (priority 3) displaces the aim (`0x32`) and the run (`0x2D`) only when forced; the push (`0x2B`), the switch (`0x25`), the ladder, the interactions and `0x47` outrank it; it doesn't conflict with the walk, the shot or the hit.

**The automatic request** (`0x100E6DF0`, each frame in vt+`0x48`, before the controller): `PA+0xDE4` follows `m_Reload_BlankShotBeforeForced` (0) while the clip isn't empty; after a dry shot (`PA+0xDEF`, set by the shot `0x100E6760`) a timer `PA+0xDF0` runs to `m_Delay_AutoReload` (`PA+0x90C`, **0.5 s**, the class's default), then `PA+0xDEF` = 0 and `PA+0xDF4` = 1: **a reload starts 0.5 s after the first dry click** when there's a reserve (later clicks don't restart the timer). `PA+0xDEE` ("switch after an empty clip") is never set (its only writers clear it); `PA` vt+`0x1E8` (`0x100E6860`, empty with no automatic reload and `PA+0xDE4` 0) has no caller found. **The weapon itself never reloads** (ready update `0x10053F10` and the dry shot `0x10059050` need `m_HaveAutoReload_*`, 0).

### 6.3 Behaviour `0x22` (vtable `0x1031A354`, `0x1C` bytes; 3, `0x11`, `0x10`) [V]

```
enter 0x1025E480: PA vt+0x1DC(0, 1) → 0x100E64C0(length override, speed):
    PA+0xDEC = 0; w = the weapon in hand
    L = the handling level (7.1); cur = the arms' action
    a = cur == 48 (AimToNeutre) ? 64 Reload_FromAim : 34 Reload        (type 0xF: 76 / 72)
    expert (PA vt+0x210 0x100E5C90: L >= m_WeaponMinimumHandlingLevelToHaveToLaunchExpertReloadAnims, PA+0x910, 3):
        34 → 81, 64 → 82 (72 → 85, 76 → 89)
    PlayAction(a, 1, 0); r = the level's m_speedRatio_Reload (handguns 0.93, 1, 1.07, 1, 1.15 at levels 0–4)
    len = the action's length / r, its speed r
    (m_Reload_OneByOne: the end callback 0x100E5F50 instead: not the Browning)
    0x10255F50(len, r): the attack's m_Reloading_Duration = len, m_Reloading_AnimationSpeed = r, the weapon's event 0xE
update 0x1025E830: done when PA vt+0x1EC (0x100E5CF0) says so; aborted: the cancel (PA vt+0x1E0), 2;
    the arms' signal list 1010 live (0x1025BE40 → 0x100F5080): WE+0x4BB = 1 ("transfer now")
PA vt+0x1EC: 34 / 64 / 81 / 82 done once not playing, or with the aim wanted past 0.9 of it
stop 0x1025E5F0: 1 (done) with the aim wanted: the aim (0x32) in mode 1 → 93 ReloadToAim; 3: not done → the cancel, 2
PA vt+0x1E0 (0x100E5990, the cancel): the weapon in 0xE back to ready (vt+0x160: event 9); 36 (84 expert: both empty in the
    pistol kit) played
```

So **R while aiming**: the forced reload displaces the aim, whose stop plays 48, and the reload's enter then sees 48 and plays **64** [I: the order of the behaviour manager's stop and enter]. With the right mouse held the reload ends at 90 % of its action, then 93 `ReloadToAim`.

### 6.4 The weapon's reload states [V]

State **`0xE`** (from 9, 6 or 10 on event `0xE`; to 9, or 8 the disarming):

```
enter 0x10056E20: +0x4BA = +0x4BB = 0; +0x47C = expert ? 13 : 3; played on the weapon puppet at m_Reloading_AnimationSpeed
    (not type 2); SND global parameter 0xA5 (global 15) = that speed; the timer +0x618 = 0; +0x4C4 = 0;
    m_Reloading_Duration = the weapon puppet's action's length (3.233 s, or 2.867): the PA's len and the .reflx's 0.3 are
    overwritten; the owner's PA+0xDE8 | 0x10 (the prompt hidden)
update 0x10056C60(dt): ended = the weapon puppet's action has played
    (+0x4BB or ended or timer > m_Reloading_Duration) and !+0x4BA: the transfer 0x100560E0(1), PA+0xDE8 & ~0x10, +0x4BA = 1
    ended or timer > m_Reloading_Duration: (the transfer if not done) +0x4BA = 0, event 9 (ready)
    timer += dt
exit 0x10057220: +0x4BB = +0x4B9 = 0; PA+0xDE8 & ~0x10
```

So the weapon's timer ignores the speed r its enter just set: at r < 1 it's ready before its puppet's 3 has played, which its ready state's 0 `Wait` then cuts (known-bugs.md #72).

**The transfer** (`0x100560E0`): n = min(capacity − clip, reserve); with a reserve the clip += n (an infinite reserve, −1: the clip full); the inventory moves n rounds from the type-101 stacks into the weapon's slot (`0x1024A630` → `0x101F9240`; emptied stacks cleared); the pad's `m_Rumble_Reload`; the HUD's state (`0x10053DB0`). **A reload cut before list 1010 moves nothing** (the exit doesn't transfer). State `0xD` (the reload after a shot) needs `m_HaveReload_AfterShoot`: unused.

### 6.5 The blocking flags `PA+0xDE8` [V]

| Bit | Set / cleared by | Meaning |
|---|---|---|
| 1 | `0x10053DB0` | no reserve |
| 2 | behaviour `0x47`'s enter `0x100F8050` / exit `0x100F9FB0`; the application `0x101F9ED0` | [I] the scanner or the inventory application |
| 4 | behaviour `0x46` (crouched, `0x100F7070` / `0x100F92D0`) | in a crouch area |
| 8 | the controller | deep water |
| `0x10` | the weapon's `0xE` enter / the transfer, exit | reloading |
| `0x20` | `0x1020B220` / `0x1020B7A0` | [I] a GamePad application |
| `0x40` | `0x10053DB0` | the clip full |
| `0x100` | the controller | no weapon in hand |
| `0x200` | the ladder `0x44` (`0x100F6D30` / `0x100F8FA0`) | on a ladder |

Cleared by PA vt+`0x218` (`0x100E66E0`) and the constructor; set and cleared through `0x100594B0` / `0x100594F0`, which refresh the prompt when the flags go between 0 and not 0. **With no reserve R does nothing**: no animation, no sound, no prompt; attack presses click, and the automatic request is consumed silently.

### 6.6 A reload, frame by frame [V; I ±1 frame]

R held, not aiming, clip 3, 9 in reserve, handgun level 0 (r = 0.93), 60 fps (the engine's `pistol_reload` matches each row to the frame, from its frame 61):

| t | What |
|---|---|
| 0 (frame 0) | the controller (rank 10) starts `0x22`: arms **34 at 0.93**; the weapon 9 → `0xE`: its puppet's **3 Reload at 0.93**, `m_Reloading_Duration` 3.233; `PA+0xDE8` + `0x10` (the prompt hidden); `PC_Weapon` item 1 `Wea_HandGun_Reload` (34's list 2000 at 0, rank 0 bank 1) |
| from frame 1 | the HUD: state `0xE` → `displayAmmoEvent("1")` every frame (8 s re-armed) |
| 0.143 s | `PC_Fol_Short` (item 79 at 0.133 / 0.93) |
| **1.183 s** (frame ≈ 71) | list **1010** live (1.1 / 0.93) → `WE+0x4BB` → the weapon's update, the same frame: **clip 3 → 12** (9 moved, the reserve 0), rumble, `PA+0xDE8` − `0x10` (+ 1: no reserve) |
| the next frame | `setAmmoEvent("0.076923", "12", "13")` |
| 2.616 s | `PC_Fol_Short` |
| ≈ 3.25 s (frame ≈ 195) | the weapon's timer past 3.233 s (real seconds, not scaled) → event 9: ready, its puppet's 0 `Wait` (its 3 cut 0.23 s before its end: known-bugs.md #72) |
| 3.477 s | 34 has played → `0x22` done (with the right mouse held: at 90 %, 3.13 s, then 93) |

Expert (level ≥ 3, r 1): 81, the transfer at 1.033 s, done at 2.867 s. After a dry click with the aim held: the reload starts about 31 frames (0.52 s) after the first click, as 64 (its list 1010 at 1.133 s / r).

Signal list **1006** (0.333–0.867 s in 34) has no reader (no `0x3EE` in the DLL or the exe) [V by absence].

### 6.7 One round at a time: the shotguns [V]

`m_Reload_OneByOne` is set for the three shotguns only: the Remington 870 (`WPN_ShotGun01_Entity`, type 2, 4 rounds), the Benelli M4 (type `0x10`, 7) and the double-barrelled hunting shotgun (type `0xF`, 2) [V data]. The rifles (the Lee-Enfield, type `0x11`, and the Remington 770, `0x12`: the game's "carbines") reload a magazine like the pistol.

```
the start (0x100E64C0): the arms' 34 (64 from the aim's end; 81 / 82 expert) at r, and, but for type 0xF, the end
    callback 0x100E5F50 on it and nothing more (no weapon reload yet)
0x100E5F50(action, reason), when an arms action ends by itself (reason 0):
    r = the handling modifiers' Reload ratio (1 without)
    the weapon not in 0xE: its reload (0x100DD410: m_Reloading_Duration = 35's length / r, the speed r, event 0xE)
    the clip not full and a reserve: 35 (83 expert) at r with this callback again;
        the weapon's round (0x10055FB0: the duration that length / r, its puppet's 3 Reload (13 expert) at r, +0x47C)
    else: 36 (84 expert) at r; for type 2 the weapon's round with the end: its puppet's 4 ReloadEnd (the pump)
    (PA+0xDEC would cancel instead, vt+0x1E0: it is never set, only cleared)
the weapon's 0xE: its enter counts the rounds missing, at most the reserve's (+0x4C4; +0x4CC cleared); its update
(0x10056570, not type 0xF) runs cycles of m_Reloading_Duration, putting one round in (0x10056400: the count − 1, the
clip + 1, the inventory − 1, the HUD's state, the weapon's sound item 2) once its timer passes 0.24 s (types 2 and
0x10; 0.19 s expert, 0x10056370); with none missing or no reserve left, the end: the puppet's action stopped once it
has played (vt+0x12C) while 4 ReloadEnd (13 expert) is to come; without it in the kit (the Benelli's), stopped and
event 9 queued at once; with it played, event 9 queued (0x100144C0)
```

Behaviour `0x22` ends when 36 has played (`PA` vt+`0x1EC`: 34 / 35 aren't done while one by one). The right mouse pressed during it (action 7 changed) forces the aim over it (`0x100F3247`..`0x100F32C3`), in mode 1: `0x22` stops and cancels (the weapon ready again, its rounds in so far kept), and the aim plays 93 `ReloadToAim` (94 at an expert level). The Remington 870 with 1 round and 6 in reserve (`shotgun_reload`): 34 at 0.85, then three 35 (0.82 s each), each putting a shell in 0.24 s into it (its puppet's `B_weaponRemington870_cartridge` moving the shell in), clip 1 → 4, then 36 with its puppet's 4 (`B_weaponRemington870_slide`, the pump, 47 mm) and back to ready; sounds `Wea_Shotguns_Reload_Begin`, `Wea_ShotGun_Reload` ×3, `Wea_Shotguns_Reload_End`, `Wea_ShotGun_Pump`. The Benelli (`shotgun_benelli_reload`, 5 and 6): two shells, the weapon ready as the second goes in (its kit has no 4), the arms finishing 35 and playing 36.

**The double-barrelled shotgun** (the hunting shotgun, `WPN_HunterShotGun_Entity`, type `0xF`, 2 rounds) has its own reload, one barrel at a time [V] (`rabbids/weapons/weapon_entity_special_reload.cpp`, `weapon_puppet_cartridges.cpp`). Its puppet's kit (`WEAPON_02_HunterShootGun.ack`) has 9 `SpecialReload_Begin` (1.2 s), 10 `_Right` (0.8 s), 11 `_Left` (0.9 s), 12 `_End` (0.567 s) and the expert's 14..17; the arms' kit (`HumanFPSActionKit_WP06_DoubleBarrelWP06.ack`) 72..75 `Weapon_SpecialReload_Begin` / `_Right` / `_Left` / `_End`, 76..79 their `_Aim_` versions, 85..92 the expert's; the arms' 73 and 74 have list 1010 at 0.4 s.

```
the start (0x100E64C0): the arms' 72 (76 after 48 AimToNeutre; 85 / 89 expert) at r, no end callback: the weapon's reload
    at once (0x10255F50: the action's length / r, r, event 0xE)
0xE's enter (0x10056E20), type 0xF: +0x6B0 = +0x6B1 = 0, +0x6B4 = 0; +0x6B1 = the arms play 76 (not 89: known-bugs.md #78);
    +0x47C = 9 (14 expert); +0x4C4 = the rounds missing, or 1 when it's the weapon its owner's game player's actor uses and
    the inventory holds one shell (0x1024A300(0x66)); 2 missing: the shells made where they aren't (0x1005D9A0,
    0x1005DA00(2)), then 0x1005DA00(1); 1 missing: (2) likewise, then (0); the puppet's 9 at r (the common part);
    one by one: +0x6AC = 1 with the capacity missing, 0 with one
0xE's update (0x10056570, type 0xF), each frame:
    9 / 14 playing: at 0.58 s of it (+0x6B4, then −1) the empty shells' effects (0x1005D4C0(+0x6AC): a copy of the puppet's
        VFX_Ejection_Right_Shotgun at _CartridgeRightfx, with both VFX_Ejection_Left_Shotgun at _CartridgeLeFfx; +0x380,
        +0x374 set; none in the Hunter's data, so nothing)
    9 / 14 played: 10 (15), the moving shells shown (0x1005D370(1, 1)), the arms' 73 (77 from the aim; 86 / 90)
    10 / 15 played with both: +0x4BB = +0x6B0 = 0, +0x380 set (0x1005D3E0(1)), 11 (16), the arms' 74 (78; 87 / 91)
    the last barrel's played (11 / 16 with both, 10 / 15 with one): +0x4BB = +0x6B0 = 0, +0x380 and +0x374 set
        (0x1005D3E0(0)), 12 (17), the arms' 75 (79; 88 / 92), +0x6B1 = 0; nothing more this frame
    else +0x4BB (the arms' list 1010, behaviour 0x22) and !+0x6B0: a round in (0x10056400: the clip + 1, the inventory − 1,
        the HUD's state, the weapon's sound item 2), (the pad's m_Rumble_Reload,) +0x6B0 = 1, the sound item 2 again and
        the HUD's state again (the shotguns' puppets have no sound kit: neither plays)
    else 12 / 17 played: event 9 queued (0x100144C0)
0xE's exit (0x10057220): the four shells hidden (0x1005E5E0(0): their objects' vt+0x74)
the arming (0x10052CC0, last): the shells made (0x1005DA00(2)), +0x380 set and +0x374 unless the clip's full
    (0x1005D3E0), all hidden (0x1005E5E0(0)); the disarming (0x10059120): destroyed (0x1005DA00(3)); the puppet's
    init (0x1005F1C0): a copy whose actor is a weapon of type 0xF makes them (0x1005DA00(2))
```

**The shells** (`Weapon_Puppet` `+0x36C`..`+0x390`, its constructor `0x1005C650` sets `+0x374` = `+0x380` = 1 and the links −1): four copies of `W02_Cartridge_DBS.obj` (`5AD069FC`, the DLL's global reference `0x10363E6C`), each on a bone of the puppet's `W02_DBS.skn` under `B_W02_DBS_reloadBarrel`: `_CartridgeLeft` (`0x78A9653F`, `+0x36C`) and `_CartridgeRight` (`0x41C77FC1`, `+0x378`), the moving shells: the begin throws the spent ones out over the shoulder on these bones and the barrels' actions bring the new ones in on them; `_CartridgeLeFfx` (`0x7A7BA4E8`, `+0x370`) and `_CartridgeRightfx` (`0x3EFBECB5`, `+0x37C`), the shells sitting in the chambers. `0x1005DA00(2)` makes each one missing: a copy at its bone's world translation (`SKL_GlobalTranslationGet`, `OBJ_DuplicatePosSet`) with the bone's sight (`SKL_GlobalSightGet`, ABI 2005, exe `0x716850`: the bone's world Y axis) and its own banking, hidden (the moving ones) or shown (the chambered, with `+0x374` / `+0x380` set), and the first time linked to its bone in the puppet's table (`TBL_LinkCreate`) with the offset its matrix × the inverse of the bone's world matrix turned π/2 (the moving) or π (the chambered) about its Z (`0x10024BE0`, `0x1005F560`, `0x10012790`; `TBL_LinkOffsetSet`): the shell keeps to its bone's origin. `(1)`, both barrels: the moving shells shown as `+0x374` / `+0x380` (both set since the arming), the chambered hidden, the flags cleared; `(0)`, one barrel (the right fired first): the left moving one hidden, the right as `+0x380`, the left chambered one shown (its round stays), the right hidden, `+0x374` set and `+0x380` cleared; `(3)` undoes the links (`TBL_LinkDestroy`) and destroys the copies (`OBJ_DestroyRequest`).

Measured (`ZOMBI --headless --give WPN_HunterShotGun_Entity,c,4`, R from frame 80, handling level 0, r 0.85; ±1–2 frames for each action's end):

| Frame | One barrel (clip 1, `hunter_reload_one`) | Both (clip 0, `hunter_reload_both`) |
|---|---|---|
| 81 | 72 at 0.85, the weapon `0xE`, its 9; shells L −, L fx shown, R shown, R fx − (`0x1005DA00(0)`); `Wea_HunterGun_Open` | the same with L shown, L fx − (`(1)`) |
| ≈ 116 | 0.58 s into 9: the ejection effects (none) | the same |
| 167 | 9 played (1.41 s): 10 and 73, L shown | the same |
| 193 | 73's list 1010: the right round in, clip 2, reserve 3 | clip 1, reserve 3 |
| 217 | 10 played: 12 and 75, `+0x374` / `+0x380` set | 11 and 74 |
| 242 | | 74's list 1010: clip 2, reserve 2 |
| 253 / 273 | 75 played: `0x22` done | 12 and 75 |
| 254 / 310 | 12 played: ready, the shells hidden | `0x22` done (309), ready (310) |

Both barrels fired from the aim, then R after the aim's 48 (`hunter_shots_reload`): 76, 77, 78, 79 (`+0x6B1`). Cut short: the right mouse at frame 210, after the first round (`hunter_reload_aim`): the aim forces `0x22` off (its cancel), the weapon ready with **clip 1** kept, the shells hidden, 93 `ReloadToAim`; at 180, before it: clip 0. The run key at 200 (`hunter_reload_sprint`, 6.8): the run at 203, clip 1 kept. Renders: `hunter_shells` (150 frames into a reload of both barrels: the right shell chambered, the left in the left hand). **Before**: the type-`0xF` branch wasn't mirrored, so the weapon stayed in its reload, never loading, until the aim cancelled it.

### 6.8 The run cancels a reload [V]

The run (`0x2D`: priority 3, channels `0x13`, blocked `0x92`) and the reload (`0x22`: 3, `0x11`, `0x10`) conflict. The controller's explore update (`0x100ED280`) doesn't send the run event while `0x22` runs, unless the run action **changed** (its key pressed or released) since the run last started (`+0x1F0`, set after that test, cleared by the run's start, `0x100EE100`). So holding the run key from before the reload leaves the reload alone, and pressing it during the reload starts the run, forced (`CanDo(0x2D, 1)`): scheduled against the running `0x22` of the same priority, it asks `0x22` to stop (its update aborted), which cancels the reload (vt+`0x1E0`: the weapon back to ready, 36 / 84 played, at once replaced by the run's 44). **What was moved stays**: before the transfer (list 1010) the clip is as it was, after it the clip keeps the rounds; a one-by-one reload keeps the shells already in; the double-barrelled shotgun's the same way (6.7). Checks: `pistol_reload_sprint` (the run key pressed 50 frames into the reload: clip 3, the weapon ready, the run), `pistol_reload_sprint_late` (110 frames in, after the transfer: clip 12 kept), `shotgun_reload_sprint` (two shells in, then the run: clip 3), `hunter_reload_sprint` (the double-barrelled shotgun's first barrel loaded, then the run: clip 1). **Before**: the controller's `+0x1F0` was taken as the GamePad's run button, never set, so no run could start during a reload.

## 7. Aiming, recoil and the camera

### 7.1 The handling level [V]

Several speeds and the recoil depend on the player's handling level with the weapon's category, which the engine doesn't mirror yet (deviations.md T37 (9): speed 1):

- The weapon's category (`WE+0x5A4`) is set at the init by `0x10059710(m_WeaponType)`: the Browning's type 1 is **category 0** (handguns; its `m_ProficiencyItems` {1, 14, 13}).
- The level `L = 0x1019ABE0(the game player, category)` = `clamp(round(m_XP_WeaponsPerLevel[cat](xp[cat] + 0.5)), 0, 4)` (`0x10289C40`; versus mode: `m_XP_VersusWeaponLevel`). `xp[cat]` is the game player's `+cat × 4`, + 1 per kill with that category (`0x10255510` → `0x1019AB40`), loaded from the save (`0x1019AA30`). With `Xp_handgun.crv`: **level 0 in a new game**, 1 at 4 kills, 2 at 14, 3 at 28, 4 at 45.
- The game manager (`Mng_Game.reflx`): `m_XP_WeaponsPerLevel` `+0xFC`; `m_XP_WeaponsModifierPerLevel` `+0x12C`, 6 entries of `0x74` bytes: `m_ProficiencyItems` `+0`, `m_ModifiersByLevel[5]` `+0x10` of `0x14` bytes: `Reload` `+0`, `Switch_In` `+4`, `Switch_Out` `+8`, `m_speedRatio_Aim_In` `+0xC`, `m_speedRatio_Aim_Out` `+0x10` (`0x10289D90` returns the level's entry; none: 1).
- Handguns, level 0: both aim ratios 0.8; levels 1–4: `Aim_Out` 0.87, 0.94, 1.02, 1.1, `Aim_In` 0.84, 0.88, 0.92, 0.95.

**In the engine** (`rabbids/managers/game_manager_weapons.cpp`, `rabbids/player/player_manager.cpp`, `rabbids/weapons/weapon_handling_upgrade.h`): the game manager reads `m_XP_WeaponsPerLevel`, `m_XP_WeaponsModifierPerLevel` (`rabbids::s_XP_WeaponProficiencyTweaksByLevel`, `rabbids::s_XP_WeaponModifiers`) and `m_XP_VersusWeaponLevel`; a weapon's category is `0x10059710`'s at its init (the Browning 0, the bat and the boots −1), the level the game player's (`PA+0x328`, `0x1019ABE0` → `0x10289C40`), the modifiers `0x10289D90`'s. The game player's kills by category (`0x1019AB40`, from the kills' paf `0x80000`) and the save aren't mirrored (deviations.md T37 (4), T48 (5)): the level is 0, a new game's. the headless mode's `gun` line shows the category and the level.

### 7.2 The aim's zoom [V]

The aim shares **the running zoom's slot** (`PA+0xBB4` the curve, `+0xBB8` its time, `+0xBBC` its speed; [../player.md](../player.md), Camera). `0x100DC1F0` (aim on / off), after the channel `0x40` and the crosshair:

```
if PA+0xCAD == on: return; PA+0xCAD = on
on:  mask | 0x40; the HUD's current crosshair hidden (m_Aiming_CrosshairActivate 0); slib::ai vt+0x88(0, 0xAC, 1)
     (sound global 22 = 1); curve = m_AimInCurve (WE+0x2D8); a non-melee weapon: the puppet's sound item 20 (vt+0x90(0x14, 1));
     speed = the level's m_speedRatio_Aim_Out (+0x10)
off: mask & ~0x40; the crosshair hidden; global 22 = 0; curve = m_AimOutCurve (+0x2E0); frac = 1 − t / maxX(AimIn) when the
     slot still holds the AimIn curve; a non-melee weapon: sound item 21; speed = m_speedRatio_Aim_In (+0xC)
     (the two ratios' names are swapped against their use: [../known-bugs.md](../known-bugs.md) #58)
if curve != PA+0xBB4: PA+0xBB4 = curve, +0xBB8 = 0, +0xBBC = speed
if a curve: +0xBB8 = maxX(curve) × clamp(frac, 0, 1)      (frac 0 on the start)
```

The running zoom's update (`0x100DCE10`, PA vt+`0x204`, every frame in vt+`0x48`) runs it: `t = min(t + speed × dt, maxX)`, the target `C(t)` (held while the current zoom lies between `C(t)` and `C(maxX)`), the zoom moving toward it by at most π per second, `cam+0x34 = 1 / z`, and the focal `cam+0x34 × m_Focale_Current × the FOV option` ([../player.md](../player.md), Camera).

**The Browning at level 0**: in, `PadControl_View_AimingZoomIn` (flat 1 to 0.107, then up to **1.1503** at 0.3) over 0.3 / 0.8 = **0.375 s**: the FOV unchanged for 8 frames, then 59.0°, 58.1° … **52.17°** by frame 22 after the press (60° option; 82.1° horizontal at 16:9 instead of 91.5°). Out, `…ZoomOut` (from 1.142): z drops at once from 1.1503 to 1.142, back to 1.0 in about 0.29 s. Other FOV options: 55 → 47.8°, 50 → 43.5°, 45 → 39.1°, 40 → 34.8° aiming. A melee weapon has no curves: aiming empties the slot. **Correction for [../player.md](../player.md)** (Camera, the running zoom): "Aiming doesn't change the FOV" holds only for melee weapons.

**In the engine** (`PlayableActor::aimSet`, `rabbids/player/playable_actor/playable_actor_weapon.cpp`): as above, with the sound global 22 and the aim sounds, kit 1's items 0x14 / 0x15 (`ONO_GUNAIM_NORM_SRVM1` / `ONO_GUNRELEASE_NORM_SRVM1`) through the actor's vt+`0x90` (the puppet's `0x10274F20`, which sets the instance parameter and the follow on its helper's other list: [../known-bugs.md](../known-bugs.md) #71). `pistol_zoom`, the press at frame 61: 60° to frame 69, then 59.04, 58.10, 57.22, 56.41 … 52.17 at frame 83 (22 frames after the press), 52.16 held; the release at frame 102: 52.58 at once (z 1.1503 → 1.142), 60 at frame 119 (0.28 s).

### 7.3 The aim behaviour with a gun [V]

- Its enter (`0x100F6AD0`) and stop (`0x100F8C10`) set the action's speed from the same handling entry: 47 / 51 / 62 / 93 / 94 at `+0x10` (0.8: 47 lasts 0.208 s, and its list 6007 with it), 48 `AimToNeutre` at `+0xC` (0.8: 0.5 s).
- Its update (`0x100FA8F0`) **skips the gait-2 switch, the first-person puppet's category 5 and the automatic re-fire while `t / maxX` of the slot's curve is below 1**: for the first 0.375 s the maximum speed is still the walk's (3 m/s), then the aim's.
- **Speed** (`0x1027E370`, in category 5): `STEERING_SPEED_MAX_AIMING` (2 m/s) × `m_AimMoveCoef` (1) × the aim's speed variation (1): forward 2.0, strafe 1.70, back 1.55, diagonal 1.85 m/s with the keys.
- **The mouse isn't scaled while aiming** (`0x100EFA70`, around `0x100F1700`): the mouse delta (`0x10196E70`, `IO_MouseMove` × the sensitivity, Y by the option) is added after the pad's part; `m_AimRotationCoef` and the `IS_*` aim curves only scale the stick. So the view turns as many degrees per count while the FOV narrows.
- **The run and the aim** [I, from the CanDo rules]: the aim starts only with a non-forced `CanDo(0x32)`, so not while running; the explore state starts the run with a forced `CanDo(0x2D, 1)`, which should end the aim.
- **The arms' lag** (the IK, [../player.md](../player.md) Camera; only with a weapon at `FP+0x27C`, chosen by `PA+0xCAD`): `m_IK_Rotation_MaxOffset` × `m_IKRotationCoef` (0.03 m × 1 / × 1.5 aiming: 0.045 m), the strafe tilt `m_IK_Straff_MaxAngle` × `m_IKStrafeCoef` (0.02 × 1.5 = 0.03 rad / × 2.5 = 0.05 rad aiming), the strafe offset × the same (0). They move Spine2 (the arms and the gun), not the view.

**In the engine** (`rabbids/behaviours/player/behaviour_aim.cpp`, `rabbids/player/human_puppet_fps_arms.cpp`): the enter's action at the handling level's `Aim_Out`, 48 at `Aim_In`; the update skips the gait 2 and category 5 while the zoom curve's time is short of its last x; the take-out (30) at `Switch_Out` and the lowering (49 / 54) at `Switch_In`. The arms' IK: the strafe tilt (`0x10078E90`), the turns' lag and the strafe's, crouch's, landing's and jump's offsets (`0x10076760`) with the weapon in hand's `m_IKRotationCoef` / `m_IKStrafeCoef` (aiming or not), Spine2 moved and `CamProp1` set back ([../player.md](../player.md), Camera; deviations.md T20).

### 7.4 Aim assist [V paths; I noted]

Not only the pad's. Every frame with a view (the game player's `+0x40`) the aiming-help manager (the AI manager's `+0x78`, `Mng_AimingHelp`, `0x102B4280`) tests every registered `rabbids::AimingHelper` (the zombies carry one, ID 2) against the screen's centre: a target (`+0x60`) and a snap target (`+0x64`), each with a line of sight (`0x102B31D0`); the strength `h` = `RotationStickFactor(|look stick|²)` × the score, blended in at `m_AimingHelper_BlendSpeed` (50), out at `m_NoAimingHelper_BlendSpeed` (12).

- **The slow-down** (`exp(−100 h dt)`, not aiming `(e − 1) × m_AimingHelper_NoAimRotationFactor (0.5) + 1`) scales only the stick's rotation: **nothing with the mouse**.
- **The strafe tracking** (`+0x24`) **acts with the keyboard**: not running, the move stick not 0 (the keys make one) and a target: the yaw takes −`+0x24` per frame before the mouse delta, `+0x24` being the target's bearing change from the player's own move this frame × the strafe shape, speed and distance (0.6 → 0.7 beyond 0.2 m); aiming the full amount, else × `m_AimingHelper_NoAimStrafeFactor` (0.8). Gated by `0x100F38C0` (1 unless the controller's `+0x33A8` bit 14, whose writer isn't found [I]).
- **The snap** (`m_AimingHelper_SnapTime` 0.5 s, `_SnapDistance` 20 m, aiming, the target within 20 m, `aimingHelperSnapSpeed` > 0, profile 0's curve `6D0027A0` for every profile) needs the universe's `+0x10D3` at 0; **it defaults to 1** (`0x1018E0D0` writes `0x01010101` at `+0x10D0`): **off by default**, an options item (page `0x101A8CD0`, item 4) switches it [I: its label].

### 7.5 The recoil (`FP` IK, `0x10079530`) [V]

`Puppet::SetWeapon` (vt+`0x188`, `0x1007B350`) copies the weapon's curves into the first-person puppet, each falling back to the puppet's `_Default`: `+0x778` vertical offset (VO, `m_Recoil_VerticalOffsetCurve`), `+0x788` gauge (GA), `+0x798` vertical animation (VA), `+0x7A0` its gauge factor (VAG), `+0x7A8` the restore speed (RS); always the puppet's own: `+0x790` `m_IK_ShootRecoil_GaugeFactor_Default` (GF), `+0x610` `m_IK_ShootRecoil_HorizontalOffsetCurve_Default` (HO). `+0x744` = −1 (no shot yet). Each shot with rounds, the player's shot (`0x100E6760`) calls `FP` vt+`0x184`: `+0x75C` = 1, **the same frame as the press**.

```
each frame with a weapon:  L = the handling level (7.1);  H = WE+0x35C + L × 0x10  (VOF +0, HOF +4, SGF +8, VAF +0xC)
if +0x75C:                                            // a shot
    +0x7B4 = 0
    dur (+0x76C) = action 40's length (0x102731E0(0x28): 0.4), or m_ShootAnimTimer_BeforeSkip when > 0 (0.3)
    rate (+0x770) = SGF / dur
    the LCG DAT_1035C010 = (s × 0xF25 + 0x7385) & 0x1FFFF   (each shot)
    ((s >> 8) ^ s) % 3 == 0: +0x74C = 2 × table[DAT_10399CA0++ & 0x7FF] − 1, its jump from the last capped at 1;  else 0
    +0x744 > 1.5 dur: gauge (+0x760) = VO⁻¹(+0x750) in [0, gauge] (0x100114C0, 5 refinements)    // re-synced after a pause
    +0x774 = VAG(gauge); +0x768 = gauge; +0x744 = 0
inc = 0 <= +0x744 < dur ? GA(+0x744 / dur) × rate × dt (× GF(gauge) when > 0) : 0
gauge = clamp(gauge + inc, 0, 1); +0x764 = gauge
if +0x744 >= 0:
    +0x744 += dt
    +0x750 = +0x744 >= dur ? max(0, +0x750 + RS(+0x744 − dur) × dt) : VO(gauge)
    vert = +0x750 × VOF
    |+0x7B0| > 1e-7 and |vert| <= 1e-7: +0x7B4 = 1     // the recoil ended
    falling = +0x7B0 − vert > 0.01; +0x7B0 = vert
    pitch += VA(+0x744) × +0x774 × VAF + vert
    +0x754 += (+0x74C − +0x754) × min(1, 20 dt);  yaw = HOF × HO(gauge) × +0x754
+0x75C = 0
+0x7B4: +0x768 = +0x764 = 0;   elif +0x768 > 0 and falling: +0x768 −= 8 dt × +0x768
CamProp1 turned about X by the pitch (the view's +0x6A0 plus the kick), then about Z by the yaw; Spine2 follows, the neck
shift 0.2 × pitch
```

The Browning's curves: VO 0 → 0.18 rad over the gauge (Hermite: 0.3 → 0.034, 0.5 → 0.084); GA 10 to 0.25, 4.73 at 0.436, 0.48 at 0.64, 0.24 at 1; VA 0.045 rad to 0.03 s, down to 0 at 0.4 s; VAG 1 → 0.65; RS 0 → −2 rad/s over 1 s; the puppet's GF 1 − gauge and **HO 0 everywhere** (a Hermite that dips below 0, clamped by `0xB614C0`). **So no gun kicks sideways** ([../known-bugs.md](../known-bugs.md) #57), though the LCG step and the table draw still happen.

At level 0, 60 fps: **one shot** kicks the view 2.62° on its frame, peaks at **4.89° at 0.167 s**, 3.96° at 0.3 s, back to 0 at 0.483 s (gauge 0.383). Shots 0.3 s apart never re-sync the gauge: 0.383, 0.618, 0.764, 0.855, 0.911, peaks 4.9°, 8.2°, 10.1°, 11.1°, 11.5°; restored about 0.65 s after the fifth. More than 0.45 s apart the gauge is re-synced from the current offset (0 once the view is back).

**Where the kick goes**: only `CamProp1` (and Spine2: the arms and the gun with it); the look (`0x1007A630` reads `+0x6A0`) and the actor's pitch aren't touched, and the view comes back. **But the shots follow it**: the weapon's aim matrix is the camera object's (PA vt+`0x200` = `0x100E5BC0`: the camera's object, vt+`0x54` `0x10192140` then vt+`0x3C`), last frame's `CamProp1` with the kick, copied every frame by `0x100E6DF0`, so the next shot's ray starts along the kicked view [V chain].

The dispersion's `WE+0x5E0` (3.1) is this gauge at the last shot (`+0x768`, decaying) or half the current one; the Browning's precision curve is 1 everywhere, so the gauge doesn't widen its cone.

**Every shot of a weapon whose clip isn't empty kicks** (`0x100E6760` calls the first-person puppet's vt+`0x184` after any shot, `0x100542C0`): the bat's swing too (its clip is endless), with the puppet's default curves and the bat's `m_HandlingUpgrade` at level 0: up to 0.85° over 9 frames. Each kick's length also reads action 40's (`0x102731E0`), whose variation pick steps the gamecode's generator.

**In the engine** (`rabbids/player/human_puppet_fps_recoil.cpp`; `MTH_FloatCurveMinXGet` added to the AI function table): as above; the headless mode's `gun` line shows the gauge, the gauge at the shot and the kick. `pistol_recoil` (shots 20 frames, 0.333 s, apart): the first kicks 2.62° on its frame, 4.89° at 10 frames (0.167 s), 3.96° at 0.3 s, 0 at 29 frames (0.483 s); the gauges 0.383, 0.619, 0.765, 0.855, 0.911; the peaks 4.89, 8.23, 10.15, 11.09, 11.55°; each next press leaves along the kicked view (the second 3.5° higher). Render: `pistol_kick` (the first shot's peak).

## 8. Feedback: flash, casing, sounds, impacts, noise

### 8.1 The muzzle flash [V code and data]

The shooting enter calls the weapon puppet's vt+`0x1A0(0)` (`0x1005EFA0`, its only caller):

```
pos = SKL_GlobalTranslationGet(WP's skeleton, the type's bone entry [1] (WP+0x360 → DAT_103627A8): …fxGun, 0.1875 m along the gun)
tpl = m_VFX_MuzzleFlash (WP+0x314); none: return     (type 0xE: pos + the sight × 0.15)
dup = OBJ_DuplicatePosSet(tpl, pos); its sight and banking the gun object's (vt+0x30); PAR_ResetOldMatrix
applied and rendered; OBJ_HieSetFather(dup, the weapon puppet's object)        // it follows the gun, not the bone
```

`VFX_MuzzleFlash_Gun_1st_Level1.obj` (`06D010F3`, `_kit_VFX_weapons`): a `.par` (`06D010EF`, `VFX_MuzzleFlash_Gun.mat`), a `.lig` (`06D010F1`), `rabbids::SFX_ParticuleAutoDestroy` and `rabbids::GFX_LightAnim`.

- **Particles** (camera-facing, random colours): `1st_Flame`, one quad (0.1–0.15 × 0.2–0.3, kept in the emitter's space, 0.7 m/s along the barrel) living **0.04–0.06 s**, `VFX_MuzzleFlash_Gun_Front_DA`; `1st_Smoke`, a burst of 15 (emitter life 0.15 s) living 0.1–0.5 s, 0.4–0.6 × 0.2–0.3, 2–7 m/s along the barrel in a 0.05 rad cone, `VFX_Smoke_01_DA`.
- **The light**: an omni (255, 189, 142), near 1.3 m, far 2.0 m, no shadow, its file multiplier 0; `GFX_LightAnim` (`0x1013D520`; init `0x1013CCE0`, update `0x1013BDA0`) drives the multiplier (`MDF_Setf(light, 1, …)`) along `m_Activate_MulFactor` = `LGT_Impact_Flash_MuzzleSpecific.crv` (`5800D4A5`): 0 at 0, **0.25 at 0.078 s**, 0 at 0.15 s (at 60 Hz 0.03, 0.10, 0.18, 0.24, 0.19, 0.11, 0.03): **a warm light within 2 m for 0.15 s**.
- **Its life** (`SFX_ParticuleAutoDestroy`, `0x10120670`; init `0x1011FF80`, update `0x1011FB40`; the class's defaults `m_TimeToStart` 0.5, `m_LifeTime` 0, `m_DecayTime` 0, `m_DestroyAfterLife` 1): destroyed 0.5 s after the shot or when its last particle dies (≈ 0.65 s at most), the later of the two.
- "Level1" is shared by every pistol, rifle and the UMP45; no Level2 exists; upgrades don't change it.

### 8.2 The casing [V]

The shooting update's first pass (the delay `WP+0x308` 0; type ≠ `0xF`) calls `0x1005D7C0`: `m_Cartridge_VFX_Template` (`VFX_Cartridge_Handgun.obj`, `5800B1A9`) duplicated at the **`…fxEject`** bone (the type's entry [0], `0x70D628CC`), its sight from the gun's (`0x1005D430`; −30° about the banking for type 2, −60° for `0x10`), the gun's banking, **not fathered** (it stays in the world); the later passes `0x1005D8F0`: its `.par`'s emitters stopped (`MDF_Seti(0x3D)` for each emitter ID returned by `MDF_Geti(0x33,index)`, not the index itself; the exe's `0x84A950` case 4). So the casing comes out **one frame after the shot**. `Handgun_Cartridge.pam`: one **mesh particle** (`handgun_bullet.PC.geo`), 2–2.5 m/s along the gun's up (Z) in a 0.15 rad cone, gravity −10…−12, tumbling (x 15–22 rad/s), living 0.8–0.9 s, **no collision** (it falls through the floor), **no sound** (no kit, `m_SfxType` −1, no contacts). `m_Cartridge_Template` (`WP+0x300`) is never read [V by offset search].

### 8.3 The sounds [V code and data; levels from `zd_sound`]

The weapon's play (vt+`0x98` = `0x10053020`; vt+`0x94` = `0x100531C0` with an owner): for items 0, 1 and 3 (and not `+0x630`, the continuous loop), when the sound manager (`0x102A4800`) finds the listener in a sound-field bind between two areas of layer 1 (`snf` vt+`0x10` / `0x14`), **items 11 + each area's class**, cross-faded by the bind's progression (instance parameter 5, `0x73`; kept at `+0x660` / `+0x664`); else the item on the weapon puppet's kit following its object, with **switch variable 3 (`Weapon_Reverb_Switch`: 0 Gen, 1 Street, 2 Ext Wide, 3 Indoor, 4 WareHouse)** = the class of the layer-1 area at the gun (`0x102A46C0`: the first field whose `snf` vt+`0x24` gives an area UID, class = UID / 10, −1 → 0; class 5 has no variant: silent) [I: `snf` vt+`0x24`'s semantics]. In the Safe House the UIDs 30–32 are Indoor and 40–41 (the hall, the living room) WareHouse. The item plays through the puppet's `0x10274DE0` (vt+`0x98`) or `0x10274E90` at the owner (vt+`0x94`), but for a continuous primary attack (`+0x1C8`) through the weapon puppet's `0x1005EDB0`, its instance kept at `+0x65C` (8.6).

| Event | Trigger | Kit, item | Sound | Bus, level |
|---|---|---|---|---|
| **Shot** | the shooting enter, vt+`0x98(0)` | `Wea_HandGun.snk` (the weapon puppet's `.skm`), 0 | `Wea_HandGun_Shoot.smp` → `_Shoot_Switch.smp` (variable 3: `_Gen`, `_Street`, `_Ext_Wide`, `_Indoor`, `_Warehouse`, all the L9A1's waves; `_Gen` reuses `_Ext_Wide`'s) + `SMX_Gun_Shoot.smx` | 21 `WEAPON_PC_Shoot`, −1663 mB; the snapshot ducks the ambience −400 and the music −200 mB, out in about 0.25 s; the Indoor sample 1.08 s, its tail baked in |
| Shot in a door's bind | the same | 11–15 | `Wea_HandGun_Shoot_Bind_{Gen,Street,ExtWide,Indoor,Warehouse}.smp`, cross-faded | 21 |
| **Dry click** | state 10's update with an empty clip, vt+`0x98(6)` | 6 | `Wea_HandGun_Shoot_Empty.set` (every gun's kit has its item 6, `Wea_<gun>_Shoot_Empty.set`; a continuous gun's plays through `0x1005EDB0`, 8.6) | 27 `WEAPON`, +1 mB |
| Take-out | the arming, vt+`0x94(4)` at the owner's actor's object | 4 | `Wea_HandGun_Swap_In_Gen.set` (the bat's `Wea_Mel_Bat_SwapIn.set`) | 20 `PC_Foleys`, −599 |
| Put away | the switch and the lowering (`0x100E6890`, `0x100E5A40`) call `0x100DD480` on the weapon in use / in hand: its vt+`0x98(5)` (49's list 2000 is empty) | 5 | `Wea_HandGun_Swap_Out_Gen.set` (the bat's `Wea_Mel_Bat_SwapOut.set`) | 20, −599 |
| A round loaded | vt+`0x98(2)` (`0x10056400`, `0x10056570`, `0x10056C60`) | 2: not in the kit | silent | |
| Aim in / out | 47 (and 51's leaf) at 0.067 s / 48 at 0.2 s; the aim's items 20 / 21 (7.2) | `Pc_SoundBank_Commun` (rank 0) bank 0, 79 | `PC_Fol_Short.set` | 20, −599 |
| Reload | 34 at 0 s (and 64); 0.133 s, 2.433 s | rank 0 bank 1, 1; bank 0, 79 | `Wea_HandGun_Reload.set`; `PC_Fol_Short.set` | 20, −599 |
| Expert reload | 81 / 82 at 0 s | rank 0 bank 1, 61 | `Wea_HandGun_Reload_Expert.set` | 20 |
| Impact | 8.4 | the sound manager's impact helper (`+0xCC`), 0 | `Wea_Imp_Bullet_SWITCH.smp` (variable 4 = the material) | 28 `WEAPON_Impacts`, −640 mB (the zombie's parts: 18) |

No sound signal in 30, 40, 41, 54, 62, 93 or the weapon puppet's kit; no bullet whizz (`Projectile_Bullet` has no kit: its items 1 and 2 never play). The reload's `SND` global 15 (`0xA5`) = its speed [I: what it drives].

### 8.4 The impacts [V code and data]

The bullet itself (`m_weaponHandGunBullet.PC.geo` and a `.trg` trail with `VFX_Trail.mat`, mirrored in 8.6) makes one 400 × dt step (6.7 m at 60 fps), impacts, and stays where it stopped until its effect dies (0.1 s; `m_AutomaticDesactivateAtSpawnEffect` 0 keeps it visible; the effect's destructor `0x1003B810` deletes it, `m_AutoDeleteByEffect`). The impact's look and sound: **`rabbids::SFXManager`** (`0x1028E1F0`, the AI manager's `+0x4C`, `Mng_SFX.reflx`):

```
the hit object has custom bit 0x40000000 → nothing
weapon types 1, 0xD, 0xE, 0x11, 0x12 → m_PistolSFX (+0x1A0)   (2, 0xF, 0x10 the shotgun's; 6, 8, 0x15, 0x16 melee; 9 the foot;
                                                                 0xA–0xC, 0x13, 0x14 m_ImpactOptimized; else m_GenericSFX)
vfx = 0x1028E610: 0 <= material < 44 ? (m_SfxByMat[material] or m_SfxDefault or m_GenericSFX.m_SfxDefault) : none
no vfx → return
type 4 / 9, or material 37..40 (the zombie's head, body, arm, leg): the template itself moved to the hit, the sound's owner, no visual
else 0x1028E430: a copy at the hit, its Z the normal (OBJ_BankingSet), applied, rendered, into the FIFO (0x1028ECC0)
the sound (0x102A4F10): at most m_Sound_LimitationPlayInCountTrameLimitation (4) a frame, then muted until a 10-frame counter wraps
```

`m_PistolSFX.m_SfxByMat`: [0] `VFX_Impact_Gun_Default`, [12] `VFX_Impact_Generic_WoodenFence`, [41] `VFX_Impct_Ladder_Gun`, [42] `VFX_Impact_RottenMeat`; default `VFX_Impact_Gun_Default`. The manager's reset (vt+`0x48`, `0x1028E7F0`) fills every pistol and shotgun entry whose template isn't loaded with `m_GenericSFX`'s (4 `VFX_Impact_Generic_Concrete`, 5–8 `…_Metal`, 10–12 `…_Wood`, 14 `…_Glass`, 18–19 `…_Water`, 20 `…_Mud`, 42–43 `VFX_Impact_RottenMeat`; [gameplay/gore.md](gore.md) 6.2) [V]. The material is the hit surface's sound id (the `.mta`'s, or the MOTION shape's; [../formats/physics.md](../formats/physics.md)), and the point and normal the ray's hit, which with the bullet's mask `0x50801` is on the level art's render meshes, not the LD collision the player walks on ([gore.md](gore.md) 6.4: a vehicle's windscreen, not the collision box in front of it).

| Material | Visual | Decal | Sound (variable 4) |
|---|---|---|---|
| 0 Generic, 1–3, 9, 13, 15–17, 21–24 (dirt, gravel, sand, the other metals and woods, armour) | `Gun_Default`: sparks (4 stretched quads, 30–50 m/s, 0.1–0.18 s), smoke (1.5–2 s), puffs, a flash; no light | **`VFX_Decal_Concrete_01_DA`** (0.1–0.14 m) | the material's (`_Metal_*`, `_Wood_*`, `_Zmb_Armo_Body` for 24; 0 Generic `_Default`) |
| 4, 5–8, 10–11, 14, 18–19, 20 (concrete, metals, woods, glass, waters, mud) | the generic table's (the reset): `VFX_Impact_Generic_Concrete`, `…_Metal`, `…_Wood`, `…_Glass`, `…_Water`, `…_Mud` | concrete 0.08–0.12 m, metal 0.08–0.11, wood 0.1–0.14, glass 0.18–0.35 ([gameplay/gore.md](gore.md) 6.1) | the material's (`_Concrete`, `_Metal_*`, `_Wood_*`, `_Glass`, `_Water_*`, `_Mud`) |
| 12 Wood_Fence | `WoodenFence` (debris, dust, smoke) | `VFX_Decal_Wood_01_DA` | `_Wood_Fence` |
| 37 Zombie_Head | none | none | silent (a HOLE in the switch) |
| 38–40 Zombie_Body / Arm / Leg | none | none | `_Zmb_Gen_Body` / `_Arm` / `_Leg` + `Wea_Imp_Bullet_Zmb.smx` (bus 18) |
| 41 (rotten fruit, `Zombie_Eye`, bones) | **the ladder's sparks** | none | `_Flesh` |
| 42 (rotten meat, a dead cat) | `RottenMeat` | `VFX_Blood_Splatter_03_DA` | `_Flesh` |
| 43 (gore, cadavers) | `RottenMeat` (the generic table's, by the reset) | `VFX_Blood_Splatter_03_DA` | silent |
| a miss (material 0xFF, 100 m out) | none | none | none |

The 41 / 43 rows look like a mismatch between the SFX table (the `.gms` ids: 41 Ladder, 43 Flesh) and the switch and `.mta` (the `.sva` ids) ([../known-bugs.md](../known-bugs.md) #59). **On a zombie the bullet makes only the impact sound here; its blood comes from the zombie's `CharacterVFX::m_Hit_SFXTemplates`** (the blood and gore research): `VFX_Blood_Zombies_HandGun` (`06D00160`), `VFX_Impact_ArmorZombies_HandGun` (`5800B000`), `VFX_Blood_Zombies_HeadShot`, `_HalfHeadShot`, `_HeadBreak`, `_Arm{Left,Right}Shot`, `_Leg{Left,Right}Shot` (and `_Japan` variants), `_BloodSpurt`.

**Decals** [V code; I the parameters' meaning]: `VFX_Impact_Gun_Default.reflx` (`SFX_ParticuleAutoDestroy`): `m_LifeTime` 5, `m_DecayTime` 1, `m_DestroyAfterLife` 0, a projected texture `VFX_Decal_Concrete_01_DA` (`08026FAD`), scale 0.1–0.14 (an LCG draw), its origin the hit + the normal × 0.1 projected along −the normal, a random rotation in [−π, π], depth 0.21, created through the exe's `Interface` service (`g_Interface`, `0x1039A0B4`, vt+`0xC`; its fade vt+`0x28`, removal vt+`0x10`). **At most 19 linger**: the FIFO's count (`+0x8B8`, never decremented) past `m_DecalImpact_MaximumDisplay` (20) flags the oldest for its 1 s fade; without the flag a decal is held forever (`m_DecalImpact_DestroyAfterMaxDisplay` 1).

### 8.5 The noise [V code and data]

| Source | Data | Emitted | Where |
|---|---|---|---|
| **The shot** | `m_ListStimulus_AtShoot`: type `0x10`, **2 s, 35 m, path radius 10 m, priority 0** | each shot reaching state `0xC` (not the dry click), from `0x10055ED6` (the runtime copy at `+0x694`, which the perks' pass empties for a weapon that can have the silencer, `0x10054F80`, whether it's on or not: the P226 and the MP5 SD fire without a stimulus, not the Browning; [workbench.md](workbench.md) 2); following, no emitter | the weapon entity's object: the gun (`0x10059480`'s follow mode 2, `0x1025B140` after the physics) |
| The impact effect | `m_ListStimulus_Effect`: `0x10`, 5 s, **radius 0, path 0** | yes (`0x1003BBA1`) | the hit; with both radii 0 **never heard** |
| The bullet's `m_ListStimulus_Impact` {1 s, 8 m, 5 m} / `_Start` {5 s, 15 m, 10 m} | | **never**: nothing reads `Projectile_Base`'s `+0x74` / `+0x84` lists for a bullet (the only reader, `0x100498B0`, is another class's) | |

So a zombie with hearing within **35 m with a clear ray** (mask `0x801` from its feet to the gun + 0.1 z), or with a navmesh path under 10 m, hears each shot for 2 s ([zombies.md](zombies.md) 5.8): its hub reacts (state `0xE`, the turn generics, up to 5 s), then with no target it **runs** (`0x10` is in `0x113113`) to within 0.2 m of where the gun was and looks around 5 s. The shot's priority 0 loses to the player's own running noise (2) when both reach it. Shots aren't merged unless the gun's position is bit-identical (an emitter-less stimulus is deduplicated by its exact position). Correction for [zombies.md](zombies.md) 5.8's table: the bullet's impact and start rows are data nothing emits.

### 8.6 Continuous weapons and shared light animation [V except marked I]

The SA80A2 (weapon type `0x14`), AK47 (`0x13`), UMP45 (`0xB`) and MP5 (`0xC`) have `m_ShootIsContinue=1` in their `Weapon_Entity` data. Their `m_ShootAnimTimer_BeforeSkip` is respectively 0.105, 0.085, 0.100 and 0.075 s; `m_Projectile_RateOfFire` is zero and is not the shot clock. The controller (`0x100F1A90`) treats a held Fire input as another valid press while Aim is held and the clip isn't empty (an empty one needs a fresh press, as any gun). The continuous `zd_BehaviourShoot` branch (`0x1025E900`, while the actor's vt+`0x1FC` = `0x10255E20` says continuous: attack 0's `m_ShootIsContinue` and a clip that isn't empty) waits for `WE+0x610` (`0x100574F0`), starts the looped item 0 sound once (`0x100550F0`), takes the first-person recoil gauge at the last shot (`FP+0x768`) into `WE+0x5E0`, computes fresh rays (`WE vt+0x144`), shoots (`PA vt+0x1D8`), and restarts the firing action. Each shot's round is taken at the weapon's update (state `0xC`'s enter, 4.1), so the pass after the last round finds vt+`0x1FC` false and the behaviour ends as any fire-arm's shot, once the weapon's last shot is over (state 10 left); its stop (`0x1025E690`) stops the loop and plays the tail (below). The weapon's `m_Precision_Automatic_ShootContinue` curve scales its cone on each shot (`0x100576E0`); the first-person puppet's recoil curves build and recover the gauge.

**The release** [V `0x100F2806`..`0x100F2A63`, the end of `0x100F1A90`'s attack part]. After the shot's start, with the shot's handle (`+0x88`) held: the attack action's binding is read again (vt+`0x1C`, held); held and the puppet not in deep water (`0x10273F60`), nothing. Otherwise, the weapon in hand's attack 0 continuous: an automatic in use (types `0x13`, `0xC`, `0x14`, `0xB`) with a clip that isn't endless (`0x10053A70`) waits until **two rounds of the burst** have gone (`+0x1F4`, the ammunition `0x100533B0` when the shot started, at `0x100F2757`, minus the ammunition now ≤ 1: nothing); then **behaviour `0x21`** is started resumably (`0x100D8570`, the table's `0x1000DAA0`: vtable `0x1031A2E4`, prio 5, channel 1, blocked `0x40`) and the loop stopped (`0x100550F0(0)`). On channel 1 above the shot's priority, `0x21` aborts the shot `0x20`, whose stop keeps the arms' attack action playing because `0x21` runs (`0x1025E690`). `0x21`'s enter ends the weapon's shot (`0x1000E6F0` → `0x10256110`: event 9), its update (`0x1000E980`) is done once a reload could start (vt+`0x1F0`: 40 / 41 over and the weapon ready) or the next shot could follow (vt+`0x1F8`). A press while it runs (the shot handle let go but `CanDo(0x20)` refused, or the handle still held) with a continuous weapon in use (`0x100F3890`) kills it, not to be resumed (`0x1025D940`, `0x1025D6F0`: its record running; `0x10097990(1)` → `0x1025DC70`), and fires (`0x100F2496`..`0x100F2510`). So **a one-frame tap fires two rounds**, and a hold fires until the trigger is let go; letting go of the aim alone doesn't stop a burst (only the attack's binding is read), and the aim's end (`0x33`, prio 3, blocking `0x50`) waits for it. The shotguns and rifles aren't continuous: none of this applies to them.

**The sounds** [V code and data]. The shooting enter plays no item 0 for a continuous gun (4.1); the burst's first pass starts the loop, `0x100550F0(1)`: for types `0x13`, `0xC`, `0x14`, `0xB` only with more than one round left (one round left sets `+0x630`, so that start stops instead), `+0x630` set and item 0 played by vt+`0x94` (`0x100531C0`) into `+0x648` at the weapon's object (item 1, `Shoot_P2`, with the firing perks `+0x3F8` / `+0x3FC`, `+0x3D4`: [I] no perks) through `0x1005EDB0` (the weapon puppet's: its sound helper's kit play `0x1003A1C0` directly, flags 0, no test of what the list plays, no instance parameter 10), the instance kept at `+0x65C`. `0x100550F0(0)` (the release, the shot's stop) with `+0x630` set clears it, stops `+0x65C`'s instance, the list `+0x648` (`0x1025C080` → the puppet's `0x10274FF0` → `0x1003A440`) and the binds' `+0x660` / `+0x664`. The shot's stop then plays the **tail**, item 3, when rounds went since its enter (`0x1025E690`: types `0x13`, `0xC`, `0x14`, `0xB`, the clip below `+0x24`): vt+`0x94(3)` into `+0x634`, through `0x1005EDB0` with more than one round left, else (`+0x65C` −1) the puppet's `0x10274E90` at the weapon's object. The **dry click**, item 6, comes from state 10's update with an empty clip as for every gun (4.1), by vt+`0x98` (`0x10053020`), whose continuous branch plays through `0x1005EDB0` into `+0x65C`: the next stop's `0x100550F0(0)` finds `+0x630` clear and leaves it playing. Holding the trigger through the last round leaves the press buffered (`+0x8C`, 0.3 s), so the click comes as soon as the burst's shot ends; a fresh press clicks again. The arming (`0x10052CC0`) forgets `+0x65C`, `+0x660`, `+0x664` (−1) and `+0x630` without stopping them. The automatics' kits (`Wea_SA80A2.snk` `C2D02D55`, `Wea_AK47.snk` `C2D02D2F`, `Wea_UMP45.snk` `C2D02D3D`, `Wea_MP5.snk` `C2D02D20`): 0 `Wea_<gun>_Shoot.smp` (the MP5's `_Shoot_Switch.smp`; the loop, `_Gen.set` … by switch 3, with `SMX_Gun_Automatic.smx`), 1 `_Shoot_P2.smp`, 3 `_Shoot_Tail__Switch.smp`, 4 / 5 swap in / out, 6 `_Shoot_Empty.set`, 11–15 `_Shoot_Tail_{Gen,Street,Ext_Wide,Indoor,Warehouse}.set` (the binds' tails, [I] the binds aren't mirrored: 8.3).

**The rumble** [V code and data]. The shooting enter queues `m_Rumble_Shoot` for **every** shot (`0x102BE6B0` at `0x100557AF`, after the `m_ShootIsContinue` test that only skips the sound), so each round of a burst queues one: {priority 2, mode 1, force 1.0, 0.2 s; the MP5 0.3 s} for the four automatics, the same priority and mode as every gun's (the Browning's 0.7 / 0.2 s; the 870's 1.0 / 0.2 s; the rifles' 0.5 / 0.15 s). The manager ([../player.md](../player.md), The pad) sends a mode-1 pulse when it becomes the current one; with equal priorities a later shot never displaces the current pulse, and when it ends the last one queued becomes current and is sent for the time it has left, so a burst rumbles as a chain of pulses (the MP5: 300 ms at its first shot, then about 283 ms each time the current one ends). No rumble comes from a dry click (state 10's empty branch never reaches state `0xC`) nor from a pump or bolt's chambering (`0x5F` replays animations only).

**The fire modes** (the user's report, 2026-10-08: no rumble while firing an automatic, no click from an empty one):

| Mode | Guns | Shot rumble | Dry click |
|---|---|---|---|
| Single | Browning (1), P226 (`0xE`), Desert Eagle (`0xD`), Benelli M4 (`0x10`), double-barrelled (`0xF`), Crossbow (4), AW50 (3; its `m_Rumble_Shoot` has force 0) | every shot (`0x100557AF`) | item 6 through the puppet's `0x10274DE0` |
| Pump / bolt | the 870 (2), Lee-Enfield (`0x11`), Remington 770 (`0x12`) | every shot; none at the chambering (`0x5F`) | the same; an empty clip shoots, never re-fires (`0x100F276A`: `0x5F` needs a round) |
| Continuous | SA80A2, AK47, UMP45, MP5 | every shot of the burst | item 6 through `0x1005EDB0` |

**Before** (2026-10-08): the engine queued the shot's rumble inside the sound's `m_ShootIsContinue` test, so the automatics never rumbled; vt+`0x98` dropped every item of a continuous gun (its continuous branch wasn't mirrored), and the shot's update ended an empty continuous gun's shot at once instead of taking the normal path, so its dry click never played; the tail (item 3) wasn't played; the release was a stand-in that killed the shot when Fire or Aim was let go (a tap fired one round, letting go of the aim stopped the burst); the rumble manager picked the first queued pulse rather than the last one and tracked the current one by identity rather than by index. The single and pump/bolt guns were already faithful in both.

**Checks** (2026-10-08, `tools/regress.sh --texts` against the baselines of main at `99b7215`, built in the same worktree): 155 cases, all identical but the two new automatic ones, `auto_burst` and `auto_burst_empty`; `shotgun_empty` (the 870's last round: its shot, a 200 ms pulse of 19660 at the next frame, the pump, then the dry click `Wea_ShotGun_Shoot_Empty_Gen.set` without a pulse) is the same before and after, as are `pad_rumble`, the `zombie_rumble_*` cases, `pistol_empty` and the shotgun and rifle cases. `auto_burst` (the MP5, the pad): the 40-frame hold still spends eight rounds (30 → 22); it now sends pulses of 19660 (force 1.0 × 0.3) at frames 107 (300 ms), 125 and 142 (283 ms) and 159 (83 ms, the last shot's remainder), plays `Wea_MP5_Shoot_Tail_Gen.set` at the release (frame 146) and runs `0x21` after it; the one-frame tap fires two rounds (22 → 20; before, one) with its loop, a 300 ms pulse, its tail at frame 193 and a 100 ms remainder. `auto_burst_empty` (the AK47, five rounds, held through the last): pulses at frames 107 (200 ms), 119 (116 ms), 126 (200 ms) and 138 (100 ms); the last round's shot now runs its 0.085 s (before, the burst's end cut it two frames after the round), the tail `Wea_AK47_Shoot_Tail_Gen.set` plays at frame 137 through the puppet's `0x10274E90` (one round or fewer), the buffered press clicks at 138 and the fresh press at 186 (`Wea_AK47_Shoot_Empty.set`, before: silent, no pulse either way). In both, the zombies' later sounds keep their frames but change level: the added plays advance SLib's shared random table (`DAT_00DB9360`) that the sets' random volumes draw from.

The muzzle's copied `VFX_MuzzleFlash_Gun_1st_Level1.obj` and the explosive zombie's copied `VFX_Explosion_Generic_Light.obj` both use `rabbids::GFX_LightAnim` (`0x1013D520`). `0x1013CCE0` collects a light on its object and duplicates any `m_Lights_Objects` at the owner minus `m_Light_Offset`; its before-destroy callback (`0x1013B920` → `0x1013C300`) retires those copies. Each apply (`0x1013BDA0`) evaluates the multiplier curve (`0x1013C960`) independently of optional colour (`0x1013C680`), near (`0x1013CB50`) and far (`0x1013C840`) curves. A scan of all 78 shipped `GFX_LightAnim` `.ai` files found **no** instance with a colour or radius curve, while eight spark instances do use `m_FXs`; that particle-control path (`0x1013C760`) is mirrored ([VFX](../formats/vfx.md#electrical-sparks)). The engine light modifier's per-instance parameters are set by `MDF_Setf` (`0x7E8750`) and read by `MDF_Getf` (`0x7E7730`); its type gates distinguish omni 100–101, spot 102–108, direct 150–151, box directional 202–204, environment 302 / 400–402, and sun 500–502. The mapping of the latter type structs to named render fields is **[I]** (deviations.md T67), since the getter gives internal offsets but not field names. The muzzle uses `LGT_Impact_Flash_MuzzleSpecific.crv` (`5800D4A5`, 0→0.25→0 in 0.15 s); the explosion uses `c_flash_explosion.crv` (`08025F99`).

The projectile's `.trg` is loaded and rendered. The three bullet trail files (`5AD02A4E`, `5AD02A91`, `A6D006CB`) share the same XMen parameters (their modifier headers differ by one flag byte) and have tag `TRG`, version 14, component class `0x27`, and a material ref to `VFX_Trail.mat` (`08026FCF`). The exe's loader at `0x818F60` reads the modifier header then `u32_Type` and delegates to one of `0x541B40`, `0x5426B0`, `0x53D8A0`, `0x5435A0`; this file's type is 4, the XMen branch (`0x5435A0`). In file order after the material ID, z-list 3 and draw mask `0x014E4271`, it has flags `0x91`, a **0.05 s history sample interval**, history exponent 5 (**32 samples**), one bone, strip mode 3, a small float at runtime offset `+0x34`, and values 1, 0.5, 1, 0, 1 at runtime `+0x4C`, `+0x50`, `+0x5C`, `+0x60`, `+0x64`. Its sole bone entry has index 0, width **0.08 m**, offset `(0,0,0)` and direction `(1,0,0)`; its bounds are `(-3,-3,-3)` to `(3,3,3)` [V data and `0x5435A0`].

The XMen update (`0x543F40`, dispatched by `0x53C260` from the render item's pass) advances a 32-slot ring. Each sample stores two 3D edge points per bone; the `0x10` flag centers them at ± half width and the `0x80` flag fades the ring's life value. `0x543960` sets the fade scalar `+0x58` to `1 / +0x50`. The shipped `.trg` has `+0x50 = 0.5` seconds, so each older sample loses **2.0 life per second**, clamped to zero (`0x543F40`). Bone mode 3 makes `0x5431E0` form the side as `normalize(cross(cameraWorldZ, currentPosition − previousEdgeMidpoint))`, returning zero for parallel travel. `0x543F40` then stores `position ± 0.04 × side`. `DAT_00D94460`, read at `0x5431E0`, is assigned to the camera-world matrix by `0x477BA0`; its constructor chain `0x48D200` → `0x48AE40` → `0x4A08B0` → `0x4B5930` → `0x4B5970` makes the default Z column `(0, -1, 0)`, while `0x4B5B40` assembles each live camera matrix from the object’s X, −Z, and Y axes. With that camera basis, the vector sampled by `0x5431E0` is the **backward** view axis. The host game camera's Y column is its forward direction (`CAM_ViewMatrixSet`, `0x64A4C0`), so the port passes its negative to the trail update. This also establishes the cross-product sign without a screenshot-based choice.

For the shipped flag `0x91`, the buffer builder (`0x53B300`, XMen case of `0x539260`) copies the 32 edge pairs into every fourth slot of a circular 128-pair buffer. It calls `0x543C50` at stride 4 and then at stride 2. Each pass inserts midpoint pairs between the existing pairs, then changes each existing pair to **½ itself + ¼ of each adjacent midpoint** (`0x543BA0` handles the wrapped first pair). After each pass `0x53B300` restores the live-ring pair and its preceding pair at the seam. It emits eight vertices per history entry, with UV along the cumulative history distance and one fade-ring alpha repeated across a sample's four subpairs. The draw method (`0x53C0A0`) sends those buffers with the trail material. `VFX_Trail.mat` has two `VertexLitTransparency` layers using `VFX_Trail_Bullet_01_DA.tex` (`08025FAE`): the first layer is active (header flags 0), the second inactive (header flags 1, `0x4D3DE0`). The material's loader is `0x4F6E00` and its draw setup is `0x4F6930`; the PC shader source is `Shaders/material/vertexTransparency.fx`. The engine now stores each sampled edge pair at update time, applies those two smoothing passes, and draws the active layer with its diffuse texture in the forward pass. `0x4F6930` selects `tech_Transparency_NoLighting` because the active layer has +`0x190` = 1; `fxlist_PC.fxl` file 35, technique 1 has the no-lighting VS/PS (keys `01840000000000A3` / `08A3`) with no `USE_UV_TRANSFORM`, so the stored rotation modifier does not rotate the strip in that cached PC variant. The earlier no-lighting inference in T67 is retired. The existing bullet visual and material-specific impact/decal path in 8.4 remains active.

The first strip implementation's focused `pistol_trail` render submitted one strip draw with 24 triangle-list vertices and differed from the same shot with trails disabled by 536 pixels (threshold 2, maximum channel difference 22). Its full `--renders` pass had six differences from the pre-weapons baseline: `bat_concrete_mark`, `pistol_kick`, `pistol_slide`, `pistol_trail`, `zombie_explosive`, and `zombie_hair_nurse`. The first five preexisting package-7 differences were the light animations, flash and casing documented below; `pistol_trail` was the new textured strip. Every other view, including the six `--map` cases, was within threshold. Its full `--texts` pass had only the 131 previously documented gamecode-object-count differences, one changed line per case.

**XMen fidelity follow-up against the starting commit `f458e7d`:** the pistol trail now submits 744 triangle-list vertices, or 124 quads, from the 128 refined edge pairs with the live-ring seam omitted. Of 75 render cases, 73 are pixel identical. `pistol_slide` changes 425 pixels over threshold 2 (maximum channel difference 14), and `pistol_trail` changes 331 (maximum 17), confined to the trail's visible area; these are the expected result of storing camera-facing edges at update time, smoothing both edges and fading at the data's rate. All 153 text cases are identical. The baseline was built from the starting commit in an isolated worktree; a first comparison using an older binary showed an unrelated explosive-corpse change, and a concurrent baseline render and effect-pool trace showed tiny timing-dependent differences. Rebuilding the starting commit and rerunning the affected cases sequentially removed those unrelated differences.

**Checks against the branch's post-sound-merge base `47d4bf9`:** all four continuous templates fired at their data timers while Fire and Aim were held. In the MP5 check, a 40-frame hold spent eight rounds (30 → 22); 40 frames after release spent none, and a 3-round clip reloaded from nine reserve to 9/30 after empty. The recoil gauge grew from 0.42 to 0.89 and the kick from 0.9° to 6° during the hold, then decayed. The full `--texts` comparison had 131 differing cases: in each, the only change was the level's count of running gamecode objects, because `GFX_LightAnim` is now registered (262 changed lines, an old and new count per case). The full `--renders` comparison had five cases over the 300-pixel threshold: `pistol_kick` and `pistol_slide` (shot flash/casing), `zombie_explosive` (the shared blast light), and `bat_concrete_mark` and `zombie_hair_nurse` (shipped static light animations now run). Every other case was within the threshold; the six `--map` views rendered. After correcting the casing emitter ID, the focused `pistol_shot` texts still differed only by that count, and focused pistol renders retained the same two expected changes.

### 8.7 The crossbow's arrow [V code and data]

`WPN_Crossbow_Entity.obj` (`5AD04243`) is weapon type 4. Its projectile is `Projectile_Arrow.obj` (`5AD03B30`, class `rabbids::Projectile_Arrow`, `0x21C35459`), a `Projectile_Ray` subclass; its impact is the shared `Effect_BulletImpact` (`5AD02966`). The projectile's `m_ProjectileSpeed_ByLifeTime` is `crv_speedbylifetime_arrow.crv` (`5AD03B34`), 140 m/s at the start of the checked shot. The weapon's normal damage is 95. The class registration is `0x1004C020`, and its flight, impact and end are `0x1004BA90`, `0x1004BC40`, `0x1004BA10`.

The shot computes its ray and hit record at the press, as for the bullet. Each arrow update advances the speed curve, tests its **already travelled** squared distance against its maximum and then the hit record's distance; at the latter it snaps to the hit point and enters impact. Otherwise it moves `direction × speed × dt`. There is no gravity, MOTION body or frame-by-frame sweep in this branch. `crossbow_zombie` logs the launch at `3.8451,6.2252,56.9428`, the first two 60 Hz samples at `3.9819,3.8965,56.8894` and `4.1188,1.5678,56.8360`, then the snap and 95-damage paf at `4.0297,3.0836,56.8707`. The apparent overshoot on the second sample follows the original's pre-move distance test.

At impact, ordinary zombies retain the arrow; an armoured zombie breaks it unless its helmet is gone and the hit part is the exposed head, and a jammer breaks it only while teleporting (`0x1004BC40`). `Effect_BulletImpact` passes the projectile reference in the paf (`0x1003C787`). The zombie hit reaction (`0x10260650`..`0x10260BAF`) resolves that reference, calls `CharacterVFX`'s `0x10269250` to put the shaft between the hit and the bone's horizon and link it to the hit bone, then increments the zombie's `+0xE90` and calls its loot callback with **inventory type 104, count 1**. The shaft follows animation and ragdoll motion by the table link; `0x102697F0` unlinks and destroys it on clear. `crossbow_zombie` logs its changing position and type-104 count 1. The round goes into the body's loot container (`0x10177000`, [loot.md](loot.md) 6).

**Correction to the roadmap's proposed wall pickup:** `0x1004BC40` breaks an arrow on a world or prop hit, plays its kit item 0, spawns `VFX_Explo_Arrow.obj` (`5800BAA4`), and ends the projectile (`0x1004BA10`). That effect's data has only a particle and AI part, no `PickableObject`. There is no wall arrow to pick up in the PC path. `crossbow_world` checks the break and lack of a retained shaft; no wall pickup is implemented.

### 8.8 The held sniper scope [V code and data; implementation in progress]

Both `WPN_Crossbow_Entity.reflx` (`5AD04246`) and `WPN_Remington770_Entity.reflx` (`5AD04CB5`) set `m_DRC_HaveAimApplication` at weapon `+0x286` (registration `0x1005AD70`). During behaviour `0x32`'s aim update (`0x100FA8F0`), once the zoom-in has finished, holding action **5** (Space on PC) and not reloading requests DRC application **7** (`0x102AC480`) and calls `0x100552C0(1)`: it saves the weapon's moving and idle dispersion opening angles (`+0x5D4/+0x5D0` into `+0x5D8/+0x5DC`) and zeros them. The aim's stop (`0x100F8C10`) closes application 7 (`0x102ACBB0`: its application's closing at once, `0x101D7EE0` → vt+`0xA0(0)` → `0x101D74B0`, the scope's camera out of the game player's slot 1, then current 7 → −1) and restores both angles with `0x100552C0(0)`. The closing comes before the switch turns the minimap back on, whose on keeps a reference to the slot's camera to give back at its off (`0x101EBEF0`): left to the switch, the scope's camera was kept, and the next application to turn the minimap off (a barricade's mashing, the backpack) put it back in slot 1, where its context 6 takes the TV's view and the GamePad's views get no camera (`scope_then_barricade_remove`, and a door bar's, mode 5, `scope_then_door_bar` with the crossbow and `scope_remington_then_door_bar`: the view stuck where the scope was, no mashing screen). The DRC manager's request condition and current-application field are `0x102AC480`, `+0x658`; application 7's ready check is `0x102ABD10(7)`.

Application 7 is `DRC_AppSniper.obj` (`33004E28`): its `rabbids::APPAim` modifier (`33004E2B`, vtable `0x1033A360`, `m_currentType=1`) shares the class with the scanner; the second AI modifier is a `CAM_BaseCamera` (`33004E2D`) with `m_DisplayTarget=1` and `m_Focale_Current=0.885`. `0x101D6CF0` installs that camera in camera-manager slot 1 (`0x1019A7C0`), starts its view from the player's camera pose (below), and starts at `2^-m_Zoom_MinZoom`. The class defaults give min **2** and max **4**, so the display-1 focal is `0.885 × 0.25 = 0.22125` radians initially and `0.885 × 0.0625 = 0.0553125` at full zoom (`0x102E0A60`); the camera matrix goes to display 1 in `0x102E0C10`. `0x101D6100` updates its aim matrix and positions `m_Model_IronSight` (`WPN_Crossbow_IronSight_DRC.obj`, `5AD042D1`) along the view direction at the interpolated `m_Model_OffsetY_MinZoom=0.135` / `_MaxZoom=0.49` metres. It sends `displayScopeEvent("1")` to FIRe player 4 when the scope is shown, and `0x101DD0F0` sends `"0"` when it hides. `FireGlobalMng.fir` (`44D02AB8`) assigns player 4 to **display 0**; the reticle event belongs to the main view, while the sniper camera and iron sight belong to display 1. `0x101D74B0` removes camera slot 1 and the iron-sight model on closing. `0x101D7A80` smooths the focal to the two zoom endpoints by factors 0.3 and 0.7; `0x101DD0F0` selects them with DRC actions `0x104/0x105`. In `Mng_Player.reflx` (`F6000B6D`), the PC keyboard/mouse map assigns those actions to slots 106/107, wheel up/down. The scoped rotation in `0x101D6100` turns that start by the look, limited by the data's `m_MaxVerticalAngle=20` and `m_MaxHorizontalAngle=60` degrees (below).

The registered sniper app, its initial display-1 view, kit iron sight, HUD event and PC wheel zoom easing are mirrored. `0x101D4900` makes player-4 `dps_sniper_x2` and `dps_sniper_x4` elements; `0x101D7A80` selects their frame pairs (2,1) at minimum zoom and (1,2) at maximum zoom. The DRC manager's `0x102AC480`/`0x102ACBB0` switch and the aim behaviour's entry and exit now run: `scope_crossbow` and `scope_remington` show application 7 current at frames 80 and 87 respectively, −1 after aim exit at frame 171, then minimap 11 at 172. The viewer's `--play --display 1 --screenshot` captures the GamePad camera; ordinary `--play --screenshot` composes the PC scope and HUD. The view's turn is mirrored (below); the gyro, the input map's pages and the shot's kick are still T81.

**The view** (`rabbids/drc/app_aim_view.cpp`, shared with the scanner) [V DLL]. The opening's common part (`0x101D6CF0`, once an activation) takes the player camera's matrix as the view's base and the object's, the yaw 0 and the pitch the actor's puppet's (vt+`0x104`), levels the base by that pitch and keeps its offset from the player's position (`0x1019A150`, `+0x2FC`). Each shown frame (`0x101D6100`) the base goes to the player's position plus that offset, and the controller's look this frame (its `+0x198` / `+0x19C`, written by the look input `0x100EFA70`: the pad's turn fmod 2π with the mouse's counts / 30000, before the sensitivity) turns it, by `m_Pad_CoefRotationFromAimView_SniperInZoom2` (0.33) at the first zoom or `_SniperInZoom4` (0.12) at the second: the yaw within `m_MaxHorizontalAngle` (60°) of the opening's direction, the pitch within `m_MaxVerticalAngle` (20°) of the level. The kept angles are the limited ones, but the base turns by the frame's own, so the frame that crosses a limit overshoots it by its step (`0x101D6866`, `0x101D697D`). The look comes from the controller when the look action is on in the input map's page (`0x1000A7B0`: the sniper's `0x107` in page 1, which the opening selects); without it the GamePad's gyro (`0x101989F0`, the DRC's only) turns it. The shot's kick (`0x101DCDE0`, after the turn) lifts the view: while it runs (`+0x1DA`), `m_AimSniper_RecoilShoot`'s value at its time (`+0x1DC`; halved at the second zoom) is added to the sight's z, and the view's Y and Z turn about X by the angle from the sight to that; past the curve's last x it stops (the time 0). The weapon's shooting enter (`0x10055620`) starts it for a gun with `m_DRC_HaveAimApplication` and `m_WeaponType` `0x12` (the Remington, not the crossbow) while the sniper is shown (its `+0xD0` bit 4, mode 1); the activation (`0x101DB490`) clears it. **The shot follows the view**: while the sniper is the GamePad's current application (`0x102ABD10(7)`) the weapon's aim matrix is the view's (the actor's `0x100E5BC0`: `0x101D7F00`, `+0x1EC`, copied by `0x10044650`), so the aim ray, the dispersion and the bullet leave from the view's position along its sight (firearms.md 4.2), whatever the body's own sight. Check (`scope_remington_look`): scoped, turned to −128.65° and up to 12.88°, then LMB: the press's view (−0.60882, −0.76134, 0.22294) is the view's; the kick lifts it to 21.7° ten frames later and the curve brings it back to 12.9°. **The action set** [V DLL, run]: the sniper's opening selects the controller's set 1 (`0x10196A90(1)` at the end of `0x101D6CF0`'s first activation, not for mode 3) and every closing selects 0 (`0x101D74B0`); in set 1 the explore's move reads nothing (W/A/S/D are `0x1A`..`0x1D` in set 0 and the menus' stick `0x111`..`0x114` in set 1; the move stick `0x10004860` reads only in its group's set), so **the scoped player can't walk**, while the scanner keeps set 0. The aim test `0x100DC4B0` and the weapon control `0x100F1A90` read set 0's actions only in set 0; with the weapon in use's `m_DRC_HaveAimApplication` and the sniper current (`0x102ABD10(7)`) the control reads the set-1 ones (`0x100F1AAB`..`0x100F1F0F`): `0x10A` (RMB) keeps the aim (it stands for the aim test, `0x100F3241`), `0x10B` (LMB) is the attack held and its change the press (`0x100F2095`, `0x100F2106`) and the continuous attack's hold (`0x100F2806`), `0x10C` (R) the reload's request (`0x100F3507`), `0x10D` (T) pressed makes no application current when the sniper is (`0x102ACBE0(7, 1)`) where the weapon cycle may start (`0x100F3180`). **The scope stays held** with RMB: Space (action 5, no set-1 action) only opens it (the aim's update, `0x100FA8F0`, set 0); nothing closes it on Space's release, but the aim's end does (`0x100F8C10` closes application 7), which comes when `0x10A` is let go. So scoped: RMB holds the scope, LMB fires, R reloads (the reload, `Reload_FromAim`, stops the aim and so closes the scope), W/A/S/D do nothing. T leaves it another way: with no current application the DRC manager's switch takes its default one (11), whose change closes the sniper (set 0), while the aim is left suspended until RMB is pressed again (run: [I] what suspends it isn't traced) and the weapon keeps the scope's zero dispersion (`0x100552C0`'s restore is the aim's end's, which finds the sniper no longer current). Check (`scope_remington_set`): scoped at frame 87 (set 1 at 88), RMB+W held: no movement; LMB at 161 fires (the clip 5 → 4); R at 312 reloads (the scope closed, set 0 at 314; the clip 5, the reserve 9); after it W walks (3 m/s). the headless mode's `--view` prints view 0's sight: with the Remington scoped and the mouse moved up, the pitch climbs 0.64° a frame (10 counts) to 20.64° on the frame it crosses, then holds at 20°; sideways the yaw stops at 60°.

**On PC** (retail, the user's screenshot, 2026-10-08): the scoped view is the sniper camera's full screen, under the scope's vignette, crosshair and chevron, with display 0's HUD (weapon icon and ammo) on top. The camera (`DRC_AppSniper_Camera`, `m_DisplayTarget` 1) goes into the game player's camera slot 1 with context 6 (`0x101D6CF0`), so the views manager puts it in the TV's view 0 in place of the player's camera (`0x102DFD80`) and gives it the TV's focal, its zoom × 0.885 × the FOV option (0.232 rad at the first zoom, [player.md](../player.md), Camera, The views); its close (`0x101D74B0`, from the deactivation's vt+`0xA0`) takes it out; the x2/x4 buttons never show (`0x101DB490` clears their visible bit, `0x101D7A80` only changes their frames). The sniper's activation (`0x101DB490` → `0x101D8090` → the first-person puppet's vt+`0x150` `0x100726C0`) removes viewport bit 0 from the arms, and `0x101D6100` sets it on the iron-sight model for display 1, so the view shows the sight's model, not the arms. The PC views manager makes the main and secondary rectangles full screen (`0x102DF440` → `0x102DF840` / `0x102DF7A0`) and the tools show the view it sends to the TV (deviations.md T82 (6)). New objects now start with their rendered bit and initial state flags as `0x632250` → `0x632D10` and the flush `0x610AE0` → `0x63DB30` give them (the sight's file has `+0x40` set and `+0x20` clear, so it starts hidden until `OBJ_ControlRenderSet(1)`).

**Scope HUD and voice** [V DLL]. The weapon's crosshair update `0x10052220` asks the DRC manager for app 7 (`0x102AABF0`) and hides the ordinary crosshair when the application's `+0xD0` shown bit (`0x10`) is set and its `m_currentType` (`+0xD8`) is 1. This leaves the scope sight and the HUD gauges visible. In `0x101D6CF0`, opening plays voice-kit rank 1 item `0x12` through the actor's vt+`0x98`; with the shipped male voice this is `ONO_GUNAIM_PANIC_SRVM1_DRC.set`, the scope inhale. `0x101D74B0` plays the paired item `0x13` on its closing-phase path. Releasing Space in the traced manager switch calls `0x101DB490(0)` → base `0x101CF350(0)` directly, so the ordinary scope exit does not run that closing phase or its item `0x13`. The `scope_remington_sound` case logs the inhale at frame 88 and the app's exit at frame 171; the latter has no separate DRC exhale.

## 9. The HUD

### 9.1 The ammunition gauge [V]

[../formats/fire.md](../formats/fire.md) 7.5's, already mirrored (`playable_actor_hud.cpp`, checked against `0x100E20C0`, `0x100E2860` and `0x100E4220`'s part: the same conditions, formats, timer, alpha and low latch): the re-equip sends **`displayAmmoEvent("1", "3")`** (shown: a fire-arm with a clip and a living player; icon 3 for type 1) and `setAmmoEvent(1 − clip / 13, clip, 13)`, 8 s; each frame, newly low (clip / 13 ≤ `m_ammoIndicator_lowPercentage` **0.25**, the class's default: **3 rounds or fewer**) or reloading (state `0xE`, every frame): `displayAmmoEvent("1")` and 8 s more; while it's up, `setAmmoEvent` when the ratio changes (each shot, the transfer); then the last second's fade and `displayAmmoEvent("0")`. So after a shot the gauge updates only while it's up (within 8 s of the take-out, low, or reloading). Today's engine already sends `displayAmmoEvent("1", "3")` and `setAmmoEvent("0.000000", "13", "13")` at the take-out of a given pistol (`ZOMBI --headless --hud --give WPN_HandGunBrowningMP_Entity`).

### 9.2 The reload prompt (`0x100E6330`) [V]

```
show = PA+0xDE8 == 0 (6.5) and !PA+0xE20 and a weapon in hand and 0x10054210(it)
    0x10054210: capacity < 2: capacity 1 and the clip 0; else a reserve and clip / capacity <= m_Reload_PercentRemainingForWarning (0.3)
icon = the HUD's 0x1012F200(the input map's +0x2C54, action 20, 0)
text = StringStruct{the player manager's m_LocalizationMenuBank (+0x1000), rank 7, entry 0x11}
0x1012E530(show, text, icon)
```

The text is `FireGlobalTextList.txi` rank 7 (`AITexts.txd`, `6E00183F`) entry 17, `DAI_INTERA_01_27_TXTV`, line `F1001391`: **"RELOAD"** [V data; I that the rank is the reference order and the entry the file order]; its slot is the cross HUD's **left** one (action 20 → icon 1 in the Xbox 360 group 2, [../formats/fire.md](../formats/fire.md) 7.1), the key R. **For the Browning: RELOAD shows at 3 rounds or fewer with a reserve** (3 / 13 = 0.231; 4 / 13 = 0.308 doesn't; 4 with the perk's 16), hidden while reloading (`0x10`) or full (`0x40`), and with no reserve (1). `0x10053DB0` (the weapon's HUD state, when it's its owner's weapon in use and the HUD exists) sets bit 1 (no reserve) and `0x40` (full) and refreshes the prompt; it runs at each shot, the transfer, the arming and a pickup. Correction for deviations.md T41 (7): with the melee weapons this hides the empty left slot, with the pistol it's the RELOAD prompt.

### 9.3 The crosshairs [V `0x10052220`, checked against `weapon_entity_crosshair.cpp`]

- **The pistol lowered**: crosshair 0 (`viseur0`, the dot), its alpha by the speed as with the bat (1 standing, fading when walking forward, 0 running); the frames 30..60 don't change the dot (its frames 1–400 are all the dot).
- **Aiming**: `0x10057320(1)` makes **`viseur1`** current at frame 30, hidden; the next update shows it at (640, 360). The DLL never sends `viseur1` an alpha (the alpha is sent only for crosshair 0 and while aiming a melee weapon), so it keeps the movie's (the refused 100 of [../known-bugs.md](../known-bugs.md) #48: whatever HUD.feu's own state leaves). The release: the next update hides it, makes 0 current and shows the dot the same update.
- **`viseur1`'s shape** [V `zd_fire`]: three marks (left, right, below; none above) at `6 + 0.526 × (frame − 1)` stage pixels from the centre: frame 30 → 21.3 px, 45 → 29.1, 60 → 37.2, 84 → about 50; frames 401–800 the red set (the GamePad's ray only).
- **Its frames with the Browning** (min 30, max 60, blend down 0.3, blend up `crv_Crosshair_BlendUpBySpeedPercentPlayer(ratio)`: 0 below 0.2003, 0.075 at 0.2, 0.19 at 0.85, 0.2 at 1; the ratio is the speed over the current maximum, so 2 m/s aiming counts as 1; sent truncated):

| Situation | Frames sent |
|---|---|
| Standing, aiming | 30 |
| Walking, aiming (ratio 1) | 36, 40, 44, 47, 50, 52, 53, 54, 55, 56, 57, 57, 58, 58, 58, 59…, then 59 |
| Strafing (ratio 0.85) | 35, 40, 44, 47, 49… 59 |
| Stopping | 50, 44, 40, 37, 35, 33, 32, 31, 31, 30 |
| One shot standing | **52, 58, 45** (the kick, then halfway back), 40, 37, 35, 33, 32, 31, 31, 30 |
| One shot walking (above 59: the overshoot branch) | 81, 84, then 79, 75, 72, 70, 68, 66, 65, 64, 63, 62… back to 59 |

- **Never read** [V, a scan of the weapon's field accesses]: `m_Crosshair_Size_Min` / `Max`, `_Move_BlendSpeed`, `_Idle_BlendSpeed`, `m_Crosshair_Idle`, `m_Crosshair_Dispersion_ShootBlend`; `m_Crosshair_Shoot` only through `Shoot`'s `+0x5E8`, which nothing reads.

## 10. Animations

### 10.1 The kit merge [V]

The same as the bat's (2.4; [melee.md](melee.md) 2.3): `ACT_KitMerge(the arms' kit, the entity's ACI ID 5, flags 0, 20, 100)` (`0x10074960`), every slot 20–100 replaced, the empty ones included. **`HumanFPSActionKit_WP01_Pistol.ack`** (`5AD048DF`, 33 actions) fills 30–34, 37–54, 62, 64–66, 70, 71, 80–82, 93; 20–29, 35, 36, 55–61, 63, 67–69, 72–79, 83–92, 94–100 are empty while the pistol is in hand (among them 55–60, the melee's downward strikes, and 85 / 89, the expert variants of the shotgun's and the rifle's reloads that `0x100E64C0` asks for) [V data].

### 10.2 The pistol's actions (30 Hz track lists) [V data]

| Action | Animation | Length | Signals |
|---|---|---|---|
| 30 `TakeOut` | `FPS_FGH_W01_Select_In` | 0.867 s | |
| 31 / 33 / 37 / 50 `GrabEnter` (prone / standing / aiming) | `FPS_GRBD_W01_*_Enter` | 0.367 s | 1012 at 0.2 s; sounds |
| 32 `FinishHim` | `FPS_ATK_W01_STD_Execution` | 2.033 s | 1009 0–0.933 s, 6000; five sounds (the execution with the pistol) |
| **34 `Reload`** | `FPS_FGH_W01_Reload` | **3.233 s** | **1006** 0.333–0.867 s, **1010** 1.1–2.633 s; sounds at 0 (rank 0 bank 1 item 1), 0.133 and 2.433 (item 79) |
| 38 `Move` | a tree: `FPS_MOV_W01_N_vr01` (1.6 s), `_vr02` (1.067 s), `_Breathless` | | footstep foley 70 / 71 |
| 39 `Wait_WithBreathless` | a tree: `FPS_WAIT_W01_Breathless` (1.267 s), `FPS_WAIT_W01` (4 s) | | |
| **40 `IronSight_Shoot`** | `FPS_Aim_FGH_W01_Shoot_NoCamMouv` | **0.4 s** | none (no shot signal: the shot is at the press) |
| **41 `IronSight_ShootBlank`** | `FPS_Aim_FGH_W01_Shoot_Empty` | 0.3 s | none |
| **42 `IronSight_Wait`** | `FPS_Aim_WAIT_W01` | 4 s, loops | |
| **43 `IronSight_Move`** | a tree: `FPS_Aim_WAIT_W01`, `FPS_Aim_MOV_W01` (1.333 s) | loops | 1002 (sounds) at 0.467 / 1.133, foley 70 / 71 |
| 44 / 53 `Rush` / `Rush_Cycle` | `FPS_MOV_W01_Rush_Bg` (0.333 s) / tree (0.8 s) | | 72 / 73 |
| 45 `InteractAvailable` | `FPS_ACT_W01_Object_Interact_Bg` + `_Cy` | 0.5 + 0.367 s | |
| 46 `Push` | `FPS_FGH_W01_Push` | 1.233 s | **1001** 0.233–0.5 s (the push's hit window, as the bat's), 1002, 6002 0.2–0.533 s; 75, 80 |
| **47 `NeutreToAim`** | `FPS_FGH_W01_NeutreToAim` | **0.167 s** | **6007** 0–0.167 s (no shot meanwhile, 3.1); item 79 at 0.067 |
| 48 `AimToNeutre` | `FPS_FGH_W01_AimToNeutre` | 0.4 s | item 79 at 0.2 |
| 49 `TakeIn` / 52 `StandToCrouch` | `FPS_FGH_W01_Select_Out` | 0.433 s | 6002 0–0.433 s |
| 51 `TakeOutToAim` | a tree: `FPS_AIM_W01_Select_In` (0.867 s), `NeutreToAim` | | 6007 |
| 54 `TakeInFromAim` | `FPS_Aim_FGH_W01_Select_Out` | 0.4 s | |
| 62 `RushToAim` | `FPS_FGH_W01_RushToAim` | 0.2 s | 6007 0–0.2 s |
| **64 `Reload_FromAim`** | `FPS_AIM_W01_Reload` | 3.233 s | 1010 1.133–2.233 s; rank 0 bank 1 item 1 |
| 65 / 66 variations | `FPS_WAIT_W01_vr01` (2.667 s) / `FPS_Aim_WAIT_W01_vr01` (1.467 s) | | |
| 70 / 71 water | `FPS_WAIT_W01_Water` / tree | | |
| 80 `Hit` | `FPS_HIT_W01` | 1 s | |
| 81 / 82 `Reload_Expert` / `_FromAim_Expert` | `FPS_FGH_W01_Reload_Expert` / `FPS_AIM_W01_Reload_Expert` | 2.867 s | 1010 1.033–2.467 s / 1.0–1.767 s; rank 0 bank 1 item 61 |
| 93 `ReloadToAim` | `FPS_AIM_W01_Reload_Ed` | 0.333 s | |

Transitions: 38 → 43 through 47 (5 frames) and 43 → 38 through 48 (5 frames); 40 falls back (`0xFFFE`) over 3 frames with flag 2; 34 / 64 / 81 / 82 blend out over 5–10 frames [V].

### 10.3 What plays when [V]

| Moment | Arms (the player's puppet) | Weapon puppet |
|---|---|---|
| In hand, not aiming | 39 standing, 38 walking (behaviour `0x12`); 44 / 53 running | 0 `Wait` (5 `WaitEmpty` when empty) |
| Right mouse | 47 `NeutreToAim` (the aim, `0x32`), then 42 / 43 (behaviour `0x13`, 3.4) | |
| Left mouse while aiming | 40 `IronSight_Shoot` (behaviour `0x20`), then 42 / 43 again | 1 `Shoot`, or 6 `LastShoot` on the last round; then 0 / 5 |
| Left mouse, empty | 41 `IronSight_ShootBlank` | the dry click (item 6), 5 `WaitEmpty` |
| Release | 48 `AimToNeutre` (`0x33` ends `0x32`) | |
| Reload | 34 (64 from the aim's end, 81 / 82 at the expert handling level) (6) | 3 `Reload` (13 `Reload_Expert`) |
| Take-out / put away | 30 / 49 (54 from the aim) | |
| Left mouse without aim | 46 `Push` (the shove) | |

### 10.4 The weapon puppet's own animation [V]

The weapon's puppet (`m_aiPuppetObject`: the Browning's `WPN_HandGunBrowningHP_PuppetFirst.obj`; `rabbids::Weapon_Puppet`, [melee.md](melee.md) 2.3) is an object of its own: a skinned mesh (`.vii`), its own skeleton (`.skl` → `.skn`), its own action kit (`.aci` → `.ack`), particles (`.par`), hung rigidly on the arms' `RightProp1` (`TBL_LinkCreate`, link type 1: it has its own skeleton). **The arms don't drive it**: no mapping table, no signal list. The weapon's state machine plays the puppet's actions itself (10.3): its ready state 0 `Wait` (5 `WaitEmpty` with an empty clip, `0x10053F50`), its shooting state 1 `Shoot` (6 `LastShoot` for the clip's last round with `m_HaveLastShootAnimation`, `0x10055620`), its reload state 3 `Reload` (13 at the expert level, at the reload's speed, `0x10056E20`); the take-out, the holster (`+0x47C` = −1), the aim and the dry click (a sound only, `0x10059050`) play nothing on it. The puppet's update steps its own kit (`0x10271390` → vt+`0x78` → `0x10273880`), and the engine's action kit poses its own skeleton (`act/modifier.cpp`), which its skinned visual draws with because the skeleton binds its own object's visuals at its init (`0x637FA0` → `0x638050`, [formats/visual.md](../formats/visual.md#skinned-meshes)). The two animations stay in step because both start on the same frame and run at the same speed (the reload's ratio, 6.3).

The kits share the action numbers: the Browning's `WEAPON_01_HandGun.ack` 0 `Wait`, 1 `Shoot`, 3 `Reload`, 4 `ReloadEnd`, 5 `WaitEmpty`, 6 `LastShoot`, 13 `HandGun_Reload_Expert`; the Lee-Enfield's and the Remington 770's (the game's "carbines", ammunition `CARBIN_MK1` / `CARBIN_770`) 0, 1, 3, 13; the Remington 870's (shotgun) 0, 1, 3, 4, 18; the double-barrelled shotgun's 0, 1, 3, its special reload's 9..12 and 14..17 (6.7); the SA80's 0, 3, 13; the crossbow's 0, 1, 3, 5, 6, 13 [V data]. The bat's (`WEAPON_MELEE_01_BaseBallBat.ack`: 0 `Wait`, 1 `Shoot`) and the boots' (`WEAPON_08_Boots.ack`: 0, 1 `Attack`) time their swings; their visuals aren't skinned meshes and no bone of theirs moves.

What moves, from `ZOMBI --headless --melee`'s `wpup` lines (the bone furthest from its bind pose):

| Weapon, action | Bone | Movement |
|---|---|---|
| Browning, 1 `Shoot` (0.2 s) | `B_weaponBrowningHPslide` | back 15 mm on the shot's frame, 30 mm the next, home by 0.5 of the action |
| Browning, 3 `Reload` (3.233 s at 1, 3.477 s at 0.93) | the slide, `B_weaponBrowningHPcharger` | the slide held back 30 mm to 0.2 of the action; the magazine out to 221 mm at 0.29 and back in by 0.38; the slide back and released at 0.67–0.77 |
| Lee-Enfield, 1 `Shoot` (2.24 s) | `B_weaponLeeEnfield_Realod` | the bolt worked: back 114 mm from 0.53 to 0.74, home by 0.80 |
| Lee-Enfield, 3 `Reload` | the bolt, `B_W02_LeeEnfield_magazine` | the bolt open (114 mm) from 0.25 to 0.79; the magazine out to 338 mm at 0.50, back in by 0.65 |

Renders: `pistol_slide` (the slide back, the shot's second frame), `pistol_magazine` (the magazine out, 61 frames into a reload), `rifle_bolt` (the Lee-Enfield's bolt back, 80 frames after a shot), `hunter_shells` (the double-barrelled shotgun's shells, 150 frames into a reload of both barrels, 6.7).

## 11. What the engine has and lacks

**Has** (melee stage 1, zombies stage 1, HUD stage 5): `Weapon_Entity` with its machine (holstered, arming, ready, shot, charging, shooting, the reload `0xE`; `0xD` an empty shell), `Shoot`, the paf records, the shot's stimuli into the interest manager, the take-out / re-equip / switch / lowering, `Puppet::SetWeapon` on `RightProp1`, `ACT_KitMerge` 20..100, the aim behaviours `0x32` / `0x33` and the controller's melee half, the shared shoot behaviour (`zd_BehaviourShoot`, `0x1025E4C0` / `0x1025E900` / `0x1025E690`, hand-to-hand branch), the paf message and the zombie's damage part (T38: the bone, the headshot × 3, the apply, the combo meter), the HUD's ammunition gauge and crosshairs, `zd_WeaponGive` (a pistol given with `--give WPN_HandGunBrowningMP_Entity` already takes out, merges the pistol kit, aims (47) and shows `viseur1` and the ammunition gauge), physics rays (package 1: several hits nearest first, on the collision objects with their surface's sound id and game material from the MOTION stand-in, and on the run-time objects' bone-linked MOTION bodies, each hit's object, body kind and part), the shot (package 2: the press's hits, behaviours `0x20` and `0x13`, the dry click), the bullet and its impact (package 3: `Projectile_Base` / `_Ray` / `_Bullet`, `Effect_Base` / `_BulletImpact`, the paf `0x101` with the distance curve), the handling, zoom, recoil and arms' IK (package 4), the reload (package 5: behaviour `0x22`, the controller's trigger and the automatic request, the weapon's `0xE`, the transfer, `PA+0xDE8` and the RELOAD prompt, with a tools-only reserve), the zombies' hit reactions and deaths (round 3) and capsule sweeps (the COBs and the zombies' bone-linked MOTION bodies), particles (`vfx`), sound kits.

**Lacks**:

| Area | Missing | Notes |
|---|---|---|
| Physics (engine) | ~~the rays' several hits against the run-time bodies, their game material~~ (package 1, done; the library's since MOTION package 7); the impulse on a body (vt+`0x34`) | `physics/queries.cpp`; deviations.md T37 (1) |
| Gamecode, the shot | ~~the controller's fire-arm path, the press's hits, behaviour `0x20`, the shooting enter's gun parts, the empty shot, the paf record's order, behaviour `0x13`~~ (package 2, done); the flash call (package 7) | `player_controller_weapon.cpp`, `weapon_entity*.cpp`, `behaviour_shoot.cpp`, `behaviour_arms_aim.cpp`; T48 |
| Gamecode, new classes | ~~`rabbids::Projectile_Base` / `Projectile_Ray` / `Projectile_Bullet` (the launch, the machine 6 → 7 → 8, the impact), `rabbids::Effect_Base` / `Effect_BulletImpact` (the apply, the damage with the order and the distance curve, the paf `0x101`, the life time), `rabbids::GMatManager`'s `m_ListPenetratingCoefByGMat` (`0x102A9020`)~~ (packages 2 and 3, done); the bullet's first update in the shot's frame (the engine's object pass) | one class per file; T48 (4) |
| Gamecode, the player | ~~the handling level and its table (`0x10059710`, `0x1019ABE0`, `0x10289C40`, `0x10289D90`: the take-out, lowering and aim speeds, the recoil's level), the aim's zoom (`0x100DC1F0`'s curve into the running zoom's slot, the aim's update's wait), the recoil (`0x1007B350`, `0x10079530`'s part, vt+`0x184`), the arms' IK coefficients by weapon, the aim's sounds 20 / 21 and global 22~~ (package 4, done); ~~the reload's speed and the expert reloads~~ (package 5, done); the kills' count (`0x1019AB40`) | `playable_actor_weapon.cpp`, `human_puppet_fps*.cpp`; T37 (9), (12), (14) |
| Gamecode, the reload | ~~behaviour `0x22`, the controller's trigger and the automatic request, the weapon's `0xE`, the transfer, `PA+0xDE8` and the prompt (`0x100E6330`, `0x10053DB0`, `0x10054210`)~~ (package 5, done); ~~the one-by-one reloads~~ (mirrored with the weapon puppets, 6.7), ~~the double-barrelled shotgun's special one (type `0xF`)~~ (mirrored, 6.7); `0xD` (`m_HaveReload_AfterShoot`, unused), the GamePad's reload pick, the pad's rumble | `behaviour_reload.cpp`, `playable_actor_reload.cpp`, `weapon_entity_reload.cpp`; T48 (6) |
| Gamecode, the inventory | ~~`rabbids::Inventory`, `AppInventory`'s slots (the counts, the selection `0x100E6BE0` with the clip from the slot, the shot's and the transfer's counts), the save's profiles (`m_DefaultProfile`, `m_RebirthState`)~~ (package 6's first part, done); the weapon cycle (behaviour `0x25`'s wheel), `PickableObject`'s pickups, the loot (`PlayerZombieSpawner`, John Doe): [inventory.md](inventory.md) 11 | T71; the tools' `--give` goes through the inventory (deviations.md #7) |
| Effects | ~~the muzzle flash and casing~~ (mirrored in package 7); ~~the bullet's trail~~ (mirrored in package 7); ~~the impacts by material, decals, `rabbids::SFXManager` (`0x1028E1F0`)~~ (gore package 2, the bullet's call wired with it) | 8 |
| Data | `_kit_projectiles_effects.wor` (`5AD02962`: `Projectile_Bullet`, `Effect_BulletImpact`) and `_kit_VFX_weapons.wor` (`06D02352`: the impacts, blood, casings) read on demand like the weapons' kit (T37 (11)) | T10 |

## 12. Implementation plan

Packages sized for one agent each, each with its check, merged one at a time after `tools/regress.sh`. The round-3 work in progress (the zombies' attacks, hit reactions and deaths: `bunny_*`, `behaviour_hit*`, `behaviour_death`, `actor_damage.cpp`, `bunny_actor_damage.cpp`, `bunny_controller*`) isn't touched by any of these: the pistol's paf goes through the existing `paf.h` send, and the zombie's side of it is theirs. Every existing case must come out identical unless a package says otherwise (the bat belongs to no handling category, so its speeds stay 1).

### Stage 1: the pistol fires and kills

1. **Rays** (engine, `physics/queries.cpp`; deviations.md T37 (1)). **Done** (2026-10-01): the rays answer several hits nearest first, the collision objects' (each its nearest crossing, its surface and game material from the MOTION stand-in, T8, T16) with the run-time objects' bone-linked capsules and spheres (solved exactly; a ray starting inside a shape hit it at its origin [I]; since the MOTION research, none, as the library's rays: deviations.md T37 (1)), each hit's object, body kind and part, sound id and game material (`zd_CastHit::zd_GameMaterialGet`, vt+`0x10`); `ZOMBI --headless --ray` / `--ray-eye` probe them (`physics_rays`: from the eye 1.2 m from the subway's roaming zombie, its head's body 6, sound 37, game material 19, at 1.13 m, then a stand at the tunnel's far end 16.07 m out (`AssistanceStand01_0`, game material 20); the floor's game material 23 in the subway, 0 in the Safe House room). Every existing case came out identical: the zombies' group-6 shapes answer the bullet's mask and the default one, but none of the existing default-mask rays (the ground snaps, the footsteps' and landings' ground rays, the torch's ray to the zombie's eye) met another actor's body in them. Since the zombies' dead bodies came (the subway's `Chav_Third_Z_M_Fat`, lying at the roaming zombie's spawn), a zombie stepping over one hears its bodies under its feet, as the original's default-mask footstep ray does: the bank's `Zmb_Bsc_Sfx_Fs_Wlk_Zmb_Body` / `_Arm` / `_Leg` (sound ids 38 / 39 / 40) instead of concrete (`zombie_fight`, `zombie_shove`, `zombie_finish`, `zombie_domino`). The plan was: `physics::Interface` vt+`0x84` with several hits, nearest first, against the collision objects and the run-time objects' bone-linked MOTION bodies (the zombies' ragdoll capsules and spheres, at their bones, as the capsule sweep already sees them, each shape whose query flags meet the mask), the ignore list by object; a hit's object (vt+`0x14`), body kind (`hit+4` vt+`0xC`), part (`hit+8` vt+`8`), sound id (vt+`0xC`) and **game material id** (a new `zd_` method for vt+`0x10`: the shape's `+0x10`, a COB's layer-0 GMat; 0 for a COB without a `.gml`). Check: a `zd_physics` / headless probe ray from the eye through the subway zombie (`--zombie Roaming_00`) reports its head body (part 6, sound 37, GMat 19 or 27) before the wall behind; a ray along the floor reports the COB with GMat 0; the existing rays' cases (footsteps, the ground snap, the sight ray, the torch) identical. Leaves [I]: the library's order of equal hits, the ray against a capsule as the sweep's stand-in. **Retired** (MOTION package 7, 2026-10-08): the rays are the library's ([../formats/motion.md](../formats/motion.md) 10; deviations.md T8 retired): the hit body is the zombie's at the pose MOTION's drive gave it (the head without the look-at's turn, so a shot aimed at a looking zombie's head can pass by it: `pistol_critical_jammer` now hits the wall behind the nurse, and the head hits in `pistol_headshots`, `pistol_zombie`, `pistol_critical` and `physics_rays` land 1 mm to 5 cm off the bones' capsule), the props are hit (`pistol_body`'s first shot meets `PFB_GPE_PHY_GaragePlasticCrate` behind the zombie, its third hit), and the ray against a capsule is the decoded `0x8EE890`.
2. **The shot** (gamecode: `player_controller_weapon.cpp`, `weapon_entity*.cpp`, `behaviour_shoot.cpp`, a new `behaviour_aim_arms` for `0x13`; T37 (13)). **Done** (2026-10-01; `weapon_entity_press_hits.cpp`, `behaviour_arms_aim.cpp`, deviations.md T48): the controller's fire-arm path with the chain, behaviour `0x20` (the shared shot base), the press's hits (the aim ray, the cone's two draws, the bullet ray's hits nearest first with `GMatManager`'s penetration and the critical), the paf records' order, the shooting enter's sound item 0, 1 / 6 `LastShoot` and the automatic re-fire flag, the dry click (item 6) and its event, behaviour `0x13`, the weapon's sounds through the sound manager's switch (`0x102A46C0`; the area's class [I] 0). Behaviour `0x13` runs with the bat too (the melee kit has 42 / 43): its plays draw the gamecode's generator (`0x10272CB0`'s variation pick), which shifts the later random picks, so a bat hit's zombie reaction takes another variant of the same generic (`0x8002E`'s action 108 instead of 106 in `zombie_fight`, 106 instead of 109 in `melee_zombie`; the bat's concrete marks' sizes and rolls in `bat_concrete_impacts` and `bat_concrete_mark`). `pistol_shot`: the aim from frame 61 (47, then 42 from frame 72); the press at frame 101 fires at once: the aim ray to the room's wall 14.15 m out (its render mesh `LT_PlywoodWallLeft`: the LD surface 0.68 m in front of it doesn't answer the bullet's mask, [gore.md](gore.md) 6.4), the cone 1° with the draws 0.18683 / 0.89639, one record {material 10, order 0, 13.69 m from the hand}, 40 `IronSight_Shoot`, the weapon 9 → `0xC` and its puppet's 1 the same frame, `Wea_HandGun_Shoot_Gen` and `SMX_Gun_Shoot`, the stimulus {16, 2 s, 35 m}, clip 13 → 12 (`setAmmoEvent("0.076923", "12", "13")` the next frame), `viseur1`'s frames 52, 58, 45, 40, 37, 35, 33, 32, 31, 31, 30 (9.3); the second press 0.2 s later (frame 113) is kept and fires at frame 121, 20 frames after the first; clip 11. `pistol_empty`: the 13th shot plays 6 `LastShoot`, the weapon puppet then 5 `WaitEmpty`; the 14th press plays 41 and the click (`Wea_HandGun_Shoot_Empty`, bus 27), no stimulus, no round. `pistol_zombie`: 4.2 m from the subway's roaming zombie, a press 2.7° down hits its head (body 6, sound 37, its offset from the body, order 0; no critical roll beyond 3 m). The plan was: the controller's fire-arm path (3.1: behaviour `0x20` from `0x100EB5A0`, the press's hits, the chain, `0x100E22D0`), `WE` vt+`0x144` (4.2: the aim ray, the dispersion with the gamecode's random table, the bullet ray, penetration through `GMatManager`'s `m_ListPenetratingCoefByGMat`, the critical), the paf records' `+0x48` order, the fire-arm branch of `0x1025E900` / `0x1025E690`, the shooting enter's gun parts (the weapon puppet's 1 / 6, the sound item 0's call, the click and event 9 of the empty shot), behaviour `0x13` (3.4). The pafs are logged, not sent (package 3). Check (`--give WPN_HandGunBrowningMP_Entity --melee --input "60 .;40 RMB;2 RMB+LMB;30 RMB;2 RMB+LMB;60 RMB"`, regression case `pistol_shot`): the aim 47 then **42**; the press: 40, the weapon 9 → 10 → `0xC` (the same frame [I], by the ranks' order), 9 again 0.3 s later (18 frames), its puppet 1 then 0; the clip 13 → 12 → 11 (`setAmmoEvent` while the gauge is up); the second press, made 0.27 s after the first, kept and fired at the shot's end; each shot's ray, its 1° cone (the two draws), its hits and records printed (the subway's wall: an environment record of material 0); the stimulus {16, 2 s, 35 m, 10 m}; with 13 more presses, 41 and the click (`--sound`: `Wea_HandGun_Shoot_Empty`), the weapon puppet's 5, no stimulus, no round (`pistol_empty`). Render: `pistol_aimed` (ZOMBI's `--play-give`). Leaves [I]: the frame the bullet's first update runs.
3. **The bullet and the impact** (gamecode, new files `projectile_base`, `projectile_ray`, `projectile_bullet`, `effect_base`, `effect_bullet_impact`; `gmat_manager.cpp`'s penetration list; the `_kit_projectiles_effects` world's templates read on demand like the weapons', T10 / T37 (11)). **Done** (2026-10-01; deviations.md T48 (4)): the weapon's paf per record (`0x10051F40`: the muzzle or, within 1 m, the eye; the bullet duplicated there, its launch `0x10045260`), the bullet's machine (`0x1004CE40`, `0x1004CB70`, `0x1004CD50`), the impact (`0x1004CFE0`, `0x1003C820`, `0x1003C2E0`: the damage with the order and the curve, the paf `0x101` with the body part), the effect's life (`0x1003C290`). With round 3 merged the zombie reacts and dies (5.1, 5.2): `pistol_zombie` (a headshot at 4.2 m: launch at frame 101, impact and paf at 102, the hit at 103: 231, 350 → 119, level 2, `0x80020`), `pistol_headshots` (the second 4.4 s later, when the zombie has come back to 1 m, kills: `0x100015`), `pistol_body` (four body shots 77 each, the fourth knocking it down at 42 (`0x10000A`), the fifth, on the leg, kills: `0x10000E`), `pistol_critical` (100,076.9 at 1.58 m from the camera, dead at once, `0x100016`), `pistol_far` (from behind at 13.99 m: 74.09, `0x8001D`; inputs retuned after gore package 3, 5.2; the shot's noise, stimulus 16, reaches the zombie's brain the frame after the press, before the hit: behaviour `0x14`, then the shot's point as its point). Settled: the bullet's first update is in the shot's frame in the original (4.3; one frame late here); a headshot's combo level is 2, not 3 (5.1); the melee kit has 42 / 43 (3.4); a miss's normal is up. Not met on the test lines: a penetration (no grid, glass or water between the player and the zombie; the press's coefficients are package 2's). The plan was: `WE` vt+`0x10C` (4.3: the bullet duplicated at the muzzle, its launch), the bullet's machine (6 → 7 → 8: the impact on its first update, 0.1 s per order), the impact's apply (4.4: the damage with the order and `crv_dmg_L9A1`, type `0x101`, the paf through `paf.h`; the body's impulse not applied while MOTION isn't simulated, a temporary difference), the effect's 0.1 s life. Check (`pistol_zombie`): the subway roamer 5 m in front (`--zombie Roaming_00 --start …`), a shot at its head: paf type `0x101`, damage 77, impulse 10, weapon type 1, body part 6 → the zombie's hit (T38's damage part): headshot, × 3 = 231, health 350 → 119, combo level 3; a second headshot: 0 (the death is round 3's); on a fresh zombie a body shot: 77 (350 → 273), level 2; from 20 m: 65.3; a critical within 3 m with a fixed `--local-second` whose draws give one (health 0). Leaves [I]: the impulse, the stats counters.
4. **Handling, zoom and recoil** (gamecode: `playable_actor_weapon.cpp`, `human_puppet_fps*.cpp`, the game manager's tables; T37 (9), (12), (14)). **Done** (2026-10-01; `game_manager_weapons.cpp`, `human_puppet_fps_recoil.cpp`, `human_puppet_fps_arms.cpp`; 7.1–7.5): the zoom and the recoil match the plan's figures to the hundredth (`pistol_zoom`, `pistol_recoil`, render `pistol_kick`); the arms' IK, which this needed (the coefficients only scale it), is the whole of `0x10076760`'s and `0x10078E90`'s offsets and tilt. Not as planned: the bat's cases aren't identical, since the bat's swing kicks too (7.5) and the arms now lag and tilt with every weapon; quick shots climb with the kick, so `pistol_body` spaces its shots and looks down between them, and `pistol_headshots` fires its second 3.8 s after the first (4.4 s since gore package 3, 5.2). Since gore package 3 (its table draw per zombie built) the bat's kick draws make `zombie_fight`'s third hit a critical (melee.md 12: none of the first waits tried keeps its six hits). The plan was: the categories and levels (7.1: `Mng_Game`'s `m_XP_*`, level 0 with no save), their speeds (the take-out 0.8, the lowering 0.8, the aim's 47 / 48 at 0.8, the reload's 0.93), the aim's zoom (7.2: the curves into the running zoom's slot, the aim update's wait), the recoil (7.5: `0x1007B350`'s curves, the gauge, the kick on `CamProp1`, the LCG and the table's draw every shot), the IK coefficients, the aim's sounds 20 / 21 and global 22. Check (`pistol_zoom`, `pistol_recoil`): the FOV per frame from the press: 60 for 8 frames, then 59.0, 58.1 … 52.17 by frame 22, back over 0.29 s on the release; one shot's kick 2.62° on its frame, 4.89° at 0.167 s, 0 at 0.483 s; five shots 0.3 s apart peak at 4.9, 8.2, 10.1, 11.1, 11.5°; the bat's and the bare hands' cases identical.
5. **The reload** (gamecode: a new `behaviour_reload`, the weapon's `0xE` / `0xD`, `PA+0xDE8`, the prompt `0x100E6330`, `0x10053DB0`, `0x10054210`; T41 (7)). **Done** (2026-10-01; `behaviour_reload.cpp`, `playable_actor_reload.cpp`, `weapon_entity_reload.cpp`, the controller's `reloadControl`; deviations.md T48 (6)): 6.6's timeline to the frame (`pistol_reload`: R from frame 60, 34 at 0.93 and the weapon's `0xE` with its puppet's 3 at frame 61, `Wea_HandGun_Reload` then `PC_Fol_Short` 8 frames later, the transfer 71 frames in (clip 3 → 12, the reserve 0, `PA+0xDE8` `0x10` → 1), the weapon ready 195 frames in, 34 done 209 frames in, then the arms' 39; the second `PC_Fol_Short` at 2.6 s); the prompt (`pistol_reload_hud`: RELOAD in the cross HUD's left slot from the arming at 3 rounds, hidden at the reload's start, not shown again with no reserve; the gauge's `displayAmmoEvent("1")` every frame of the reload and `setAmmoEvent("0.076923", "12", "13")` the frame after the transfer); the automatic request (`pistol_reload_auto`: a dry click while aiming at frame 101, the reload 31 frames later as 64, the aim's release first; with the right mouse held it ends at 90 %, 188 frames in, then 93 `ReloadToAim`); R with no reserve (`pistol_reload_none`): nothing, the flags 1. Render `pistol_reloading`: the subway, 70 frames into a reload. The crouch areas and the ladders now set their blocking bits (4, `0x200`) through the setters that refresh the prompt (`0x100594B0` / `0x100594F0`, inline in theirs), and the crouch's end refreshes the weapon's HUD state. Found: the weapon's timer ignores the reload's speed (known-bugs.md #72). The plan was: R held (action 20) and the automatic request 0.5 s after a dry click, behaviour `0x22` (34 / 64 / 81 / 82 / 93), the transfer on list 1010, the blocking flags. Needs a reserve: until package 6 a tools-only `--give WPN_HandGunBrowningMP_Entity,clip,reserve` (deviations.md #7). Check (`pistol_reload`): 6.6's timeline (34 at 0.93, the transfer at 1.183 s, clip 3 → 12, the gauge, ready at 3.25 s, 34 done at 3.48 s); RELOAD shown at 3 rounds or fewer with a reserve, hidden while reloading and when full, never with no reserve; R with no reserve: nothing; the dry click then the reload 31 frames later as 64.
6. **The inventory and the loadout** (gamecode: `rabbids::Inventory`, `AppInventory`'s slots without its GamePad screens, `PickableObject`, the save's profiles, behaviour `0x25`). **Planned and tracked in [inventory.md](inventory.md) 11** (four packages: the inventory and the loadout, the wheel, the pickups and the loot popup, the backpack); the first is done (2026-10-08). The original plan: the new game (no weapon), the rebirth's state (the bat out, the pistol with 6), the pickups (the bat, handgun rounds), the selection with the clip from the slot, each shot's and the transfer's counts, the wheel (23 the next melee, 30 the previous gun). John Doe's spawn and his loot need the loot screen (a GamePad application): a tools-only stand-in that hands his inventory over. Check: a rebirth start in the Safe House: the bat out; wheel down: the pistol (1.083 s take-out) with 6 rounds, the gauge "6 / 13"; wheel up: the bat; the four `SafeHouse_Common` handgun pickups: + 5 each; the clip kept across switches. Retires `--give` for the pistol (deviations.md #7 keeps it for tests).
7. **Feedback** (8): the muzzle flash and its light, the casing, the bullet's visual and trail, ~~the impacts by material (the SFX manager), decals~~ (gore package 2, the bullet's impact calls it since the merge), the shot's sound with its tail. Renders: `pistol_flash` (the frame of a shot), `pistol_impact` (a wall's spark and hole); `--sound` lines for the shot, the tail and the click.

**Order.** 1 → 2 → 3 in turn (3 needs 1's hits and 2's records); 4, 5 and 7 each after 2, in any order; 6 after 5 (it retires 5's stand-in reserve). Relative to round 3: 1 and 2 can start now; 3's damage rows check against the merged damage part (T38), its reaction and death rows wait for round 3's hit-reaction and death packages to merge (then `pistol_zombie` gains the reaction's generic and the death: done, round 3's packages 1 and 2 merged before package 3). Package 1 can change the perception cases where one zombie stands in another's sight line, since rays will then see the zombies' bodies as the original's do: compare and explain any such row, don't hide it.

### Later

- The aim assist's strafe tracking (7.4: it acts on PC with the keys), and the snap with its option.
- The keys 1–4, the GamePad's inventory and loot screens, the save. (The workbench's upgrades and perks, the 88 damage, the 16 rounds, the precision and firing-speed perks: [workbench.md](workbench.md).)
- The other guns: their paf types (type 2 → `0x104`), the continuous fire (`0x5F`, `m_ShootIsContinue`), the double-barrelled shotgun's special reload (6.7; the others' one-by-one reloads are mirrored), the shotguns' pellets (`m_Dispersion_Offset`), the scope.

## 13. Open questions

1. **The frames of a shot**: ~~whether the duplicated bullet's first update (rank 32) runs in the shot's frame~~ (it does: 4.3); the shooting timer's `_CIfmod` operands (as melee's).
2. **Shooting during a reload** [I]: the aim can't start while `0x22` runs (the same priority, unforced) and `0x20` needs channel `0x40`; `PA` vt+`0x1F0` refuses the reload while 40 / 41 play. That nothing fires mid-reload is inferred, not traced end to end.
3. **The run and the aim** [I]: that the forced run ends the aim, from the CanDo rules.
4. **The aim assist's strafe tracking** on PC (7.4): its gate's bit (`+0x33A8` bit 14) has no writer found; the snap's option item's label.
5. The keys 1–4 (actions 11–14) on PC; the GamePad inventory's reload pick (`Inv+0x584`) through the PC's inventory screen (Tab).
6. The rebirth state's `currentItem` value (every path traced takes the bat out); whether the looted pistol comes out by itself when the bat was skipped; the loot screen's clamp of a weapon's count (`0x101F77A0`); the per-type cap of a stack (`0x102D3250`).
7. `snf` vt+`0x24` (the area at a point, layer 1), which picks the shot's reverb variant; what `SND` globals 15 (the reload's speed) and 22 (aiming) drive.
8. Other `.trg` types beyond the shipped bullet XMen files; the exe's decal service (`g_Interface` vt+`0xC`, `+0x28`, `+0x10`); who sets an object's custom bit `0x40000000` (no impact).
9. Signal list 1006 in 34 (no reader); `PA` vt+`0x1E8` and `m_Reload_BlankShotBeforeForced` (no caller); `PA+0xDE8` bits 2 and `0x20`.
10. `WE+0x628` (the cone's radius at the aim point) and `WE+0x5E8` have no reader found.

**To check in retail** (the user's checks would settle these):

- **The start** (most important): a new game has no gun; the pistol comes from John Doe's bag after the bat (8 rounds, 9 spare, a first-aid kit); a reborn survivor starts with the bat out and the pistol at 6 rounds, no spare.
- **The wheel**: down takes the pistol out, up the bat; up does nothing with only the bat.
- **The aim**: the FOV narrows from 60° to about 52° over 0.375 s (the first 0.13 s unchanged); full walking speed for the first 0.375 s, then 2 m/s; the mouse turns as many degrees per count while aiming.
- **The recoil**: about 5° up per shot, up to 11.5° under quick fire, never sideways, and the view comes back; a quick second shot lands higher (the shots follow the kicked view).
- **The crosshair**: aiming shows three marks (left, right, below) opening from about 21 to 37 px when walking and jumping on a shot; the dot shows with the pistol lowered.
- **The fire rate**: about three shots a second at most; a click in the first 0.2 s of the raise fires once the raise is done.
- **The reload**: R held reloads; RELOAD shows at 3 rounds or fewer with spare rounds; 0.5 s after a dry click the reload starts by itself (with spare rounds); with none, R does nothing.
- **The flash and the casing**: one flame for 1–3 frames, a smoke puff for about 0.5 s, a warm light on the hands and a near wall for 0.15 s; a casing one frame after the shot, falling through the floor, silent.
- **The sounds**: the Warehouse variant in the Safe House's hall and living room, Indoor in the small rooms, a cross-fade in a doorway, the ambience and music dipping; a silent holster.
- **The impacts**: sparks and a concrete hole on almost everything (glass and water included), splinters on wooden fences; at most 19–20 holes at once.
- **The zombies**: one 20–30 m away in sight turns and runs to where the shot was fired; one next to the impact but out of the shot's reach doesn't react; two headshots or five body shots kill within 12 m.

### Mounted-gun live fixes (2026-10-20)

- **Fixed, verified: initial visibility.** `MountedWeapon::zd_Reset` (`0x1015B720`)
  creates material-animation instances for visual submaterials 0 and 1. Our scene/runtime
  split (T73) then draws the gun as a runtime item, but its skin had no initial placement
  until a bone moved on interaction. The exe's object initialization (`0x632250`) queues
  `0xFFFFFF7F`, including bit 2; dispatch `0x63DB30`, skeleton `0x6382C0` and modifier
  propagation `0x63DAC0` place the skin. The runtime path now supplies that placement
  before its first draw. No visibility override is added to the gun.
- **Fixed, verified: bullet hit records.** Application 19's firing update (`0x1020CA20`)
  uses `Projectile_Base::launchBy` (`0x10045570`), distinct from the handheld weapon
  launch. We omitted the hit entity's object reference and body-part record, and wrote
  world position/normal only for entity hits. `Effect_BulletImpact::apply` (`0x1003C820`)
  rejects an entity hit without a valid reference. Every hit now stores point, normal and
  surface; entity hits also store the body's kind/part, zero local position, hit-minus-body
  position in the part's normal field, material, count 1, and entity object reference
  (`0x10006150` → `0x100451F0`). The existing bullet, impact, damage and destructible
  paths perform the response.
- **Faithful, verified: shipped configuration and persistence.** Front Gates object
  `DA9006BB` uses 297 rounds, damage 90, delay 0.08 s, `Projectile_Bullet` (`5AD02985`,
  speed 400 m/s) and `Effect_BulletImpact` (`A6D006D0`). Opening `0x1020B220` reads
  ammunition; closing `0x1020B7A0` writes it. No tuning or save fields changed.

`tools/check_mounted_weapon.py` (`mounted_weapon_hits`) checks the skin's world placement
before interaction, four actual 90-damage bullets reducing the placed zombie from 350 to
zero health, wall hit positions, a bullet destroying barrel `95D00F4D` and starting
`Effect_Zone_Explosion_RedBarrel`, then the existing fire/reload/Q/save/continue sequence.
The barrel fixture removes attackers with `--zpaf`; the barrel itself receives only gunfire.
All assertions pass in scratch save/config folders.

Targeted comparison against `3987800b`, with `-j 2` only:

| Case | Result and cause |
|---|---|
| `mounted_weapon_idle` (new render) | 22,690 pixels over tolerance, maximum difference 78: the gun now appears before interaction. |
| `mounted_weapon_fire` | 6,229 pixels over tolerance, maximum difference 145: wall impacts now create sparks and their feedback; muzzle/casing/HUD still draw. |
| `strip_curtain_swing` | Pixel-identical; another skinned level visual using runtime placement. |
| `pistol_body` | Identical, 168 lines; the handheld projectile path is unchanged. |
| `zombie_type_spitter` | Identical, 376 lines; the shared actor launch still handles the spitter case. |
| `mounted_weapon_hits` (new check) | All assertions pass, including ammunition 377 after reload and fresh-process continue. |

No new retail uncertainty is introduced. The scene/runtime routing remains the host
adaptation recorded in T73; the old incomplete launch-hit record entry was removed from T65.
