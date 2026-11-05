# Throwables, fire and explosives

[V] PC DLL, EXE and data verification, 2026-10-15. The five roadmap pieces are separate: item handling and flight; flare; grenade; molotov/fire; explosive props. **Item handling, flight, the flare, the grenade, mines, the molotov and its fire, burning, water, and the barrels and gas tanks are implemented**, with their remaining boundaries below. Mines and their test/integration boundaries are in §7; the throw's live fixes in §8; the molotov, fire and water in §9; the corpse decay and the molotov's trail in §10; the barrels, tanks and chain reactions in §11.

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

### 1.1 Held Molotov effects and sound

[V] Rechecked 2026-10-20 against the DLL, EXE and shipped resources:

- **Following the wick:** `580097E1` uses PAR `580097DF`, element flags `0x107`, and `Fire1.pam` (`580097EA`), flags `0x11004`. EXE `0x4E6FD0` has a separate `!0x40 && 0x1000` branch: add the emitter's translation delta to existing particles after motion, without rotating their velocity/acceleration. The host previously required both bits, leaving this flame behind in world space. The missing branch is now mirrored. The authored rate (7 particles/s), size and `(0,0,0.24)` link offset are unchanged; no extra flame was added. The existing both-bits affine-follow path remains intact ([VFX](../formats/vfx.md)).
- **Putting it away:** weapon-puppet control override `0x1005CDA0` calls the base control, forwards to the linked puppet, sets idle effects' render/apply to `apply || render`, and sets the four cartridge references' render likewise. Previously only the base puppet was hidden: the idle effect remained registered after the weapon moved to the player's feet. This override is now implemented (T82(2) retired).
- **Idle audio:** `0x10052CC0` clears `+0x690/+0x691`, plays item 11 into list `+0x67C`, then arms the loop. Update `0x100502C0` waits for that list to finish (`0x10039C30`), plays item 10 into `+0x668` through `Entity::playSound` (`0x1025C000`), and marks it playing. Disarming `0x10059120` and projectile launch `0x10051F40` stop the started loop (`0x1025C080` → `0x10274FF0`), play item 11 and clear both flags. The first-person kit `C2D01831` selects bank `C2D0181F`; item 10 is `C2D05069`, `Wea_Def_Molotov_InHand_Fire_Lp.set`, and item 11 is null. Thus the shipped loop starts on the next update; no ignition/extinguish sound was invented.

Targeted checks against main `7581d91b`, scratch saves/config, two workers:

- `particle_follow`: two assertions pass for translation-only follow versus world-space particles, including unchanged velocity under emitter rotation.
- `molotov_held`: three assertions pass across equip, unequip, re-equip and throw: the idle effect is registered only while held, the authored rate/scale remain 7/1, and exactly one held loop starts/stops with it.
- `throwable_molotov_hand` and new `throwable_molotov_hand_move`: inspected before/after renders. Respectively 12,793 and 170,721 pixels differ above tolerance (max 153/218). The moving capture previously shows detached flame away from a dark wick; now the flame follows the bottle.
- `throwable_molotov_flight`: all non-sound lines identical. Audio adds the held loop at frame 102; subsequent randomized sound volumes change with its random draws. Launch, contacts, inventory and behaviour are unchanged.
- `hunter_shells` and `spit_on_cam_move`: pixel-identical. `hunter_reload_both`: identical, 524 lines. These cover cartridge control and the existing affine-follow particle path.
- `molotov_wall`, `molotov_burn_zombie`, `molotov_water_out`: completed, but no local pre-change baselines existed; these are execution checks, not identical comparisons. No full suite was run.

### Scanner handback follow-up (2026-10-20)

[V] `Weapon_Entity` init `0x10059B80`, instructions `0x10059D28`–`0x10059D42`, stores its initial duplicated puppet in the first-person context at `+0x2F0` through `0x1000B810`, then sets that puppet's kind to 1. The host set the kind but omitted the context write. After the scanner's puppet swap, `0x10059200` therefore copied a fresh first-person puppet with an empty idle-effect reference, while the original retained the hidden flame. Re-equipping kept selecting the new copy. The context now retains the initial puppet, as the DLL does; no effect recreation or scanner-specific workaround is added.

