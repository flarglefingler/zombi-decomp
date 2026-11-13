# Melee: the cricket bat, damage and health

Research for the player's first fight: the cricket bat in hand, the swing and the shove, how a swing finds what it hits, how damage reaches a zombie and how it reacts, the finishing blow, and the player's own health against the zombies' punches and bites. The zombie is [zombies.md](zombies.md); the fire-arms (the Browning pistol) are [firearms.md](firearms.md); the player's actor, behaviours and sounds are [../player.md](../player.md). Sections:

1. Summary
2. The bat
3. Input and behaviours
4. Hit detection
5. Damage
6. The finishing blow
7. The player's health
8. Sounds and effects
9. What the engine has and lacks
10. Implementation plan
11. Open questions

**Conventions** as [zombies.md](zombies.md): `0x10…` the DLL, others the exe; [V] / [I]; `PA+0x…` the player's actor (`rabbids::PlayableActor`), `H2H` = `rabbids::Weapon_Entity_HandToHand`, `WE` = `rabbids::Weapon_Entity`. The player's values are `PC_Actor.reflx` (`A8D00068`) over `rabbids_PlayableActor.rflxi`; the bat's `WPN_BaseballBat_Entity.reflx` (`A9D00267`) over `rabbids_Weapon_Entity_HandToHand.rflxi` (`46D02625`).

## 1. Summary

