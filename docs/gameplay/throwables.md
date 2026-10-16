# Throwables, fire and explosives

[V] PC DLL, EXE and data verification, 2026-10-15. The five roadmap pieces are separate: item handling and flight; flare; grenade; molotov/fire; explosive props. **Item handling, dry-land flight, the flare, grenade and mines are implemented**, with their remaining boundaries below. Fire and chain reactions still need the later pieces' verification. Mines and their test/integration boundaries are in §7. Explosive props are deferred out of the current Codex scope.

## 1. Disposable weapons and their hands

All three campaign items use **`rabbids::Weapon_Entity_Disposable`**, hash `23E69C3E`, size `0x6E0`, registration `0x1006B6E0`, constructor `0x1006B690`, vtable `0x10321778`. This class was absent from the registry; treating its resource as a base weapon did not implement its overrides. The inventory's capacity lookup and the developer `--give` path also excluded its class hash.

| Item | Type | Entity object / reflection | First-person puppet object | Projectile object |
|---|---|---|---|---|
| Grenade | `0x51` (81) | `5AD04077` / `5AD0407B` | `5AD0407E` | `5AD0298F` |
| Molotov | `0x52` (82) | `5AD04089` / `5AD0408A` | `5AD04084` | `5AD04026` |
| Flare | `0x55` (85) | `5AD04475` / `5AD04476` | `5AD04485` (`WPN_FlareGun_PuppetFirst`) | `5AD04492` |

Class defaults: `46D02624`. Each weapon has capacity 1 and `m_SignalAnimation_HaveShootSignal = 1`. The three extra reflected fields are:

- `+0x6C0`, `m_Throwing_Direction_OffsetForAiming`: `(0,0,0.25)` for all three.
- `+0x6CC`, `m_Throwing_LinearSpeedForVelocity`: grenade/molotov 18.5, flare 19.
- `+0x6D0`, `m_Throwing_SpeedCoefMul_FromOpeningAngle`: curve `5AD04103` for all three.

The existing weapon-context swap (`0x10059200`, `0x10053960` / `0x10057440`) chooses the supplied first/third-person puppets and the holder's animation kit; no replacement hand poses are authored here.