`molotov_held` now opens the level-2 scanner while holding the Molotov, releases C, then switches away and back. It fails at frame 540 on `49179925` (old flame hidden/unregistered), and passes after the fix: live particles, render registration and exactly one held-fire loop before scanning, after handback and after re-equip. Existing equip/unequip/throw assertions also pass. Targeted comparisons against `49179925`: `scanner_lowered_tv` pixel-identical; `hunter_reload_both` identical (524 lines). Scratch saves/config only; no full suite.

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

**Water:** `0x100498B0` and `0x10044CC0` use the floating-zone interface (EXE `0x7257B0`); checked in §9.4.

Fire and explosions are in §6 and §9–11. Still pending: the throw statistics (`0x1004B1F0`, indices `0x14`–`0x16`, T200). Existing effects firing in these cases are not proof of their fidelity.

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

[V] The flare is not a new effect class. Projectile `5AD04492` rests using reaction 2 (`speed² <= 0.15`, `0x100498B0`), then creates `Effect_Explosion` `5AD04494` / reflection `5AD04497`. `0x10044F30` excludes flare/molotov effects **only in water**, through `0x10044CC0`. The old implementation excluded these types on every impact. The floating-zone caller is checked in §9.4; dry-land effects were checked in piece 2.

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

Needs retail: compare perceived flare brightness, smoke density and attraction timing with the same dry-land throw. Water puts the flare out (§9.4). Colour curves remain T67. The flare uses neither those nor the `GFX_LightAnim::m_FXs` list ([VFX](../formats/vfx.md#electrical-sparks)). Section 6 covers grenades; §8 records the untested molotov/fire implementation.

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

## 9. Molotov and fire

[V] Implemented by Codex (2026-10-16, unbuilt), then built, re-read against the DLL and checked
(Claude, 2026-10-16). Flight, equip and throw are the disposable path (§2–4, §8).

### 9.1 Impact, falling liquid and zone [V]

`Projectile_Molotov.reflx` (`5AD04027`) selects effect object `5AD0402A`, whose reflection is
`Effect_Zone_Explosion_Molotov.reflx` (`5AD0402B`), with `m_Explosion_WaitBeforeExplode` 0.2: the
effect's start (`0x100414A0`) waits (event 6, state **7**) instead of exploding (event 7, state 8).

- State 7's enter, `0x1003FE70` (weapon type `0x52`): the effect moves half a metre along its
  normalised apply offset (back toward the thrower) and keeps that start (`+0x288`); kit item 10
  within 9 m (3D) of the first player, else 11 — empty in the shipped kit (`Effect_Zone_Explosion_Molotov.skm`
  has items 3, 4 and 5 only), so nothing plays; `m_VFX_Falling` (`06D115CB`) and
  `m_VFX_ExploGlasse` (`06D115DC`) are copied there, rendered and applied. Two rays in query
  context 2, world 0, one hit, the reset mask without `0x6000` (`0x50801`): from 0.25 m along the
  offset back 2.75 m (the wall: the copies' Y its normal, else against the offset; their Z the
  falling copy's banking, `vt+0x30`), and from 0.1 m above down 20 m (the landing, `+0x270`, else the
  start). The wait becomes 0.2 s per metre of the fall (`+0x214 × |start − landing|`).
- State 7's update, `0x1003F000` / `0x10042BF0`: the falling copy moves linearly (clamped) from the
  start to the landing over the wait; then the effect takes the copy's position, the copy's
  particles are let go (`SFX_ParticuleAutoDestroy`, `0x1011FDF0(1, 1)`; another class is destroyed)
  and event 7 starts state 8. The clock advances last.
- State 8 (`0x1003F3A0` / `0x1003EE70` / `0x10041610`, the grenade's and spitter's existing code):
  zone type **2**, deployment 30, the persistent duration **6 s**, a paf per target every **1 s**,
  the player's and the others' curves (`5C002797`, `5AD002EB`), the blocking ray; the fire's
  persistent object `7A3000FD`; kit item 3 within 9 m, else 4, and the loop item 5.
- `m_EffectsType` (`0x1003B9E0`), previously not read: with `m_EffectType_WithBase` 0 every
  `rabbids::Effect_Type` ORs its type (the molotov's `0x200`) and adds its damage bonus (0) to a
  nonzero paf; mode 2 zeroes it. `0x1003BBE0`'s mode-2 copies of each entry's model are made.

Measured (`molotov_wall`): thrown up at the Safe House room's far wall, it breaks at 3.1 m over the
floor (frame 258, (−83.90, 8.62, 61.04)); the burning liquid falls 2.26 m in 0.4511 s (0.2 s/m), its
copy at 61.04, 60.87, 60.62… m every three frames; state 8 then grows the zone to 3 m with item 3 and
the loop; the fire burns 6 s and ends (state 9). Thrown level (`throwable_molotov_flight`) it breaks on
the floor 12 m out (frame 258), falls 0.045 m (0.0091 s), and the fire starts at frame 260: before
this work the effect's state 7 was the zone's default (destroy), so a molotov made no fire at all.

### 9.2 Burning actors [V]

Re-read: `0x10255510` (dispatch), `0x102543F0` (Actor's burn start), `0x10095920` (BunnyActor's),
`0x10260270` (behaviour 10's enter, from its bytes: Ghidra has no function there), `0x102619A0`
(its update), `0x1025FB70` / `0x102602B0` / `0x102618E0` (behaviour 0xB), `0x10254B40` (the
explosion's roll), vtables `0x10346528` / `0x10324410`; zombie_types.md 12.

- Any paf with bit `0x200` ends in vt+`0x118`(paf, 0) after its type's behaviour (`0x10255510`);
  the explosion behaviour 0xF calls it with 1 when `0x10254B40`'s draw is under
  `m_DamageExplosion_BurningProbability` (`+0x214`). One burn at a time (`+0x314`); an ended one is
  released in the actor's update before the pafs (`0x10253210`).
- BunnyActor's start (`0x10095920`): unless quiet or armoured (`+0x4F8`), above 1 HP, not crossing,
  its puppet without custom flag 8 nor in categories 7, 2, 3, and behaviour 7 allowed: a 1-damage
  `0x101` flinch (`0x10010500`: the paf's direction, position and sender, weapon type 1, a default
  body part) started directly as behaviour 7 (`0x10262650`); then the Actor's (behaviour 10).
- Behaviour 10 (no channels, priority 5): enter copies `m_BurnDuration` (`+0x238`),
  `m_BurnDamageTimer` (`+0x244`) and `m_BurnDurationAfterDeath` (`+0x23C`) and starts the flames;
  each update counts down the duration and the tick; dead (at the update's start), only the
  after-death clock; alive with the tick at 0, a paf of `0x200` with `m_BurnDamageAmount`
  (`+0x240`), the molotov's weapon type kept (else −1), the actor's position, direction (0,0,−1), no
  body parts: lethal behaviour 0xB (kill), else behaviour 8, and the tick again. Over when either
  clock reaches 0: dead, no revival (`+0x2C4`); the flames stopped. Abort returns 3; its exit is empty.
- Behaviour 0xB (`0x88` bytes): the hit's enter (the action's, the death generic, the damage), no
  revival, the flames, with a ragdoll `+0x283`/`+0x284` and commands `0x32` = 0, `0x33` = 1, the
  generic `0x10001B` (b2 set), category 2; its exit stops the action and the flames.
- CharacterVFX (`0x10265A60`, `0x10265B20`, `0x10265C10`, `0x1026AC20`'s tail): on, unless decaying
  or disabled, channels B and D off and C on, `m_Burning_SFXTemplate` and `m_Burning_LightTemplate` on
  `m_BoneId_Default`, sound item 100; each uncut forearm its `m_BurningArm_SFXTemplate`; off, the
  copies let go, channel `0x10` (BlackBurnt) on at 0, a 1.5 s fade of C's and `0x10`'s parameter
  `0x10006`, after which C goes off; the decay descriptor takes `m_Burning_Decay_SFXTemplate`. The
  corpse's quiet test (`0x10265D00`) resolves the burning copies.

Measured (`molotov_burn_zombie`): a subway zombie walking into the fire is hit by its `0x200` paf
(50, frame 337): the flinch (1 HP, behaviour 7) and the burn (10), the flames on its body and both
forearms, `Zmb_Gen_Sfx_Burning_Lp`; every second a tick of 50 (behaviour 8) while it keeps attacking;
the seventh tick kills it (behaviour 0xB, the death generic, then 2); the flames stop 2.45 s after the
death (`m_BurnDurationAfterDeath`), and the BlackBurnt fade ends 1.5 s later. The fire's own pafs on a
zombie only ignite: the damage is the burn's ticks (`0x10255510` has no damage path for `0x200`).

### 9.3 The player [V]

`0x100E16D0` sets `+0xF80` to 3 s on an accepted paf with `0x200` (`0x100E19C2`, inside the alive
branch); `0x100E1260`, after the spit and water screens in `0x100DB2E0`, counts it down while alive
and keeps the third-person puppet's FX item 0 running while it is positive (`0x1007E9E0` /
`0x1007EAB0`). The damage is the fire's own paf (25 from the molotov's player curve at 2.4 m, once a
second while in it, `molotov_burn_zombie`).

### 9.4 Water [V]

`0x10044CC0` asks the MOTION entity's body 0 for its floating zone (vt+`0x130`, `0x7257B0`, the
engine's `zd_FloatingZoneGet`, water.md 2.5); only an object without a MOTION entity casts the old
rays. In flight (`0x100498B0`), a flare's or molotov's body in a zone hides its idle effect and asks
for the projectile's destruction, and the impact's effect (`0x10044F30`) is skipped for those two in
water. Measured from the front swamp's bank (−115, −30, facing west): `flare_water_out` — the flare
reaches the water 15 m out at frame 266 and is gone, no impact, no flare effect (main's floats on,
bouncing, its idle flame burning); `molotov_water_out` — likewise at frame 264, no fire.

### 9.5 Checks

See §11.5 for the whole round's runs and every changed case.

## 10. Decay and the molotov's trail

### 10.1 Corpse decay and ashes [V code; not reached in the checks]

| Path | DLL | Mirrored |
|---|---|---|
| Scheduled | `0x10253210` (`0x102538DC`–`0x10253942`), factory `0x1010C290` | The death over, no revival (vt+`0x180`), vt+`0x178` false (Actor and BunnyActor), vt+`0x19C` and the table's slot 3 allowed: behaviour **3**, resumable, priority 6, channels and blocked `0xBF`. |
| Allowed | `0x10254C30`, BunnyActor `0x10095C40` | Released by the enemy manager's cadaver cap (`+0x2C5`), the finishing blow's (`+0x660`) and the loot's enter callback (`+0x68`) not in use; the serum's (`+0x8D0`) has no mirror (T38) and counts as idle. |
| Enter | `0x10262B30` | The first puppet's soft collision off (vt+`0xE0` → `0x10012C80(0)`); its MTN 0 not applied, the other MTNs' bodies' query flags 0 (body vt+`0xA0`, `0x728DA0`); its zones (`0x13`) not applied; a literal 7 s; vt+`0x1B8`. |
| BunnyActor's vt+`0x1B8` | `0x10095F60` (bytes) | `+0xE8B` set (read by the loot, the finishing blow and the hiss), CharacterVFX's decay. |
| Update, exit | `0x10263440`, `0x10262D50`, `0x1006D370` | vt+`0x1BC`; done at 0; exit: the enemy puppet's effects reset (vt+`0x18C`: `0x1008D920` → `+0x5D4` = 100, `0x100D01A0` → `0x10274510` + CharacterVFX's clear), then the entity manager's destroy list. |
| CharacterVFX | `0x10265D90`, `0x102661A0`, `0x10266160`, `0x1026AE00` | As Codex wrote it; re-read, matching (the hit, splash, mouth, puddle, burn, head, explosion, jammer, ghost, super, spitter, screamer and curtain cleanup in the DLL's order; channel B on, `0x1C` = 0; the template at the bone's frame; Hips alignment against the ragdoll's contact normal, entity vt+`0x80` → `+0xDC` report `+0x6C`). |

Not reached by the checks: no case releases a corpse (the cap is `ms_MaxCadaverCount`, 8; the
subway's pre-dead zombies keep theirs). Electrified variants stay with T65.

### 10.2 The molotov's trail [V]

`Projectile_Molotov.trg` (`5AD04101`, version 14) is generator type **0**, which `0x818F60` /
`0x761F50` give no generator: the loader reads its header and material and draws nothing. Before,
it failed with "TRG: expected XMen type 4" (the warning is gone from `throwable_molotov_flight`).

## 11. Barrels, gas tanks and the explosions' fire

[V] Implemented by Codex (unbuilt), corrected and checked (Claude, 2026-10-16). Code:
`rabbids/gpe/destructible.*`.

### 11.1 The classes

`rabbids::GPE_Destructible` (`8F016E05`, `0x1C8` bytes, registration `0x101401D0`, constructor
`0x1013FC40`, vtable `0x1032F580`; base Entity, rank 30 by `0x100A09B0`): `m_DamageEffectAtDestruction`
(`+0x1A8`); its start (`0x10140140`) sets custom bit 4; hittable by every weapon but the boots
(`0x1013FD50`). Its owner (`+0x1B0`) is a `rabbids::GPE_Destructible_Group` (`0x10144C70` →
`0x10140120`), told of the destruction (`0x1013FD60`); no shipped object has that class, and the
callback `+0x1C0` is only cleared: nothing to mirror.

`rabbids::GPE_Destructible_Gen` (`5027393E`, 2000 bytes, registration `0x10143740`, constructor
`0x101411A0`, vtable `0x1032F6E0`): 28 shipped instances (26 barrels and tanks: `PFB_GPE_BarrelExplosive`,
`PFB_GPE_GazTank`, `PFB_GPE_GazTankLittle`, 90 HP, leaking 10 or 15 a second, excluding melee
and crossbow bolts (`m_ExcludedReactPafType` [5, 6]), their destruction `TrigExec_ObjectDestroy`
with mode 0 and no dust, the barrels' also `Exec_PlaySnd`; two ladders, 5 HP, no triggers).
`m_ReactPafType` is −1 for all (the class default).

Each barrel object also lists a particle system of its own (`PFB_GPE_BarrelExplosive*.par`, a
BarrelOnFire set) whose modifier header has neither the apply nor the render bit: its init
(`0x759960` → `0x63EBC0`) leaves it off and nothing turns it on, so an untouched barrel shows no
fire ([formats/vfx.md](../formats/vfx.md), Systems on run-time objects). Its fire is the kit's
`VFX_Fire_Generic_BarrelOnFire.obj` (`m_VFX_Idle`), copied at the first hit; with the barrels
entities, ours rendered the own system from the start (2026-10-16 to the fix): Brick Lane's Market
Street barrels burning before anything happened, as blocky squares, since its emitters cut the
flame textures into 8 × 8 and 8 × 4 tiles (`barrel_market_idle`, `barrel_market_burning`).

### 11.2 Hits, leak and destruction

| | DLL | Behaviour |
|---|---|---|
| Reset | `0x101434C0` | Health to the total; the flags and timers cleared, the hit timer −1; the zone, action and sound kit modifiers; MTN 0 applied; the state 1 when a force test has a method; the action node; the sound helper; the destruction list untracked. (The material flash `+0x6DC` needs a slot `+0x68C` ≥ 0: the constructor's −1 is never changed, so it never has an instance.) |
| CB_Paf | `0x10141DD0` | Above `m_DamageThreshold` and accepted (`m_ReactPafType` 0–5 takes `0x8000`, `0x100`, `0x200`, `0x1000`, `0x800` or `0x100000` alone; otherwise every type but the excluded ones, 6 the crossbow's weapon type 4): hit (`+0x6B4`); its MiniMap_Danger applied, its radius the damage effect's player curve's reach (`0x101F0ED0`), alerted (state 7); the first hit: `m_VFX_Idle` at the object (Z its banking, the object its father) and `trigger_OnFirstPaf`; out of health it's depleted, else `m_VFX_IdleAtImpact` at the hit (Y against the paf) and the damage taken; a player sender kept; the paf's type, position, normalised direction and damage; the action (`0x10142630`), `trigger_OnPaf`, the sound (`0x10142830`, with a kit: Sound_OnPaf or 1, after the destruction Sound_OnPafAfterDestruction or 3); the hit timer 3 s, state 1. |
| Update | `0x10141B30` | (`m_ReactPafType` 0's kick prompt: [I] T204, no shipped object.) Sound_Idle once; hit and leaking, the timer counts to 1 s and the update after takes one `m_DamagePerSecond` dose; its danger applied while hit; out of health: depleted, state 2, the action and sound, the danger retired (`0x101F0EC0`). State 1 `0x10144300` (force test 1 then 2, `i_logicalTest` and/or; the hit timer's end → 0), 2 `0x10144260` (the delay, then once `0x10142580`; 3 when the trigger asked for the removal, else 0), 3 `0x10142400`. |
| Destruction | `0x10142580`, `0x1013FDC0` | The damage effect copied at the object, its Z to the ground 2 m under body 0's box centre (vt+`0x38`), its Effect_Zone applied (offset up, the player attacker, weapon −1) and started; health 0; the destruction feedback; with a kit Sound_OnDestruction (or 2); custom bit `0x100`; the six `trig_onDestruction`. |
| TrigExec_ObjectDestroy | `0x10142930` | The destruction's action; a dust (none shipped: its GRP branch is [I] T204) with its copies, orientation (OBJ_Rejoin, now in the table, or the transform and the ground under the local centre of mass) and o_destroy_object's copies; i_transmit_paf passes a bullet on (a 0.2 m ray; a Gen hit is reset first); mode 0 → removal after the action, else the first visual hidden, the second shown. |
| Removal | `0x10142400` | With a kit the hit and idle sounds stopped; the idle and impact copies destroyed; the object's destruction request once its action is over (a level object is switched off, a copy deleted). |
| Script tests | `0x101433B0`–`0x10143400` | StopText (`+0x6D5`), Destroy / NotDestroy (`+0x6B6`), Paf (`+0x6B4`, cleared), PafThreshold (`m_Threshold` percent, `m_InvertResult`). No shipped script calls them. |

The damage effects: the barrels' `Effect_Zone_Explosion_RedBarrel` (`A6D005FB`, a type-2 fire, 6 s,
a 3 m zone, a paf each second) and the tanks' `Effect_Zone_Explosion_TankGas` (`5AD05708`, an
explosion); both `m_Explosion_FromGPE` and `m_EffectsType` `0x200`, so their pafs are `0x1204`
(the first pass) then `0x200`: actors take the explosion hit and catch fire, props take the damage.

### 11.3 Chain reactions and ignition

There is no direct chain: an explosion's ordinary overlap pass (`0x10041610`) sends its pafs to the
props in its zone, whose CB_Paf takes them as any hit. The explosive zombie's blast, a grenade's, a
mine's and the barrels' and tanks' reach actors through behaviour 0xF, whose `0x10254B40` roll can
now set them on fire (§9.2); before, the draw was made and dropped.

### 11.4 What isn't mirrored [I]

T204: the kick prompt of a push-only prop (`m_ReactPafType` 0: the HUD's "Kick!", `0x100241F0`,
`0x1012E530`) and a dust with a GRP modifier (`GRP_ApplySet`, `GRP_RenderSet`, `GRP_OwnerPosSet`,
`GRP_SightSet`: the engine has no GRP module); no shipped Gen object uses either. The attacker is
held through the Entity's handle, not the DLL's pointer. The triggers bind at the object's init
(T70).

### 11.5 Checks (2026-10-16)

Build `engine/build-fire`; baselines from an unmodified build of main `9ddf3c4a`, regenerated for
the requested groups only (the branch's: `throwable_`, `flare_`, `molotov`, `fire_`, `mine_`,
`barrel`, `tank`, `explos`, `grenade_`, `gs_`, `minimap_`, `water_`; the opening's:
`flow_seq_safehouse`, `front_opening_generator`, `safehouse_`, `m01_run`, `flow_area_nightmare`,
`flow_nightmare_run`, `flow_session`, `dialogs_safehouse`, `dialogs_subtitles`, `missions_`; `-j 2`,
scratch saves and config). 114 cases: 48 identical (`safehouse_generator_off`,
`safehouse_arrival_dark` among them), 66 differ, for the causes below. A run with the Gen class's
registration taken out (`fire_new_nogen`, the first round against `061fe838`) separated causes 1
and 2; the same build with the direct starts' mission fixture switched off and on separated cause 3.

**New cases** (no main counterpart; each run twice, identical): `molotov_wall`,
`molotov_burn_zombie`, `flare_water_out`, `molotov_water_out` (§9), `barrel_shot` (the swamp
barrel: 90 → 13 at the first Browning shot, its idle fire, its leak, the second shot, the RedBarrel
fire 6 s), `barrel_fire` (render, inspected: the fire burning where the barrel stood),
`tank_leak` (the subway tank: 13 HP after the shot at frame 122, a 10-HP dose at frame 190 and 247,
destroyed at 4.1 s, the TankGas explosion's `0x1204` pafs to the player (50) and two zombies, its
danger on the minimap from the hit to the explosion), `barrel_chain` (`--opaf` on the Tower
beach's barrel: its RedBarrel fire's `0x200` pafs (50) set off the gas tank 2.9 m away 1 s later;
the explosions push the third barrel).

**The grenade cases re-aimed** (inputs only, in both builds): `grenade_damage`, `grenade_blast`,
`grenade_props_impulse` and `grenade_props` look down 200 units before the aim (one mouse step):
at that pitch the full-speed throw (§8) leaves at 8.1 m/s and lands 2.7 m out as the 5.7 m/s
throw they were written for did (the subway: (5.67, −4.70), 8.3 m from the gas tank, which stays
out of the 6 m blast; the zombie takes 222 at 3.7 m; the packages are within the 7.5 m impulse
radius; in the supermarket the player takes 50 and the group-12 office chair stays asleep).

**Cause 1, the fire work** (differs with the Gen class out too): `throwable_molotov_flight` (the
molotov's fire now starts, its loop and `Explo_Flame_Far` at frame 259; the TRG warning gone; the
later random sound choices shift); `mine_catacombs`, `mine_gas_station`, `mine_zombie`,
`zombie_type_explosive`, `grenade_damage`, `grenade_props_impulse` (an explosion's burn roll,
`0x10254B40`, now sets a zombie alight: `VFX_Zombies_Generic_Burning`, its forearms',
`Zmb_Gen_Sfx_Burning_Lp`, the burn's ticks).

**Cause 2, the props are entities** (identical with the Gen class out): the levels with Gen
objects (the Safe House's three tanks, the front swamp's tank and two barrels, the Tower beach's,
the Brick Lane supermarket's) now run their resets, inits and starts; each init queues the
entity's spawn (`0x10143460` → `0x1025CAA0` → `0x102A70E0`), and the entity manager's five units a
update (`0x102A71F0`) make the boot's set-up end a frame later (the flow's event `0xB` at B34
instead of B33 in the Safe House), so every later spawn, the AI's first updates and their random
draws move: the throw's cone draws (`throwable_flare_range`'s press: 0.14635 / 0.42554 instead
of 0.95425 / 0.69955) and so the flights of `throwable_flare_quickslot`, `_flare_range`,
`_grenade_release` (384 pixels), `_grenade_repeat`, `_last_no_fallback`, `_pitch_velocity`,
`_sprint_aim`, `flare_attraction`, `flare_lifetime`, `flare_burning` (the flare comes to rest
under the table: 310,777 pixels), `grenade_blast` (787,088 pixels; the blast and the dismembered
zombie both there), `mine_place_return`; the B-frames of `dialogs_rebirth_film`,
`dialogs_rebirth_reminder`, `dialogs_safehouse`, `dialogs_subtitles`, `minimap_lists`,
`minimap_markers`, `minimap_sonar`, `minimap_pip` (6,540), `minimap_pip_sonar` (32,013),
`grenade_props` (a dialogue 2 frames earlier); the swamp's `water_corpse_blood` (1,915),
`water_corpse_blood_after` (2,029), `water_corpse_blood_fx`, `water_corpse_float`,
`water_player_deep`, `water_prop_float`; the Tower beach's `zombie_explosive` (4,482),
`zombie_explosive_corpse` (334), `zombie_type_explosive_corpse`.
Also in this round: the boot's frames alone (the same lines, at other frames) in
`flow_seq_safehouse`, `front_opening_generator` (the New Game's Safe House: play at 9567 instead of
9566; the generator lights the room as on main), `flow_area_nightmare`, `flow_session`, `m01_run`,
`streaming_safehouse_m02` (play after 37 frames instead of 36), `missions_complete`,
`missions_generator`, `minimap_lists`, `minimap_objective_arrow`; `flow_nightmare_run` (the Safe
House's arrival spawns its zombies in another order, so their outfits and idle categories draw
other values); `safehouse_card_door_half` (1,684 pixels of far specks), `safehouse_collision_dynamic`
(17,712: the subway zombies' poses, play at B43 instead of B38), `video_safehouse_bob` (34,452: the
cinematic a frame on); `minimap_travel` (the travel's loading counts: two copies fewer dropped, one
object more taken in, not traced further). And the props' own dangers: `GPE_Destructible_Gen`'s
update (`0x10141B30`) applies its `MiniMap_Danger` only while it's hit, so an untouched barrel or tank
is no longer on the dangers (main lists them from the data's own apply, [minimap.md](minimap.md)):
`minimap_markers`, `minimap_markers_detected`, `minimap_sonar` lose the gas tanks' "on the dangers"
lines, and `minimap_pip_doors` (26,671), `minimap_pip_marker` (29,652), `minimap_pip_arrow` (8,532),
`minimap_pip_travel` (5,915) their red rings (with the boot's other moves: in `minimap_pip_doors` the
roaming zombie bashes the door at the capture, its dust and the barricade's prompt; in
`minimap_pip_marker` the office zombie wears another outfit).

**Cause 3, the direct starts' mission fixture** ([deviations.md](../deviations.md) T205; the same
build with it off, then on): the validations that come before play now hold, each with its
`HUD_TV_Com_Objective_Completed` (`0x102E71B0`'s first call), whose instance's draws of the shared
random table move the later sounds' levels by a millibel and some later random choices. In the Gas
Station, mission 11's objective 1: `mine_bullet` alone, and `mine_gas_station` (with mission 11's
next objective's `HUD_TV_Com_Objective_New` at 333). In the subway's state (play at B43), the
walkthrough's (19, 1) at B36: `tank_leak` (one sound more, at frame 0), `dialogs_rebirth_reminder`
("B36 mission 19 objective 1 validated"), and with the `--profile rebirth` runs `mine_zombie`,
`flare_attraction`, `grenade_damage`, `grenade_props_impulse` two sounds: the walkthrough's and
`LD_MissionObj_SEQ_M01`'s sequence 12's (the objective already validated, no line). In the Safe
House room the walkthrough validates at B36 as on main; its `--profile rebirth` runs
(`mine_place_return`, `molotov_wall`, `throwable_molotov_flight`, `throwable_flare_quickslot`,
`throwable_grenade_repeat`, `flare_lifetime`) gain sequence 12's sound, which main runs at B35,
before play, and refuses.

**The opening** (`dialogs_safehouse`, `dialogs_subtitles`): `SEQ_Walkthrough_Mission_01`'s first
sequence executes 0.5 s after the reinit (B36), whatever the flow's state; its
`Exec_ValidateMissionObjective(19, 1)` needs the mission manager's `+0xB4`, which the manager's
update takes (`0x102E8B50`: the DRC manager's application 21) only once the flow is in play, and
keeps. With the tanks the set-up ends a frame later (play at B37), and a direct start's fresh
manager refused the validation, so `LD_Seq_COmmon`'s sequence 18 ('GENERATOR AT M00',
`Test_MissionObjectiveIsValidated(19, 1)`) never activated the generator's AI modifier. The DLL
orders nothing between the two (the exe's set-up runs the sequencers as ours does, its frames at the
wall clock's time): the game comes to the Safe House with `+0xB4` from M00's play, and the
validation holds however long the set-up takes (`front_opening_generator`'s New Game; the live
window's asynchronous load through the airlock validates 8 and 22 frames into the set-up, before
play). The direct starts now begin with `+0xB4` as such an arrival holds it
([deviations.md](../deviations.md) T205): the walkthrough validates at B36 again, as on main, and
`LD_Seq_COmmon` 18 follows.