- **The bat** is `WPN_BaseballBat_Entity.obj` (the cricket bat: its textures are `M01_CricketBat*`): a hand-to-hand weapon entity with a first-person puppet hung on the `RightProp1` bone; in hand, its kit `HumanFPSActionKit_Melee.ack` replaces the arms' actions 20–100 (`ACT_KitMerge`). The story doesn't start with it: it's a pickup in the Safe House (`PFB_Pick_Weapon_BaseballBat`, M01a) [V data].
- **On PC, the swing is aim + attack**: hold the right mouse (aim: the bat raised) and left-click; left-click alone is the shove (the push), which uses a separate "front kick" weapon [V code; confirmed in retail by the user, 2026-10-01: left click without aiming shoves, with any melee weapon, any gun or none; right click readies a melee weapon or aims a gun, and left click then strikes or fires].
- **The swing** (behaviour `0x3F`) plays action 40 (`Strike_Loose`, 1.267 s; a downward strike at a zombie on the ground when looking down), drains stamina at 0.13/s, and its speed follows the stamina. Hits are tested only while the animation's signal list **1001** is live (0.333–0.533 s): a **capsule swept along the bat** (radius 0.2, from the tip 1.2 m along it) between last frame's pose and this one, at most two entities per swing, each needing a clear line of sight.
- **Damage**: a flat **65** per hit (the bat's paf always marks the head, but its type suppresses the headshot multiplier), so a 350-health zombie takes six; a critical roll by distance (8 % at 0 m, 35 % at 1.3–1.6 m) adds 99,999.9 and kills at once. The paf is queued in the zombie's Entity and starts its hit reaction (behaviour 7) or its death (8); a combo meter grades the reactions (65 is a medium hit; the fourth quick hit knocks it down).
- **The player** has **100** health; a zombie's punch takes 20 (× 0.625 Easy, × 1.5 Survivor), its bite 110. The player's hit is behaviour 8 (the voices; its generic `0x80000`, action 80 `Weapon_Hit`, is picked but not played in first person: 7.2), the heartbeat starts below 20, death at 0.

## 2. The bat

### 2.1 Objects (`_kit_PC_weapons.wor`, `F6000AAC`) [V data]

| Object | Key | AI | Components |
|---|---|---|---|
| `WPN_BaseballBat_Entity.obj` | `A9D00266` | H2H (`A9D00267`) | ZDE `A9D00265` (the swing's zone, 4.1); ACI `_FPS` ID 5 → **`HumanFPSActionKit_Melee.ack`** (`5AD048E5`); ACI `_TPS` ID 6 |
| `WPN_BaseballBat_Puppet_First.obj` | `A9D00262` | `rabbids::Weapon_Puppet` | skeleton, sound kit, four visual instances (one shown: the offline variant `A9D0026B`), ACI → `WEAPON_MELEE_01_BaseBallBat.ack` (0 `Wait`, 1 `Shoot`: they time the swing; no bone of the bat moves, and its visuals aren't skinned meshes, [firearms.md](firearms.md) 10.4), a particle system |
| `WPN_Boots01_Entity.obj` | `A8D00176` | H2H (`A8D0017E`) | the "front kick" weapon the shove uses (ZDE `A8D00182`) |
| `WPN_BootsHM_Puppet.obj` | `A8D004C6` | `rabbids::Weapon_Puppet` | its puppet: skeleton, ACI (0 Wait, 1 Attack: the kick that times the shot), a table whose group is a third-person body (`H_M_Third.grp`) and whose one shape is a police torso (`Weapon_BootsHM.shp`: `H_M_COP_med_Body.obj` on `Hips`); control `0x400C43`, never rendered, so the torso never shows (a table's shape objects render only while their owner does, [../formats/visual.md](../formats/visual.md#the-first-person-body)) |

The nailed bat and the shovel are the same class. The melee kit (named "Pickaxe", a leftover): 30 `TakeOut`, 32 `FinishHim`, 38 `Weapon_Baseball_Move`, 39 `Wait_WithBreathless`, **40 `RightShoot`**, **41 `RightShootBlank`**, 42 / 43 `IronSight_Wait` / `_Move` (the arms while raised, behaviour `0x13`: [firearms.md](firearms.md) 3.4), 44 / 53 rush, **46 `Push`**, 47 `NeutreToAim`, 48 `AimToNeutre`, 49 `TakeIn`, 51 `TakeOutToAim`, 52 `StandToCrouch`, **55 `IronSight_Shoot_2`**, 56 `ShootBlank_2`, 57–60, 65 / 66 variations, 70 / 71 water, **80 `Hit`** [V].

### 2.2 Values [V]

H2H (`0x10068670`, hash `0x8DC4D4DC`, size `0x798`, constructor `0x10065740`, vtable `0x10321068`; base `WE` `0x1005AD70`, size `0x6C0`); an attack is a `rabbids::AttackType` (`0x1004D5C0`: `m_Charging_Duration` +`0x14`, `m_Damage_CoefByDistance` +`0x1C`, `m_Damage_Normal` +`0x24`, `m_PhysicsImpulse` +`0x30`).

| Value | Bat | Boots | Class |
|---|---|---|---|
| `m_Attack_Primary`: damage / impulse | **65** / 20 | 0 / **65** | 40 / 20 |
| `m_Attack_Push` (H2H `+0x6F8`): damage / impulse | 50 / 20 (unused) | 0 / 20 | |
| `m_Projectile_Type` (the paf's type) | **`0x100032`** | **`0x8000`** | 0 |
| `m_WeaponType` / `m_Weapon_AttachType` | **6** / **1** | 9 / 2 | |
| `m_CapsuleCast_Radius` / `_Length` | **0.2 / 0.6** | 0.1 / 0.5 | 0.1 / 0.5 |
| `m_SphereCast_Radius` / `_Size`, `m_Paf_MaxTargets` | 0.25 / 1.6, 1 | 0.25 / 1.6, 10 | |
| `m_Strain_AnimSpeedRatioCurve` (2), `m_Strain_AnimStaminaFactorCurve` | `Strain_AnimSpeedRatio_Default` / `_Vertical`, `Strain_AnimStamina_Factor` | | |
| `m_Footkick_AnimSpeedRatioCurve` | `PushBack_AnimSpeedRatio_Baseball` | | |
| `m_HeadShot_Proba` | **`wpn_critcalproba_bat`** | | |
| `m_ComputePafOnShoot`, clip | 0, −1 (never empty) | 1 | |
| `m_ListStimulus_AtShoot` | noise 2 s, radius 10 ([zombies.md](zombies.md) 5.8) | | |
| `m_Rumble_Paf` | priority 2, 1.0, 0.3 s | | |

Curves [V]: `wpn_critcalproba_bat` (distance m → %): 8 at 0, 35 at 1.3–1.6, 8 at 3 (0.75 m → 15.8 %, 1.5 m → 37.9 %); `Strain_AnimSpeedRatio_Default` (the action's ratio → speed): 0 → 0.9, 0.106 → 0.59, 0.172 → 0.506, 0.236 → 1.23, 0.41 → 1.23, 0.489 → 0.99, 0.786 → 0.857, 1 → 1.146; `Strain_AnimStamina_Factor` (1 − stamina → factor): 0 → 0.45, 0.167 → 0.72, 1 → 1; `PushBack_AnimSpeedRatio_Baseball`: 0 → 1, 0.35 → 0.997, 0.44 → 0.694, 0.6 → 0.470, 0.85 → 0.903, 1 → 0.997.

### 2.3 Getting it, holding it [V]

- **The pickup** (M01a, `MSafeHouseRo_M01a_ActivateLights_LD`): `PFB_Pick_Weapon_BaseballBat.obj` (`511149EA`) at (−44.438, −9.741, 58.669), a `rabbids::PickableObject` (inventory type 6, template `A9D00266`, an interactive callback: 2.5 m, 30°, text rank 2), next to the tutorial `SEQ_Default_TUTO_BASEBALL` [V data].
- **In hand**: PA vt+`0x1D4` (`0x100E5A00`) is the weapon in hand (`+0xE20` ? the boots `+0xE18` : `+0xDD8` ? it : the `+0xDC4` entry of `+0xDB8`, a weapon list only the versus respawn fills; the campaign's inventory is `PA+0xDB0`, [firearms.md](firearms.md) 2.3); the boots are made at the actor's init (`0x100E2BD0`) from `m_Weapon_FrontKick_Template`. **The take-out** (`0x100E6170`): `PA+0xDE0` = the weapon, the puppet's `SetWeapon` (vt+`0x188` = `0x10275AF0`), the kit merge requested (vt+`0x198(1)`), `PlayAction(30 TakeOut)`.
- **Attach** (`0x10275AF0`): the bone is `m_Weapon_AttachmentBoneIndexes[m_Weapon_AttachType]` of the first-person puppet: [`LeftProp1`, **`RightProp1`** (`0x9820BF06`, a child of `RightHand`), `MagicBox`]; the weapon puppet's object is linked to the puppet's table on it (`TBL_LinkCreate`), and the H2H's own object rides on the puppet object's origin (`OBJ_HieSetFather`).
- **The kit merge** (the puppet's AI update when `+0x2A8`, `0x10074960`): `ACT_KitMerge(kit, the bat's ACI ID 5 kit, flags 0, 20, 100)`. The native (ABI 95, exe `0x7FBC10` → `0x8062D0`; missing from `abi_map.csv`):

  ```
  for i in from .. min(to, 999):
      if (!(flags & 1) or dest[i] == 0) and (!(flags & 2) or src[i] != 0):
          release dest[i]; dest[i] = src[i] (null included); addref
  notify the kit's listeners
  ```

  So with flags 0 **every slot 20–100 is replaced**, and the slots the melee kit doesn't define (21–29, 34–36, 61–64, 67–69, 72–79, 81–100) are empty while the bat is in hand [V]. Correction for [../formats/animation.md](../formats/animation.md) 5.1, which had it untraced.

## 3. Input and behaviours

### 3.1 The weapon controller (`0x100F1A90`, at the end of the explore state's update) [V]

The input object (actor `+0x328` → `+0x34`) has, per action, an enabled mask and a condition object (`0x103194D0`: vt+`0x1C` held, vt+`0x20` just changed).

- **Swing** (action 6): only while **action 7 (aim) is held**; a press is buffered for 0.3 s (`TIME_Elapsed(+0x8C, 0.3)`); then, with the H2H in use and `CanDo(0x3F)`: the action = the weapon's vt+`0x118(0)` (`0x10065F00`: **40**, or **55** when the puppet's pitch is below −0.5 and the bat's zone holds a zombie that isn't standing); behaviour **`0x3F`** started resumably; the push locked out for 0.35 s (`+0x5C` = −1.35, counting to −1).
- **Push** (action 9): only **without** aim, outside the lock-out, not while crouched; buffered 0.3 s; `CanDo(0x2B)` → the boots armed (vt+`0x14C`), behaviour **`0x2B`** started resumably.
- **Aim** with the bat is behaviour `0x32` (prio 3, channels `0x31`): 47 `NeutreToAim` / 51 `TakeOutToAim`.

On PC the left mouse carries actions 6, 9, 267, 22 and 4 (`Mng_Player.reflx`'s slot), the right mouse 7 and 266: **right mouse held + left click swings; left click alone shoves** [V code]. The shove is action 9, whose binding is the trigger's short press (player.md, The controller's listeners): the click only drives that binding's timer, so the shove starts the frame after the click is let go, when it lasted at most 0.5 s (a held click never shoves; open-traces C OT-1201). Every test of actions 6, 7 and 9 requires the input object's page (`+0x250`) to be 0; the page-1 actions (266 aim, 267 attack, 268, 269) are read only when the weapon in use has `m_DRC_HaveAimApplication` (`WE+0x286`) and the GamePad's application 7 runs (`0x102ABD10`): the Wii U GamePad's aiming screen, not the PC's [V `0x100F1AD9`..`0x100F1EED`, `0x100F1FD9`..`0x100F2083`].

### 3.2 The behaviours (the player's table `0x1000CF80`) [V]

| Id | Prio, ch, bl | Enter / update / stop / exit | What |
|---|---|---|---|
| `0x3F` | 3, `0x41`, `0xC0` | `0x100F8B60` / **`0x10105B70`** / `0x1025E690` | the swing (on the generic shoot behaviour `0x1025E4C0` / `0x1025E900`) |
| `0x2B` | 4, `0x11`, `0x90` | `0x100F7B50` / **`0x101001D0`** / `0x1000E700` / `0x100F97A0` | the push |
| `0x32` | 3, `0x31`, `0x30` | `0x100F6AD0` / `0x100FA8F0` / `0x100F8C10` | aim (raise the bat) |
| `0x53` | 5, `0x13`, `0x32` | `0x100F7A40` / `0x100FF360` / — / `0x100F96D0` | the finishing blow |
| 8 | 5, 4, 4 | `0x100F7240` / `0x10261D10` | **the player hit** (first person) |
| 2 | 5, 1, 1 | `0x10262980` / `0x10262D80` / — / `0x10262D00` | death |

Correction for [../player.md](../player.md) (Movement, the speed modifiers): `0x101001D0` is the **push**'s update, not the bat's. Only the push pushes `hthCoefFromTime_Move` / `_Rotate` (`PadControl_HandtoHandAttack_DisplacementCoefFromTime.crv`: 1 at 0, 0.40 at 0.35–0.45 s, back to 1 at 1.2 s) into the move and rotation lists; the swing doesn't.

### 3.3 The swing, behaviour `0x3F` [V]

```
enter 0x100F8B60:
    the shoot base: the action (+0x1C); "shot done" = !m_SignalAnimation_HaveShootSignal (1 for the bat):
        the weapon's Shoot (vt+0x1D8 → WE vt+0x154 0x10051190: the attack, its position and direction, event 10)
    PlayAction(+0x1C, b1 = 1, b2); speed 1
    +0x28 = the weapon's hit count (+0x58C); PA+0xE64 = max(PA+0xE64, m_TimeMeleeAttack_Invicibility 0.5)
    +0x2C = 1 − stamina
update 0x10105B70(dt):
    done once the action has played (0x1025BE80)
    speed = the H2H's vt+0x11C (0x10068270): C = Strain[0] (40, 41) or Strain[1] (55, 56);
            F(1 − st) · (C(ratio) − 1) + 1, F = m_Strain_AnimStaminaFactorCurve      → the action's speed
    stamina − m_Stamina_DecreaseSpeedWhenHandToHandBash (0.13/s; Easy 0.11) · dt      (0x100E0870 case 2)
    if the action is 40 / 55 / 57 / 59 and a hit landed since the enter (+0x28 < +0x58C):
        switch to the "Win" action (41 / 56 / …) at the same point (ratio × length(a) / length(a + 1))
    else, once, when this shot hit an entity: voice item 47 ONO_EFF_KICKBAT
```

At full stamina the swing plays at 0.80–1.10× (F = 0.45), exhausted 0.51–1.23×. The actions [V track lists, 30 Hz]:

| Action | Animation | Length | Hit window (list 1001) | Sounds (list 2000) |
|---|---|---|---|---|
| 40 `RightShoot` | `FPS_FGH_M01_Strike_Loose` | 1.267 s | **0.333–0.533 s** | 0: `PC_Fol_Short_Low` (81); 0.267: `Wea_Mel_Bat_MoveX_Strike` (`PC_Weapon` 82) |
| 41 `RightShootBlank` | `Strike_Win` | 1.267 s | none | |
| 55 `IronSight_Shoot_2` | `Strike_Front_Loose` (downward) | 1.4 s | **0.533–0.767 s** | `Strong_Short` (89), 82 at 0.4 |
| 56 | `Strike_Front_Win` | 1.4 s | none | |
| 46 `Push` | `FPS_FGH_M01_Push` | 1.233 s | **0.233–0.5 s** | `Strong_Medium` (90), `PC_Fol_Push_Rd` (80) at 0.133 |
| 32 `FinishHim`, 57 | `Strike_Combo_Finish` | 1.4 s | none | Hold (80), Strike (82), `Wea_Imp_Bat_Zmb_Gen_Head_Explo` (84) at 0.533, voice 47 at 0.567 |
| 80 `Hit` | `FPS_HIT_M01` | 1.0 s | | |

40 and 41 have a transition into 46 over 8 frames: a push can cut the swing's recovery.

### 3.4 The push, behaviour `0x2B` [V]

```
enter 0x100F7B50: PA+0xE64 = max(…, m_TimePushBack_Invicibility 0.5); action 46 (212 in a crouch area); PlayAction
update 0x101001D0:
    state 0: wait until the boots' shot isn't running → 1
    state 1: the first frame list 1001 is live (P+0x144): the boots' Shoot with m_Attack_Push from its aim matrix
             (0x10057500), the hits list handed to the boots; then, once, voice 46 ONO_EFF_PUSHBACK when it hit
    state 2: done when 46 has played (1 when it hit, else 2)
    every frame: speed = (C(ratio) − 1)(1 − st) + 1 (C = the bat's m_Footkick_AnimSpeedRatioCurve);
                 the move and rotation lists += hthCoefFromTime_Move / _Rotate(time);
                 stamina − m_Stamina_DecreaseSpeedWhenPushBack (0.1/s) · dt
```

## 4. Hit detection

### 4.1 The weapon's machine (`WE+0x480`, built by `0x100514A0`) [V]

States: 6, 7, 8, 9 (ready), `0xE`, 10 (shoot), **`0xB` charging** (counts to `m_Charging_Duration`, 0 for the bat, then event `0xC`), **`0xC` shooting** (enter vt+`0xE4`, update vt+`0xE8`, exit vt+`0xEC`), `0xD` reload. `Shoot` (WE vt+`0x154` `0x10051190`) takes the attack (H2H vt+`0x110`: 1 → `m_Attack_Push`, else the primary) and sends event 10 → `0xB` → `0xC`. The H2H's shooting enter (`0x100660D0`) clears the shot's hit count (`+0x788`) and allows one wall impact and one "miss" stimulus. The shooting update (`0x10055320`) collects this frame's hits (vt+`0x148`), runs the **paf** (vt+`0x10C`, 5.1) for each entity not hit yet this shot, counts the shot's hits (`+0x58C` += 1 on the first, which the swing reads) and the rumble; it ends with the puppet's action. The weapon's AI applies at rank 12 (vt+`0xC4`, `0x100913E0`: `MOV EAX,0xC`), after the player's actor (rank 10) and before the zombies' actors (30), in the object pass by rank (`0x601010`).

### 4.2 The bat's swept capsule (`0x100676D0` → `0x10066970`, attack 0) [V]

While the player puppet's **signal list 1001** is live (`ACT_CurNumSignalsGet(0x3E9)` > 0):

```
M = the weapon puppet object's matrix (on RightProp1): rows X, Y, Z (along the bat), T; P = last frame's
L = m_CapsuleCast_Length 0.6, r = m_CapsuleCast_Radius 0.2
no turn since last frame (|Zprev × Z| <= 1e-7): no test
tip = T + Z·2L; tipPrev = Tprev + Zprev·2L                       // 1.2 m along the bat
d = normalize(tip − tipPrev), dist = |tip − tipPrev|; f = normalize((T + Tprev)/2 − tipPrev)
frame F (0x102FF9F0): Z = d, Y = f (orthogonalised), X = Y × Z
capsule (physics::Interface vt+0xCC, set with vt+0xC): axis F.Y, radius r, half-length L, centred at tipPrev + F.Y·L,
        swept along d over dist; params (vt+0xF4) with the weapon puppet and the player's puppets 1, 2 ignored
vt+0x94 (capsule sweep vs world 0), at most 4 hits, the default query mask 0x52801; vt+0xFC(0)
for each hit (one per shape):
    behind the player (dot(hit − player, sight) < 0): skip
    no entity on the hit's object, and its AI of class 0xE6D23CD1 (0x1004EA90: a rabbids::GPE_Raven, a crow or a rat):
        at once, for every such hit, a paf to its rank-0 modifier (0x10010780, at 0x100673F2..0x100674AC): type 0, direction the
        hit's normal reversed, damage 100 (0x42C80000), impulse the primary attack's (+0x1E0), sender the weapon, the hit's
        point, weapon type +0x278, no part; no line of sight, no count, the swing's found flag untouched. The animal's
        receiver (0x101819C0) kills any live animal, whatever the type (ambient_animals.md 3)
    no entity on the hit's object (not an animal): once per swing a wall impact (its material, the impulse to its rigid body)
    an entity, fewer than 2 this swing, not hit yet: a ray from 1.5 m above it (or its own point) to the player's
        point (mask 0x801, the weapon puppet, the player's puppet and its own ignored) must be clear → a record
        {entity, its body part (the hit shape's index), material, normal}
keep M for the next frame
```

So the swing sweeps the bat's outer half between frames, hits at most **two** zombies and one wall, and `m_Paf_MaxTargets` doesn't apply (only the sphere sweep reads it).

The bat's **zone** (`A9D00265`, a box on the player's feet frame: x ±0.7, y −0.5..2.25, z −0.5..1.5) only chooses the downward strike (55) [V].

### 4.3 The push's sweep (`0x100676F0`, attack 1) [V]

While the boots' list 1001 is live: a capsule from the boots' zone (`A8D00182`: radius = half its height (0.167), half-length = half its width (0.23), from its back face, pitched by the view clamped to ±0.4 rad), swept 1.41 m forward, at most 5 hits, no two-entity cap, a line of sight from 1.5 m above each; the environment takes `m_Effect_PafImpulse` (15). The capsule frame exchanges X and Z with a positive quarter turn about Y before pitching [V, `0x100676F0`]. **No animal branch** [V]: `0x100676F0` never calls `0x1004EA90`, so a crow or rat the push sweeps (an object without an entity) is a wall (the once-per-shot impact and the impulse to its body when it isn't static), not a paf: a kick doesn't kill an animal, only the bat's capsule does (4.2; [ambient_animals.md](ambient_animals.md) 3). Retail check: kick a rat, then hit one with the bat.

### 4.3.1 Shove audit and the stale direction regression (2026-11-05)

**Fixed [V DLL/run].** `Entity::entityUpdate` (`0x1025B790`) first updates activity and
resets the command, then checks its puppet in follow mode 0. If the squared distance
between their objects exceeds **0.25**, it calls vt+`0xB0(1, 0, 1)`:
`puppetPlace(true, false, true)`. That places the puppet at the entity with its sight
and up, cutting the move (`0x1025C910` → `0x10275080`). The port omitted this branch
since `9ad9fc3d`. The boots are a separate entity/puppet pair, shared by shoves with
every held weapon; their positions could remain separated after the player moved.

Commit `36eab750` preserved a child's own world-matrix changes in its father's space
(`0x710F40` → `0x62FBE0` → `0x62EC80`, T281). This exposed the omission: the boots'
after-physics follow (`0x1025B140`) could retain the old puppet's orientation in the
child entity. A later shove played visibly but swept backwards and sent no paf to
the zombie in front. Restoring the original distance check corrects both position
and orientation. As a historical isolation check, removing only `36eab750`'s local
matrix retention also restored the second shove; the final fix keeps that retention.

The audited path and the gates retained from the original [V]:

| Part | Evidence | Result |
|---|---|---|
| Input and boots | `0x100F1A90`, creation `0x100E2BD0` | PC left mouse without aim, or the pad's push action, arms the front-kick weapon. The input buffer, interaction-tap gate, cooldown, crouch/deep-water checks and behaviour permissions remain. |
| Action and shot | `0x100F7B50`, `0x101001D0`, `0x100F97A0` | Behaviour `0x2B`, action 46/212, one shot on the human puppet's cached list 1001, only while boots are ready; disarm on exit. The held weapon supplies its speed curve, not the hit volume. |
| Weapon machine | `0x100514A0`, `0x10051190`, `0x10055320`, `0x100660D0` | Attack 1 runs the boots' action; each target gets one paf per shot. Events are dispatched synchronously; no delayed disarm/arm race was reproduced. |
| Contact and visibility | `0x100676D0`, `0x100676F0`, `0x732740` | Five nearest capsule hits with mask `0x52801`; owner puppets ignored, bodies deduplicated, parts 8/10 excluded. The target must accept weapon type 9 and pass the `0x40801` sight ray. No extra range or fallback hit was added. |
| Paf delivery | `0x10065AF0`, `0x10010780`, `0x102529E0`, `0x10254000`, `0x10253210` | Type `0x8000`, zero damage, primary impulse 65, weapon type 9; queued on the target's actor and dispatched through `0x10255510`. The wall impulse is separately 15. |
| Zombie reaction | `0x10097F20`, `0x10095BF0`, `0x10254630`, `0x10260650`, `0x10096850` | Standing targets enter behaviour 7 and the authored kick reaction/root motion. Downed and ragdolled targets follow their existing branches. Combo/no-animation timers and behaviour priorities remain; the domino window rejects `0x8002`/`0x8004`, not the player's plain `0x8000`. |
| Displacement | `0x1027FAF0` → `0x10280320` | The standing reaction's animation moves the zombie; this fix adds no direct velocity or teleport to the target. |

`tools/check_shove.py` (`player_shove_turn`) shoves Subway `Roaming_00`, relocates the
player to the second roamer and reverses facing, then shoves again. Main `c52187db`
sweeps along −Y on both attacks and fails the second-hit assertion. With the fix,
the second sweep is +Y and `Roaming_01` receives one zero-damage paf and enters
behaviour 7. The check covers unarmed, pistol, bat and grenade. The unarmed/pistol/bat
hits occur at 2.317 and 6.617 s; the grenade's different action timing gives 2.433 and
6.733 s. Separate first-encounter probes at 10, 15, 20, 30, 60 and 120 FPS each hit.
Scratch saves and settings isolate every run.

Targeted comparison against `c52187db`, two jobs at a time: `--only shove`,
`zombie_grab`, `melee_zombie`, `pistol_zombie`, `zombie_ragdoll` and `molotov_held`.
All **17 existing cases are identical**, including the three renders
`subway_shove`, `zombie_ragdoll_mid` and `zombie_ragdoll_rest` (zero changed pixels).
The only difference is `player_shove_turn`: the old build's missing-second-hit
assertion becomes the four passing encounter checks above. No full suite was run.

**Limits:** this identifies and fixes a reproduced native regression, not every
possible retail refusal to shove. The weapon puppet's base movement step
(`0x102751C0`, T37 (9)) remains unmirrored; the omitted entity resynchronization is
sufficient for this reproduced failure. The existing combo, range, visibility and
high-priority behaviour refusals are preserved.

### 4.4 What a hit records [V]

A hit list entry (`0x28` bytes): the entity, body-part records (`0x24` bytes: flags = 1 | kind << 1 | body part << 3, position, material, normal), environment records. `rabbids::HitEntry` is not this: it's an effect table's entry (`CharacterVFX::m_Hit_SFXTemplates`). The body part → bone table (`0x102668E0`): 0 Spine, 1 RightLeg, 2 LeftLeg, 3 LeftLeg, 4 RightLeg, 5 Spine, **6 Head**, 7 / 8 LeftForeArm, 9 / 10 RightForeArm; the paf's bone is the most frequent among the kind-1 records (Spine by default) [V; I that the indices are the ragdoll bodies'].

## 5. Damage

### 5.1 The bat's paf (H2H vt+`0x10C` `0x10065AF0`, per new entity) [V]

```
no entity: once per shot the environment's impact effect (SFXManager 0x1028E1F0, gore.md 6.2); return
mdf = the target's rank-0 modifier (its puppet's object, or its object)
dmg = attack.m_Damage_Normal (× m_Damage_CoefByDistance(|hit − P|) when set)
the primary attack on a zombie: the record's body part = 6 (Head), always
    not a special zombie: d = |hit − the camera|; d <= 3 and rand × 100 <= wpn_critcalproba_bat(d)  →  dmg += 99999.9
the push on the head: the body part cleared
0x10010780(mdf, type = m_Projectile_Type, dir = the holder's object's sight (+0x56C's object, vt+0x2C), dmg, impulse = Attack_Primary.m_PhysicsImpulse,
           sender = the player, pos = the hit, m_WeaponType, record)
```

### 5.2 The paf message and its delivery [V]

`0x10010780` builds a `0x58`-byte message (`0x10010500`): +0 the target modifier, **+4 the type**, +8 the direction, **+0x14 the damage**, +0x18 the impulse, +0x1C the position, +0x28 the weapon type, +0x34 the sender, +0x38 the body-part records; and calls every listener of that modifier (`DAT_1035C364`: one of the engine's users, events `0x8000004`, `0x1000ED60`; a destroyed modifier's records go with it, event `0x8000000` → `0x10010BD0`, and the world's reinit empties the list, event 4 → `0x10010BC0`, deviations.md T94). An Actor listens on its puppet's rank-0 modifier with `Callback_Paf` (`0x102529E0` → `0x102542A0`), which queues it (vt+`0x110` `0x10254000`: pafs of the same type in one frame merge, damage and impulse summed, direction and position averaged by damage). The Entity update (`0x10253210`, the actor's vt+`0x48`) sorts the queue and, per paf: the direction normalised (else −sight), damage × `m_DamageCoefFromDotDir`(dot(−dir, sight)) when set (none for zombies), then **vt+`0x160`(paf)**; it also counts down the combo and no-animation timers.

### 5.3 The zombie's side [V]

`BunnyActor` vt+`0x160` (`0x10097F20`): a radar jammer (`+0x478`), or a zombie whose puppet (vt+`0x94(0)`) is on the ground (category 6: a sleeper), keeps a player sender's object reference as its attacker (`+0x410`, [zombies.md](zombies.md) 5.6); the special types' immunities; then the ActorDetector's `0x10258810` (skipped for a push in the zombie's own push window, 5.4, and for a jammer while its behaviour `0x50` runs): the Actor's dispatch by type (`0x10255510`), then the detector learns the attacker (detected at once when it had no target). The dispatch: `0x1000` → behaviour `0xF`; `0x80000` → killed; **`0x100`, `0x8000`, `0x2000`, `0x100000`, `0x20000`, `0x10000` → vt+`0x120`** (the bat's `0x100032` and the boots' `0x8000` both), started directly. vt+`0x120` (`0x10095BF0`: `+0xEA8`, then the Actor's `0x10254630`) picks the hit behaviour on the puppet (vt+`0x94(0)`): standing (not in categories 7, 2 or 3, a crawler included) with an action without custom flag 8: health ≤ 0 → behaviour **8**, else **7**; otherwise **9** when a ragdoll may run (`0x10276530`: `m_bAuthorizeRagdoll`, and one runs already, `+0x280` / `+0x284`, or the enemy manager's ragdolls, `+0x298`, are under its cap, `+0x29C`, physics::Interface vt+`0x10C`'s `RagdollMaxCount`), else 8. The zombie's table makes them (`0x10090620`: 7 `0x10090CC0`, 8 `0x10090DD0`, 9 `0x10090DA0`): one class, the hit reaction (`0x98` bytes, `0x1025FD60`), under three vtables: **7** (`0x103464F4`, init `0x10262650` with 1: the reaction plays), **8** (`0x103243A8`, init `0x10262780`: the reaction isn't played, no turn) and **9** (`0x103243DC`, `0xA0` bytes, init `0x10262730`, enter `0x10261440`, update `0x10261ED0`). Priority 5 on channels 6 (8: none), they abort the brain's behaviour ([zombies.md](zombies.md) 4.3); a second hit stops the first (equal priorities: its update is aborted, the new one enters the next frame). The Entity's own death (behaviour 2) follows from health 0 ([zombies.md](zombies.md) 4.4).

**The hit's enter** (`0x10260650`; the zombie's: it reads the `BunnyActor` of the actor's object, `0x10049490`):

```
a hit on the ground (category 6): omniscient (detector vt+0x150(1, −1))
bone = Head with +0x8A, else Spine, or the records' (0x102668E0) for anything but a push (0x8000);
     an explosion's (0x1000) own kill / level / bone (0x10254B90, 0x10254A90, 0x102673F0), one that
     doesn't kill becomes a push
headshot = bone == Head; leg = a leg bone and standing (category 0)
the armour (m_Armored +0x4F8, cleared by the reset): 1 the head or Neck: the helmet comes off (0x1008CA20)
     once its damage (+0x4F4) passes its maximum (0x10260200), damage counted; 2 Spine / Spine1; 4 the
     forearms; 8 the legs → +0x89
no armour (or an explosion): a headshot × m_Damage_HeadshotMultiplier (3) unless type & 0x100000, and
     the rage + 1 / m_RageSettings[speed category − 1].m_HeadshotsToEnrage (0x10098340); armour: × m_Armored_ArmorFactor
wasDead = the health at 0; the play (0x1000E600); +0x78 = the death generic (vt+0x144, 0x100011); apply (0x1025FDE0)
dead = the health at 0 now; down = dead; level = the combo meter (graded damage, fatal = an explosion or wasDead)
dead: a medium level is drawn light or heavy (the generator: odd 3, even 1); decap = headshot without armour
cut = no armour and (decap, or heavy off the spine, or a headshot while the combo animates)
a player (type 0x15) sender, killed by the head or a type 0x100000: its 0x100DC660 within its +0xB68 (the blood on its view)
cut: the head's part is HeadDeform1 (0x64C9BE01) unless dead; a headshot ejects the hat (0x1008CA20);
     unless +0xD2E: the part cut (0x102663C0, when not yet: m_CharacterVFX's m_bCanGetDismembered) with
     the sound 0x35 (head) / 0x32, or a projectile's (weapon type 4) stuck (0x102668B0)
turn (+0x8B): alive, standing, and a push (9), a kick (0x8020), a medium or heavy hit or a leg's
     → the pending sight (+0xD4) the attacker's way (front: dot(dir, sight) < 0, the dir reversed), or
     away; on a ladder the dir less 1.5 × the sight; a jammer turns on the spot (+0x90)
fall: armour 2 (level 1), a jammer front + 2 (level 1); else a leg hit, not cut, alive: the generator
     (0x10116070) above m_DamageHitLegFallProbability (0.5) → 1
the reaction: vt+0x140(paf, level, down, headshot, cut, bone, armour, front, fall) → generic, sound, switch
decap: the blood splash (0x102657C0, gore.md 3.4), the puppet's own sounds muted (0x10274FB0(0)); else, not a push:
     a melee weapon (6, 0x15, 0x16): the stance (0x10096E90: standing, not yet in 0x22 / 0x23, health /
     max < m_Melee_HitCombo_PercentLife[0] (0.3) → 0x23, < [1] (0.5) → 0x22, vt+0x120); a generic that
     maps to action 0x70 there is 0x80044 in deep water or 1 time in 5 (0x10046D90(0, 5))
     damage and a weapon type: m_CharacterVFX's hit effect (0x10267A00, gore.md 3.2) and, animated without armour,
     the blood splash on the wall behind (0x102657C0)
+0x78 = the generic (−1 when wasDead)
alive before: animated with a generic: play it (b2: not down, or +0xE78); down: lying (category 2);
     down or a leg hit without a fall, when a ragdoll may run: +0x283 = +0x284 = 1, ragdoll commands
     0x32 (0) and 0x33 (0.9 × the generic's length, 0x10273300), lying
     not animated: +0x10 = the puppet's generic when it's a hit's (0x80000 bit)
the sound (alive, or a melee hit, or armour): vt+0x98 without a switch, else vt+0x94 with switch 0 / 8;
     killed now by the body with a non-melee weapon: 0x15
```

So the bat's hits are flat 65s: the head is marked but type `0x100000` skips the multiplier; and since every bat hit is a headshot while the combo animates, the first one cuts `HeadDeform1` (the scalp: `Zmb_Gen_Sfx_Hit_Scalp_Off`) and the killing one the head.

**The update** (`0x10261E20`): the base's (`0x10261D10`: done once the generic or the action has played; killed standing with another death generic, that one played lying), then a jammer's turn at up to π rad/s. 8's is the same; 9's (`0x10261ED0`) waits for the body to rest (vt+`0xB4`, `0x1008D780`: fully ragdolled (`+0x282`), the hips' body asleep or, with contact analysis on, its state's "not moving" bits `0x30`, and the speed isn't read; otherwise the steering speed under 1e-7) after 1 s, or 5 s. 9's enter: the hit's, then, animated, the action frozen and stopped (`0x1025BF00`, `0x1025BFC0`), lying, `+0x284`, the ragdoll command `0x35` (limp at once) and the paf's impulse on the first record's body: normalize(the paf's direction, its z zeroed when between −0.9 and 0) × the paf's impulse, **central** (body vt+`0x30`), not at the hit point ([../formats/motion.md](../formats/motion.md) 5.3).

The zombie's table holds two more of the family, outside the hits [V]: **`0xD`** (`0x88` bytes, vtable `0x10324374`), built by the actor's vt+`0x124` (`0x10254890`, init `0x10262900`: a damage, weapon type −1; its caller `0x10254FF0` sends it with the surface damage paf `0x4000`, never run in the shipped game, [zombies.md](zombies.md) 5.10), whose enter (`0x10261830`) applies it and plays `CharacterVFX`'s hit effect at level 1 on `Spine` ([gore.md](gore.md) 3.1); and **`0xE`** (`0xB8` bytes, vtable `0x10324478`), the landing after a fall (the actor's update `0x10253210` → `0x102526B0`), whose enter (`0x10261630`) plays `0x8002C` / `0x8002D` (back / front) and, when the landing kills (health 0), the blood splash at its own position. Neither is mirrored (deviations.md T38).

**Apply** (`0x1025FDE0`): the attacker's damage statistic; a damage power-up's boost; type bit `0x800000` kills outright; else `health = max(0, health − damage)` (the head's health with a headshot and `m_UseHeadHealth`) through vt+`0xE0`; killed → vt+`0x15C`(type); a player's kill of a zombie credited (the score's event, the weapon kills, the kill count: [score.md](score.md) 2); the achievements and tracking counters (score.md 5).

**The combo meter** (`0x10254900`; Actor fields `+0x1D4`.., run time `+0x35C` timer, `+0x360` no-animation timer, `+0x364` count, `+0x368` level):

```
level = 3 if fatal or dmg > m_DamageCombo_HeavyHitThreshold (120), 2 if > Medium (50), else 1
animate &= down or the no-animation timer is 0
current < level: count = 1, current = level, animate
elif animate: count += 1; past LightHitNumber (3) → 2; past Medium (2) → 3; past Heavy (1) → down, 0
     (the level returned is the one held)
timers by level: combo LightHitTimer / Medium / Heavy (1 / 1.5 / 2 s); with animate the no-animation timer
     0.2 / 0.3 / 0.5 s
```

With the bat (65: medium) a second hit within 1.5 s stays medium, the third is heavy, a fourth within 2 s (after the heavy's 0.5 s) overflows into **down**: the knock-down, which the reaction takes as a death (the hit map's dead keys) while the health stays. Zombie values (`Zombie_Actor.reflx`): thresholds 10 / **50** / **120**, counts 3 / 2 / 1, timers 1 / 1.5 / 2 s, no-animation 0.2 / 0.3 / 0.5 s, leg fall 0.5, headshot × 3, combo stance 0.3 / 0.5, `m_HeadshotsToEnrage` 200 / 1 / …, `m_DeathDuration` 6, `m_AutoDeathTimer` 3; the puppet's `m_bAuthorizeRagdoll` 1, `m_CharacterVFX.m_bCanGetDismembered` 1.

**The reactions** (vt+`0x140`, `0x10096850`; F the attacker in front): a cut head on a dead headshot (decap) hides the head's objects (`+0xDD4`, `+0xE5C`, `+0xEF0`: none on the campaign's zombies). Then, without `+0xE78`, on the enemy puppet: a kick (type `0x8020`) `0x80025`; on a ladder `0x80025` / `0x80026`; else no weapon type: dead `0x100011` / `0x100013`; an explosion `0x100019` / `0x10001A`; alive with a push (9): `0x8002A` / `0x8002B` (type `0x8004`), `0x80028` / `0x80029` (`0x8002`), `0x8002A` (`0x8008`), `0x80028` (`0x8010`), else **`0x80025` / `0x80026`**; alive with a melee weapon: **`0x8002E` / `0x80045`** (armour standing with its hat on: `0x80052` / `0x80053`); a dead jammer nothing; otherwise **the hit map** (puppet `0x100CEEF0`: `+0x94C`, the global `0x10273EF0` that the puppet's generic actions' fill `0x100872F0` writes, 90 keys {level, back, bone, dead, fall}: for each bone the light, medium and heavy hits front and back `0x80001`…`0x80024`, the falls 2 / 3 `0x80031`…`0x80042`, the legs' falls 1 `0x80046`…`0x80051`, and the deaths light and heavy front and back `0x100001`…`0x100018`; `0x80000` without a key). With `+0xE78`: dead `0x100020`, else `0x80043` / `0x80030` by the level. The sounds (the zombie's kit): a headshot **`0x53`** (alive, melee: `Wea_Imp_Bat_Zmb_Alive`) or `0x50` (`Wea_Imp_Bat_Zmb_Dead_Body`) with switch 0 the weapon's family (melee 2); armour `0x19` / `0x1A`; decap `0x51`; dead `0x28` (a burn `0x2C`); pushed `0x33` with switch 8 the attacker's weapon in use; alive `0x14` (`0x18`).

The generics resolve in the puppet's category ([zombies.md](zombies.md) 7.4): `0x8002E` is 106–109 `HIT_Melee_Front_Combo_01` (and variations) standing, 111 `Combo_02` in 34, 112 `Combo_03` (113 its water variant) in 35, 114 `Combo_04` crawling (4); their list 1007 signals set the stance: `Combo_01` 34 → 0, `Combo_02` 35 → 0, `Combo_03` and `Combo_04` 4 (**the zombie crawls**). Every hit's magic box throws the body back (`Combo_01` 2.70 m, `HIT_KICK_FRONT_HEAVY` 2.99 m, its variation 2.49 m).

**Knock-down and getting up.** A knock-down plays a death animation (the hit map's dead key: `DEATH_*`, or 150 crawling) and lays the body down (category 2, a random lying child); the hit behaviour ends with the animation, the brain finds it not upright and starts **behaviour `0x31`** ([zombies.md](zombies.md) 4.4, state `0x10`), whose enter (`0x10263520`) turns the idle generic into the get-up: the lying pose of the ragdoll's body 5 (`0x100CEF30` → `0x10276320`: its matrix's rows' z against ±0.707 (`0x3F34FDF4`): X up 0x17, Y down 0x12 (front), Y up 0x13 (back), else Z's sign 0x15 / 0x14, else 2), generic 0 there (1 crawling): `LYING_{FRONT,BACK,LEFT,RIGHT}_TO_STANDUP` (421–426), whose list 1007 runs 28 → 7 → 0. The brain carries on once it's upright.

**The ragdoll.** The traced switch to the ragdoll is the hit enter's fall (`0x102612E9`): on a knock-down or a death (or a leg hit without a fall) with a ragdoll allowed, `+0x283` and `+0x284` set, the effector command **`0x32`** at the hit and **`0x33`** with 0.9 × the death action's length (`0x10276080` → the ragdoll's MOTION component, index 1, `Fixed_Part_skeleton.mtn`, physics vt+`0x2C` → the entity's vt+`0x48`: the `.mtn`'s effectors 50, the limbs powered toward the animation, and 51, limp; the float is 51's timer, which also fires at the first contact of a thigh, the spine, the head or an upper arm: [../formats/motion.md](../formats/motion.md) 5.2), the body laid down; and the actions' list 3000 signals (`0x10271420`: `DEATH_Front_Heavy_Head_var1` / `_var2` send 50 and 51 at 0.033 s, the get-ups 52; 0x3C, 0x33 and 0x35 lay the body down), behaviour 9's `0x35` and the finishing blow's kill (6). Commands 0x32 / 0x34 / 0x36 / 0x3D clear `+0x285`, 0x33 / 0x35 / 0x3C / 0x3E set it (list 1007 is ignored while it's set).

### 5.4 The push between zombies (the domino) [V]

A zombie thrown back by a shove staggers the zombie it runs into, and that one the next. Nothing in the hit itself does it: the push reactions' animations carry a window, signal list **5005**, and while a zombie plays one it pushes the bodies it overlaps.

- **The window.** The zombie puppet's signal pass (vt+`0x54`, `0x10086420`, after the Puppet's `0x10271420`) sets its pushed id (`+0xA64`) to −1 and, with `m_needToUsedPushedAnim` (`+0xA49`, 1 in `Fixed_Part_Puppet_AI.reflx`), to the id of the last list-5005 signal live. In the zombie kit: the kicks' heavy reactions 101–104 (`HIT_KICK_FRONT_HEAVY` / `_BACK_HEAVY` and their variations: id **1** for their first 0.3–0.47 s, then id 0 to 0.73–1.07 s), the medium ones 97–100 (`HIT_KICK_FRONT_MED` / `_BACK_MED`: id 0, 0.37–0.97 s), two of the hit map's reactions (36 `HIT_Front_Medium_Spine_var3`: id 1 then 0; 77 `HIT_Back_Medium_Spine_var2`: id 0), `CRUNCH` (431) and `GRAB_ESCAPE` (563). The light kicks (93–96) and the melee combo's reactions (106–114) have none: a bat hit doesn't push the zombie behind.
- **The push** (`0x100953D0`, from the actor's update `0x10094AC0` after its callbacks, with the pushed id read at the update's start; −1 forgets the pushed list `+0xE64`): the puppet's soft collision zone (vt+`0xE0` → `+4`, 6.5 in [zombies.md](zombies.md)) overlapped against the zones of class `0x13` and ID 11 (`SCR_AddFilter`, `ZDE_OverlapSnPBvBvGetAllMdf`, at most 16); each zone with custom bit 4 (a zombie's body) and without bit 8 (the death's), whose object isn't in the list yet: the direction to it from the puppet's position, the object added to the list, and a paf (`0x10010780`) to its rank-0 modifier: **`0x8002`** when the id is 1 and the pusher's velocity (vt+`0x70`) along the direction is above 0.9 m/s, else **`0x8004`**; damage 1, no impulse, from the pusher, at its position, weapon type 9, one empty record. The player's zone (bit 2) is never pushed; a frozen, finishing or dead zombie's zone is out of the world (its soft collision off) or has bit 8.
- **The neighbour** (its receiver `0x10097F20`): while its own puppet is in a push window (`+0xA64` ≥ 0) it drops a paf with the `0x8002` or `0x8004` bits, so two zombies don't push each other back and forth. Otherwise the push is a hit (5.3): damage 1, behaviour 7 standing, and its reaction (vt+`0x140`, weapon type 9): `0x8002` → `0x80028` from the front / `0x80029` from behind (97 / 99 `HIT_KICK_*_MED` and their variations), `0x8004` → `0x8002A` / `0x8002B` (93 / 95 `HIT_KICK_*` light); on a ladder `0x80025` + back. A zombie in a category without those generics (a crawler, a lying one) takes the hit without an animation.
- **The chain.** The neighbour's medium reaction has its own id-0 window, so it pushes the next one with `0x8004`, whose light reaction has none: a shove staggers at most three zombies in a row (the shoved one heavy, the second medium when the first came at it fast enough, the third light). Each pusher pushes each body once per window.

### 5.5 A hit by the zombie's state [V]

The hit behaviour (`0x10254630`) reads two things only: the puppet's category (vt+`0x94(0)`, the tree's `0x102720B0`) and its action's custom flag 8 (vt+`0x118`). A sleeper's poses (`SLEEPING_FRONT` 390, `_LEFT` 398, `_RIGHT` 402: custom flags `0x8820`) have no flag 8 and category 6 isn't one of 7, 2 or 3, so **a sleeper is hit as a standing zombie**. Every hit type of 5.3 (the bat's `0x100032`, the boots' `0x8000`, a gun's `0x101`…) goes the same way:

| The zombie | Category | Behaviour | What happens |
|---|---|---|---|
| standing, chasing, attacking, staggered; the melee combo's 34, 35, 37 | 0's children, 27…, 34, 35, 37 | **7** | its reaction (5.3: a shove `0x80025` / `0x80026` `HIT_KICK_*`, a bat `0x8002E` / `0x80045`, a gun the hit map by level, bone and side), thrown back by its magic box; a knock-down or a killing hit lays it down and, with the gate, starts the ragdoll (`0x32`, `0x33`) |
| crawling | 4 | **7** | the crawl's reactions (`Combo_04` 114, the hit map's crawl keys); its death or knock-down `DEATH_CRAWL` (150) with the same ragdoll switch |
| sleeping | 6 (8, 9, 14–17, 41, 43) | **7** | the reaction resolved in the sleeping category (the shove's `0x80025` and the bat's `0x8002E` both play `SLEEPING_FRONT_HIT`, 391), no ragdoll; the hit's enter makes it omniscient (vt+`0x150(1, −1)`), and its receiver keeps a player attacker (`+0x410`, 5.3); when the reaction ends the brain finds it not upright and it gets up (`0x31`: `SLEEPING_FRONT_TO_STANDUP`, 392, in its own category since it isn't lying, 2) |
| lying after a knock-down, getting up (`0x31`: 2's children, then 28 and 7 under the get-up's list 1007), ragdolled | 2, 7 | **9** while the gate (`0x10276530`) lets a ragdoll run, else **8** | 9: the action frozen, the body limp at once (`0x35`), the paf's impulse on the hit body through its centre (5.3); 8: the damage and the sound only |
| dead | 2's children | **9**, else 8 | a dead body whose death went limp has its `+0x284` set (the hit's fall, or the scripted bodies' `0x35(0.1)`), so the cap doesn't stop it (one whose death played without a ragdoll waits for the cap): shoved, it's kicked limp across the floor; its death (behaviour 2) runs on alongside |

So **a shove ragdolls only a zombie that is already down** (lying, getting up, dead): a standing, crawling or sleeping one plays its reaction. And **the shove reaches only what rises 0.43 m above the floor**: its capsule (4.3) starts 1.14 m up and, pitched down by at most 0.4 rad, ends its 1.41 m with its lowest point 0.43 m above the floor, so a body lying flat is out of its reach with the view level, and looking down it meets only the parts that stick up within 1.4 m (an arm, a body on its side) [V: `0x100676F0`; the headless mode].

- A subway dead body (`zombie_shove_dead`: `LD_Spawner_Dead_01($DAD)_5`, the player 1.1 m away looking down 1.35 rad): the shove's sweep meets its arm (part 7, its body 0.33 m above the floor) at 2.783 s: paf `0x8000`, impulse 65, behaviour 9 alongside its death (2), `0x35`, and the body slides about 1.2 m in half a second. The same shove with the view level sweeps over it. (Since the textile sets' picks, [zombies.md](zombies.md) 7.7, the case takes `--local-second 11`, whose dead body lies where the shove meets it at the same 2.783 s; with 4 the body is another outfit and the sweep misses it.)
- A zombie lying after a knock-down (`zombie_shove_lying`: the combo's knock-down at 4.82 s, lying pose 20): the player walking up is stopped 1.05 m from its object by the soft collision ([zombies.md](zombies.md) 6.5); looking down 0.41 rad the shove's sweeps (5.70–5.77 s) find nothing.
- A sleeper (`zombie_sleeper_shove`, `zombie_sleeper_bat`: the Palace's `SPW_Zombi_GSalle_Sleeper`, category 8, the player 6.55 m away so it sleeps on; the pafs from the player by `--zpaf`): behaviour 7, `SLEEPING_FRONT_HIT` (391) from 1.017 s, omniscient; 0.83 s later the get-up (392). The shove does no damage; the bat's 65 (its head, a headshot without multiplier) leaves 285.
- A sleeper getting up (`zombie_sleeper_bat_getup`: the player walks up, which wakes it at once within 2 m ([zombies.md](zombies.md) 4.4), and swings): the bat's hit at 1.817 s finds it in category 28 (`SLEEPING_FRONT_TO_STANDUP`'s crouch): behaviour 9, `0x35`, the bat's impulse 20; at rest it gets up again (`0x31`, `LYING_BACK_TO_STANDUP` 422, `0x34` at 2.967 s).

## 6. The finishing blow [V]

A zombie that is down (lying, crawling, crouched, sleeping: not standing) and alive offers the player a finishing blow: hold the left mouse (action 22) for 0.3 s within 3 m of its head. The player's body is pulled onto the zombie's head through the finishing action, the zombie freezes (and plays its own reaction when it has one), the head is smashed a third of the way in, and the blow's end kills the zombie.

**The callback.** `BunnyActor::m_finishHimCallback` (`+0x660`, an `InteractiveCallback`, template type 6; `Zombie_Actor.reflx`): `m_Button` 3 (action 22, the left mouse; the additional button 2 has no action), `m_Press` 1 (a hold) for `m_InteractionDuration` 0.3 s, `m_Range` 3, `m_Angle` 270 (the cone round the zombie's sight), `m_AllowedAngle` 60, `m_PositionGlobal` (0, 0, 0.5), `m_Reach_Position`, the line of sight checked, `m_AnimToPlay` `0x1000003`. The reset (`0x1009B940`) gives it the actor's modifier and object (`0x1015E270`), resets it (vt+`0x10`) and hooks five delegates (this and a method each):

| Slot | Method | What |
|---|---|---|
| `+0x168` (vt+`0xC0`, `0x1015DB00`: anded with the base's) | `0x10095720` | the player's actor not in a crouch area's interaction (vt+`0x134`) and within 0.5 m of the zombie in height |
| `+0x178` (vt+`0xF0`, `0x1015E210`: the manager's last test) | `0x10097AE0` | a ray (query mask `0x800`, world 0, one hit) from the zombie's position 0.5 m up along the difference to the player's actor's position hits nothing |
| `+0x188` (vt+`0xC4`, the begin) | `0x10098AD0` | the brain frozen (its `0x10096320`: the handle's behaviour killed, event 9: state 8, behaviour `0x59`), the puppet's soft collision off (`0x10012C80(0)`) |
| `+0x198` (vt+`0xC8`, the use) | `0x10099080` | with the generic `0x1000003` in its category (`0x1025BCF0`: 439 `Interaction_FinishHim` in categories 0, 4, 7, 18 and 28, 115 in 37), behaviour `0x3E` plays it once (`0x10092E90`, `0x10091DB0(0x1000003, 0, 1, −1)`), started directly |
| `+0x1A8` (vt+`0xCC`, `0x1015E3E0`: the end, then the base's clears) | `0x100991A0` | the kill (below) |

**Its offer**, each frame in the eye-point update (`0x1009A930`, before the Entity's update; the callback's own update `0x1015D790` after it): its base direction the zombie's sight, its base point the eye (the head) 0.2 m up, its point's height 0; enabled when the puppet isn't in category 0 or 3 (or it's a stuck zombie under a shutter, `+0xE78` with `+0xE74` 2: [zombie_types.md](zombie_types.md) 10), the zombie is alive (health above 0, or vt+`0x180`: reviving on its head's health), its head is on (`CharacterVFX`'s cut set, `0x10266D00`), the callback isn't in use, its death isn't over (vt+`0x18C`: `m_DeathDuration` within the time since the death), `+0xE8B` and `+0xD2E` are clear, it wears no helmet (`m_Armored` bit 0), and a ray 0.5 m down from its `Head` bone (1 m during action `0x71`; the puppet's object ignored) hits: the base point is then the hit 0.2 m up, so the template's point is 0.7 m above the floor under the head. The loot's callback (`+0xE5C`, the object's `rabbids::AI_InteractiveObjectCallback`) can hold it back while in use. A crawler's head rides close to 0.5 m: its offer comes and goes from frame to frame.

**The offer by state** [V: the trace above; the headless mode's `--melee`'s lines at each change of the zombie's action, category, behaviours or offer]: nothing but the category and the head's ray decides, frame by frame, so the offer lasts as long as the head stays within 0.5 m of the floor under it:

- standing (0's children) or on a ladder (3), dead, or with its head cut: never.
- crawling (4): the head rides at about 0.5 m, on and off from one frame to the next (`zombie_finish_offer`: the crawler from 4.467 s, on at 4.483, off at 4.500, on at 4.517 s).
- knocked down: from the knock-down's frame for as long as it lies (`zombie_finish_offer`: 4.817 s); off while the blow is in use (5.167 s, the player's `0x53` from 5.150 s).
- getting up (`zombie_finish_offer_getup`): on from the knock-down at 10.667 s, through the lying (limp from `0x33`) and into `LYING_FRONT_TO_STANDUP` (421, behaviour `0x31` from 12.367 s, `0x34` at 12.517 s); off at 13.917 s, when the head has risen past 0.5 m, 1.55 s into the get-up, while its category is still 18 (7 from 14.0 s, standing 11 from 15.233 s).
- sleeping (`zombie_sleeper_walk`: the Palace's `SPW_Zombi_GSalle_Sleeper`, category 8): on from 0.233 s while it sleeps; the player walking up wakes it within 2 m at 0.417 s, and its `SLEEPING_FRONT_TO_STANDUP` (392) keeps the offer for its first 0.48 s (to 0.900 s), then never (to 0.933 s until 2026-10-07, when the offer's head-to-floor ray still met the collision meshes: deviations.md T8; the second window, 1.450–1.533 s, these lines had is gone since the head's look-at, zombies.md 7.6).

The hold counts only the frames the callback is offered and selected (the template takes input while selected, `0x101614C0`; a frame off doesn't reset it), so on a crawler the 0.3 s add up across its head's dips, and on a get-up the hold has to be under way when it starts: a waking sleeper's offer lasts 0.52 s, a knocked-down zombie's get-up 1.55 s. The ragdoll changes none of the tests: the `Head` bone is read after MOTION's write-back (a limp body's head is its ragdoll's), the head's ray leaves out the zombie's puppet object (its MOTION bodies are that object's), and the zombie's shapes don't answer the last test's mask `0x800` nor the manager's line of sight's mask 1 ([../formats/motion.md](../formats/motion.md) 3.1).

**The player's side.** The interactive objects' manager selects it like any template; with it selected, a press of the left mouse only shoves (or swings) when it's quick (`m_Footkick_MaxInputTimeWhenInteraction`, `m_Shoot_MaxInputTimeWhenInteraction`), and a 0.3 s hold uses it: `StartInteraction` (`0x100E0190`) type 6 starts **behaviour `0x53`** (vtable `0x1031AC84`, `0x18` bytes, `0x100D87F0` / `0x100E2770`: the template `+0xC`, its object's reference `+8`; prio 5, channels `0x13`, blocked `0x32`).

```
enter (0x100F7A40), with the template's object there:
    interactions allowed by m_CanUseInteractiveTemp (+0xF60); the view mode 2 (0.2 s)
    the template used (vt+0xC8: the zombie's use); its generic 0x1000003 played (32 FinishHim)
    the soft collision's excluded bits 6; the actor follows the puppet (+0x1A4 = 2)
update (0x100FF360): aborted once the template's gone from the manager (0x102B5260)
    the actor's vt+0x78(1), the template's refresh (vt+0xBC)
    anchor = the zombie puppet's head matrix (vt+0xF4 = 0x1008D5A0: the Head bone after the physics)
             brought onto the zombie object's ground (into its frame, 0x100246B0; z dropped; back)
    time = (the action's the wanted one and not waiting for its request) ? ratio × length : 0
    B = SnapBox1 at that time in the action (ACT_ActionItemBonePosGet 2698, item 0) · the body's matrix P
    R = P · B⁻¹ (0x1005F560)
    B turned about P's position, about Z, by the signed angle from B's horizontal offset to the
      anchor's (0x10300540, 0x102FF610), then put on the anchor;  T = R · B
    k = min(1, 3.33 × ratio)²
    the position: P's lerped toward T's by max(6 dt, k) (within 0..1); the rotation slerped by
      max(8 dt, k) (0x102FEFB0)
    moved at all: for each of the first three DYN spheres that are there and on, a ray (mask 0x1002,
      world 0, context 2, the puppet's un-collided objects ignored) from its centre now to its
      centre at T, lengthened by its size; the move cut to the nearest hit's distance / the ray's
      length (0 within the size)
    the body placed (vt+0xD8): T's position, its Y the sight and the look, its Z the up
    the zombie not playing 0x1000003 (+0x21C), alive, and k = 1: its puppet's vt+0x5C(1), every frame
    the generic played again when it changed; done once it isn't waiting and has played (0x1025BEE0,
      0x1025BEA0)
exit (0x100F96D0): the follow off; the template's use over (vt+0xCC: the kill); interactions allowed;
    the view mode back; the soft collision's bits cleared
```

The zombie puppet's vt+`0x5C(1)` (`0x100861D0`) is the head smash: the pad's rumble, `CUT(Head)` and `0x10267630` (`m_FinishHim_SFXTemplate` on `Neck`, once: its `+0x1BB`) ([gore.md](gore.md) 4.2). A zombie that plays its own `Interaction_FinishHim` (439) smashes through that action's list-5000 signal 1; the player's behaviour does it only for the others (a lying zombie in any pose but 18: from ratio 0.3 to the end, each frame).

**The zombie's side.** The brain's state 8 (`0x100B7BA0`) starts **behaviour `0x59`** resumable (vtable `0x10324200`, `0x14` bytes; prio 5, channels `0x12`, blocked `0x12`): its enter (`0x100916B0`) keeps the action's speed (at least 0.01), its update (`0x100919D0`) slows the current action to 0.01 over 0.1 s and never ends, its exit (`0x10091760`) puts the speed back. Behaviour `0x3E` (vtable `0x103241CC`, `0x1C` bytes; prio 5, channels 0, blocked 2) is the play-action base with its exit (`0x1000E720`). **The kill** (`0x100991A0`, the blow's end, done or aborted): the head smashed when it's still on; `+0x2C4` cleared (vt+`0x180` off); with a player (`0x102DB610`), a paf of type **`0x800000`** (it kills outright, `0x1025FDE0`) from the first player's actor, direction (0, 0, −1), the zombie's health as its damage, no impulse, at the puppet's position, weapon type 9, one empty record (`0x1001D380(0)`), handed to behaviour 9 (`0x10262730(paf, 0)`: not animated) started directly; then the brain's release (`0x100990E0`: the handle's behaviour killed, event `0x12`: the active state). The dead zombie then takes its death behaviour 2 and stays where it lies.

## 7. The player's health

### 7.1 Values [V]

- `+0x1B4` is **`rabbids::Actor::m_Health`** (registration `0x10256C30`; `+0x1B8` `m_HeadHealth`, `+0x1BC` `m_UseHeadHealth`), `+0x2C0` its maximum (`+0x2BC` the head's), not a reflected field. Corrections for [../player.md](../player.md), Heartbeat.
- The player's init (vt+`0x14` `0x100E72C0`): max = `m_HealthMax_Story` (`+0x37C`; `m_HealthMax_RTS` in the RTS mode): **100** in `PC_Actor.reflx` (class 200); health = max.
- Set health (vt+`0xE0` `0x10255280` for players): not below the current value in a protected state (`0x101242B0`) [I], at least 1 with a global flag (`[DAT_10379E8C]+0x106C`, a cheat [I]), the hurt feedback (`0x102558A0`), never below 0.
- Dead (PA vt+`0x114` `0x100E2810`): health 0. The Actor update then starts behaviour 2 (death).
- `PA+0xE64` (set to 0.5 s by the swing and the push, counted down in `0x100DB340`) is **never read** [V by absence]. What keeps zombies off during those moves is `PA+0xE4F`, written every update from signal list 6002 (`0x1772`) by the human puppets' signals (`0x10071D10`): authored on the pushes (`FPS_FGH_*_Push`, 0.2 s, 0.3 s long), the melee swings' loose strikes, the weapons' `Select_Out` and the throwables' shot, it makes `0x100DCF70` false, so no zombie **starts** an attack then ([zombies.md](zombies.md) 4.4, Who may attack the player); a punch already in flight is not stopped.

### 7.2 What hurts the player [V]

| Source | Damage | Path |
|---|---|---|
| A zombie's punch | `m_DamageFirstattack_Punch` **20** × 0.625 (Easy) / × 1.5 (Survivor; class 1.375) | the punch behaviour `0x4E`'s hit, paf type `0x1008001` |
| A zombie's bite | the grab-bite (behaviour `0x39`, `0x100A3440`): 0 when lethal (unprotected: the usual case), else health − `m_DamageFirstattack` **110**; `0x100A4570` (called by `0x100A39F0` and `0x100A3C50`, the other grabs' code [I: which class]) takes health − 110 without a lethal case | [zombies.md](zombies.md) 4.4 |
| A fall | `Collision_GroundPaf.crv`: 0 below 3.75 m, 25 at 4, 75 at 5, ≥ 100 at 6 m | `0x100E77D0` ([../player.md](../player.md)) |

PA vt+`0x160` (`0x100E16D0`): unless the type is ignored or the actor's puppet (vt+`0x94(0)`, either person's) takes no pafs (`0x10273FC0`), alive → behaviour **8** (first person; **7** with a third-person puppet, its puppet's vt+`0x94(2)`: vtable `0x1031A800`, the table's `0x1000D890`, prio 5 on channels `0x14` blocked `0x14`, its enter the player's hit enter itself, so the reaction plays on that puppet; mirrored, `behaviour_player_hit_third.h`, and its start aborts a running interaction, a loot's kneel included, [loot.md](loot.md) 4; `0x57` for types `0x8020` / `0x1000`: the same enter with the reaction played, then a knock-back along the paf's flat direction at `m_Hit_MoveAnim` (`Paf_MoveAnim.crv`, 16.9 m/s falling to 0 over 0.5 s), mirrored with [zombie_types.md](zombie_types.md)'s package 4) with the paf (`0x100E26C0`), started directly; a hit indicator (`0x100DF6C0`, 2 s); the hit screen (`m_HitScreen_Duration` 2 s); a camera shake by direction (`0x100E31B0`: 2 from the front, 1 from behind, 3 / 4 the sides). Behaviour 8's enter (`0x100F7450`, vtable `0x1031A834`) clears the reaction's animation flag (`+0x7D`) and runs the player's hit enter (`0x100F7240`, shared with the third-person 7): the damage applied (`0x1025FDE0`); alive: the reaction PA vt+`0x140` (`0x100DF5C0`: generic **`0x80000` → 80 `Weapon_Hit`**, 1 s), played only with `+0x7D`, so **not in first person** (correction: the generic is picked but never played); the voice: 30 `ONO_ISHIT_GEN` (29 explosions, 39 burns, 40 blinding) with the effects kit's item 30 (78 for a fall's type `0x400000`), or 35 `ONO_DIE` when it killed.

### 7.3 The heartbeat

With health and its maximum in place, the heartbeat of [../player.md](../player.md) (Heartbeat: below 20 % of the maximum, item 34 and its scene mix) runs as traced. It starts **at 20** health already: `0x100DB340` tests `0.2 ≤ health × (1 / max)` in floats, and 20 × (1 / 100) rounds to the float just below 0.2 (the exact product falls on the midpoint and rounds to even) [V code; the engine gives the same].

## 8. Sounds and effects [V names; the effects' path I]

- **Swing**: `PC_Weapon.snk` 82 `Wea_Mel_Bat_MoveX_Strike` (the animation's signal), 80 `_Hold`, 81 `_Release`; 84 `Wea_Imp_Bat_Zmb_Gen_Head_Explo` in the combo finish.
- **Voice** (kit 1): 46 `ONO_EFF_PUSHBACK`, 47 `ONO_EFF_KICKBAT`, 48 `ONO_EFF_PRE_KICKBAT`, 45 `ONO_FINISHINGM`, 30 `ONO_ISHIT_GEN`, 31 `ONO_ISBITTEN`, 35 `ONO_DIE`, 54 `ONO_ISGRAB`, 55–57 the struggle.
- **Effects**: `VFX_Blood_Zombies_CricketBat`, `VFX_Impact_CricketBat_{Concrete,Glass,Metal,Mud,Water,Wood}`, the bat puppet's particles (`CricketBat_{Heavy,Light}_{Hand,Weapon}_1.pam`), chosen through `rabbids::SFXManager` (`m_MeleeSFX`) and the zombie's `CharacterVFX::m_Hit_SFXTemplates`. The zombie's hit calls them through its puppet's `m_CharacterVFX` (`+0x5D4`): `0x10267A00` (the hit effect, [gore.md](gore.md) 3.2: the weapon type's blood templates, a burn's and an armour's, the hole `0x10267F70` (`MATANIM_AddHole`, empty on PC), and the wound handed to the `Shape_Manager` by `0x10271400` (channel `0xF` for a heavy hit)), `0x102657C0` (a ray 5 m behind the hit for the blood decal on the wall), the dismemberment (`0x102663C0`: the cut bones' set `+0x2D0`, the limb objects), the hat (`0x1008CA20`), the head's blow (the zombie puppet's vt+`0x5C`, `0x100861D0`: the head cut and `0x10267630`), and the player's blood (`0x100DC660`, [gore.md](gore.md) 8.1, made since gore package 4). Blood and gore are their own stage ([gore.md](gore.md); its `CharacterVFX` replaces the hooks one for one): the engine records the calls (the headless mode's `--melee`'s `effects` lines) and keeps the cut bones' set.
- **The noise**: each swing emits a 10 m, 2 s hearing stimulus ([zombies.md](zombies.md) 5.8).

## 9. Implementation

[V] The melee weapon machine, bat swings, shove sweeps, damage queues, reactions,
finishing blows and player death are implemented. The matching code is in
`rabbids/weapons/weapon_entity_hand_to_hand*.cpp`, `rabbids/behaviours/`,
`rabbids/bunny/` and the player's controller. §§2–8 contain the behavior and
binary addresses; [gore.md](gore.md) covers the effects and ragdoll transitions,
[inventory.md](inventory.md) the pickups, and [flow/death.md](flow/death.md) rebirth.
Remaining host differences are in [../deviations.md](../deviations.md).

## 10. Checks

The `melee_`, `zombie_fight`, `zombie_shove`, `zombie_finish_blow` and
`bat_blood_on_cam` cases cover combat and feedback. `tools/check_shove.py`
checks the traced hit acceptance path, including armed/unarmed controls,
multiple targets and the low-frame-rate shove-window regression (§4.3.1).

## 11. Retail checks

The controls are traced and confirmed: left click alone shoves; holding right mouse
and clicking left swings the melee weapon (`0x100F1FD9`..`0x100F2083`).
The key tests `0x10001840` / `0x10001960` take the key slot (-1 unbound) and the pad's mask and
report "just pressed" / "just released" only while the game's window is the active one (traced;
`PlayerManager::actionKeyChanged`, `zd_WindowActive`). The capsule setter's argument order is
traced (2026-11-12): `0x645D20` keeps axis, radius, half-length, centre, direction, length;
`0x733F00` / `0x732260` copy them into the library's descriptor, whose sweep `0x87D810` scales the
axis by the half-length and adds the radius to each half-extent; the callers' order is the
setter's.
The old body-part-index question is resolved there: kind is the object's MTN rank
(`0x72DE40` → `0x7510C0`), part is its body index (`0x725990`).

Animation-dependent checks remain:

- Shoving a flat corpse from about a metre away: the capsule ends 0.43 m above
  the floor, so the kick misses unless a body part protrudes into it.
- Hitting a sleeper: compare `SLEEPING_FRONT_HIT` followed by
  `SLEEPING_FRONT_TO_STANDUP` against retail.
- Compare finishing-blow prompt timing while a sleeper or knocked-down zombie
  gets up; the head-height and stance-category gates are specified in §6.

## 12. Equip transitions

The following equip-transition correction is shared by melee, firearms and throwables.

### Nothing in hand (2026-11-09)

[V DLL] The take-out (`0x100E6170`) asks for the kit merge whatever the new weapon in use is. With
none, the first-person merge (`0x10074960`) takes the kit of the first-person fixed part
(`0x100DF670`, `Player_Fixed_Part_First.obj`) over actions 20–100, so `Weapon_TakeOut` and the
waits that follow are the unarmed `W00` ones. Only M14's confiscation leaves the campaign's player
with nothing in hand ([inventory.md](inventory.md) 13); `circus_arms` checks it.

### Immediate aim during equip (2026-10-20)

[V DLL] Weapon-switch update `0x10104290` ends the switch once aim is requested during
`Weapon_TakeOut` (action 30). Its stop `0x100F8F40` starts aim behaviour 0x32 in mode 0.
Aim enter `0x100F6AD0` requests action 51 (`TakeOutToAim`) and retains the take-out ratio.
Update `0x100FA8F0` increments its blend by `dt * 3`, capped at 1, and calls the active
puppet's vt+0x13C twice: action 51, variable 0 = `1-blend`, variable 1 = `blend`.
`0x10273630` resolves the action and sets the variables on item 0's tree only when that
action is playing and the variables exist.

**Fixed:** the native behaviour calculated the blend but omitted those two virtual calls.
The shipped action retained its default weights `1/0`, leaving the equip branch looping.
It now calls the existing `Puppet::actionVariableSet` for both weights, on puppet kind 0,
as the DLL does. No input delay, extra animation, or weapon-specific gate is added.

[V data/run] The Browning's action 51 contains the take-out and aim branches
([firearms.md](firearms.md) 8). Before the fix its tree was still `1/0` and action 51 at
frame 300. After the fix, sampled weights progress through `0.6/0.4` and `0.1/0.9` and
settle in held-aim action 42. `tools/check_equip_aim.py` (`player_equip_aim`) checks
immediate aim with the pistol, cricket bat, AK47, grenade, molotov, flare and mine:
all seven exercise action 51, blend both branches, then remain in held aim rather than
restarting equip. Scratch save/config folders isolate each run.

Targeted regressions against `636d1cb0`: `player_wheel_sound` identical (120 lines),
`pistol_body` identical (168 lines), `player_bat_swing` identical (265 lines). The new
check changes from a missing-blend assertion failure to seven passing cases. No full suite.