| DLL body | Mirrored operation |
|---|---|
| `0x1006B640` | Base init; create the weapon puppet's idle effects (`0x1005D080`), initially hidden (`0x1005EF30`). |
| `0x1006B3A0` | Base arming; show idle effects and the main weapon puppet. |
| `0x1006B300` | Base shot; hide the spent hand-held object and its idle effects. |
| `0x1006B4C0` | Base ready update; an unlimited clip's rendered puppet shows its idle effects. The versus/network unlimited path remains outside campaign (T18). |
| `0x1006B530` | Before base shooting-enter, compute the signed angle between aim Y (the view's sight) and the **sight** (vt+`0x2C`) of the owner's puppet's object, about aim X (`0x10300540`): the view's pitch. Sample the speed curve at the negative angle in degrees (up positive); multiply by linear speed (section 8). |
| `0x1006B3F0` | Weapon vt+`0x124`: normalize the last shot direction plus the world-space direction offset, then multiply by that speed. The base weapon's `0x100538F0` returns zero. |

`Weapon_Puppet::m_VFX_Idle` is an array of `Weapon_ObjectLink`s. `0x1005D080` duplicates a link only when its template exists, its instance does not, and its pivot offset is nonzero; it places the effect at puppet position + offset, parents it, and enables render/apply. `0x1005EF30` toggles visibility. The molotov's first-person link is `580097E1` (`VFX_Fire_Generic_MolotovOnFire`) at `(0,0,0.24)`; grenade and flare have empty lists. The held wick flame is visible in `throwable_molotov_hand`. The molotov/flare aim animation draws the throwing arm back, outside the first-person view; the idle pose shows the held object.

The init also clears weapon byte `+0x692`; the base constructor/reset/init write it, but the DLL instruction scan found no reads. It is not represented by a new host flag.

## 2. Input, release and inventory

The PC controller's existing aim/shoot path (`0x100F1A90`, weapon tests `0x100EC270`) drives these weapons: RMB aims; LMB starts the throw. **Release of the projectile is an animation signal, not release of LMB.** No separate charge mechanic or preview arc was added: the traced controller/behaviour path does not request one. The projectile's trajectory-curve method (`0x1004A430`) is not evidence of a PC HUD arc by itself.

`0x1025E4C0` starts the player's selected throw action (40 for these items); grenade first requests action `0x13`. `0x1025E900` waits for `0x1025BE60` → `0x100F5080`: signal list **1011 (`0x3F3`), id 0**. This signal wait was missing. On it the actor shoots through its normal weapon path, which consumes the inventory count and duplicates the projectile at the weapon's attachment bone (`0x10051F40`). The animation continues after the hand object is hidden.

At the animation's end `0x100E5060(type,count,forced)` replaces a spent item:

1. `0x101F9350(1)` clears its equipped disposable slot.
2. `0x101FA6B0` searches the bag for another of the same type, and uses it with `forced = false`.
3. The holster searches (`0x101FA530`, `0x101FA4A0`) return false in campaign: `m_NbHolster` stays zero ([inventory.md](inventory.md) 2.2). Then `0x101FA630` finds the bat, or `0x101FA670` the Browning.

The actor's `+0xDFC` records same-type replacement. `0x100E6890` skips the put-away animation for an empty throwable or this replacement. The interrupted throw's `0x1025E690` uses the forced replacement path and clears the weapon's `+0x5A8`. The base weapon's `0x100502C0`, `0x10052CC0`, `0x10059120` maintain that visibility flag and disable the spent puppet. The controller's no-reserve reload fallback (`0x100F3839` → `0x100EC270`) uses the fallback search without discarding an unspent item.

The existing wheel and quick-slot paths now reach the registered class. Each throwable occupies one capacity-1 stack. Tests give two single-item stacks rather than asking the tool to put two rounds in a capacity-1 weapon. Quick-slot assignment/use remains `0x101FA990` / `0x101F8B30`; `throwable_flare_quickslot` assigns backpack slot 3 to key 1, leaves the backpack, uses key 1, and throws it.

## 3. Flight and contacts

The projectiles are **`Projectile_SentFromHand`**, whose weapon-launch slot is the base **`0x10045260`**. It copies the weapon's vt+`0x124` velocity into projectile `+0x138`; our launch discarded that vector before this fix. The spitter's actor-launch overload remains `0x10045570`.

The existing MOTION path is shared, not replaced by a ballistic stand-in:

- `0x1004A1B0`: set the body's linear velocity, its angular velocity from normalized `(banking * m_AngularVelocity_AxePercentBanking - X) * m_AngularVelocity_Speed`, and exclude the owner's rank-1 ragdoll from collisions.
- `0x100498B0`: read MOTION contacts, apply the data's linear/angular damping after first contact, update impact/rolling sounds, and trigger the reaction: 0 first contact, 1 fuse timer, 2 squared speed at most 0.15. Gravity, collision response and sleep use the existing MOTION library and shipped `.mtn` data.
- Grenade data: reaction 1, timer 4 s, linear/angular damping 0.2. `throwable_grenade_repeat` records both flight paths, floor contacts, bounce and sleep, followed by the fuse response. Section 6 verifies its explosion.

**The inactive owner capsule [V]:** the first molotov flight probe hit `Casual_Third_H_M_Reg_TEST.obj` immediately after launch. The inactive third-person puppet still had a colliding MOTION body. EXE modifier vt+`0x9C` (`0x7503F0`) propagates apply changes through `0x7403F0` to the existing `0x729D10` active-body gate. That missing callback is now mirrored, including its owner flags, sleeper wake and activation-frame stamp ([../formats/motion.md](../formats/motion.md) 3). No extra owner collision exclusion was added. In `throwable_molotov_flight` the projectile now launches at frame 215, flies freely, and hits the floor at frame 245 rather than hitting the inactive capsule at frame 216.

**Water (T200, caller implemented; untested):** `0x100498B0` and `0x10044CC0` now use the merged floating-zone interface, EXE `0x7257B0`; see §8.3. This is not a contact-code or crossbow test.

Fire/explosion implementation is covered in §6 and §8. Still pending: throw statistics (`0x1004B1F0`, indices `0x14`–`0x16`), and the molotov's unsupported non-XMen trail. Existing effects firing in these cases are not proof of their fidelity.

## 4. Checks

Starting code: `c9d3af0422d853fbb0b50f356b61497885caba20`. Build: `engine/build-fire` in the `codex/fire-explosives` worktree. All probes use scratch save/config directories.

Focused existing baselines: `inventory_wheel`, `inventory_wheel_kept`, `zombie_type_spitter`. New text cases: `throwable_grenade_repeat`, `throwable_molotov_flight`, `throwable_flare_quickslot`. New renders: `throwable_grenade_hand`, `throwable_molotov_hand`, `throwable_flare_hand`, `throwable_grenade_release`. Outputs are outside version control, under `out/regress` or `/tmp`.

The former build rejected the disposable class in `--give`; the new cases intentionally cover previously unavailable weapons. Expected changes when these items are present: hand/weapon draws, throw sounds, inventory consumption/switches, moving MOTION projectiles, and their existing impact effects. Results against the starting code:

- `inventory_wheel` and `inventory_wheel_kept`: identical (1,625 and 78 lines).
- `zombie_type_spitter`: all non-sound lines identical. Contact sound events differ after the apply-state fix (Palace chair and armoured-hat friction/impact); subsequent random sound choices also shift. This is an expected baseline change, not an identical result.
- All seven new cases ran. Hand renders were inspected; the grenade release shows the airborne object leaving the animated hand. The grenade lands, bounces and sleeps; the second stack is selected after the first throw, then the bat after the second. The flare quick-slot case launches at frame 1,080 and replaces the spent item; the molotov reaches the floor at frame 245.
- Comparing the new cases before and after the MOTION callback: the three held-item renders are identical; the release render changes 2,363 pixels above tolerance (maximum channel delta 13) with the corrected projectile position/shadow. Flight/contact text, ensuing effect positions and contact sounds change accordingly. These are development comparisons, not pre-existing main baselines.

No solver or collision-response algorithm was changed. After the merge was reverted, the requested [full regression audit](throwables-regression-audit.md) against `94e0469b` ran all 490 cases: 332 existing cases match, 147 differ for the individually documented causes, and 11 are new. The audit also corrected light-copy operation order and the sound helper list argument against `0x1013CCE0` / `0x1013C960`. Still needed live: confirm the hands and throw timing with the PC controls, wheel and quick slots. The later pieces must check the effects and their full lifetimes before this pass can claim them faithful.

## 5. Flare (piece 2)

[V] The flare is not a new effect class. Projectile `5AD04492` rests using reaction 2 (`speed² <= 0.15`, `0x100498B0`), then creates `Effect_Explosion` `5AD04494` / reflection `5AD04497`. `0x10044F30` excludes flare/molotov effects **only in water**, through `0x10044CC0`. The old implementation excluded these types on every impact. The floating-zone caller is implemented but untested (§8.3); dry-land effects were checked in piece 2.

- Projectile contact stimulus (`0x100498B0` → `0x10295490`): type 16, 1 s, radius 8, priority 0, path radius 0, follows the projectile and retains it as emitter. The base projectile's flight sound (`0x10044970`, kit item 1) stops at impact (`0x10044910`).
- Effect stimulus: type `0x110`, **10 s**, radius **40**, path radius **22**, priority **5**, no emitter and no following. The existing effect/interest-point path consumes these data, so no special zombie AI rule was added.
- Zone type 2 lasts **14 s**, deployment speed 1; its damage curves are absent and AoE physics is off. `0x1003F3A0` starts the kit's loop item 5 and close/far item 3/4 (within/outside 9 m).
- Persistent effect `06D0FB6D` (`VFX_Distress_Flare`) has the shipped particles and `GFX_LightAnim`; offset z 0.2, oriented to the zone. Its light template is `5800970D`, multiplier curve `5800970E`, looping. No colour/near/far curve or `m_FXs` list is present.
- `0x1003EE70` enables material 0's layer 1 halfway through its duration. At the end `0x1003F220` stops loop audio and particle emitters, and calls the light stop `0x1013C600`. The light fades by multiplying its captured multiplier by **0.75 per update** (`0x1013C390`). The spent flare remains for another **60 s** (`0x1003EDF0`).
- Shared `GFX_LightAnim`: `0x1013CCE0` positions external lights at effect position minus direction times offset length; it does not subtract offset components. `0x1013BDA0` applies the duration branch before curves. The multiplier/near/far routines (`0x1013C960`, `0x1013CB50`, `0x1013C840`) reset looping clocks without sampling on that frame and stop resampling completed nonloops. Kit item 0 and multiplier parameter `0x6E`, plus item 1 on the multiplier's zero-to-nonzero transition, now follow the DLL. This also restores existing electric-cable sounds; random audio choices downstream can consequently differ.

### Piece 2 checks

Against piece 1 (`d8726359`), `tools/regress.sh --only flare` runs six cases:

- `throwable_flare_hand`: pixel-identical.
- `throwable_flare_quickslot`: all non-sound lines identical. Sound differences are the newly active GFX light kits, ensuing random audio choices, projectile flight audio and flare ignition/loop.
- New `flare_burning` and `flare_expired`: inspected at 6 s and 25 s, respectively. The first shows the flare, lit floor and smoke; the second has no flare light or smoke.
- New `flare_lifetime`: an 80 s run completes. Release frame 215, rest/ignition frame 273; the persistent particle effect stops spawning after its 14 s duration and finishes its remaining particles at frame 1254. Sound logs contain the throw, rolling contacts, close ignition and loop.
- New `flare_attraction`: the zombie changes from chasing the player to brain state 6, target point `(6.137,-5.165,55.536)` at the resting flare, and returns to player-directed behavior after its 10 s stimulus expires. Its navigation and perception code are unchanged.

Needs retail: compare perceived flare brightness, smoke density and attraction timing with the same dry-land throw. Water extinction is implemented through body membership and awaits validation (§8.3). Colour curves and the generic `GFX_LightAnim::m_FXs` branch remain T67; the flare does not use them. Section 6 covers grenades; §8 records the untested molotov/fire implementation.

## 6. Grenade (piece 3)

### Traced behavior

- [V] The hand grenade remains `Projectile_SentFromHand`, reaction 1. `Projectile_Grenade.reflx` (`5AD04095`) sets `m_CollReact_TimerBeforeEffect = 4`. `0x100498B0` increments this timer during flight, independently of first contact; at expiry it dispatches event 7. Bounces/rest do not restart the fuse. Launch, contact damping and replacement of the spent item are the piece-1 paths.
- [V] Its effect is `Effect_Zone_Explosion_Grenade` (`5AD0296D`, reflection `5AD0296E`), the same `Effect_Explosion` class as the explosive zombie. No grenade-specific damage or ragdoll implementation was added. Type 1 runs one damage pass (`0x1003EE70` → `0x10041610`) then finishes. Up to 16 overlapping damage zones are checked; a ray from explosion position + 0.5 m to each target's bounding-volume centre uses mask `0x801` and up to four hits. A static/keyframed obstacle with positive game-material penetration coefficient blocks that target. Damage uses **horizontal** distance, not the ray's 3D length.
- [V] The shipped curves are `5AD002E9` (`crv_damagebydistance_zone_fragmentation.crv`) and `5C001C54` (`..._MC.crv`). Both end at 6 m; beyond that `0x10011490` gives no damage. The normal curve is 300 through 1.5 m, then linear to 100 at 6 m. The player curve has steps at 1.5, 3 and 5 m: 105, 75, 50, then approximately 30 (its final segment slopes to 29.91206 just short of 6 m). Boundary and interpolation behavior remain the shipped curve evaluator, not rounded ring constants.
- [V] The grenade's paf is `0x1001`, with its owner and type `0x51`; existing actor dispatch `0x10255510` routes explosion hits into behaviour `0xF` (`0x10260470`). That path supplies the radial ejection, damage threshold, severed parts and gore already used by explosive zombies ([zombie_types.md](zombie_types.md) 6.4, [gore.md](gore.md) 5.2). The player's hit uses behaviour `0x57`. Its health write (`0x10255280`) calls hurt rumble `0x102558A0` → `0x102BE6B0`. The grenade effect itself adds no separate rumble call.
- [V] **Newly wired prop impulse**, `0x1003F3A0` → `0x100407A0`: gated by `m_GenerateAoEPhysic`, not spitter, and either GPE, grenade (`0x51`) or type `0x12F`. The explosive zombie has weapon type −1 and does not enter it. Default force is 20; default radius is `max(curve reach) × 0.5 × 2.5`, hence 7.5 m for this grenade. Sphere overlap uses context 0, world 0, mask `0x110800`, all-mask 0, maximum 16 shapes. Each nonstatic hit receives an impulse from explosion to its world centre of mass, magnitude `force × (1 − 0.3 × clamp(distance / radius, 0, 1))`, through body vt+`0x30` with both switches set. There is no LOS test, no body deduplication, and no zero-distance guard in the DLL. The filter matters: the supermarket office chair's group-12 flags `0x10A8` do not intersect this mask; package props in group 1 do. Ragdoll response to a living zombie's damage remains behaviour `0xF`, independent of this prop query.
- [V] Existing sound/effects stay data driven: `0x1003F3A0` plays item 3 within 9 m (3D), otherwise 4; surviving players within the damage radius also get item 6. `VFX_Explosion_Generic_Grenade` (`58008C90`) supplies the particles, projected scorch and shared `GFX_LightAnim` flash. `0x10040E50` places/orients the effect against the floor below. The effect emits a 35 m, 3 s, priority-1 stimulus. The water-sound call `0x102A4EB0` is now wired for the existing water test; water membership of thrown flare/molotov bodies is wired in §8.3 (untested).
- [V] **Camera action list now mirrored:** `m_ShakeCams` selects action 10 within 20 m, channel `0x16`, unique. `0x100E31B0` prepends it with `TIME_Get` and the action's duration for −2; `0x100E34D0` expires entries and selects the newest remaining action. Player hit action selection follows `0x100E16D0`. Camera wrappers `0x10191ED0` / `0x10191F30` / `0x10191DA0` / `0x10191F80` use ACT natives; `ACT_CurFinished` / `ACT_CurGet` are `0x7F7020` / `0x7F71A0`. As previously traced in [player.md](../player.md), Camera/Shakes, these animate the camera object's skeleton but **do not move the PC view** with its shipped null `m_EmptyObject`. No synthetic camera displacement was added.

### Checks and remaining boundaries

Against the accepted piece-2/audit build, focused `--only grenade`, `--only explosive` and `--only motion_overlap`:

- Held grenade and release renders: identical; repeated throws: identical (444 lines).
- `grenade_damage`: launch frame 216, blast frame 456 (4 s), damage/gore output unchanged. Four added cardboard impact/friction events at frame 456 come from the newly impulsed props; two subsequent zombie sound volumes change with the sound random draws. No other text differs.
- `grenade_props`: identical (365 lines). The group-12 office chair is deliberately excluded by the original mask, even while the player receives blast damage.
- New `grenade_props_impulse`: group-1 packages asleep at frame 450 wake at the blast. One moves from `(1.20960,-2.31868,55.45029)` to `(1.11119,-2.25400,55.45026)` by frame 460; a second from `(0.35040,-7.02361,55.46828)` to `(0.14492,-7.02289,55.46755)`. A connected simulated pad receives the blast's existing hurt pulse at frame 459: low motor 15728, 300 ms.
- New `grenade_blast`: inspected at frame 470 with an unobstructed camera, showing flash-lit walls, smoke/debris and the dismembered falling zombie. The preliminary development camera looked into geometry; the final input/view replaces that unusable capture. Its difference from that local preliminary baseline (913,656 pixels above tolerance) is a fixture change, not a rendering-code change.
- All seven explosive-zombie cases match: four text cases (`zombie_type_explosive`, `_head`, `_chain`, `_corpse`) and three renders (`zombie_explosive`, `_corpse`, `zombie_hair_explosive`).
- New `motion_overlap`: 11 checks pass (sphere tangent/outside, box corner/face, capsule end, per-shape results, maximum count, any-hit, query/material masks and ignored entity).

[I] T201 records overlap-query limits: existing broadphase order (T52), missing mesh/type-7 overlap pairs (T60), and the contact-report flag-8 branch. The grenade uses flags 0. Null current-action nodes return safe values in the two ACT natives. Burning selected by the shared explosion behavior remains the subsequent fire piece; this commit does not claim to complete it. Needs retail/live check: the same dry-land throw's timing, sound/flash and response, plus the physical controller's hurt pulse.

The full suite then completed **495 cases: 164 renders and 331 texts**, with no missing outputs. Against the preserved reverted-main baseline `94e0469b`: **332 match, the same 147 accepted-audit cases differ, and 16 are new**. Only the two requested ragdoll fixture changes alter the existing render comparison metrics; no additional existing case becomes different. Every differing existing case and the new grenade cases are enumerated in the [audit's full-suite follow-up](throwables-regression-audit.md#grenade-full-suite-follow-up). This is an explained-differences result, not an identical pass.

## 7. Mines

[V] `AI_Trap` (`0x101642F0`, class `298AB3FB`) derives from `PickableObject`;
`AI_MineTrap` (`0x10167CE0`, class `2B9BD7AF`) derives from it. The weapon is type
`0x12F` (303), `5AD04B5B`; its placed object is `5AD04B6A`. Its first/third weapon
puppets are `5AD04B5F` / `5AD04B63`. They use the existing equipment, wheel and
weapon-animation paths. A mine is planted, not launched through
`Projectile_SentFromHand`.

### Placement and activation

- [V] `0x10055620` selects the planting branch for weapon types 302/303. From the
  owner's kind-0 puppet, it goes forward by the first DYN shape size minus 0.2 m,
  then up 0.5 m, and casts 2.5 m downward: physics context/world 0, mask 1, one
  hit, holder object ignored. A nonzero hit position calls `0x10051DD0`: duplicate
  the projectile there, orient its banking to the hit normal, apply/render it,
  and attach it to the hit object. The function reports success even if the
  template/copy is absent; the shot is counted as the original does.
- [V] Shooting exit `0x10055F40` resolves the kept object, finds its `AI_Trap`, and
  calls vt+`0x134` (`0x10163D90`): event 8. Thus arming follows the planting
  animation's shooting state. `Exec_ActivateTrap` (`0x10166060`) uses the same
  event and marks a script activation.
- [V] `0x10163DB0` builds root 5 and states 6 (pickup), 7 (arming), 8 (armed), 9
  (triggered), 10 (deactivated). Events 6/8/9/10/7 select those children in that
  order. Init `0x10164240` selects event 8 for `m_Trap_IsActifAtInit`, otherwise 6.
  `0x10166D30` offers pickup only in state 6. Pickup `0x101662E0` is the normal
  `0x101698D0` item transfer; inventory's subclass test `0x100D9000` must accept
  the mine rather than requiring the exact `PickableObject` class.

### Proximity, warning and explosion

- [V] Arming `0x101655F0` samples at most four overlaps using the queued SCR
  filter `0x90000`, excluding the mine. A `HumanPuppet` overlap sets player-safe;
  other initial nonlive/category-6 puppets have their positions remembered.
  The next update posts event 9 (`0x101654D0`). The arming sound is item 10,
  suppressed for script activation and traps active in the file.
- [V] Armed update `0x10167080` samples at most four overlapping modifiers.
  Candidates require a Puppet and ZDE custom bit `0x20`. A live `BunnyActor`
  through its `BunnyPuppet` (`0x101661B0`) triggers unless in action category 6.
  A human triggers only after player-safe clears: no overlaps, or the player at
  least `m_Radius_SafeDetectionPlayerAfterPosing` away (shipped default 3 m).
  Remembered other puppets must move at least 0.5 m **and** be within 0.6 m of
  the mine (`0x10166E10`); a newly encountered one qualifies immediately.
- [V] Each eligible candidate gets `0x10165B70`'s LOS test: mine and target
  positions +0.6 m in Z; world/context 0, mask `0x803`, one hit, mine ignored.
  Any hit blocks that candidate. An unblocked candidate posts event 10.
- [V] Trigger entry `0x10165A40` plays item 15 and starts the 0.75 s timer.
  Paf callback `0x10166220` records every paf; bit `0x100` posts event 10. A paf
  already received suppresses the warning and starts the timer at 0.75, so the
  next triggered update explodes immediately. The test precedes that update's
  timer increment (`0x10165840`).
- [V] `0x10166380` copies the referenced `Effect_Explosion`, applies/renders it,
  calls its start, then its apply with weapon 303, no owner/projectile, the mine
  position and banking normal. This uses the shared grenade/explosive-zombie
  damage, sound, camera and prop-impulse path; no second explosion algorithm.
  Shipped effect `5AD04B6F` uses the gas-tank damage curves `5AD05718/19`, FX
  `7F900062`, and a 35 m, 5 s, priority-1 stimulus.

### Halo, scanner and jamming

- [V] `0x10165340` lazily copies halo `AF001315` at the mine and matches its
  orientation. `0x10167080` pulses it using `m_Halo_TimerDisplay` /
  `m_Halo_FrequenceNotInZone` (defaults 0.15 / 1 second). `0x10165EC0` destroys
  it on explosion. The destructor only releases its reference (`0x10164DD0`).
- [V] Init `0x10167670` samples `m_Curve_Zone` at 0.5 for the overlap sphere and
  1.5/2.5/3.5 for near/medium/far beep bands. `0x10166B20` uses 1.4 times the
  player-to-mine displacement; after scanning and once player-safe is clear,
  items 13/12/11 play at the respective frequencies (defaults 4/2/1 Hz).
  DRCManager's pending jamming word +`0x670` suppresses those beeps.
- [V] The shared DRCManager jamming producer/consumer is mirrored: live jammer range
  `0x10094640` → `0x100982E0` calls `0x102AC2E0`, accumulates map/scanner bits
  and keeps the nearest source. `0x102AE7A0` updates the app's interference,
  entry/exit sounds 35/36 and distance parameter `0xB0`, then clears the requests.
  Mines read `jamMask()`; they do not produce jammer requests. The integration
  uses main's `DRCManager::jam` and `jammingUpdate` without a second copy.
- [V] `MiniMap_Danger` (`0x101F0CA0`) keeps its flags/radius/retired state and
  registers in **PlayerManager**'s +`0x1134` list (`0x101F09F0` / `0x101F0AD0`);
  `DAT_103952F4` is PlayerManager, not a MiniMap singleton. Apply callbacks are
  the AI modifier's `0x703080`. Arming enables the marker; triggering changes
  its radius to the explosion curve's reach (`0x101F0ED0`) and sets flag 4;
  explosion disables and retires it, and retires ScannerPickable. The minimap
  display consumer is now main's minimap implementation. Mines use its
  `radiusFromCurve`, `alertSet` and `goneSet`; the separate scanner-folder
  danger class and PlayerManager list have been removed.

### Map instances and saves

[V] Gas Station's `BrkLnGS_Topo_LD` (`AFD03DC9`) has six armed traps:
`AFD0C74B`, `AFD0C756`, `AFD0C761`, `AFD0C76C`, `AFD0C777`, `AFD0C782`.
`M13_ChurchSewertoChurchCatacombs` loads `MBrkLnChSe_Topo_LD` (`ADD157A9`):
`53D037B9` is armed at `(42.03379,43.43066,-9.63931)`, while `53D040F4` is an
unarmed pickup at `(26.49748,45.37228,-8.59547)`.

[V] Mine reset `0x10167BF0` duplicates each file object and requests the original
be switched off. The duplicate's inherited `0x1016A0B0` clears `m_Save`.
Consequently the shipped pickup/armed copies do not write persistent taken
records; player-planted copies do not either. `0x601BC0` removes unowned copies
on world reinit, and file traps are copied again by reset. The inventory's
remaining mines still save through `0x101BFD50`. No placed-mine save format or
persistence rule has been invented.

[V] This exposed a missing existing manager reset: EntityManager vt+`0x10`
(`0x102A7B30`, table `1034A4D8`) frees all requests, clears its entity map and
empties its destruction list. Without it, the initial mine copies were deleted
by world reinit while their queued spawn callbacks survived. The host reinit
walk also now captures the retained-object list before running resets, matching
`0x601B00` / `0x601E90`; a mine's duplication can otherwise invalidate its C++
vector iterator. `0x632250` also restores **every** retained object's file apply
and render bits before reset/init. The previous T130 restriction restored only
objects switched off by `OBJ_DestroyRequest`; other entities stayed off after
their earlier init and relied on stale requests to spawn. Mirroring the manager
reset without the file-control restoration loses those entities. Both sides are
now present. The host's first-update/reinit scheduling remains T130; the
regression audit distinguishes its timing consequences from mine behavior.
The startup test overrides `--zapply` / `--play-zapply` and `--play-obj-apply`
now set initial control bits as well, like `--zplace`'s initial matrix. Otherwise
restoration correctly erases the test setup before play (including the Tower
outfit probes and the thunder activation capture). Timed `--obj-apply` retains
runtime-only semantics; no level data or gameplay activation is changed.

The mine-arming statistic `0x102E1280(0x17)` remains in the existing unmirrored
statistics system (T71). Query ordering/caps share T201's engine limits. These
are recorded boundaries, not alternative mine gameplay.

### Checks

[V] Focused `tools/regress.sh --only mine_` completes eight new cases:

- `mine_hand` / `mine_armed`: inspected renders of the held mine and a Gas
  Station floor trap's red halo.
- `mine_place_return`: the placed mine arms with player-safe set; leaving clears
  it, returning triggers the warning, and the blast kills the player.
- `mine_gas_station`: all six file traps become applied armed copies; entering
  the first trap's zone triggers its warning and explosion.
- `mine_catacombs`: the unarmed example transfers one type-303 item and plays
  its pickup sound; the other example arms and explodes on approach.
- `mine_zombie`: a chasing live zombie triggers the placed mine. At frame 292
  the shared explosion emits weapon-303 pafs (`0x1002`), including 400 base
  zombie damage and 30 player damage; the tracked zombie dies and ragdolls.
- `mine_bullet`: the Browning hits the Gas Station trap at frame 122 (paf
  `0x101`, 77 damage). The immediate path plays the explosion at frame 124 and
  applies damage at frame 125, without the proximity warning.
- `mine_saves`: two separate inventory mines, one planted; a bed save and
  fresh-process continue retain the one unspent mine. The STMF round-trip also
  checks that no planted-copy pickup record is written and no planted copy
  survives the reload.

These runs use isolated save/config directories. The full-suite comparison and
all differing cases are recorded in [the regression audit](throwables-regression-audit.md).


### Shared-manager integration (2026-10-15)

[V] GitHub `origin/main` was `c0dbb1b7`; local main `accf89fe` contains the
minimap and resources-manager merges. Both are integrated. Main's jammer
implementation remains authoritative: `0x102AE7A0` sets the interference's
position, rather than restarting its timeline, and resolves the live scanner
application. Its `0x100982E0` caller retains the two `jam` calls. The mine's
`0x10166B20` gate reads the same pending mask (+0x670) before the consumer clears
it. Main's AI apply callback, `ZDE_TypeGet`, MiniMap_Danger registration and
PlayerManager danger list replace the duplicate mine implementations.

[V] Rechecked DLL `0x102A7B30` and `0x10292110` and EXE `0x7032B0` / `0x702FA0`:
EntityManager's reset is vt+0x10 (request/map/destruction cleanup). EnemyManager's
start is vt+0x18 (enemy lists, counters, followed enemy, zones). The engine's
reset sets the first-apply flag; first apply calls start once, then update.
Neither manager calls the other's cleanup, and EnemyManager's start is not
also called from EntityManager reset or world reinit. The separate destructor
cleanup is retained. This verifies that pair's lifecycle order; T130's broader
host scheduling limit remains. No second manager reset was introduced.

[V] The old Codex worktrees and temporary baseline worktrees were removed in the
preceding cleanup (about 11.8 GiB); the current fire-explosives worktree remains.
Checks for this integration are limited to the requested six groups at `-j 2`;
results and individual differences follow in the regression audit. Water
extinguishing is the next fire piece, using `zd_FloatingZoneGet`; barrels and
gas tanks remain excluded.

## 8. Holding and throwing: the live report (2026-10-16)

[V] The user's live report on main: the throw "far too weak", the item stuck in the hand or the arm
snapping back without a throw, and a spent item left in an empty hand with the RELOAD prompt.
Headless runs of the throw paths (wheel and quick slot; repeated, moving, sprinting, right after the
take-out, last of a stack, cancelled by the wheel or a run), a randomised sweep of those inputs, and
the DLL gave three causes in our code and three original behaviours.

**The launch speed** (cause 1, fixed). `0x1006B530` reads the owner's puppet object's vt+`0x2C`
(`0x1006B5A1`), its **sight**; our mirror read vt+`0x34`, the banking. The angle from the view's
sight to the banking is 90° at a level aim, so every throw sampled the curve at −90° (clamped to its
−60° end, 0.31) and left at 5.7 m/s instead of 18.9. The curve `5AD04103`
(`crv_Throwing_DisposableWeapon_CoefSpeedFromOpeningAngle.crv`) spans −60°..60° to 0..2: 0.31 at
−60°, 1.02 level, 0.9 at 60°. Measured launches (`bullet velocity`, `|v|` = linear speed × curve):

| Throw | Pitch | Curve | Speed |
|---|---|---|---|
| Flare (19), level | 0° | 1.0225 | 19.4278 m/s |
| Flare, up | +21.5° | 1.2675 | 24.0816 m/s |
| Flare, down | −21.5° | 0.6903 | 13.1158 m/s |
| Grenade / molotov (18.5), level | 0° | 1.0212 | 18.8915 m/s |
| Grenade, before the fix | any | 0.31 (−60°) | 5.7 m/s |

The direction is the normalised shot direction plus `(0, 0, 0.25)` (`0x1006B3F0`, now in its operand
order), about 14° over the view. MOTION's gravity is (0, 0, −20) (`0x731710`, [../formats/motion.md](../formats/motion.md)):
from 1.75 m over the floor a level flare's flight lasts 0.69 s and lands 13.1 m out; in
`throwable_flare_range` it lands 13.0–13.5 m out (frames 255–257). A launch from beside a wall can
touch it at once and get the data's after-contact damping (the subway's start 7,−7 in the grenade
cases): the shipped contact path, not a launch fault.

**The run while aiming** (cause 2, fixed). The explore update gives the run event only when the aim
isn't wanted (`0x100ED280` → `0x100DC4B0`, `0x100ED48F`); our mirror took the aim as absent. With the
run key held, the run (`0x2D`, priority 3) aborted the aim (`0x32`, equal priority), whose stop takes
channel `0x40` out of the behaviours' mask (`0x100DC1F0(0)` → `0x1025DE10`), and that kills the
throw (`0x20`): before the release the arm snapped back with the item kept, and while the run held
no aim could start, so LMB did nothing. `throwable_sprint_aim` throws three flares with W, Left Shift
and RMB held: all three leave at 19.4278 m/s, each replaced, then the bat.

**The disarming's +0x5A8** (cause 3, fixed). `0x10059120` sets it (`0x1005918C`), as the arming does;
our mirror cleared it. Only the interrupted throw's `0x1025E690` clears it, which hides a spent
puppet through the update's test (`0x100502C0`).

**Original behaviours, reproduced** ([../known-bugs.md](../known-bugs.md)):

- #201: with no other stack, holster, bat or Browning, the replacement (`0x100E5060`) selects nothing:
  the spent item stays in use, the hands empty, the RELOAD prompt shown (`throwable_last_no_fallback`,
  the new profile).
- #202: before its release a throw is unprotected; whatever displaces the aim (the wheel, the run once
  RMB is let go) kills it through the mask. After the release the forced replacement runs.
