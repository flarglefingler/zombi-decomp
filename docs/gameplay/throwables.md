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

**Open dependency (T200):** inside `0x100498B0`, flare/molotov types `0x55` / `0x52` hide their idle effect and request destruction if body vt+`0x130` is nonzero. EXE `0x7257B0` returns the body's floating-zone pointer at `+0x98`. Floating-zone membership/buoyancy is not implemented by the engine, so water extinguishing remains absent. This is not a contact-code or crossbow test.

Also pending the subsequent numbered pieces: fire/explosion response, throw statistics (`0x1004B1F0`, indices `0x14`–`0x16`), and the molotov's unsupported non-XMen trail. Existing effects firing in these cases are not proof of their fidelity.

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

[V] The flare is not a new effect class. Projectile `5AD04492` rests using reaction 2 (`speed² <= 0.15`, `0x100498B0`), then creates `Effect_Explosion` `5AD04494` / reflection `5AD04497`. `0x10044F30` excludes flare/molotov effects **only in water**, through `0x10044CC0`. The old implementation excluded these types on every impact. MOTION floating-zone membership remains T200; dry-land effects now run.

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

Needs retail: compare perceived flare brightness, smoke density and attraction timing with the same dry-land throw. Water extinction remains an engine dependency, not a substitute ray for MOTION bodies. Colour curves and the generic `GFX_LightAnim::m_FXs` branch remain T67; the flare does not use them. Section 6 covers grenades; molotov effects remain a subsequent piece.

## 6. Grenade (piece 3)

### Traced behavior

- [V] The hand grenade remains `Projectile_SentFromHand`, reaction 1. `Projectile_Grenade.reflx` (`5AD04095`) sets `m_CollReact_TimerBeforeEffect = 4`. `0x100498B0` increments this timer during flight, independently of first contact; at expiry it dispatches event 7. Bounces/rest do not restart the fuse. Launch, contact damping and replacement of the spent item are the piece-1 paths.
- [V] Its effect is `Effect_Zone_Explosion_Grenade` (`5AD0296D`, reflection `5AD0296E`), the same `Effect_Explosion` class as the explosive zombie. No grenade-specific damage or ragdoll implementation was added. Type 1 runs one damage pass (`0x1003EE70` → `0x10041610`) then finishes. Up to 16 overlapping damage zones are checked; a ray from explosion position + 0.5 m to each target's bounding-volume centre uses mask `0x801` and up to four hits. A static/keyframed obstacle with positive game-material penetration coefficient blocks that target. Damage uses **horizontal** distance, not the ray's 3D length.
- [V] The shipped curves are `5AD002E9` (`crv_damagebydistance_zone_fragmentation.crv`) and `5C001C54` (`..._MC.crv`). Both end at 6 m; beyond that `0x10011490` gives no damage. The normal curve is 300 through 1.5 m, then linear to 100 at 6 m. The player curve has steps at 1.5, 3 and 5 m: 105, 75, 50, then approximately 30 (its final segment slopes to 29.91206 just short of 6 m). Boundary and interpolation behavior remain the shipped curve evaluator, not rounded ring constants.
- [V] The grenade's paf is `0x1001`, with its owner and type `0x51`; existing actor dispatch `0x10255510` routes explosion hits into behaviour `0xF` (`0x10260470`). That path supplies the radial ejection, damage threshold, severed parts and gore already used by explosive zombies ([zombie_types.md](zombie_types.md) 6.4, [gore.md](gore.md) 5.2). The player's hit uses behaviour `0x57`. Its health write (`0x10255280`) calls hurt rumble `0x102558A0` → `0x102BE6B0`. The grenade effect itself adds no separate rumble call.
- [V] **Newly wired prop impulse**, `0x1003F3A0` → `0x100407A0`: gated by `m_GenerateAoEPhysic`, not spitter, and either GPE, grenade (`0x51`) or type `0x12F`. The explosive zombie has weapon type −1 and does not enter it. Default force is 20; default radius is `max(curve reach) × 0.5 × 2.5`, hence 7.5 m for this grenade. Sphere overlap uses context 0, world 0, mask `0x110800`, all-mask 0, maximum 16 shapes. Each nonstatic hit receives an impulse from explosion to its world centre of mass, magnitude `force × (1 − 0.3 × clamp(distance / radius, 0, 1))`, through body vt+`0x30` with both switches set. There is no LOS test, no body deduplication, and no zero-distance guard in the DLL. The filter matters: the supermarket office chair's group-12 flags `0x10A8` do not intersect this mask; package props in group 1 do. Ragdoll response to a living zombie's damage remains behaviour `0xF`, independent of this prop query.
- [V] Existing sound/effects stay data driven: `0x1003F3A0` plays item 3 within 9 m (3D), otherwise 4; surviving players within the damage radius also get item 6. `VFX_Explosion_Generic_Grenade` (`58008C90`) supplies the particles, projected scorch and shared `GFX_LightAnim` flash. `0x10040E50` places/orients the effect against the floor below. The effect emits a 35 m, 3 s, priority-1 stimulus. The water-sound call `0x102A4EB0` is now wired for the existing water test; water membership of thrown flare/molotov bodies remains T200.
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