- #203: the release signal is a 0.1 s window (the grenade's 0.267 s) read before the animation
  advances; one step over it drops it (`throwable_release_low_fps`: at 7 fps no launch).

A press during the replacement's take-out is consumed by an empty-clip shot: the press computes
action 41 from the spent weapon before the switch's enter (the aim's restart kills it once, it
resumes with 41, which the throwing kits lack, and ends). This follows the traced order; the next
press throws.

The tools' `bullet velocity` line prints a weapon launch's `+0x138` when it isn't zero (the thrown
items'; the guns' and the spitter's lines are unchanged).

### Checks

Build `engine/build-throw` (RelWithDebInfo), against the main checkout's baselines, which an
unmodified build of the same commit reproduces exactly (all eight existing `throwable_` cases).
Only the requested groups ran (`--only throwable_`, `flare_`, `mine_`, `inventory_wheel`, `-j 2`):

- `throwable_flare_hand`, `_grenade_hand`, `_molotov_hand`: identical (0 pixels). The held items and
  hands are unchanged.
- `throwable_grenade_release`: 5,966 pixels over tolerance (maximum 36): at the capture frame the
  grenade, at 18.9 m/s, has already left the view that the 5.7 m/s one was still crossing. The hand
  pose is unchanged.
- `throwable_grenade_repeat`, `_molotov_flight`, `_flare_quickslot`: identical up to each launch,
  then the new `bullet velocity` line (18.8915, 18.9165, 19.4278 m/s) and the flights differ. The
  replacements, the next item and the bat follow as before.
- New: `throwable_flare_range` (13.0–13.5 m), `throwable_pitch_velocity` (the table above),
  `throwable_sprint_aim` (3 launches; the unmodified build launches none), `throwable_last_no_fallback`
  (#201; the stuck state identical to the unmodified build's, only the flight differs),
  `throwable_release_low_fps` (#203; identical to the unmodified build's).
- `flare_burning`, `flare_expired`: the flare now rests at the room's far end by the dishwasher
  (about (−84.2, 7.9)), so both cameras moved there (`--play-camera -84.2,4.5,59.5,90,-25`, from
  −83.7,−5.0); inspected: at 6 s the flare, its lit floor and smoke; at 25 s neither.
- `flare_attraction`: the zombie still turns to brain state 6, its target point now the flare's rest
  at (6.104, −1.202, 55.530). `flare_lifetime`: identical up to the launch.
- `mine_` (8 cases), `inventory_wheel`, `inventory_wheel_kept`: identical.
- After merging main (`0aa9878c`) every throwable output is byte-identical to the run before it;
  `mine_zombie` and `flare_attraction` then also move one subway zombie's ragdoll line from frame 74
  to 78 (1.2 s, before any throw): main's object-pass change (`f111f830`), not this one.

Not run here (outside the requested groups) and expected to change with the launch speed: the
`grenade_` cases (in `grenade_damage`'s fixture the zombie still dies, 252.96 damage) and any fire
or molotov case that throws.

## 9. Molotov and fire — implementation handoff, 2026-10-16

**Status:** implemented on `codex/fire-explosives` after `77e9d5e2`, **not built or tested**. The user explicitly requested implementation without tests; no viewer, headless probe, render, WAV or regression was run for this piece. This is a handoff for validation, not an integration-ready claim. Barrels and gas tanks remain outside this piece.

### 9.1 Impact, falling liquid and zone [V]

`Projectile_Molotov.reflx` (`5AD04027`) selects effect object `5AD0402A`, whose reflection is `Effect_Zone_Explosion_Molotov.reflx` (`5AD0402B`). Flight/equip/throw are the existing disposable path (§2–4). The missing state was **7 of `Effect_Explosion`**, entered by `0x100414A0` when `m_Explosion_WaitBeforeExplode > 0`.

- `0x1003FE70`: weapon type `0x52` moves the effect half a metre along the normalised apply offset; stores that start; plays kit item 10 within 9 m of the first player, otherwise 11. Duplicates `m_VFX_Falling` (`06D115CB`) and `m_VFX_ExploGlasse` (`06D115DC`), rendering and applying each. A ray back along the offset gives their orientation; a second ray from 0.1 m above down 20 m gives the landing point. Both use context 2, world 0, one hit, the reset mask with `0x6000` removed. The wait is **0.2 seconds per metre** in the shipped data.
- `0x1003F000` / `0x10042BF0`: clamped linear interpolation of the falling copy. At expiry, the effect takes the copy's last position, releases its particles with `canBeDestroyedSet(1,1)` (or requests destruction for another class), and posts event 7 into state 8. The clock advances last; no extra final snap was added.
- Existing `0x1003F3A0` / `0x1003EE70` / `0x10041610` then supply the spreading fire: zone type **2**, deployment speed **30**, persistent duration **6 s**, per-target paf cooldown **1 s**. It uses the player and other-target distance curves (`5C002797`, `5AD002EB`) and the existing blocking-ray path. First pass type `0x1004`, subsequent passes `0x200`. The data's persistent object `7A3000FD` supplies the fire effects; the existing persistent-effect, ground snap, sound and light-animation machinery is reused. The fire grows the zone's size to the curve reach; no new surface flood-fill or fire-to-fire propagation was invented.
- **Previously absent `m_EffectsType`:** `0x1003B9E0` ORs each `rabbids::Effect_Type::m_EffectType_Type` and adds its damage bonus when incoming damage is nonzero and base mode is 0. Mode 2 suppresses damage. The molotov entry is **`0x200`, null extra SFX, zero bonus**. `0x1003BBE0`'s mode-2 SFX copies are also implemented. This is shared effect logic, not a molotov-only injected flag.

### 9.2 Burning actors [V]

Re-read DLL `0x10095920`, `0x102543F0`, `0x10260270`, `0x102619A0`, `0x102602B0`, `0x102618E0` and the vtables `10346528` / `10324410`; see [zombie_types.md §12](zombie_types.md#12-burning-and-electrified-zombies).

- `Actor::pafDispatch` (`0x10255510`) now calls vt+`0x118` for `0x200`. `BunnyActor`'s override performs the one-damage `0x101` flinch only under the DLL's quiet/armour/health/crossing/action/category/behaviour gates, then starts one retained behaviour **10**. A hit while the handle exists does not restart its clocks. `0x10253210` releases an ended handle before the next paf dispatch.
- Behaviour 10 has priority 5 and no channels. Enter copies `m_BurnDuration`, `m_BurnDamageTimer`, `m_BurnDurationAfterDeath`. A tick applies `m_BurnDamageAmount` through behaviour 8, or behaviour **0xB** when lethal; it preserves molotov weapon type `0x52`, otherwise uses `-1`, clears hit parts and uses direction `(0,0,-1)`. After-death time counts only when already dead. Expiry ends the flames and disables revival for a corpse. Abort has the DLL's empty exit.
- Burn death applies the kill, disables revival, starts generic **`0x10001B`**, sends ragdoll commands **`0x32=0`, `0x33=1`** when allowed, changes category to 2, and stops the burn effects on exit. It reuses common hit damage/death logic.
- Ordinary explosion hits (`0x10260470`) now use their existing burn-probability draw to invoke this same burn path with `quiet=1`. This deliberately changes some grenade/explosive-zombie outcomes; previously the draw was consumed and discarded. No new random draw was added.
- `CharacterVFX` (`0x10265A60`, `0x10265C10`, `0x10265B20`, tail of `0x1026AC20`): channels B/D off, C on; reflected body/light effects and uncut-forearm effects; sound item **100**; emitter release and a **1.5 s** fade into channel `0x10` through parameter `0x10006`. The corpse-quiet test includes the burn, fade and retained emitters (`0x10265D00`). BlackBurnt remains enabled as in the DLL. Burning does not replace the zombie's normal walking/attack brain.

### 9.3 Player and water [V]

`0x100E16D0` (`0x100E19C1`) sets `PA+0xF80` to **3 s** on a fire paf. `0x100E1260`, called after spit/water feedback by `0x100DB2E0`, decrements it only while health is positive and reconciles **HumanPuppetThird FX item 0**, through `0x1007E9E0` / `0x1007EAB0`. This is a puppet effect, not a guessed screen overlay or an extra player damage-over-time system. The player's existing paf receiver takes the fire zone's repeated damage.

T200's water caller is wired: `0x10044CC0` asks MOTION entity body 0 for `zd_FloatingZoneGet` (vt+`0x130`, EXE `0x7257B0`); only an object without a MOTION entity uses the existing fallback ray. `0x100498B0`, while not previously touched, hides the flare/molotov idle effect and requests projectile destruction on membership, then continues collision processing as the DLL does. It uses the merged water subsystem; no new water query or guessed surface code was added.

### 9.4 Open work and validation handoff

**Follow-up:** common corpse decay/ashes and the molotov TRG loader are implemented in §9, still unbuilt and untested. T203 retains the existing serum/network-gate dependencies and the host contact-report representation; T200 retains throw telemetry. Existing T201 overlap limitations also apply to shared explosions.

**Next work for Claude (not executed):** build this branch, then use isolated `ZD_SAVE_DIR` / `ZD_CONFIG_DIR` for focused checks, at most `-j 2`:

1. Existing `throwable_molotov_hand` / `throwable_molotov_flight`; add floor and wall impacts showing wait → falling copy → spreading fire → expiry, including the copy positions, active zone radius and sound items 10/11, 3/4 and 5.
2. Plain zombie ignition and lethal burn, armoured nonlethal half-second flames, repeat fire hits without clock reset, forearm dismemberment during a burn, and the burnt-material transition. Confirm normal movement/attacks continue while burning.
3. Player standing in and leaving the fire: curve damage and one-second cooldown; FX item 0 for three seconds after the final accepted paf, and the dead-player timer freeze.
4. Flare and molotov thrown into a real floating zone: hidden idle effect, destroyed projectile, no impact fire/flare; dry-land flare cases unchanged.
5. Existing grenade and `zombie_type_explosive*` cases: classify differences caused by the now-active original burn roll, including health/death time, behaviour 10/0xB, sounds, flames, ragdoll and corpse lifetime. Capture any unrelated change as a bug; do not bless it as a baseline update.

No expected output files or baselines were changed in this commit. No tests were run, including the full suite.


## 10. Decay and molotov trail — follow-up handoff (2026-10-16)

**Branch:** `codex/fire-explosives`, worktree `~/Desktop/zdecomp-fire-explosives`.
This follows commit `34b1427e` (molotov/fire, §8), which follows `77e9d5e2`.
**No build, executable probe, test, render or regression was run for either the
§8 implementation or this follow-up**, as explicitly requested by the user.
Read-only DLL/EXE tracing, shipped-data inspection and source review are the
only verification performed. Claude must validate before merging. No baselines
were updated. Barrels/tanks remain excluded.

### 10.1 Shared corpse decay and ashes [V]

| Path | Binary evidence | Mirrored behavior |
|---|---|---|
| Actor schedules decay | DLL `0x10253210`, `0x102538DC`–`0x10253942`; factory `0x1010C290` | After death duration, no revival, vt+`0x178` false, decay allowed, table slot present and its channels available: schedule resumable behaviour **3**, priority 6, channels/blocked `0xBF`. The existing enemy manager's `0x10292D70` releases excess cadavers; no new age-based release rule is added. |
| Permission | `0x10254C30`, Bunny `0x10095C40` | Released flag, no finishing-blow interaction and no loot-enter callback in use. The absent serum callback remains the existing inactive T38 dependency, also recorded in T203. |
| Entry and physics | `0x10262B30`, EXE `0x728DA0` → `0x7A0180` → `0x87B640` | First puppet's soft collision off; MOTION modifier 0 stops applying; later MOTION bodies' **query masks** become zero (physical collisions remain enabled); class-`0x13` modifiers stop applying. Literal **7 s** timer, not `m_DecayDuration`. |
| Actor marker | `0x10095F60`, reset `0x1009B940` | Set Bunny `+0xE8B`, call CharacterVFX decay. Existing loot, finishing-blow and explosive hiss readers now consume this flag. Reset clears it. |
| Decay effects | `0x10265D90`, burn stop `0x10265B20` | Normal decay template selected first; stopping an **active** burn replaces it with `m_Burning_Decay_SFXTemplate`. Clear hit/splash/mouth/puddle/head/special effects, curtain copies and rain emitters through their existing cleanup; channels C/D off, B on, parameter `0x1C` clock zero. Spawn the selected template in the default bone's level frame. No unconditional ashes on every previously burned body. |
| Alignment | `0x1026AE00`, EXE entity vt+`0x80` `0x72DD50` | Decay effect at Hips `DED10611`, Z opposite the ragdoll contact normal (report `+0x6C`), Y from puppet sight; identity rotation for squared normal length below `1e-7`. Host ABI accessor forwards the existing contact report normal [I representation, T203]. |
| Material completion | `0x102661A0`, `0x10266160`, `0x102697F0` | Skip first update's opacity decision. Channel B parameter `0x1E == 1` hides channel 0; subsequently `0x1D == 1` stops decay. Release retained crossbow projectiles, release the decay effect, disable CharacterVFX. Uses existing authored material animation channels. |
| Behaviour completion | `0x10263440`, `0x10262D50`, `0x1008D920` → `0x100D01A0` → `0x10274510`, `0x1006D370` → `0x102A7010` | Update actor hook and clamp timer; end after 7 s (or abort). Enemy puppet effects reset without restart; queue actor destruction in EntityManager. The optional `AIBasic+0x18` gate remains the pre-existing null host representation [I, T203]. |

The shared path applies to ordinary corpses too. Material hide/ash completion
and the behaviour's seven-second lifetime are separate clocks, as in the DLL.
Electrified/skeleton-specific decay is still part of the existing unreachable
Tesla gap T65; this work does not introduce an electrical state or effect.
The common death behaviour's abort cleanup remains its existing implementation;
this change wires the traced **decay exit**, not unrelated death/revival paths.

### 10.2 Molotov trail: authored disabled generator [V]

`Projectile_Molotov.trg` **`5AD04101`**, TRG resource version **14**, has 73
payload bytes. Its MDF header is 18 bytes; the generator type at byte 18 is
**0**, followed by material ID, z-list, draw mask, 40-byte bounds and material
reference **`B5000084`** at byte 69. The former description as an unported
non-XMen strip was incorrect.

EXE loader `0x818F60` dispatches a generator payload only for types **1–4**
(the old resource-version adjustment applies only below version 3). Setup
`0x761F50`, following constructor `0x761B50`, allocates generator storage only
for those types. Type **0** has no samples or generated strip. `parseTrail`
now accepts that common header and material reference; its modifier has no
history and emits no geometry. XMen type 4 is unchanged. There is no new
molotov strip shader or guessed strip appearance.

### 10.3 Validation handoff, not executed

First build in an isolated build directory; keep every runtime command under
scratch `ZD_SAVE_DIR` / `ZD_CONFIG_DIR`. Use focused checks with at most **two
workers**, not a full suite on the user's laptop. In addition to §8.4:

1. Follow the real cadaver-limit release path and show behaviour 3 starting
   only after release/death completion. Check active loot/finish interactions
   delay it. Confirm retained corpses are not removed just for being seven
   seconds old.
2. Capture normal decay, decay while burning, and decay after burn has already
   stopped; inspect channel B clock/opacity/threshold, selected normal/ashes
   template, Hips alignment, seven-second removal and pool reuse/reset.
3. Verify MOTION modifier 0 is unapplied and later-body query masks are zero
   only on decay entry; ragdoll simulation remains on. Revisit ragdoll mid/rest,
   corpse/loot, finishing-blow and explosive-corpse cases for unintended changes.
4. Verify a retained crossbow bolt follows until decay, then its link/object
   is released. Check no lingering fire loop, decay copy or gas-leak sound.
5. Load the shipped molotov TRG without the old unsupported-generator error;
   confirm no strip draw is produced. Run the existing XMen/bullet-trail cases
   to establish unchanged type-4 output.

**Expected differences, not measured:** released corpses now dissolve and are
removed instead of persisting; their query visibility, loot offers, hiss and
attached bolts end accordingly. Burning outcomes already described in §8.4
can change grenade/explosive cases. The molotov's type-0 TRG stops logging a
loader failure but should add **no pixels**. No case is pre-approved merely
because it differs: Claude should record actual case names and causes after
running the focused validation.

## 11. Barrels, gas tanks and explosion ignition — implementation handoff (2026-10-16)

**Status: source implementation only, not built or tested.** The user extended
this branch to barrels/tanks and explicitly delegated compilation, runtime
checks and merging to Claude. This section follows the same restriction as
§§8–9. Do not treat the binary/data observations below as passing runtime cases.

### 11.1 Classes, hits and destruction [V]

The new files are `rabbids/gpe/destructible.h/.cpp`, registered by the gamecode
library. They use the existing loader's combined AI/MOTION object and the
existing `Effect_Explosion`; there is no parallel explosion or fire system.

| Path | Evidence | Implementation |
|---|---|---|
| Base class | DLL registration `0x101401D0`, ctor `0x1013FC40`, vtable `0x1032F580` | `GPE_Destructible`, hash `8F016E05`, Entity base, `m_DamageEffectAtDestruction` at `+0x1A8`. Start `0x10140140` calls Entity start and sets custom bit 4. Hittable `0x1013FD50` refuses weapon type 9. |
| Generic class | Registration `0x10143740`, ctor `0x101411A0`, vtable `0x1032F6E0` | `GPE_Destructible_Gen`, hash `5027393E`. Health, threshold, delay, automatic health loss, reaction/exclusion types, animation arrays, sounds, FX and trigger lists come from reflection, including class defaults. |
| Reset/init | `0x101434C0`, `0x10140190`, `0x10143460` | Reset current health to total, reset hit/destruction flags and timers, enable the MOTION modifier, create current action node type 2, initialize sound helper. Entity init queues spawn; register `CB_Paf` on this object's rank-0 modifier. Trigger binding uses the existing host Trigger lifecycle (T70). |
| Accepted damage | `0x10141DD0` | Damage must be strictly greater than threshold. Reaction types 0–5 select bits `8000`, `100`, `200`, `1000`, `800`, `100000`. Otherwise apply the exclusion array; exclusion 6 rejects crossbow weapon type 4. No bullet-only filter. |
| First/subsequent hit | `0x10141DD0`, `0x10142630`, `0x10142830` | Alert `MiniMap_Danger`, derive radius from the explosion's player curve, attach idle FX once, run first-hit triggers. While health is positive attach impact FX at the hit, subtract damage. Keep a player attacker only (type `0x15`); cache hit type/position/normalized direction/damage. Play the applicable action, hit triggers and sound. Hit-test flag is consumed by `TrigTest_Paf`. |
| Leak timer | `0x10141B30` | Once first hit and automatic health loss enabled, accumulate until the timer is at least 1; on the **following update**, subtract one `m_DamagePerSecond` dose and reset the timer. Not continuous `dt * damage` and not catch-up ticks. |
| Destruction states | `0x10144300`, `0x10144260` | Force tests are both evaluated, combined by `i_logicalTest`; exhausted health enters state 2. Count down the authored delay, destroy once; state 3 is cleanup if the destruction trigger selected mode 0. Preserve the hit timer's state-reset order. |
| Damage effect | `0x1013FDC0` | Duplicate the referenced effect at the object's position. Cast down 2 m from body 0's AABB centre (object position without a body), default query parameters, ignore this object, world/context 0, one hit. Orient to the hit normal; apply the zone with offset `(0,0,1)`, player attacker or null, weapon `-1`, then start. |
| Destruction dispatch | `0x10142580` | Start damage effect, zero health, switch hit feedback to destroyed, play destruction sound (default item 2), set custom bit `0x100`, run six destruction triggers. No direct recursive chain-reaction shortcut. Another barrel is damaged through the shared effect's regular overlap/paf pass. |
| Trigger action | `0x10142930`, stock registration `0x10144090` | `TrigExec_ObjectDestroy`: destruction action, optional single-object dust and extra-object copies, orientation, optional bullet forwarding; mode 0 requests cleanup after action, other modes swap visual 0 off and visual 1 on (`0x101428B0`). Optional GRP dust remains T204. |
| Removal | `0x10142400` | Stop tracked hit/idle sound lists, destroy attached idle/impact copies, and request object destruction when its action is finished (or there is no action kit). |
| Script tests | `0x101433B0`–`0x10143400` | Stop-text flag, destroyed/not-destroyed tests, consume-hit test, percentage health threshold (`m_Threshold`, `m_InvertResult`). |

The optional dust ground ray deliberately asks for **local** centre of mass
(body vt+`0x58`, EXE `0x725AB0`), falling back to object position only when it
is zero, as `0x10142930` does. The ABI now exposes that existing MOTION getter;
it does not substitute world COM. The damage-effect ground ray above instead
uses the AABB centre. These are different original callers.

**Data inspection (not a runtime check):** 26 barrel/gas-tank `.reflx` records
found by their asset names all name `GPE_Destructible_Gen`, have total health
**90**, and carry the same `TriggerParam`: `o_mode=0`, null dust/position,
false orientation/duplicate/transmit flags and an empty extra-object array.
Examples: `GPE_BarrelExplosive.reflx` `E420193E`, `DA900651`;
`GPE_GazTank.reflx` `E420195C`, `DAD035F1`; small tank `DAD03603`.
Automatic health loss and its dose are read from each file (10 or 15 in the
inspected variants), not fixed to those numbers in code.

Barrel effect object **`A6D005FB`**, reflection **`A6D005FC`**
(`Effect_Zone_Explosion_RedBarrel`), supplies type-2 persistent fire, a 6 s
persistent duration, a 1 s per-target paf interval, deployment speed 30,
player/other damage curves and a radius-20 shake action 10. Tank effect
**`5AD05708`**, reflection **`5AD05709`** (`Effect_Zone_Explosion_TankGas`),
supplies its own curves, effect and impulse tuning. Both add effect-type bit
**`0x200`**. Damage, LOS, impulses, gore, sound and camera/rumble consumers
remain the shared explosion/actor paths already described in §6 and §§8–9.

**Correction to an older trace:** `0x1004EA90` asks for class `E6D23CD1`,
which `0x10182C70` registers as **`rabbids::GPE_Raven`**, not a destructible.
Its existing melee/scanner omission is not a reason to route barrels through
that helper. Its runtime behavior is unchanged in this commit.

### 11.2 Explosive zombies can ignite targets [V]

The path is already wired by commit `34b1427e`, and was re-read for this request:

- `BunnyActor::explode`, **`0x10096150`**, applies/starts the stored explosive
  zone (created by `0x100994A0` / `0x1009B4D0`).
- **`0x10041610`** sends the shared explosion paf to its eligible, visible
  overlap targets; the default explosion type is `0x1002`.
- Actor dispatch **`0x10255510`** sends type bit `0x1000` to explosion-hit
  behaviour **0xF**.
- Behaviour entry **`0x10260470`** calls **`0x10254B40`** before the common hit
  response. That function advances `DAT_1035C010` and compares the scaled draw
  with actor `+0x214`, **`m_DamageExplosion_BurningProbability`**. A successful
  draw calls burn start vt+`0x118` with the explosion flag set.
- Fire-bit damage also reaches burn start via the `0x200` branch of
  `0x10255510`. Barrel/tank data explicitly supplies that bit; no unconditional
  ignition is added to explosive zombies and no burn probability is invented.

This reuses §8's burn behaviour, animation, duration/damage and CharacterVFX
work. It needs runtime validation alongside that commit; the source trace
alone does not establish that flame rendering or all burn outcomes work.

### 11.3 Remaining generic-class boundaries [I]

T204 identifies optional paths outside the 26 barrel/tank destruction stocks:
GRP dust activation/placement natives; the kick-only (`m_ReactPafType=0`) HUD
hint; the material-hit helper driven by runtime submaterial slot `+0x68C`
(ctor sets `-1`); and the base's optional destruction-owner callback
`0x1013FD60`. These are **not claimed complete**. The active barrel/tank paths
above do not supply dust, extra objects or forwarded bullets in their stocks.
The class is registered generally, so other destructible prefabs must be
included in Claude's review rather than assumed unchanged. Existing query
ordering/shape gaps remain T201; the legacy no-MOTION body wrapper remains T37.

### 11.4 Claude handoff — pending, do not run a full suite on this laptop

Branch: **`codex/fire-explosives`**. Preceding untested commits:
**`34b1427e`** (molotov/fire/water), **`086de71c`** (corpse decay/ashes and
authored-disabled molotov TRG). Their previous DLL traces and validation
lists are in §§8–9. The barrel follow-up also changes the physics C++ ABI:
rebuild engine and gamecode together in an isolated build directory.

The user requested **no compilation, tests, regressions or runtime probes**
for this implementation pass. None were performed. Claude should:

1. Build and review the new class and existing loader integration, including
   the rank-0 hit recipient, MOTION body, action node and authored trigger
   binding. Keep saves/config in scratch folders.
2. Shoot a barrel, a large tank and a small tank: record hit damage, health,
   first-hit leak, timer, trigger and effect start, action/prop removal and
   sound cleanup. Include several shots and a single nonfatal shot followed
   by the automatic leak countdown.
3. Place adjacent props; establish bullet → barrel → tank and grenade/fire →
   prop propagation through ordinary effect pafs. Check a blocker, player
   damage, zombie damage/burning and prop/ragdoll impulse.
4. Exercise a real explosive-zombie blast against nearby live zombies, logging
   the existing draw/probability and burn entry. Include failed and successful
   draws; a failure is valid retail behavior, not justification to force burn.
5. Check destruction/reinit/area reload and a nonexplosive generic destructible;
   review the T204 optional paths separately. Revisit affected minimap danger
   icons, hit scripts, placed-body sounds and prop visuals.
6. Run **targeted** throwable/flare/mine/grenade/molotov/fire/explosive-zombie,
   corpse/decay and prop cases, at most `-j 2`; no full suite was requested for
   this handoff. Add explicit barrel/tank cases. Audit actual differing case
   names before merging; no baselines were regenerated or pre-approved here.

**Expected differences, not measured:** previously inert Gen props now take
hits, leak, explode, damage/ignite nearby actors and props, notify their danger
icons, and disappear after their authored actions. Levels containing Gen
instances now execute their Entity reset/init/start and destruction triggers.
Burn/decay differences from the preceding two commits remain as listed in
§§8–9. No claim is made that unrelated outputs are identical without checks.
