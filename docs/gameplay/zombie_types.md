# Zombie types

Research for the special zombies: every type the data and the gamecode have, what makes each one different from the plain zombie of [zombies.md](zombies.md), what the player sees and hears, and the plan to build them. The plain zombie's brain, perception, navigation, body and hits are in [zombies.md](zombies.md), [melee.md](melee.md) and [gore.md](gore.md); this spec only covers what the types change. Sections:

1. Summary
2. Where the types come from: the tuning, the special bodies, the take, the spawners
3. Evolved
4. Armored (the riot police)
5. Spitter
6. Explosive
7. Super zombie and the doctor
8. Radar jammer (the nurse)
9. Screamer
10. Stuck zombie
11. The rest: the tank, the dead bodies, the nurse bodies
12. Burning and electrified zombies
13. What every type shares
14. Implementation plan
15. Retail checks and open questions

**Conventions** (as [zombies.md](zombies.md)): addresses `0x10xxxxxx` are in the gamecode (`Rabbids.win32.f.dll`), the others in `ZOMBI.exe`. [V] = read in code or data; [I] = inferred, with the reason. `A+0x…` a field of the zombie's actor (`rabbids::BunnyActor`), `P+0x…` of its puppet (`rabbids::BunnyPuppet`), `CV+0x…` of the puppet's `rabbids::CharacterVFX` (`P+0x5D4`), `C+0x…` of its controller, `PA+0x…` of the player. Values are the data's: `Zombie_Actor.reflx` (`8AD01D7B`) over `rabbids_BunnyActor.rflxi` (`46D0258E`), the spawners' `zombi_type` over `rabbids_AI_Spawner_Template.rflxi` (`46D02593`), the puppets' `Fixed_Part_Puppet_AI.reflx` (`38D0262C`). Counts are of `rabbids::AI_Spawner_Template` objects in the data (1,304); "campaign" leaves out the post-game `*Revisit*` worlds.

## 1. Summary

There's no class per type. Every zombie is a `rabbids::BunnyActor` with a `rabbids::BunnyPuppet`; a type is a set of flags in the spawner's tuning (`ZombiTunning`, [zombies.md](zombies.md) 3.1) that the actor takes when it's placed (`0x100994A0`, 2.3), sometimes with a special body from the characters manager (`m_SpecialsZombies`, 2.2). The flags switch on branches spread over the actor, the brain, the damage and `CharacterVFX`, plus a few behaviours of the zombies' table (the spit `0x55`, the teleport `0x50`, the scream `0x5A`) and the classes they use (`rabbids::Effect_Explosion`, the spitter's projectile).

| Type | Flag (tuning, actor) | Body | Spawners (campaign, applied at load) | What it does [V] | Package |
|---|---|---|---|---|---|
| **Evolved** | `m_Evolved` +0x78, `A+0xD25` | its family's | 88 (86, 19); 49 in M10 | 700 health, headshot ×6, punch 30, **always runs**; bashes doors twice as fast; may plan through link types `0x10` / `0x20` | 1 |
| **Armored** (riot police, "CRS") | `m_Armored` +0x70, `A+0x4F8` | 22 `Ch_Gen_Armo_Z_M_Reg_Third` | 89 (62, 20) | 700, headshot ×6, punch 20, always walks; every hit but the bare head ×0.1, sparks, no gore; the helmet flies off after 110 head damage; never grabs while helmeted; no fire damage | 2 |
| **Spitter** | `m_Spitter` +0x60, `A+0xCD8` | 25 `NEMESIS` | 40 (27, 11) | 700, headshot ×4, punch 20; spits an acid projectile at range (section 5) | 3 |
| **Explosive** | `m_Explosif` +0x64, `A+0xD26` | 23 `ChGen_Exp_Z_M_Reg` | 33 (25, 6) | 350, headshot ×3, punch 20, always walks, never grabs; hisses within 30 m; a body shot, any melee hit, fire or an explosion blows it up: 300 → 100 damage to zombies, 105 / 65 / 40 / 25 to the player within 5 m | 4 |
| **Super zombie** | `m_SuperZombie` +0x7C, `A+0xD24` | its family's | 12 (9, 6) | 950, headshot ×3, **punch 70**, rushes (its own run), smoke on its body and forearms, red eyes | 5 |
| **Doctor** | `m_bIsDoctor` +0xA0, `A+0xD2E` | family 30 (with super) | 2 (2, 1) | a super zombie whose eye the player extracts (the GamePad's mashing) | 5 |
| **Radar jammer** (the nurses) | `m_RadarJammer_Enabled` +0x04, `A+0x478` | 4 `Nurse_Z_F` | 6 (3, 2) | 1,300 health, headshot ×2; teleports when hurt, flickers, jams the radar, kills with a punch (section 8) | 6 |
| **Screamer** | `m_Screamer` +0x88, `A+0xCEC` | 33 `SCREAMER` | 3 (3, 1) | 700, headshot ×3, punch 20, walks; every 6.5–15 s screams: two zombies spawn at listed points, sleepers within 15 m wake, the player's view shakes | 7 |
| **Stuck** | `m_StuckZombie` +0x80, `A+0xE78` | its family's | 1 (1, 0) | lies under a shutter or a counter and reaches out; never moves | 8 |
| Tank | `m_Tank` +0x68, `A+0xE94` | | 0 | immune except a weak point the Prepper pad shows | not built |
| Dead bodies | `m_ZombieType` 1 | 6, 7, 8, 32, (9) cadavers, `ROTTEN` | 4 | plain zombies lying dead in another body | 1 |

Burning and electrocution aren't types: any zombie can be set on fire (a molotov, an explosion), and the electrified state is `CharacterVFX`'s (section 12).

## 2. Where the types come from

### 2.1 The tuning's fields [V `0x1023EBD0`]

`rabbids::AI_Spawner_Template::ZombiTunning` (`0x10C` bytes, copied to `A+0xD30` by the take's `0x10094350`), the fields the types read (the rest: [zombies.md](zombies.md) 3.1):

| Offset | Field | Default | Note |
|---|---|---|---|
| `+0x04` | `m_RadarJammer_Enabled` | 0 | an int |
| `+0x08` / `+0x0C` | `m_JammerType` / `m_JamRadius` | 3 / 0 | `A+0x47C` / `A+0x480` for every zombie (the take) |
| `+0x10` | `m_JammerTeleportPoints` | [] | objects |
| `+0x20` | `m_Jammer_NeedBooh` | 0 | |
| `+0x60` / `+0x64` / `+0x68` | `m_Spitter` / `m_Explosif` / `m_Tank` | 0 | ints |
| `+0x6C` | `m_WeakPoint` | 0 | the tank's bone, 2–14 |
| `+0x70` / `+0x74` | `m_Armored` / `m_Armored_WithHelmet` | 0 / **1** | |
| `+0x78` / `+0x7C` | `m_Evolved` / `m_SuperZombie` | 0 | |
| `+0x80` / `+0x84` | `m_StuckZombie` / `m_StuckZombie_Type` | 0 | type 1, 2 or 3 |
| `+0x88` / `+0x8C` / `+0x9C` | `m_Screamer` / `m_ScreamerListToSpawn` / `m_Screamer_MaxNbZombie` | 0 / [] / 6 | spawner objects |
| `+0xA0` | `m_bIsDoctor` | 0 | a byte |
| `+0xC4` / `+0xE0` | `m_ZombieType` / `m_ZombieSpecialType` | 0 / 4 | 1: the body is `m_SpecialsZombies[m_ZombieSpecialType]` |
| `+0xF8` | `m_VirucidePolicy` | 0 | 1 carries the virucide (the doctor's eye), 2 never |

The flags are independent: 5 spawners combine evolved with armored, explosive or spitter (M10), 2 combine super and doctor, 1 evolved and super; the take's later blocks win (2.3).

### 2.2 The special bodies (`0x102BCC80`) [V]

A spawner with `m_ZombieType` 1 gets its body from the characters manager's `m_SpecialsZombies` (`+0x98`, `rabbids::CharacterInfos` {`m_Family`, `m_ZombiePuppet`}; `0x102BD340` takes the first entry of that family, its object when it's loaded) instead of a family's outfit ([zombies.md](zombies.md) 3.1, `0x102BCAB0`):

```
body = the entry's object vt+0x80(0)                      // a copy; none → no zombie
0x102BD620(the zombie fixed part, body)                   // the fixed part's modifiers, as for a family's
actor = OBJ_Duplicate(m_ZombiActor); its rabbids::Actor (0x10090330) linked to the body (0x1025C7C0)
the body's Shape_Manager (0x100717C0): +0xB4 = 0x102BCEA0(special) (no outfit id, +0xB8);
    0x1027B110(-1, -1, 0, 0, 0, 0), 0x10278FD0(0, body, 0, 1)   // the picks and set-up, as a family's
with the AI manager: a BunnyPuppet (0x1002DCE0) without a sound kit of ID 0 (OBJ_MDFGetByID(body, 0x16, 0))
    gets a voice: 0x102BD720(puppet, fixed part, male, armored = special == 22)
a missing actor or Actor: the body (and the actor) destroyed, no zombie
```

So a special body with its own voice kit keeps it, and gets neither a basic voice nor the fixed part's kit 1 ([zombies.md](zombies.md) 2.3): the spitter's, the explosive's and the screamer's [V data, `ZOMBI --headless --zombies`: their bodies have one sound kit]. The armored body has none and takes one of the three `m_ArmoredSoundBanks` at random (the generator).

| `m_Family` | `m_ZombiePuppet` | Manager id (`0x102BCEA0`) | Spawners (`m_ZombieType` 1) |
|---|---|---|---|
| 4 | `Nurse_Z_F.obj` (the default `m_ZombieSpecialType`) | 6 | 9: the 6 jammers, the circus' dead girl, M15's light zombie, the Nursery's hanged |
| 6 / 7 / 8 / 9 | `Cadaver_SGuard_Z_M_Reg_Third` / `Cadaver_Cop_Z_M_Fat_Third` / `Cadaver_Rotten_Z_M_Reg_Third` / `Cadaver_Casual_Z_M_Reg_Third` | 0 | 1 / 1 / 1 / 0, dead bodies |
| 22 (`0x16`) | `Ch_Gen_Armo_Z_M_Reg_Third.obj` | `0x44` | 88 armored |
| 23 (`0x17`) | `ChGen_Exp_Z_M_Reg.obj` | `0x46` | 33 explosive |
| 25 (`0x19`) | `NEMESIS.obj` | `0x45` | 40 spitters |
| 32 (`0x20`) | `ROTTEN.obj` | `0x37` | 1 dead body |
| 33 (`0x21`) | `SCREAMER.obj` | `0x36` | 3 screamers |

The manager's reflection also holds an unregistered hash with `ArmoredHatTemplate.obj` (no reader: dead data) [V `0x102BD9F0`'s 11 fields].

### 2.3 The take (`0x100994A0`) [V]

When the entity manager places the zombie ([zombies.md](zombies.md) 3.1, the ready callback), the actor takes the tuning in this order; a later block overwrites an earlier one's health (`A+0x2C0`), punch (`A+0xBC8`, `m_DamageFirstattack_Punch`), headshot multiplier (`A+0x1C0`, `m_Damage_HeadshotMultiplier`), speed category (`A+0x46C`) and rage (`A+0xE40`):

1. the speed category, the sleeper distance, the roaming radius;
2. the **tank**'s weak point (`A+0xE94`); the **armored** block (4);
3. the perception, the omniscience, `m_IgnoreSecto`, `m_KeepCadaver`;
4. for every zombie: `A+0x480` = `m_JamRadius`, `A+0x478` = `m_RadarJammer_Enabled`, `A+0x47C` = `m_JammerType`; then the **jammer** (8), **explosive** (6), **spitter** (5), **evolved** (3), **super** (`0x100993E0`, 7), **stuck** (`0x10099340`, 10), **screamer** (9) and **doctor** (7) blocks;
5. the scripted phases, the hanged one's rope, `m_VirucidePolicy` (`A+0xEE4`; 1 sets `A+0xEB0`, 2 clears it; 0 leaves it to the auto-injector's roll, `0x10097840`, [scanner.md](scanner.md) 4.1), a screamer's spawn's aura (9), `m_Offset`, the link types (`0x100975C0`), the health (vt+`0xE0` = `0x10097500`(`A+0x2C0` × the difficulty's coefficient `0x100967E0`, 0, 1): `m_Health_EasyCoef` 0.5 in Easy, `m_Health_SurvivorCoef` 1.5 in Survivor, else 1).

The jammer, spitter and screamer blocks each take draws of the gamecode's random table (3, 1 and 1), in that order.

| Type | Health | Headshot × | Punch | Speed category, rage | Stance category (forced, `P+0xACC`) |
|---|---|---|---|---|---|
| plain | 350 | 3 | 20 | the spawner's | |
| evolved | 700 | 6 | 30 | 3, 1 (runs) | |
| armored | 700 | 6 | 20 | 1, 0 (walks) | 10 (walk style A) |
| spitter | 700 | 4 | 20 | 1, 0 | `0xC` (style C) |
| explosive | 350 | 3 | 20 | 1, 0 | `0x19` (style F) |
| super | 950 | 3 | 70 | 3, 1 | |
| jammer | 1,300 | 2 | (its own: 10) | 3, 1 | `0x1B` (Rage) |
| screamer | 700 | 3 | 20 | 1, 0 | `0x1A` (style G) |
| stuck | (350) | (3) | | 1, 0 | |

Punches are × `m_DamageFirstAttack_Punch_EasyCoef` 0.625 / `_SurvivorCoef` 1.5 (`0x10096730`). The evolved and super blocks also set the health at once (the same value as the take's end).

### 2.4 The link types (`0x100975C0`) [V]

The actor's start and the take build the link types its paths may use ([zombies.md](zombies.md) 6.2): 1, 2, 4, 8, `0x40`, `0x80`, `0x200`, and `0x10` and `0x20` (ladders: the actions `0x1EA` `LADDER_ENTER_CLIMB_UP` and `0x1EB`) for an evolved or super zombie. The path follower's crossing (`0x100A7E40`) has no branch for `0x10` / `0x20` ([zombies.md](zombies.md) 6.2), so such a zombie may plan through a ladder link that nothing crosses [V; known-bugs.md].

### 2.5 Where they are [V data]

| Type | M02 | M04–05 | M06 | M08 | M09–10 | M11 | M12 | M13 | M14 | M15 | M17 | Common worlds | Revisit |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Evolved | | | 1 | 2 | 50 + 6 (Thames) | 3 | | 9 | | 15 | | | 2 |
| Armored | | 5 | 6 | 8 | 3 | 4 | 6 | 1 | 17 | 8 | 4 | | 27 |
| Spitter | | | 3 | 2 | 4 | 2 | 3 | 2 | 1 | 7 | 3 | | 13 |
| Explosive | | | | | 11 | 2 | 1 | 2 | 3 | 4 | 2 | | 8 |
| Super | | | | | 1 (Thames) | | | | | 4 | | 4 (Safe House, church, supermarket, front) | 3 |
| Jammer | | | | | | | 1 | | | 2 | | | 3 |
| Screamer | 1 | | | | | 1 | | | | | 1 | | |
| Stuck | 1 | | | | | | | | | | | | |

The Safe House's `LD_Spawner_Scripted_SUPER_ZOMBIE` (`SafeHouse_Common`, sectors ignored, delay 0.6 s) is started by `LD_Seq_COmmon`'s "SUPER ZOMBIE" sequence once mission 18 is active or validated [V data]: mission 18 is "Collect 7 Letters" (the letters of Dee, the notebook's `m_letterDeeList`, started by the doctor at the end of M08, `SEQSAV_M99`, whose objective 2 also switches the Safe House to its `M09_` states; [flow/campaign.md](flow/campaign.md) 3). In the subway's level states no special spawner applies at load, so [zombies.md](zombies.md)'s stage-1 cases have none. In the Palace (`M06_PalacetoPalaceSAS1`) three armored zombies, three spitters and the doctor (`Buckingham_CommonPalace`'s `SPW_Zombie_Doc`, super) spawn at load.

## 3. Evolved

**The take** (`0x10099B89`..`0x10099C2E`) [V]: `A+0xD25` = `m_Evolved` ≠ 0; with it: health `m_Evolve_Health` (700), punch `m_Evolve_DamageFirstattack_Punch` (30), headshot `m_Evolve_HeadShot` (6), speed category 3, rage 1, the health set at once. No puppet or `CharacterVFX` call: **an evolved zombie looks like its family's zombie**. `0x100960D0` sets the same for the player's own zombie (the `PlayerZombieSpawner`, by its score) [V].

**Every reader of `A+0xD25`** [V: a sweep of the DLL's instructions with that displacement]: the door bash's rate (`0x100967B0`, vt+`0xE4`: `m_Evolve_DoorBreakCoeff` 2 instead of 1, [zombies.md](zombies.md) 6.2), the link types (2.4) and the kill statistics (13). Nothing in the brain, the hits or the damage.

**What the player sees**: a zombie of any family that runs at once (rage 1 puts a standing zombie in category `0x1B` with the Rage walk styles A/B/C: 3.17 / 2.93 / 2.92 m/s, [zombies.md](zombies.md) 4.5, 7.4), takes twice the health (eleven bat hits instead of six, unless a critical kills it: the evolved isn't "special", 13, so the firearms' and the bat's criticals still kill it), hits for 30 and breaks doors twice as fast.

## 4. Armored (the riot police)

"CRS" in the animation names (`HIT_*_CRS`): *Compagnies Républicaines de Sécurité*, French riot police. A riot-police zombie with a helmet and visor on special body 22.

### 4.1 Fields and data [V]

| Field | Offset | Value |
|---|---|---|
| `m_Armored_ArmorFactor` | `A+0x4E8` | **0.1** |
| `m_Armored_CanGrab` | `A+0x4EC` (byte) | 0 |
| `m_Armored_HeadShotDamageMaxBeforeRemoveHelmet` (`_Easy` `+0xBE8`, `_Survivor` `+0xC00`) | `A+0x4F0` | 110 (110, 110) |
| `m_Armored_HeadShotDamage` (run time: the helmet's damage) | `A+0x4F4` | |
| `m_Armored` (run time: 1 head, 2 spine, 4 forearms, 8 legs) | `A+0x4F8` | |
| `m_Armored_Health` / `_HeadShot` / `_DamageFirstattack_Punch` | `A+0x4FC` / `+0x500` / `+0x504` | 700 / 6 / 20 |
| `m_Armored_BurnDuration` | `A+0x508` | 0.5 |

89 spawners: 87 armored on body 22 (one also evolved, so with the evolved's stats), 2 with `m_ZombieType` 0 (armour on a family's body: `LD_Spawner_Template_Armored($53D)_5`, the church revisit). 3 are without a helmet (`m_Armored_WithHelmet` 0: `Spawn_Mission08ZombiWander03`, `Spawn_Revisit_Backroad06_Armored`, `SPW_Couloir_Hall_Armored`).

### 4.2 The take's armored block (`0x10099551`..`0x10099645`) [V]

```
A+0x4F8 = WithHelmet ? 1 : 0
with the puppet:
    its Shape_Manager (0x100717C0): 0x1027B7F0(0x40, WithHelmet)   // body part 0x40, the helmet, shown or not
    P.0x100869C0(WithHelmet)      // P+0x270 and the sound instances' parameter 10 (id 0x78) = 1 / 0
    P.0x10086A80()                // generic map 1
    P+0xACC = 10; P vt+0x120(10)  // walk style A, forced
A+0x4F8 |= 0xE                    // the spine, forearms and legs are always armoured
health 700, punch 20, headshot ×6; speed category 1, rage 0 (it always walks)
A+0x238 (m_BurnDuration) = m_Armored_BurnDuration (0.5); A+0x240 (m_BurnDamageAmount) = 0
OBJ_CustomBitsSet(its object, 0x40000000)
```

- `0x10086A80`: the puppet's generic map is the global map 1 (`0x10273CF0(1)`), made once as a copy of map 0 with the front heavy kick's reaction `0x80025` replaced by kit action 105 `HIT_KICK_FRONT_HEAVY_CRS` (`0x100D1650`).
- `0x100869C0(on)` (also every frame from the puppet's update `0x10086160` with `P+0x270`): `P+0x270` = on; `slib::ai` vt+`0x88`(instance, `0x78`, on ? 1 : 0) on every instance of the sound helper `P+0x148` and the lists `P+0x1B4`, `P+0x18C`. So the sound instance parameter 10 is "wears its helmet": the zombie voices' sets low-pass on it, from 12.25 kHz without to 1.5 kHz with ([../formats/sound.md](../formats/sound.md), User inserts), so a helmeted zombie's voice is muffled.
- Custom bit `0x40000000` has one reader: the impact manager (`rabbids::SFXManager`, `0x1028E1F0`) does nothing for an object with it [V: every `OBJ_CustomBitsGet` / `Test` site]. So **a bullet on an armored zombie makes no material impact or sound**, only the zombie's own (4.4).

### 4.3 The body [V data]

`Ch_Gen_Armo_Z_M_Reg_Third.obj`: table parts 0 `ChGen_Armo_Z_M_Reg_LoBody00`, 1 `_UpBody00`, 2 / 3 the eyes, **5 `ChGen_Armo_Z_M_Reg_Hat00.obj` (the helmet)**, 6 `ChGen_Nak_Z_M_Reg_Head00_skA` (the bare head); materials `ChGen_Armo_M_Body00_Misc_Drt2`, `ChGen_Armo_M_Hat00_Misc_Drt2`, the visor `ChGen_Armo_M_Hat00_Misc_Visiere($1A2)`; its `Shape_Manager`'s parts: body part `0x40` = table id 5 on the Head bone. The helmet's `ChGen_Armo_Z_M_Reg_Hat00.mtn`: one dynamic body of 6 kg (a sphere r 0.145 and a box), contact sounds `GPE_PHY_ArmoredHat_Impact_Rd` / `_Friction_LP`.

The voices (`m_ArmoredSoundBanks`): `SND_Zombie_Armored_01/02/03` → `Zombie_Armored_01.snk` (`B0D0AEBB`), `_02` (`C2D03CDB`), `_03` (`B0D0AEBA`). Only these have items `0x19` `Zmb_Armo_Sfx_Hit_Body_SWITCH`, `0x1A` `Zmb_Armo_A{1,2,3}_Vox_Hit_Helmet_SWITCH` and `0x1B` `Zmb_Armo_Sfx_Hit_Helmet_Explo`; they lack the water emerge, piano, sleeper wake-up, ladder grab, eating and roam idle items of the basic banks (silent then [I]). Their switch 0 ("Impact Weapon Type": 0 bullet, 1 arrow, 2 bat, 3 pick, 4 kick) picks `Wea_Imp_{Bullet,Arrow,Bat}_Zmb_Armo_Body` / `_Helmet_Hit`.

### 4.4 Hits [V]

The paf receiver (`0x10097F20`) has nothing for armour: its special branches are the explosive's (6) and the tank's (11) ([firearms.md](firearms.md) 5.1 is corrected). The armour is the hit's enter (`0x10260650`, [melee.md](melee.md) 5.3, mirrored):

```
bone: forced Head (HR+0x8A) or the paf's records (0x102668E0: Spine, the legs, Head or the forearms;
      never Neck nor Spine1); an explosion's own level and bone only when A+0x4F8 is 0
if A+0x4F8 and HR+0x88 (the finishing blow's kill clears it):
    bit 1 and Head or Neck:
        if HR+0x8A or 0x10260200() (the maximum by difficulty) <= A+0x4F4:   // the damage BEFORE this hit
            P.0x1008CA20(dir, pos, sound 1): the helmet comes off; A+0x4F8 &= ~1
        A+0x4F4 += the hit's raw damage; armoured
    bit 2 and Spine/Spine1, bit 4 a forearm, bit 8 a leg: armoured
armoured (and not an explosion): damage × m_Armored_ArmorFactor (0.1), no headshot multiplier;
    no cut, no decapitation, no gore, no blood on the player's view, no wall splash;
    alive: level 1 and fall 2 → the *_CRS light reactions
```

So every hit that isn't on the bare head is armoured, the head included while the helmet is on. **The helmet comes off on the hit after its damage passed 110**: a Browning (77) knocks it off with the third head hit, which is still ×0.1; then headshots are ×6 (462) and two more kill. The bat does 6.5 a helmeted hit and knocks the helmet off with the third. `Exec_DoHeadShot` (`0x1023C3C0` → `0x1023CAE0`: 2000 damage on a forced head) knocks the helmet off but is armoured: 200, not lethal. Explosions do full damage but cut nothing.

**The helmet's ejection** `0x1008CA20(dir, pos, sound)` (once a body: `P+0xACA`): the `Shape_Manager`'s part `0x40` when it's rendered (`0x1027AE30`, `0x1027AAC0`) is duplicated from the puppet's table (`TBL_DuplicateShapeObj` 2724, exe `0x739D00`: the table's linked object of that bone and id, `0x6A0D50`, copied, `0x633320(1, 0, 1)`, `0x632560`; with the table's skeleton, its transform becomes the inverse of the bone's bind matrix, the `.skn`'s `+0x18`, composed with its own, `0x4E41F0`, so the copy appears where the worn one is drawn), applied and rendered (vt+`0x6C`, vt+`0x74`), its MOTION component (`0x44`) applied, and each of its bodies placed at the copy's matrix (body vt+`0x78`, `0x729CB0`) and pushed at `pos` (vt+`0x34`, `0x724A30` with a shot's scaling, the point pulled 60 % of the way to the centre of mass, `0x724660`, and the body woken) by normalize(normalize(dir) + (0, 0, 1.5)) × `m_HatEjection_ImpulsionFactor` (20, `P+0xA4C`); then the physics world 0's vt+`0xC` (`0x730950`) disables every pair of the copy's bodies and the zombie's own MOTION component's (`zd_PhysicsWorld_Disable`, `0x7307A0` → the library's `0x8779F0`), so the two don't collide. The worn helmet is hidden (`0x1027B7F0(0x40, 0)`); with the sound flag, item `0x1B` through the sound helper and `P+0x270` = 0 (parameter 10 to 0 on the helper's list and the two others). The thrown helmet stays in the level. A plain zombie's hat goes the same way on a cut headshot, without the sound (the hit's enter `0x10260650` is the only caller: `0x10260852` the helmet, `0x10260C36` the cut).

**The reaction** (vt+`0x140` `0x10096850`, mirrored): a melee hit on a standing armoured zombie that hasn't lost its helmet (`P+0xACA` 0) plays `0x80052` / `0x80053` (kit 110 `HIT_Melee_Front_Combo_01_CRS`); a kick `0x80025` (map 1: action 105); firearms the hit map's `*_CRS` lights (front kit 3, 7, 12, 17, 21, 24; back 51, 54, 58, 62, 65, 67); the sound item `0x19` (body) or `0x1A` (head) with the weapon's switch, in place of the death, push and hurt sounds.

**The effects** (`CharacterVFX` `0x10267A00`, mirrored): every `m_Hit_SFXTemplates` entry's `SFXTemplate_Armored`, `VFX_Impact_ArmorZombies_HandGun` (sparks: `Default_SparksCentral` + `Default_SparksOut`), except the kick's; the wound projection still runs (known-bugs.md). The firearms' and the bat's criticals skip special zombies (13). A crossbow bolt doesn't stick in an armoured zombie unless the helmet is off and the bolt hits the head (`Projectile_Arrow` vt+`0x64` `0x1004BC40`): it breaks (its sound, `VFX_Explo_Arrow`, destroyed).

**Fire** (the burn, 12): an armoured zombie skips the first 1-damage hit of a burn (`0x10095920`), and with `m_BurnDuration` 0.5 and `m_BurnDamageAmount` 0 it flames for half a second and takes nothing.

### 4.5 The brain and the finishing blow [V]

`forcePunch` (`0x100B2D30`): a grab needs `!(A+0x4F8 & 1) || m_Armored_CanGrab`, so **a helmeted armored zombie always punches** (20) and never grabs; once the helmet is off, the plain choice applies. The finishing blow's offer (`0x1009A930`) needs no helmet (`A+0x4F8` bit 0 clear).

### 4.6 What the player sees and hears

A riot-police zombie in helmet and visor walking with style A, never running, voiced by one of three armoured banks. Shots to the body or the helmet spark, make him flinch lightly (`*_CRS`) and do a tenth of their damage (a Browning: about 91 rounds to the body); no blood, no lost limbs. Hit in the head three times (110 damage), the helmet flies off with a crack and bounces away; then the bare head takes headshots ×6. He punches but never grabs while helmeted, can't be finished off while helmeted, and shrugs off fire; explosions hurt him in full.

## 5. Spitter

A zombie in its own body (special 25, `NEMESIS.obj`) that keeps its distance and spits a slime ball.

### 5.1 Fields and the take [V]

| Field | Offset | Value |
|---|---|---|
| `m_Spitter_TooFarToSpitRadius` | `A+0x50C` | 15 |
| `m_Spitter_ShootNorm` (the launch speed) | `A+0x510` | 23 m/s |
| `m_Spitter_LongRangeSpitRadius` | `A+0x514` | 9 |
| `m_Spitter_CloseRangeAttackRadius` | `A+0x518` | 5 |
| `m_Spitter_TimeBetweenTwoSpits` / `Random…` | `A+0x51C` / `+0x520` | 5 / 1 s |
| `m_Spitter_Projectile` | `A+0x524` | `Projectile_Spitter.obj` (`44D05C78`) |
| `m_Spitter_DamageInYourFace` | `A+0x52C` | 15 |
| `m_Spitter_DyingEffectZoneObj` | `A+0x530` | none |
| `m_Spitter_Health` / `_HeadShot` / `_DamageFirstattack_Punch` | `A+0x538..+0x540` | 700 / 4 / 20 |

The take: `A+0xCD8` = `m_Spitter`; the stats; **`A+0x224` `m_IsAlwaysLookingAtTarget` = 1**; speed category 1, rage 0; the spit's clock `A+0xCDC` = 0, its next time `A+0xCE0` = `TimeBetweenTwoSpits` + a table draw × `Random…` (5–6 s), the close-range latch `A+0xCE4` = 0; a copy of the dying zone into `A+0xCE8` when there's one (none); the puppet forced to category `0xC` (walk style C), **the steering's `SightSpeedMaxCurve` (P vt+`0xD4` = `P+0x2B0`, `+0x160`) cleared**, so its turn rate isn't slowed by its speed; `CharacterVFX` `0x1026A210`. Every actor update (`0x10094AC0`) adds dt to `A+0xCDC`, for every zombie.

### 5.2 The brain [V]

In the engage state's update (`0x100B3160`, after the anxious voice; d the 3D distance to the target):

```
if the puppet isn't crawling (category 4) and A+0xCD8:
    if spitRange(d) (0x10098FF0):
        face and look at the target (the command's sight and look, submitted)
        if the target is a living player and canSpit (0x10098DB0): dispatch 0x1F (→ state 0x1D); return
        if m_Spitter_LongRangeSpitRadius (9) <= d: return                 // 9–15 m: the chase goes on
        if a behaviour runs (0x1025DA10(0)): return
        the brain's behaviour killed; behaviour 0 with the aggressive wait 0x2000003 (b1 set), sight and look
            on the target, resumable into C+0x58; return                  // 5–9 m: it stands and stares
(otherwise the plain punch and grab decision)

spitRange(d) (0x10098FF0): the latch A+0xCE4 set below m_Spitter_CloseRangeAttackRadius (5), cleared at 9 and beyond;
    true when the latch is clear, d < m_Spitter_TooFarToSpitRadius (15) and it isn't crossing a link (0x10255390(1))
canSpit (0x10098DB0): A+0xCE0 <= A+0xCDC, a target, not crossing, the puppet not crawling, eating, lying or on a
    ladder (categories 4, 7, 2, 3); the target's eye in front (dot with the object's sight > 0); a ray from its eye to
    the target's eye (mask 0x52801, both puppets' objects ignored) clear
```

So from afar it walks in, stops at 9 m and stares, spits every 5–6 s from 5 to 15 m when it sees the player, and fights like a plain zombie once the player is within 5 m, until the player is 9 m away again. The idle state's "reachable" test (`0x100B43F0`) is true for a spitter without a path.

**State `0x1D`** (enter `0x100B8A30`, update `0x100B5EE0`, no exit; root `5` → `0x1D` on `0x1F`): the enter takes the target (none when it's dead), makes behaviour `0x55` from the table with it (`0x100AE6F0`), starts it resumably into `C+0x58` and rearms the clock (`A+0xCDC` = 0, `A+0xCE0` = 5 + a draw × 1); the update goes back to the hub (`0x19`) when the behaviour ends and clears `A+0xE58`.

**Behaviour `0x55`** (class `0x100ADF10`, `0x18` bytes, vtable `0x103263E4`; priority 4, channels 0, blocked `0xB7`): plays generic `0x200020` (kit 523 `STD_PREPARE_SPIT`, `ZMB_ATK_STD_Spitter_Menace_Warning`, 1.467 s, voice item 90), then `0x200021` (524 `STD_SPIT`, `…_Vomit`, 1.133 s, item 91; signal list 4000 id `0x70` at 0.033 s: the SFX manager's template 112 `VFX_Zombies_Spitter_Spit`, the mouth's burst, on `Chin_FACE` turned π about its Z), each as a play-generic behaviour (`0x3E`); facing and looking at the target every frame; ends with the second (fails when either fails or the target is gone). **The launch**, once, on the spit's signal list 1001 (0.1 s in):

```
template = A+0x524's object; m = the Chin_FACE bone's world matrix (P+0x6CC = CharacterVFX's m_BloodMouth_BoneId)
p = OBJ_DuplicatePosSet(template, m.T), rendered and applied; its Projectile_Base (0x1003B4F0)
g = −|world 0's gravity| (−20)
v = physics::Interface vt+0x108(ShootNorm, own eye, the target's eye, g)     // exe 0x643050, the low arc
    (no solution: normalize(target eye − own eye) × ShootNorm)
the projectile's launch by an actor (vt+0x7C 0x10045570)(normalize(v), m, 1, an empty record, 0, v, the actor)
```

The solver (exe `0x643050`) [V]: Δ = to − from, a = g²/4, b = −g Δz − v², c = |Δ|²; with D = b² − 4ac > 0, T = the smaller positive root of (−b ± √D) / 2a, t = √T, the velocity (Δx / t, Δy / t, (Δz − g t² / 2) / t), each component computed as (· / (t v)) × v. Mirrored as `physics::Queries::zd_BallisticVelocityGet` in the exe's operation order.

### 5.3 The projectile [V]

`Projectile_Spitter.obj` is a `rabbids::Projectile_SentFromHand` (`0x23E80214`, `0x348` bytes, vtable `0x1031EF88`; a `Projectile_Throwing` and so a `Projectile_Base`, [firearms.md](firearms.md) 4.3) with a MOTION body (group 18) and no visual of its own: its `m_IdleFx_Template` `VFX_Zombies_Spitter_Projectile.obj` (a slime mesh and particles) is copied and fathered to it at its init. Its `.skm` plays the loop `Zmb_Spt_Sfx_Proj_Flying_Lp` on activation. Values: `m_Effect` `Effect_Zone_Spitter.obj`, `m_CollReaction` 0, `m_DeadIfShooting` 1, damping 0.8 / 0.4.

- **Launched by an actor** (`0x10045570`): weapon type 10, its owner's puppet ignored, the velocity v; the flight's enter (`0x1004A1B0`) gives body 0 that velocity, an angular velocity of 15 rad/s, and no collision with the owner's ragdoll; MOTION carries it (gravity −20).
- **The flight** (`0x100498B0`): the first contact of body 0 (group 18 meets the player's capsule, zombie ragdolls, render meshes and props: [../formats/motion.md](../formats/motion.md) 4) ends it (`m_CollReaction` 0); a shot that hits it (`ProjectileIsPaffed_CB`, `m_DeadIfShooting`) ends it too. It has no lifetime.
- **The impact** (`0x10049E70`): the zone `Effect_Zone_Spitter.obj` copied at its position and started (`0x10044F30`), the projectile destroyed; the slime copy dropped to the ground (a 3 m ray) and left to die out; and **when it touched a `rabbids::HumanPuppet`**, a paf to it: type `0x10001`, damage `m_Spitter_DamageInYourFace` (15), the projectile's sight, from the spitter.
- **The zone** (`Effect_Explosion`, 6.3; type 2, `m_Explosion_FromSpitter`, 4 s): the splash `VFX_Zombies_Spitter_Projectile_Impact` (a projected splatter, `VFX_Blood_Splatter_01_DA` 1.2–1.5 m, snapped to the ground; `m_CanBeDestroyed` 0: nothing ever removes it), `Zmb_Spt_Sfx_Proj_Explo_Close` within 9 m of the player or `_Far`, and the loop `_Lp` for its 4 s. **Its damage curve is 0** (`crv_damagebydistance_zone_Spitter_PC`: y 0) and it has none for zombies: **the puddle hurts nobody** [V data].

**The player** (`PlayableActor` vt+`0x160`, mirrored): type `0x10001` → its hit behaviour (15 damage), the hit indicator, a shake by direction, **no red hit screen**; instead `0x100E2DF0` copies `m_SpitterScreen` (`VFX_Zombies_Spitter_SpitOnCam.obj`, `PA+0xB44`) into `PA+0xF74`, held 0.15 m in front of the camera (`0x100E2EE0`, from the player's update) until its particles die.

`Spit_OnCam.pam` has flags `0x1044`. The exe's `0x4E6FD0` carries its particles with the emitter's rotation and translation; render `spit_on_cam_move` checks the slime after a backward step ([vfx.md](../formats/vfx.md)).

### 5.4 The body and the death [V]

`NEMESIS.obj`: its own mesh (`ChSpe_Nemesis_Reg_FulBody00`) and voice (`NEMESIS.skm` → `Zmb_Spitter_Male_01.snk`, `SP1` sets), so no basic voice (2.2). `CharacterVFX`: `0x1026A210` spawns `m_Spitter_SFXTemplate_Body` (`VFX_Zombies_Spitter_SmokeBody`: white smoke and a heat distortion) on `m_BoneId_Default` (`Spine1`) into `CV+0x1FC` and sets `CV+0x1B4`; every update `0x1026A280` keeps `m_Spitter_SFXTemplate_Arm` (`VFX_Zombies_Spitter_SmokeArm`) on each forearm that isn't cut (`CV+0x200`, `+0x204`); the death's start (`0x10095D50`) calls `0x1026A250`: the body smoke let go, `CV+0x1B4` 0 (the arms follow). The dying zone (vt+`0x1AC` `0x10095E90` → `0x10098C60`, once the corpse lies at rest) is empty in the data.

### 5.5 What the player sees and hears

A distinct zombie with smoke rising from his chest and forearms walks in with style C and turns fast to keep facing the player. At 9 m he stops and stares. Every 5–6 s, from 5 to 15 m with a clear line, he winds up (1.5 s menace), vomits (a slime burst at his mouth) and a slime ball flies at 23 m/s on a low arc at the player's head: 15 damage, a slime splat over the view instead of the red flash, a camera shake. Where the ball lands: a splash, a splatter decal that stays, a sizzle for 4 s; no damage. Within 5 m he punches and grabs like a plain zombie. Killed, his smoke fades.

## 6. Explosive

A gas-masked zombie (special 23, `ChGen_Exp_Z_M_Reg.obj`: an "explosive" upper body, a masked head [I: from the names]) that blows up when shot anywhere but the head.

### 6.1 Fields and the take [V]

| Field | Offset | Value |
|---|---|---|
| `m_Explosif_EffectZoneObj` | `A+0x4CC` | `Effect_Zone_Explosion_Zombie.obj` (`44D05B45`) |
| `m_Explosif_ExplodeOnMembersShoot` / `_ExplodeOnPush` / `_CanGrab` | `A+0x4D4` / `+0x4D5` / `+0x4D6` | **1** / 0 / 0 |
| `m_Explosif_Health` / `_HeadShot` / `_DamageFirstattack_Punch` | `A+0x4D8..+0x4E0` | 350 / 3 / 20 |
| `m_Explosif_DistanceToStopSound` | `A+0x4E4` | 30 |

The take: `A+0xD26` = `m_Explosif`; the stats; `A+0xD27` (exploded) 0; speed category 1, rage 0 (it always walks); `A+0xD28` = a copy of the zone object (`OBJ_Duplicate`, once; the actor's start `0x1009B4D0` makes it too; the reset releases it without destroying it); the puppet forced to category `0x19` (walk style F). No `CharacterVFX` part. The body has its own voice (`Zmb_Explosive.snk`: mask breaths, its punch `ZMB_ATK_STD_Punch_Xplo`, the gas leak).

`forcePunch` (`0x100B2D30`) needs `m_Explosif_CanGrab` for a grab: **it never grabs, it punches** (20). Nothing else in the brain reads `A+0xD26`; it doesn't explode on contact.

### 6.2 What sets it off: the paf receiver (`0x10097F20`) [V]

```
bone = Spine, or (not a push 0x8000) the paf's records' main bone (0x102668E0)
if A+0xD26:
    ok = the bone isn't Head or Neck
    if !ExplodeOnMembersShoot: ok &= not a forearm nor a leg
    if !ExplodeOnPush: ok &= not a push (type 0x8000) and the weapon type isn't 9
    melee = weapon type 6, 0x15 or 0x16 (the bat, the nailed bat, the shovel)
    if (type & 0x1000) or (type & 0x200) or (type != 0x8020 and (melee or ok)):
        an object the paf carries (+0x50) destroyed; Explode (0x10096150); paf.type = 0x80000
(the tank's weak point; then the ActorDetector's 0x10258810: the dispatch and the attacker learnt)
```

So **every bullet, bolt or pellet that isn't on the head, every melee weapon's hit (the bat's, though its paf is marked head), any explosion (`0x1000`) and any fire (`0x200`)** set it off; a kick (`0x8020`), the boots' shove and the zombies' pushes don't. There's no health test. The paf turned into `0x80000` makes the dispatch (`0x10255510`) kill it: vt+`0x1A4` (`0x10095F80`: the player controller's notice, the kill statistic, the kill callbacks), the kill's credit to a playable sender (`0x102A80E0`, the weapon's experience), and **the entity manager's destroy list** (`0x102A7010`): the zombie vanishes, its health never set to 0, no death behaviour, no corpse. A headshot kills it the plain way (350 × 3) and leaves a body.

**`Explode`** (`0x10096150`, once: not with `A+0xD27`, nor without the copy): the stuck projectiles' list of its `CharacterVFX` destroyed (`0x102697F0`); the zone copy moved to the actor's position; its `Effect_Explosion` started (vt+`0x58`: offset (0, 0, 1), an empty record, deleting itself, no owner, weapon type −1) and triggered (vt+`0x7C`); `A+0xD27` = 1.

### 6.3 `rabbids::Effect_Explosion` [V]

One class for every explosion: grenades, C4, claymores, gas tanks, the red barrel, molotovs, the car, the explosive zombie and the spitter's puddle (5.3). Classes: `rabbids::Effect_Base` (`0x63850135`, `0xE0`, registration `0x1003BED0`; mirrored in part: `rabbids/projectiles/effect_base`), `rabbids::Effect_Zone` (`0x63D28A22`, `0x130`, `0x1003DAF0`), **`rabbids::Effect_Explosion`** (`0xAFDED677`, `0x298`, registration `0x10042610`, constructor `0x1003E600`, vtable `0x1031E480`).

`Effect_Zone_Explosion_Zombie.obj` (control `0x20C51`: not applied until it explodes): a `.zde` sphere of radius 5 (layer 2), its AI, and a sound kit `Zmb_Explosive_Projectile.snk` (items 3 `Zmb_Xpl_Explo_Close`, 4 `_Far`, 6 `PC_Sfx_Explo_Stun_Effect` with its mix snapshot). Its values (over `rabbids_Effect_Explosion.rflxi` `46D0260D`): `m_EffectBase_SFX_Template` `VFX_Zombies_Exploding_C4Blood.obj`; `m_ListStimulus_Effect` one {type 16, 3 s, 35 m, path 0, priority 1}; `m_Zone_DamageByDistance` `crv_damagebydistance_zone_zombi` (others: 300 up to 2 m, 100 at 5 m, 0 beyond), `m_Zone_DamageByDistancePC` `…_zombi_MC` (the player: 105 below 1.25 m, 65 below 2.5, 40 below 3.75, 25 to 5), `m_Zone_DamageByDistanceTurret`; `m_Explosion_FromExposiveZombie` 1; `m_Explosion_ZoneEffect_Type` 1 (instant); `m_ShakeCams` [{20 m, shake 10}]; `m_GenerateAoEPhysic` 1.

- **The machine** (`0x1003D6F0`, the gamecode's state machine): 6 idle, 7 wait, 8 explode, 9 end; the update (vt+`0x4C` `0x1003EDC0`) ticks the type-2 timers and the machine. The reset (vt+`0x10` `0x100423A0`): the zone's radius = the larger curve's maximum x (5); the impulse radius 1.25 × it; a type-1 zone's `.zde` sized to it at once.
- **Start** (Base vt+`0x58` `0x1003BA50`, mirrored as `Effect_Base::applyBase`): applied and rendered; its stimulus emitted at its position (hearing, 35 m, 3 s, priority 1: [zombies.md](zombies.md) 5.8); its on-start (`0x100413E0`): the water probe skipped for the explosive zombie; the SFX object copied at the zone and applied.
- **Trigger** (vt+`0x7C` `0x100414A0`): `m_Explosion_WaitBeforeExplode` (0) → straight to state 8. (A wait would be cancelled by its enter for anything but a molotov: `0x1003FE70` multiplies it by a vector only the molotov's fall sets.)
- **State 8, enter** (`0x1003F3A0`): the SFX turned to the zone's offset, dropped onto the floor below (a 5 m ray, `0x10040E50`: the blood decal lands on it); item 3 when the player is within 9 m (3D) else 4; within the zone's radius (3D) and surviving the damage it will take, item 6 on the player; the props' impulse (`0x100407A0`) only for the GPE's, the grenade's and weapon `0x12F`: **not for the zombie** (weapon −1).
- **State 8, update** (`0x1003EE70`): type 1: one damage pass (`0x10041610`), then state 9. **The pass**: the body zones (class `0x13`, ID 13) overlapping the zone, at most 16, minus those already hit; each needs a clear line from the zone + 0.5 m up to its bounding volume's centre (a body whose game material has a penetration coefficient blocks); the damage by the **horizontal** distance on the player's curve or the others'; the paf `0x1002` (explosion), the zone's own axis as its direction, no impulse, no sender; then, the first time, a shake (10, `Hit_ExplosionHeavy`) for each player within the smallest `m_ShakeCams` radius (20 m).
- **State 9** (`0x1003F220`): the zone object destroyed; the SFX object lives on by itself.

`VFX_Zombies_Exploding_C4Blood.obj`: particles (dust, splashes, smoke, debris, drops, a glow; lingering ground fire), a `GFX_LightAnim` flash (`VFX_Explosion_Generic_Light`: omni (255, 173, 43), 10 m, × `c_flash_explosion.crv`: 2 from 0.16 s to 0.32 s, out at 0.5 s), and a 7 m `VFX_Blood_Splatter_01_DA` projected on the floor for 22 s, fading over 3 s.

### 6.4 What the explosion's paf does [V]

- **A zombie**: behaviour `0xF` (the hit's class, `0x10260470`): the direction made radial, weapon type `0x12F`, set on fire with `m_DamageExplosion_BurningProbability` (0.5), then the hit's enter: thrown (killed) when the damage passes a random `m_DamageExplosion_EjectionThreshold` (150..250), limbs cut = round(damage / a random 50..200) with `m_Exploded_SFXTemplate` ([gore.md](gore.md) 5.2), else a push. At 300 every zombie within 2 m is killed and loses limbs. **Another explosive zombie** explodes in turn (a chain).
- **The player**: 105 / 65 / 40 / 25 by the 1.25 m rings: from full health (100) the nearest ring kills; its hit is behaviour `0x57` (`0x100F73E0`): the damage, the voice 29 and the reaction `Weapon_Hit` played, and a knock-back (`0x100FE330`) along the paf's flat direction, which the zone's pafs don't have (its banking, (0, 0, 1)) and no sender to fall back on: the explosive zombie's blast doesn't move the player ([melee.md](melee.md) 7.2). The shake it asks for (`m_ShakeCams`) moves no view ([player.md](../player.md), Camera, Shakes).

### 6.5 The gas leak [V]

The actor's vt+`0x50` (`0x10094640`): for an explosive with a puppet, `0x10097D50(on)` with on = not decaying (`A+0xE8B`), not exploded and the first player within `m_Explosif_DistanceToStopSound` (30 m, 3D): on plays item 105 (`0x69`) of its voice kit, `Zmb_Xpl_Sfx_GasLeak.smp` (the hiss, `Mus_LowRumble_CloseToExplo_Lp` and a mix snapshot), on the puppet's list `P+0xA98` unless it plays; off stops it. Nothing tests the health: a corpse hisses until it decays.

### 6.6 What the player sees and hears

A gas-masked zombie walking with style F, breathing through his mask; within 30 m a hiss and a low rumble. He punches, never grabs. Shot in the body or a limb, struck with a melee weapon, caught by fire or another explosion, he vanishes in a blood explosion at his feet: a flash, splashes, smoke, small flames, a 7 m splat on the floor, a close or far bang with a death scream; zombies within 35 m hear it. Within 5 m (horizontally, nothing in between) zombies are blown apart and the player loses up to 105; within 20 m the view shakes hard. A headshot drops him like a plain zombie, and his body keeps hissing.

## 7. Super zombie and the doctor

### 7.1 The super zombie [V]

`0x100993E0(on)` (the take; and the player's own zombie by its score, `0x102373B0`): `A+0xD24` = on; with it: health `m_SuperZombie_Health` (950), punch `…_DamageFirstattack_Punch` (**70**: 43.75 in Easy, 105 in Survivor, where one punch kills a full player), headshot ×3, speed category 3, rage 1; the puppet's `0x10087170` and `CharacterVFX`'s `0x1026AA30`; the health set at once. A family's body (all 12 spawners are `m_ZombieType` 0).

- **Its rush** (`0x10087170`): the puppet's generic map is the global map 3 (`0x10273CF0(3)`), made once from map 0 with, in categories `0x1B` (Rage) and `0x26` (RageA), the walk `0x20057`, the close range `0x2004F` and the roam `0x20058` replaced by 603 `SUPER_STD_RAGE` (`ZMB_MOV_STD_SuperZombie_Rush`) / 604 `…_CLOSE`, and in `0x27` (RageB) by 605 / 606 (`SuperZombieB`); category 40 (RageC) is cut out of Rage's random children (`P+0x138[40]` = {−1, 0, 0}), but only in the branch that makes the map (`0x100D1490`: the map still empty), so for the session's first super zombie alone: a later one's puppet keeps RageC, which map 3 doesn't override, and can draw it and run as a plain raging zombie (known-bugs.md #95). So at full rage the first draws RageA or RageB and rushes, roaming included. No brain code reads `A+0xD24`.
- **Its look** (`0x1026AA30`): the `Shape_Manager`'s material channel `0x3D` on for regions `0x30` (the eyes and the hair: [I] red eyes, `VFX_Super_Eyes_Shaders_RedEye`); `m_SuperZombie_SFXTemplate_Body` (`VFX_Zombies_Super_SmokeBody`) on `Spine1` (`CV+0x208`), `CV+0x1B5` set; every update `0x1026AAC0` keeps `m_SuperZombie_SFXTemplate_Arm` (`VFX_Zombies_Super_SmokeArm`) on each uncut forearm (`CV+0x20C`, `+0x210`). The death's start calls `0x1026AA80`: the channel off, the body smoke let go, `CV+0x1B5` 0.
- It's "special" (13): no critical kills it.
- The readers of `A+0xD24` [V: a sweep of the DLL]: the "special" test, the firearm critical, the death, the link types (2.4), the statistics.

The Safe House's super zombie (`LD_Spawner_Scripted_SUPER_ZOMBIE`) appears when mission 18 is active (2.5); it carries a weapon upgrade (item 456, the silencer perk).

### 7.2 The doctor [V]

`A+0xD2E` = `m_bIsDoctor` (two spawners in M15, both super: `SPW_Zombie_Doc` and `SPW_Zombie_Doc_Cadavre`, family 30, `m_VirucidePolicy` 1, kept cadavers). The take turns its serum callback (`m_takeSerumCallback`, an `InteractiveCallback` at `A+0x8D0`) into the eye's extraction: its text `m_Text_ExtractDoctorEye` (`InteractiveText.obj` rank 57), `m_Button` 0, its animations `0x1000032` (vt+`0xFC`, vt+`0xF8`).

- **The extraction**: the eye-point update (`0x1009AF00–0x1009AF76`) offers the callback on a dead carrier when its timed message is active, the body's linked actor carries Virucide (`0x1008DE20 → 0x100974D0`), or the doctor's corpse meets the loot-pose gate. The last condition enables eye extraction. `0x10098B50` refuses a regular extraction when the injector is full and shows the scanner's text (file 1, rank 27) for 1.5 seconds. The doctor bypasses that gate. The `Zombie_Actor.reflx` callback uses type 7, Q, rank 50 “Acquire Virucide” and generic action `0x100002F`; the doctor substitutes E, rank 57 and `0x1000032`.
- **Interaction and result**: `0x100E0190` → `0x100D8790` / `0x100E2710` starts behaviour `0x56`. Enter (`0x100F7460`) opens application 30 in mode 2 for the eye or 3 for serum. The stock app's eight-press gauge and 0.7-second completion wait add item 535 or a dose of item 507 via `0x1022FB10` → `0x101F3720`. Closing (`0x1022F3A0`) changes the callback's generic to `0x1000033` / `0x1000034` (eye success / failure) or `0x1000030` / `0x1000031` (serum). Only success clears the carrier bit. `0x100FE650` plays the changed generic and waits for completion. The M06 headless check uses the shipped patient, its actual corpse prompt, and the real mashing input. The PC extractor uses the same host approach and camera code as behaviour `0x34` [I, T279].
**The Virucide prop.** `0x10071D10` reads list 6004 for visibility and list 6011 for the syringe action. `0x10072040` applies the prop and links it to RightProp1 (`0x9820BF06`) with the two negative quarter turns. `0x10072850` transfers its shown state during a puppet switch. The normal grab holds the syringe state at entry (`0x100A1CC7`) and releases the hold on counter or exit (`0x100A29A3`, `0x100A2012`), all through `0x100724C0`. The shipped third-person extraction clips (`0A1045E1`, `0A1045E5`, `0A1045E9`, `0A1045ED`) all carry list 6004, as do the standing and crouched first-person counters (`88D00A3B` and `88D00A3F`). `tools/check_virucide.py` checks the visible syringe's changing world transform during the third-person extraction and its removal after the signal ends.

- **Checks**: `virucide_extraction` uses the M06 patient's callback and the shipped M15 `SPW_Zombie_Doc_Cadavre` (object `AFD0E4C2`, values `AFD0E4C3`). The tests press the two authored buttons, complete application 30, check item 507 or 535 and the success action, and wait for player control.
- **The rest**: no head cut on a doctor's headshot ([gore.md](gore.md) 3.1); no finishing blow (`0x1009A930`); its loot callback isn't switched.

### 7.3 What the player sees

A super zombie looks like a plain zombie with red eyes and smoke streaming from its body and forearms, and rushes with its own run; it takes 950 (no critical kills it) and kills with a couple of punches. The doctor is one of them: dead, the player kneels and pulls his eye out on the GamePad.

## 8. Radar jammer (the nurse)

The jammers are the six "Nurse" spawners (body 4, `Nurse_Z_F.obj`, its own voice `Zombie_Nurse_01.snk`): M12's `SPW_Zombie_Nurse` (the only one with `m_Jammer_NeedBooh`), M15's two in the Palace, three in the Tower's labyrinth (revisit). Each has `m_JamRadius` 30, `m_JammerType` 3 (the default) and 8 to 12 teleport points.

### 8.1 Fields and the take [V]

| Field | Offset | Value |
|---|---|---|
| `m_RadarJammer_Enabled` / `m_JammerType` / `m_RadarJammer_Radius` | `A+0x478` / `+0x47C` / `+0x480` | the tuning's (30 for the radius) |
| `m_JammerDamageBeforeTeleport` | `A+0x484` | 350 |
| `m_JammerTimeBeforeReappearing` (+ `MaxRand`) | `A+0x488` / `+0x48C` | 4 + 7 |
| `m_JammerTimeBeforeReAttaquing` (+ `MaxRand`) | `A+0x490` / `+0x494` | 2 + 0.5 |
| `m_JammerTeleportPointsRadiusMin` | `A+0x498` | 2 |
| `m_JammerDamageFirstattack_Punch` | `A+0x49C` | 10 |
| `m_JammerRadiusNotToFlick` | `A+0x4A0` | 2 |
| `m_JammerTimeBetween2Flick` (+ `MaxRand`) | `A+0x4A4` / `+0x4A8` | 15 + 5 |
| `m_JammerHealth` / `m_Jammer_HeadShot` | `A+0x4AC` / `+0x4B0` | 1,300 / 2 |
| `m_JammerFlashLight_OffsetPos` / `_OffsetRotations` | `A+0x4B4` / `+0x4C0` | (0.1, −0.17, −0.1) / (0.2, 0, 0.2) |

The take (2.3): health 1,300, headshot ×2, the combo thresholds ×3 (`A+0x1D4..+0x1DC`: heavy 360, medium 150), `A+0xCC4` = `m_Jammer_NeedBooh`; the puppet's `0x10086BF0` (below), `P+0x601` 0 (its `CharacterVFX`'s `m_bCanGetDismembered`: she loses no limb), no ragdoll (`P+0x44` 0), forced category `0x1B` (Rage); `CharacterVFX`'s `0x10268420(1)`; the teleport points (`A+0xCB0`); the damage counter `A+0xCBC` 0, `A+0xCC0..+0xCC3` 0, `A+0xD2D` 0; speed category 3, rage 1; three table draws: the flicker's random part (`A+0xCD0`, and its clock `A+0xCD4` = the same), the reappearance's (`A+0xCC8`), the re-attack's (`A+0xCCC`).

**Her body**: `0x10086BF0` gives the puppet the global generic map 2 and, every time, cuts Rage's children out of the puppet's category tree (27's has-children flag off, RageA..RageC (38..40) out), so she stays in Rage; the map is filled once from map 0 with her own actions: the lethal bite `0x20000C` → 585 `JAMMER_CRUNCH_FINISH`, the prepare punch → 600 `JAMMER_PREPARE_PUNCH` (0.8 s), the punch → 601 `JAMMER_ATTACK_PUNCH`, and in category `0x1B` the detections 593–597, the turns 588–592, the waits 598 / 599 and the moves 586 / 587 `JAMMER_STD_RAGE` (`ZMB_MOV_STD_Jammer_Rush`, 3.18 m/s). Map 0 already has her hit-teleport 602 (`0x8002F`), her deaths 583 `DEATH_JAMMER` (`0x10001E`, `ZMB_ACT_PRN_BoohDeath_Nurse`, 5.4 s) and 584 `DEATH_JAMMER_BOUH` (`0x10001F`, 2.8 s) and the `_Jammer` hit reactions. `CharacterVFX` `0x10268420(sound)`: the material channels `0x15` DistortWave (regions `0x7F`) and `0x16` EyesFX (`0x30`) on, `m_JammerMagnetic_SFXTemplate` (`VFX_Zombies_Nurse_MagneticParticles01`) copied and linked to `Hips`, and with the sound flag item `0x11D` (285 `Zmb_Nurse_Focus`) looping on `CV+0x224`; `0x10268530` undoes it.

### 8.2 The teleport [V]

- **The trigger**: the health setter (vt+`0xE0` `0x10097500`) adds a jammer's every non-lethal loss to `A+0xCBC`. The tick (`0x100B2E20`) writes `A+0xCA8` = state `0x1C` active, and in both its branches dispatches **`0x1D`** (root → `0x1C`) when `0x100B2540` (health > 0 and `A+0xCBC` ≥ 350) and `0x1C` isn't active. So she teleports after every 350 damage that doesn't kill (once, three or five times by the difficulty's health).
- **State `0x1C`** (enter `0x100B7DD0`, update `0x100B5430`): the enter keeps her living target in `C+0x160`, gives the player's grabber and puncher slots back, forgets her target and her perception (`0x102589B0`), `C+0x15C` −1, `A+0xCBC` 0, and starts behaviour `0x50` with the target; the update, once it ended: the target and the perception forgotten again, the re-attack's clock `C+0x15C` = 0, back to the hub.
- **Behaviour `0x50`** (vtable `0x103261EC`, `0x14` bytes; priority 5, channels 0, blocked 6): the enter plays the hit-teleport `0x8002F` (her puppet driving her, `A+0x1A4` 2). When it's done: her body hidden (the `Shape_Manager`'s parts `0x7F` off, her object unrendered), her magnetic effect off (`0x10268530(0)`), her soft collision and her MOTION bodies off, the projectiles stuck in her hidden (`0x10268370(1)`: `CV+0x2C4`, the list `0x102697F0` empties); a ghost: `CharacterVFX` `0x10268630(dir)` copies `m_JammerTeleport_PuppetTemplate` (`CINENurse_Z_F_Third.obj` `44D05778`: a skeleton, a table and an animation component, no AI) at her position facing the target (its sight, +Y, the direction to the target, or her body's sight without one), with `m_JammerTeleport_PuppetSFXTemplate` (`VFX_Zombies_Nurse_TeleportTrail`) and `m_JammerTeleport_SFXTemplate` (`VFX_Zombies_Nurse_Teleport`) linked to its `Hips`; her voice item `0x39` (`Zmb_Nrs_N1_Sfx_Teleport_Disappear`). **The ghost runs**: its animation component (`CINENurse_Z_F_Third.ani`, flags `0x10025`; [../formats/animation.md](../formats/animation.md) 3.8) loops `ZMB_MOV_STD_Jammer_Rush` (9.7 s) on its skeleton and carries the object along the rush's magic box, 30.85 m along its own Y over the loop, 3.18 m/s: straight at where the player was when she vanished, through him and anything else (it has no collision, no path, no target of its own), until her reappearance destroys it 4–11 s later (`0x10268930`). (The `rabbids::RadarJammer` of 20 m called `CINENurse_Z_F_Third.obj`, `90900597`, is another object: the ghost doesn't jam.) **Its look** [V data]: its table (`CINENurse_Z_F_Third_1.tbl`, default shape 1: `CINE` of `CINENurse_Z_F_Third_0.shp`) wears the `CINE_Nurse.grp` head, upper and lower body whose `.vii` take `VFX_Nurse_Generic_Shaders_DistortWave_CINE.mat` (instance colour white): three SplashRabbids layers of which the file activates only the third, additive (blend 3), unlit, self-illumination 1, the 18-frame grain `VFX_Insect_Anim_02_18x1_DA` × (1, 1, 1, 0.9) with the shell's vertex noise; the first two (a lit grain and `VFX_Smoke_Fog_03_DA`) stay inactive, nothing switches them on (the ghost has no `Shape_Manager`, and `0x10268630` sets no channel). The `.mat` has one entry for the nurse's two-part bodies (skin, uniform), which both take it (`0x4EAAA0` clamps the part's index; ../formats/visual.md). The other shape, `CINE02`, the same parts with `VFX_Nurse_Generic_Shaders_Invisible_CINE.mat`, isn't set. **Its shadow**: the upper and lower body's `.vii` have the caster bit (`0x400000`; the head hasn't), the `.mta` hasn't the spot shadow pass (`+0x18` bit 2), so only the meshes' depth batches cast into the torch: the skin's group (`ChCom_M_Body00_Skin_CA_Z1_`: the arms and hands, the legs), not the uniform's. Gone: every second, item `0x37` (`…_Vox_Teleport_PresenceOff`) from a random teleport point's object; after `m_JammerTimeBeforeReappearing` + `A+0xCC8` (4–11 s) she **reappears**: the ghost destroyed (`0x10268930`); a teleport point picked by the generator (`0x10046D90`) among those farther than 2 m from the player and off his view (`CAM_View3Dto2D` outside [0, 1]², or behind), or among all when none is left; placed there (`0x1025C8C0`) facing the player; her effect back (`0x10268420(0)`), item `0x38` (`…_Appear_Temp`), `m_JammerTeleport_SFXTemplate` spawned at her (`0x102685F0`). The exit (aborted or not) shows and enables her again and draws `A+0xCC8` and `A+0xCCC` anew (two table draws); an aborted teleport reappears where she vanished.
- While it runs, the paf receiver skips the dispatch: **she takes no damage while teleporting**.
- **The re-attack** (state `0x11`'s update `0x100B4590`): with `C+0x15C` ≥ 0, it counts; past `m_JammerTimeBeforeReAttaquing` + `A+0xCCC` + `m_JammerTimeBeforeReappearing` + `A+0xCC8`, with no target: if the old target lives, the detector's one-shot torch detection (`A+0x464`) and item `0x3A` (`…_Appear_Attack`); then the hub. So she loses the player when she reappears and comes back at him 6–13.5 s later unless she found him herself.

### 8.3 The flicker, the torch and the jamming [V]

The actor's vt+`0x50` (`0x10094640`), with the first player and its camera, d the 3D distance:

```
if not a jammer, or her death handled (A+0xCC3):        // EVERY other zombie
    PA+0xEB8 = −1 (and PA+0xEBC = 0 when it was set)    // the torch's jammer curve cleared
else:
    d < 0x100982E0() (her radius, 30; 0 once dead): the DRC manager's 0x102AC2E0(her object, m_JammerType)
    d <= m_JammerRadiusNotToFlick (2): PA.0x10096300()  // the curve cleared
    elif no jammer curve runs (PA.0x10097A20):
        A+0xCD4 += dt; past m_JammerTimeBetween2Flick + A+0xCD0: A+0xCD4 = 0, A+0xCD0 = a draw × 5,
            PA.0x100962C0(the generator % 3)            // PA+0xEB8 = the curve, its time 0
    else A+0xCD4 = 0
```

- **The torch** (mirrored: `playable_actor_flash_light.cpp`): with `PA+0xEB8` set, its intensity follows `m_flashLight_JammerCurve[i]` (`c_flashlight_Jammer_1/2/3`, 3–4 s, dips to 0), then stays **at 0 until the curve is cleared**. So beyond 2 m she makes the torch stutter and die 15 s after she appears and every 15–20 s after; it comes back within 2 m of her or when she dies. But every other zombie's update clears `PA+0xEB8` each frame, and the player reads it before the zombies run: the effect survives a frame only when the jammer is the last zombie updated (known-bugs.md) [V code; I: the effect in play].
- **The jamming**: the `rabbids::DRCManager` (`Mng_DRC.obj`, AI manager `+0x5C`; registration `0x102AFF70`) keeps the nearest registrant's type and distance each frame; its update (`0x102AE7A0`) jams the GamePad's minimap (application 11, bit 1) and scanner (18, bit 2): the `dps_jam` overlay shown while one of them is open, the static loop item 35 (`HUD_DRC_MiniMap_Sonar_Static_02_Lp`, its parameter `0xB0` the distance) and item 36 at the end. Other registrants: the level's `rabbids::RadarJammer` objects (`0x1017D0F0`: within their radius, type 3; their distance takes the jammer's own height for the height difference, known-bugs.md).
- `A+0xEE8` (positioned at the end of the actor's vt+`0x48`) isn't hers: a `VFX_Light_ThirdShadow` copy the reset only makes when it already exists, so never [V].

### 8.4 Her hits, attacks and death [V]

- **Hits**: she keeps a player sender as her attacker; the hit's enter turns her on the spot instead of the pending sight (`+0x90` = the signed angle to the hit's direction, halved for a light hit; the update turns her up to π rad/s); the fall is front + 2, level 1 (the `_Jammer` reactions, mirrored); no melee combo stance.
- **Attacks** (mirrored): her punch is `m_JammerDamageFirstattack_Punch` (10); she always punches unless the punch would kill, then she grabs and kills (her crunch, the player's `0x20001B`, no struggle; the punch's own lethal re-test, known-bugs.md #60).
- **Death** (behaviour 2, `0x10262980` / `0x10262D80`): her BoohDeath `0x10001E` (5.4 s, item 150); its list-4000 signal `0x6C` at 1.77 s (the puppet's vt+`0x58` `0x10086280`): `CharacterVFX` `0x102682B0(m_TimeJamDeathShader)` (`m_JammerExplodingDeath_SFXTemplate` `VFX_Zombies_Nurse_Exploding` at her hips, channel `0x17` Death for 1 s) and her effect and loop off, item 59 `…_Teleport_FinalDisappear`. When it ends: `A+0xCC3` (handled: the enemy manager counts her dead, `0x10098320`; the torch is freed) and, without NeedBooh, `A+0xCC1` (finished: the death clock, `m_DeathDuration` 0).
- **NeedBooh** (M12's nurse): her corpse waits; when the player scans it with the GamePad's scanner (its `ScannerPickable+0xC1`) or tries to search it (the loot callback's begin check `0x10177B70` refuses and sets `A+0xCC2`), she plays the BOUH: `0x10001F` (2.8 s, item 1 `Zmb_Nrs_N1_Vox_Booh_Scream_Expire`), the player's camera (and the scanner's) following her animation's `CamProp1` bone, his torch placed on it with her `m_JammerFlashLight_Offset*` (`0x10263490`, `PA+0xECE`), his first-person puppet asked for action 353 (`Scanner_Scary`, which only the third-person kit has: nothing plays on PC [I]); then `A+0xCC1`.
- **Scripts**: `Test_JammerDeathIsFinsihed` (`A+0xCC3`), `Test_JammerHasBeenScanned` (`A+0xCC1`): M12's checkpoints, dialogue and music.

**Corpse-scare restoration (2026-11-05) [V]:** the death behaviour previously stopped at phase 1, leaving the search refused indefinitely. It now mirrors `0x10262D80`'s phase 2, including the two-update skeleton wait, `CamProp1` world frame (`0x10273DD0`), global camera angles/offset (`0x10194570`, Euler extraction `0x102FF000`), the scanner camera-slot swap when app 18 is hidden, and the one-frame torch override (`0x10263490`). Completion restores the previous camera or first-person mode, marks the death finished and releases the corpse for decay. During the search entry (scanner app 18 not shown), it requests FIRe mask `0x240`, then restores `0x3F7` at completion (`0x10262D80` → `0x101A0990`); the single-player mask is `0x3F6`. When scanning, the app remains shown and this branch does not blanket-hide the scanner UI. The authored torch position/rotation fields are read from the zombie tuning; no replacement scare or animation was added.

**Checks [V]:** `nursery_manager` kills the shipped M12 manager, searches her, observes action 584 and the decoded Booh scream, then checks completed death, a living player, returned movement and scanner reopening/closing. `zombie_type_jammer` and `zombie_type_jammer_death` remain identical to main (504 and 367 lines). Both search and scanner entries are exercised. The scanner check also asserts that the scare camera stays in the lab: `0x10273DD0` uses `SKL_GlobalGet`, whereas the separate `0x10273E90` helper reads owner space. A separate close-range encounter, without a forced hit or omniscience, detects the player and lands attacks (health 100 → 70 → 50). This does not reproduce the reported poor sensing. The reported live scanner frame-rate drop still needs a render/profile reproduction; the functional checks do not establish its cause.

### 8.5 What the player sees and hears

A nurse wrapped in a jittering shell of white static, with glowing eyes, magnetic particles at her hips and a humming loop rushes at the player. The shell is no refraction: channel `0x15` is `VFX_Nurse_Generic_Shaders_DistortWave.mta`, a SplashRabbids layer (`SfxMat.fx`; blend 3, additive; flags `0x80C3C`: unlit, the clock wrapping at its 2 s period, the 18-frame sheet `VFX_Insect_Anim_02_18x1_DA` (grey grain) animated and blended, angular fade; slot 0 × (1, 1, 1, 0.7), self-illumination 1, UVs × 2; refraction intensity 0, no refraction slot) whose "distortion" is its vertex noise on Z (intensity 0.05, scale 10, speed 15: four cosine terms, up to ±0.175 m, at 15 cycles a second on the skinned position), so a copy of her body flickers up and down around her. The eyes' `0x16` is `VFX_Nurse_Eyes_Shaders_EyesFx.mta` (SplashRabbids, blend 3, `VFX_NurseEye_01_DA`), the particles `VFX_Zombies_Nurse_MagneticParticles01` (one emitter, `VFX_Zombies_Nurse_Exploding.mat` entry 4, `…_Sparks_Out.mta`: SplashRabbids, blend 3, `VFX_Spark_01_DA`, 0.6–0.9 s sparks). The engine draws all three with its SplashRabbids path; in `zombie_hair_nurse` the shell is almost all of what she adds (248,276 pixels against 1,557 for the particles, `ZD_FIRST_LAYER=1` / `ZD_NO_PARTICLES=1`). Within 30 m the GamePad's minimap and scanner fill with static. Beyond 2 m of her the torch stutters and dies every 15–20 s (if no other zombie is around: 8.3). She shrugs off hits with a light flinch, pivoting; after 350 damage she vanishes and her ghost runs at him with its trail, her whispers coming from around the room, and 4–11 s later she's back somewhere off-screen at least 2 m away, facing the player, and attacks again a few seconds later. She punches lightly but kills with a crunch when the player is weak. Dying, she bursts at the hips; in M12 her corpse screams at the player when scanned or searched.

## 9. Screamer

A unique full-body zombie (special 33, `SCREAMER.obj`, its own voice `Zmb_Screamer.snk`) with an electric crackle on its chest, whose cry brings more zombies.

### 9.1 Fields and the take [V]

| Field | Offset | Value |
|---|---|---|
| `m_Screamer_TimerToScream` / `…RandMax` | `A+0x560` / `+0x564` | 6.5 / 8.5 s |
| `m_Screamer_NoScreamRadius` | `A+0x568` | 0.5 |
| `m_Screamer_NbZombiToSpawn` (an int) | `A+0x56C` | 2 |
| `m_Screamer_AwakeSleepersRadius` | `A+0x570` | 15 |
| `m_Screamer_Health` / `_HeadShot` / `_DamageFirstattack_Punch` | `A+0x574..+0x57C` | 700 / 3 / 20 |
| `m_Screamer_TimeWithVFX` / `m_SpawnedFromScreamer_TimeWithVFX` | `A+0x580` / `+0x584` | −1 / 10 |

(`Zombie_Actor.reflx` also holds an unregistered hash `7C7914CE` = 6 where `NbZombiToSpawn` would be: ignored, so 2 [I].)

The take: `A+0xCEC` = `m_Screamer`; the stats; speed category 1, rage 0; `A+0xCED` (forced) 0, the clock `A+0xCF0` 0, its threshold `A+0xCF4` = 6.5 + a draw × 8.5; the spawned list (`A+0xD08`) emptied, the spawner list (`A+0xCF8`) = `m_ScreamerListToSpawn`, the maximum `A+0xD20` = `m_Screamer_MaxNbZombie` (6); the puppet forced to category `0x1A` (walk style G: 1.59 m/s, 1.86 within 6 m; it never runs); its aura `0x10269D50` (`m_Screamer_SFXTemplate` `VFX_Zombies_Screamer_Wave01` on `Spine2`, `CV+0x1F8`) and the aura's time `A+0xD1C` = −1 (for good). A zombie a screamer's copy spawned (`A+0xD18`, from the spawner's `+0x16C`) gets the same aura for `m_SpawnedFromScreamer_TimeWithVFX` (10 s).

The actor's update (`0x10094AC0`): a screamer counts `A+0xCF0` up and prunes its copies (a copy's spawner gone, or its zombie spawned and no longer alive: destroyed, erased); a screamer or a screamer's zombie counts `A+0xD1C` down while it's above −1 and at 0 lets its aura go (`0x10269D90`). The death's start lets both auras go.

### 9.2 When it screams [V]

The controller's tick (`0x100B2E20`), after the jammer's: a screamer with `0x100B29B0(d)`, state `0x1E` not active and a target (vt+`0x28(1, 1)`) dispatches `0x20` (root → `0x1E`, out of whatever state ran).

```
0x100B29B0(d): health > 0
    and (A+0xCED or (A+0xCF0 >= A+0xCF4 and d > m_Screamer_NoScreamRadius))
    and the puppet isn't crawling, eating, lying or on a ladder (categories 4, 7, 2, 3)
    and its copies (A+0xD10) are fewer than the maximum (A+0xD20)
    and it isn't crossing a link
```

**State `0x1E`** (enter `0x100B87C0`, exit `0x100B68F0`, update `0x100B5820`): the enter keeps a living target (else takes the best one) and starts behaviour `0x5A` with it resumably; the update returns to the hub when it ends; **every exit rearms the clock** (`A+0xCED` 0, `A+0xCF0` 0, `A+0xCF4` = 6.5 + a draw × 8.5).

**Behaviour `0x5A`** (class `0x100ACF60`, vtable `0x10326360`; priority 5, channels 0, blocked 2): plays `0x20003A` (525 `STD_PREPARE_SCREAM`, `ZMB_ATK_STD_Screamer_Menace_Warning`, 1.467 s, voice item 55) with the scream's burst `0x10269CC0` (`m_Screamer_ScreamSFXTemplate` `VFX_Zombies_Screamer_Wave02` on `Spine2`, `CV+0x1F4`), then `0x20003B` (526 `STD_SCREAM`, `ZMB_ATK_STD_Screamer_Cry`, 1.133 s, item 56 `ZMB_SCREAMER_ATTACK`: three layers and the mix snapshot `Screamer_Attack.smx`, which ducks the ambience by about 11 dB, the music by 8 and the zombies by 3 for about 7 s); it faces its target throughout; **the scream** comes once, on the cry's signal list 1001 (0.567 s in) or at its end; aborted (a hit stops it), the burst is cut.

### 9.3 The scream [V]

```
list = a copy of A+0xCF8; if any entry's object is gone: nothing at all
n = m_Screamer_NbZombiToSpawn (2); when n < the list's size, the list sorted nearest the screamer first, else n = the size
for the first n, while the copies (A+0xD10) are fewer than the maximum:
    copy = OBJ_DuplicatePosSet(the listed spawner's object, its position); applied (vt+0x6C(1))
    its AI_Spawner_Template's +0x16C = 1 ("spawned by a screamer"); kept in A+0xD08
for each living Actor within m_Screamer_AwakeSleepersRadius (15) (the enemy manager's 0x10291D10):
    sleeping (category 6) → 0x100963E0: with its scripted phases' state (0xA) active, dispatch 0x19 (it gets up)
the first player: a paf of type 0x200000, no damage, from the screamer → the player's shake 6 (Hit_Screamer:
    Cam_Screamer_Cry, 2.13 s), wherever the player is
```

The copies spawn their zombies by their own update (their delay, the level's one spawn a frame, their sectors); all the listed spawners are omniscient (`Omniscient` 1), so the new zombies come straight at the player. Nothing goes to the interest manager.

`Exec_Screamer_ForceScream` (the spawner's script exec, `0x1023C450` → `0x1023CD30`): the zombie's attacker = the first player, `A+0xCED` = 1 (the clock and the radius skipped). The three missions force it from trigger volumes; M17's screamer starts blind and deaf until its script restores its senses.

### 9.4 What the player sees and hears

A full-body male zombie (`SCREAMER.obj` on the male skeleton `H_M_reg_Skelet`) with a constant electric crackle on his chest walks in with style G. Every 6.5–15 s while he has a target, he stops, faces the player and moans (a bigger electric burst), then cries: the ambience and music drop, the view shakes, sleeping zombies within 15 m get up, and up to two zombies appear at the nearest listed points with the same crackle for 10 s, already knowing where the player is; no more than six of them at a time. He punches and grabs like a plain zombie; a hit cuts the scream short.

## 10. Stuck zombie

`0x10099340(on, type)` (the take): `A+0xE78` = on, `A+0xE74` = type; with it: speed category 1, rage 0, no ragdoll (`P+0x44` 0), and the puppet's map for the type [V]. The same flag makes the fake player zombie (`0x10098870`, from the `PlayerZombieSpawner`: 100 health, type 1, `A+0xE79` set). So [zombies.md](zombies.md) 4.1's and [melee.md](melee.md) 6's "E78 kind" is the stuck zombie.

| Generic | Types 1 (`0x10086AE0`, map 4) and 3 (`0x10087060`, map 5): under a counter | Type 2 (`0x10086F50`, map 6): under a shutter |
|---|---|---|
| 8 inactive | 608 `FirstFake_Stuck_Init` (`ZMB_ACT_PRN_Counter_Inactive`) | 615 `Stuck_Init` (`…Shutter_Inactive`) |
| 9 wake | 607 `…_Booh` (type 1), 609 `…_InitUp` (type 3) | 616 `Stuck_InitUp` |
| 10 wait | 610 `FirstFake_Stuck_WaitNormal` | 617 `Stuck_WaitNormal` |
| 11 aggressive | 611 `…_WaitAggressive` | 618 |
| `0x80030` / `0x80043` hits | 612 | 619 / 620 |
| `0x100020` death | 613 | 621 `Death_Stuck` |

**The brain** [V]: the tick (`0x100B2E20`), with `A+0xE78`: the detector runs (`A+0x3CC` 1) and, once (`C+0x159`), dispatch `0xA` (root → state 9); nothing else of the plain tick. **State 9** (enter `0x100B8D70`: stay where it is, behaviour 0 with generic 8, `C+0x168` 0; update `0x100B6080`):

```
d = the distance to its living target, −1 without one
0: ready = A+0xE79 ? DRC inventory application 0xC reports item 6 count > 0 (0x102AABF0 → 0x101F6E30) : a new stimulus (vt+0x24(0x3113))  → generic 9, step 1
1: once it ended: the best target taken; generic 10, step 2
2: 0 <= d < 6 → generic 11, step 3;  no target → generic 8, step 0
3: d outside [0, 8] → generic 10, step 2
```

It never moves, punches or grabs. Its hits (`0x10096850`, mirrored): `0x100020` dead, `0x80043` above level 1, else `0x80030`; no push direction, the reaction played even dead (`0x10260650`). The finishing blow is offered on type 2 (the shutter) in category 0 (`0x1009A930`); types 1 and 3 can't be finished.

**John Doe stays wedged** [V DLL, run 2026-10-15]. He's spawned in the session's boot at his record's point, (−43.9475, −10.136, 58.024), lying under the travel agency's half-closed iron curtain (`PFB_Pr_BrL_Sta_Met_IronCurtains`, a visual with MOTION bodies and no COB) with his feet behind it, against the room's wall collision (`DEC_MAP_SafeHouse_MC_Home`). Nothing keeps him there but the steering: the puppet's push into its DYN (`0x1027FB50`) asks the puppet's actor (`+0xBC` vt+`0xAC`) whether it may think (vt+`0x130`; a zombie's `0x10095790`: the game-active bit, `0x10254310` → `0x10288E70`, and the player manager's NPC test `0x10288DA0`, false while a playing cinematic has `m_LockNPCs`); when it may not, the wanted velocity is zero and the DYN's apply is switched off (`MDF_ControlApplySet(dyn, 0)`), so no gravity and no collision. M01's wake-up (`CineEVT_RTC_Rebirth_FirstSurvival`) locks the NPCs for its first ~600 frames, during which his brain doesn't tick either (`0x10253CB0`): he plays no action yet, and once the lock ends the stuck state's actions (608, the custom flags' second special state) keep his DYN's spheres off. The engine mirrored the brain's half only: the steering kept the DYN on with gravity, his feet sphere dropped him 0.11 m and the wall's embedded contacts pushed him 0.34 m back into the tenant's room behind the curtain, to (−43.9475, −10.477, 57.914), where the bag cinematic (`CineEVT_RTC_SafeHouse_M01_BOB`) showed the survivor taking the bag from nobody. `tools/check_john_doe.py` (`john_doe_wedged`) checks him at the spawn point within 1 mm through the opening, 608 from frame 600 and 607 once the bat is given.

The first Safe House's fake former survivor (John Doe) takes the `A+0xE79` branch. The DLL's `0x100B6080` tests the inventory application's count of the cricket bat, regardless of which slot is equipped; it does not wait for a mission-script signal. The host now uses `AppInventory::countOf(6)` for that branch. Before this correction it returned immediately for every fake survivor, so taking the bat could never start generic 9.

The one spawner, `Spawn_Mission_02UnderRideau` (the supermarket, M02): type 2, families 5 and 2, sectors ignored, `Stance` 29 (a lying pose), which the stuck zombie never applies: its scripted phases' state (`0xA`) is never reached [I], so it stays in its walk style's category, where its map's generics are.

**What the player sees**: a zombie lying under a half-open shutter, still until it notices the player, then reaching out and snarling when the player comes within 6 m; it dies where it lies. The finishing blow is offered from its take (the type-2 rule), wherever the player stands, as long as a ray from its head 0.5 m down meets the floor.

## 11. The rest

### 11.1 The tank [V]

No spawner has `m_Tank`. The take: `A+0xE94` = `m_WeakPoint` (2–9 an arm or a leg, 11–14 a hand or a foot), 1 → `MTH_IntRand(0, 10)`, which gives 0..9. The actor's update finds its `rabbids::ScannerPickable` (`A+0xE98`) and, once the Prepper pad has scanned it (`+0xC8` 4 or 5 [I: the scan's states]), draws a green "O" ×1.25 over the weak bone (`STR_Display_W`, no debug gate). The paf receiver: with a weak point, a scan and the paf's bone that bone, the damage is the zombie's whole health; otherwise 0 (a leg hit's records replaced by one default record). A drawn 1 matches no bone: that tank could never die (known-bugs.md). `m_weakPointBone` / `Side` / `StunTimer` belong to `rabbids::NemesisActor`, a class with only its defaults (a cut boss [I]).

### 11.2 The dead bodies and the nurses [V]

Bodies 6, 7, 8 and 32 (`Cadaver_*`, `ROTTEN`) serve four plain spawners lying dead (stances 18, 23, 32): a plain zombie's scripted phase in another body ([zombies.md](zombies.md) 4.4). Body 4 (`Nurse_Z_F`, the default `m_ZombieSpecialType`) is the jammers' (8) and three plain zombies': the circus's dead girl (M13, stance 19), the Nursery's hanged one, M15's light zombie (`SPW_ZombieLight($E6D)`, blind and deaf).

## 12. Burning and electrified zombies

Not types: states any zombie can be put in by a paf's bits, and `CharacterVFX`'s parts for them.

### 12.1 Who sets a zombie on fire [V]

The paf bit `0x200`: the actor dispatch (`0x10255510`) ends with vt+`0x118`(paf, 0) for it (a pure `0x200` paf applies no damage itself). The data's sources: the molotov's, the red barrels' and the gas tanks' explosions (`Effect_Zone_Explosion_Molotov` / `_RedBarrel` / `_TankGas`: their `m_EffectsType` OR `0x200` into the explosion's `0x1000`); **half of every other explosion hit** (behaviour `0xF`'s enter `0x10260470`: one draw of the generator below `m_DamageExplosion_BurningProbability`, 0.5 → vt+`0x118`(paf, 1)); and three scripts' `Exec_SendPaf` (M15's `SEQ_OnFire`, "spawn et enflamme un zombi", and `SEQ_Default($DA9)_1`; M04–05's `WP_SendFire_Helico`). An explosive zombie explodes instead (6.2).

### 12.2 The burn [V]

```
vt+0x118 = 0x10095920(paf, quiet):
    a burn already running (A+0x314): nothing
    not quiet, not armoured (A+0x4F8 0), health > 1, not crossing, the action without custom flag 8, not
        eating, lying or on a ladder, and behaviour 7 may start: a 0x101 paf of 1 damage (weapon type 1)
        → hit reaction 7: the flinch
    0x102543F0: behaviour 10 with a copy of the paf into A+0x314
behaviour 10 (0x1025FC60, vtable 0x10346528; priority 5, channels 0: beside the brain)
    enter 0x10260270: its clocks m_BurnDuration (A+0x238, 100), m_BurnDamageTimer (A+0x244, 1),
        m_BurnDurationAfterDeath (A+0x23C, 5); CharacterVFX's burn start 0x10265A60
    update 0x102619A0: the clocks fall (the after-death one only once dead); alive with the damage clock at 0:
        a 0x200 paf of m_BurnDamageAmount (A+0x240, 50) from below, no weapon: health <= it → behaviour 0xB
        (the burn death), else behaviour 8 (a hit without reaction), the clock rearmed; either clock out:
        no revive (A+0x2C4 0), the burn stop 0x10265B20, done
    exit: empty (an aborted burn leaves the flames on)
behaviour 0xB (0x1025FB70, priority 5, channels 6): the kill applied, generic 0x10001B (151 DEATH_Burn_1,
    ZMB_DTH_STD_Burn_Ft_var1) with the ragdoll's commands 0x32 / 0x33 when one may run; its exit: the burn stop
```

So a plain zombie burns to death in 7 s on Normal (4 in Easy, 11 in Survivor; a 700-health type 14 s, the super 19 s, the jammer 26 s); **an armored zombie** (`m_BurnDuration` 0.5, `m_BurnDamageAmount` 0, no flinch) flames for half a second and takes nothing. The burning idle and walks (467–470) are never played: their generics `0x20052` / `0x20053` have no user and the compass rose doesn't read its burn flag; a burning zombie walks, attacks and grabs as before. The burn's reaction sounds (items 24 / 44) are in no basic voice kit: silent.

**`CharacterVFX`** (`0x10265A60`, once, not decaying): `CV+0x1B6` set; channels `0xB` and `0xD` off, `0xC` (Burning, `VFX_Zombies_Generic_Shaders_Fire`) on; `m_Burning_SFXTemplate` (`VFX_Zombies_Generic_Burning`: flames, smoke, sparks, a heat haze) on `Spine1` (`CV+0x214`), `m_Burning_LightTemplate` (none); item 100 `Zmb_Gen_Sfx_Burning_Lp` into `CV+0x238`. Every update (`0x10265C10`) keeps `m_BurningArm_SFXTemplate` on each uncut forearm. The stop (`0x10265B20`): the effects let go, the loop stopped, a 1.5 s fade of channel `0xC` into `0x10` (BlackBurnt) through parameter `0x10006` (`CV+0x34C`, `+0x356`), and the decay's ashes (`m_Burning_Decay_SFXTemplate` `VFX_Zombies_Generic_AshesXplod`) chosen. Nothing switches BlackBurnt off. The decay's start picks the normal desintegration first and the ashes only when the zombie still burns then, which the 5 s after death ending before the 6 s decay rarely allows [I].

**Mirrored (2026-10-16):** burn behaviours 10 and 0xB, the flinch, the dispatch, the explosions' burn rolls and CharacterVFX's flames, sound and fade, checked in play ([throwables.md](throwables.md) 9.2, `molotov_burn_zombie`: a subway zombie set alight by a molotov's fire, the flinch, a 50-point tick a second, its death by fire, the flames out 2.45 s after it, the fade). The shared corpse decay is mirrored too, but no check releases a corpse ([throwables.md](throwables.md) 10.1, T203).

### 12.3 Electrified [V]

The paf bit `0x400` → `0x102545A0`: behaviour `0xC` (priority 5, channels 2) holding the zap's damage each frame (`A+0x31C`): action 428 `Bunny_Electric` (`ZMB_Hit_Electrocut`, generic `0x80027`) and voice item 22, `CharacterVFX`'s `0x10267220` (`CV+0x1B7`; channel `0xD` on, which the zombies' material library lacks; `m_Electrocuted_SFXTemplate` `VFX_Zombies_Generic_Electrified` sparks on `Spine1`; the X-ray skeleton visual `m_VisualId_Skeleton`, −1 for zombies); a kill plays `0x100011` and item 42, and the body sparks until it decays into `VFX_Zombies_Generic_AshesFall`. **Nothing in the data sends `0x400`**: the Tesla classes (`Effect_Zone_Tesla`, `Weapon_Entity_Tesla`, `Weapon_Puppet_Tesla`, `Tesla_Ray`) have no instance, `Effect_ProjectileElectric` is unreferenced, no script sends it. `m_BoneId_TeslaPlug` (`0xA59D2FE5`) is a bone of none of the 54 skeletons and has no reader. **No zombie is ever electrocuted in the game.**

### 12.4 The rain and the water curtains (corrections)

`CharacterVFX`'s `0x1026AF90` isn't a special zombies' check ([gore.md](gore.md) 2.1's guess): it's the rain. The weather manager (`0x10292900`, `0x10292CE0`) calls `0x10269EA0(on, channel)`: `CV+0x351` set, the rain channel (1 light, 2 heavy) in `CV+0x338`, the splashes `m_ShoulderRain_SFXTemplate` on both shoulders and `m_HeadRain_SFXTemplate` on the head (`CV+0x278..+0x28C`); every (a draw + 1) × 0.4 s `0x1026AF90` projects the zombie on the navmesh (filter 5) and shows them and the channel only when a point lies within √0.05 m (in the open). `0x1026A360` / `0x1026A790` are the water curtains' copies (the actor's `+0x310`, which the enemy manager's update sets from its list-7 zones, not the weather manager: [weather.md](weather.md) 2). The `CV+0x31C` clock switches channel `0x17` (Death) off after the jammer's exploding death (8.4).

## 13. What every type shares

- **"Special"** (`0x10054120`) [V]: `A+0xD26` (explosive) or `+0x478` (jammer) or `+0x4F8` (any armour) or `+0xCD8` (spitter) or `+0xCEC` (screamer) or `+0xD24` (super); **not the evolved, the stuck zombie nor the doctor alone**. A special zombie takes no firearm head critical (`0x100576E0`, the inline test at `0x100581DB`), no bat critical (`0x10065AF0` → `0x10053AA0`), no virucide roll (`0x10097840`), and counts as a special kill for the score (`0x102A80E0`, kind 2).
- **The paf receiver** (`0x10097F20`) has two special branches: the explosive's trigger (6.2) and the tank's weak point (11.1); a jammer's own (8). The repo's comment there called `+0xD26` the armour and `+0xE94` the jammer's: they're the explosive and the tank.
- **The kill statistics** (`0x102E1280`, from `0x1025FDE0`, `0x10260470`, `0x100A3440`; telemetry only): not special → `0xB` (zombie); `A+0xE7A` (the player's zombie) → `0x20`; armour `0xF`; evolved `0xC`; spitter `0xD`; explosive `0xE`; jammer `0x10`; screamer `0x11`; else `0x12` ("sleeper"). So a plain evolved counts as a zombie, a super zombie as a sleeper (known-bugs.md).
- **The take's draws** (2.3) and the special bodies' voice draw (the armored banks) move the gamecode's random sequences for every zombie made after them.

## 14. Implementation plan

One package per type, in the order they appear in the campaign (2.5), each committed and checked on its own: headless rows with the type spawned (the level's own spawner, started with `--zapply` and placed with `--zplace` when it waits for a script), its trait doing what the trace says, a render where it's visual; `tools/regress.sh --texts` (and `--renders` for a visual type) against the starting commit's baselines, every difference explained. New code goes in new files where the game has a class or a family (the behaviours, the projectile, the effects); `BunnyActor`'s parts in `bunny/bunny_actor_<type>.cpp`; the hooks in shared files (the take, the controller's tick and states, the behaviour table, the receiver) are a few marked lines.

1. **The special bodies and the take** (all types' stats, evolved complete). `CharactersCyclingManager::specialMake` (`0x102BCC80`), the spawner's type 1; `ZombiTunning`'s type fields; the take's blocks in the DLL's order with their table draws (2.3: stats, speed category, rage, the forced stance category, the flags; the jammer's combo thresholds ×3 and no ragdoll; the spitter's look-at); the link types (`0x100975C0`). The evolved is then complete (3). Check: the Palace's armored, spitter and super zombies (`M06_PalacetoPalaceSAS1`) at 700 / 700 / 950 health and their categories; an evolved in M10 running; the subway's cases identical. **Done** (`bunny/bunny_actor_specials.cpp`, the characters manager's `specialMake`; the test switch `ZOMBI --headless --zapply` / `ZOMBI --play-zapply`; deviations.md T65 for what each type still lacks). Checks: `zombie_types_palace` (the Palace at load: the armored bodies `Ch_Gen_Armo_Z_M_Reg_Third` (family manager `0x44`) and the spitters' `NEMESIS` (`0x45`, with only its own voice kit) at 700, the doctor at 950 with speed category 3); `zombie_type_evolved` (M10's `LD_SPW_Beach_000` started with `--zapply` and made omniscient: 700 health, category 39 (RageB), it runs at 3.0–3.6 m/s and punches for 30); the render `palace_spitter_body`. Against the starting commit's baselines every text is identical but the four `zombie_sleeper_*` cases: the Palace's special zombies now spawn just before its Grande Salle sleeper and take draws of the generator and the table (their bodies' picks, the armored voice, the take's), so the sleeper's look (shape 4 → 5, its head and accessory) and its speed category's draw change, and its rows with them.
2. **Armored** (4): the helmet (`m_Armored_WithHelmet`, the `Shape_Manager`'s part `0x40`), the puppet's map 1 (`0x10086A80`) and parameter 10 (`0x100869C0`), the custom bit, the burn's fields, the helmet's maximum by difficulty (`0x10260200`), `forcePunch`'s armour, explosive and Survivor terms, the helmet's ejection (`0x1008CA20`: `TBL_DuplicateShapeObj`, the MOTION throw, item `0x1B`), the voice's armoured items. Check: bat and pistol hits ×0.1 with sparks and `0x19` / `0x1A`; the helmet off on the third head hit with its sound and its thrown body; never a grab while helmeted; a render of the zombie and of the helmet on the floor. **Done** (`bunny/bunny_puppet_helmet.cpp`: `0x100869C0`, `0x10086A80`, `0x1008CA20`; the take's armored block in `bunny_actor_specials.cpp`; `forcePunch`'s armour and explosive terms; the natives `TBL_DuplicateShapeObj` and `OBJ_CustomBitsSet`, body vt+`0x34` / +`0x78` and the world's vt+`0xC` in `physics::Interface`). Checks: `zombie_type_armored` (the Palace's `SPW_Zombie_Feu_Armor`, five 65-damage bat hits on the head a second apart from 1.5 s: 6.5 each with sparks and `Wea_Imp_Bat_Zmb_Armo_Helmet_Hit` while the helmet's damage is 0, 65, 130; on the third, the damage before it being 130 ≥ 110, `Zmb_Armo_Sfx_Hit_Helmet_Explo` and the helmet thrown, still 6.5; the fourth and fifth 65 each, with the plain reactions); `zombie_type_armored_attack` (the same zombie left to attack: five punches of 20 that kill the player, no grab); the render `palace_armored_helmet` (3.6 s: the helmet in the air above the zombie's bare head). The same ejection now throws a plain zombie's hat on a cut headshot ([gore.md](gore.md) 4.3). Against the starting commit's baselines (main at `7620a60`) every text is identical but for the line `effects hat ejection 0x1008CA20 (when it wears one)`, the recorded hook the throw replaces, gone from the 17 cases with a cut headshot (`melee_zombie`, `pistol_*`, `zombie_*`); the subway's zombies wear no hat, so their renders are identical; `palace_armored_helmet` differs from main's, where the helmet stayed on. Left ([I], deviations.md T65): the copy's `+0x18` bits (`0x63E710`); the disabled pair (the world's vt+`0xC`) is mirrored since package 3. The helmet's contact sounds are its `.mtn`'s, MOTION's (`GPE_PHY_ArmoredHat_Impact_Rd` and `_Friction_LP` as it lands, 0.9 s after the hit).
3. **Spitter** (5): the brain's spit branch (`0x10098FF0`, `0x10098DB0`), the reachable shortcut, state `0x1D`, behaviour `0x55`, the ballistic solve (`physics::Interface` vt+`0x108`, exe `0x643050`), `Projectile_SentFromHand` on its MOTION body, `rabbids::Effect_Zone` / `Effect_Explosion` (the type-2 zone: its sounds, its splash and decal, a pass that sends nothing), the player's spit screen (`0x100E2DF0`, `0x100E2EE0`), the zombie puppet's vt+`0x58` and the SFX manager's templates (the mouth's burst), `CharacterVFX`'s smoke (`0x1026A210`, `0x1026A250`, `0x1026A280`), the dying zone (inert). Check: spits every 5–6 s between 5 and 15 m, 15 damage on the player, the screen's copy; a render of the projectile and the splash. **Done** (`bunny/bunny_actor_spitter.cpp`, `bunny/bunny_controller_spit.cpp`, `behaviours/bunny/behaviour_spit.cpp`, `projectiles/projectile_throwing.cpp`, `projectile_sent_from_hand.cpp`, `effect_zone.cpp`, `effect_explosion.cpp`, `player/playable_actor/playable_actor_spit_screen.cpp`, `vfx/character_vfx_specials.cpp`, `bunny/bunny_puppet_effects.cpp`; the solve, the world's gravity, the disabled pairs and the bodies' velocities, damping, box and contacts in `physics::Interface`; the natives `ZDE_SizeSet` and `OBJ_BVCenterGet`). Checks: `zombie_type_spitter` (the Palace's `SPW_Zombie_Spitter` made omniscient, the player 8 m away: at the take its smoke on `Spine1` and both forearms; state `0x1D` and behaviour `0x55` at 5.6 s with `ZMB_ATK_STD_Spitter_Menace_Warning`, the vomit and its stinger at 7.1 s, `Projectile_Spitter` launched from the mouth at 7.2 s up the ballistic solve towards the player's eyes; again at 11.6 / 13.1 s, 6 s later; the player starts at (−307.6, 49.5), the render's spot, since the rays met the render meshes: from (−307.6, 52.0), where the case started until then, the spitter stops 8.6 m away and the spit's eye-to-eye ray (the default mask `0x52801`) meets `BuckINT_cover_01b($A0)`'s render mesh 1.4 m before the player, so it stands and stares and never spits; from 49.5 the warning comes at 5.67 s, the vomit at 7.17 s, the launch at 7.28 s and the next at 11.17 / 12.78 s); the render `palace_spitter_spit` (the slime ball leaving the mouth). Against main's baselines (`e9bcb74`, merged in) every text is identical but `zombie_type_spitter` (the spit, the smoke, the uncurbed turn); of the Palace's renders `palace_spitter_body` (the smoke), `palace_spitter_spit` (main's spitter walks up and hits) and `palace_armored_helmet` (the thrown helmet no longer meets its zombie's bodies: the disabled pairs) differ. **The slime ball lands** since MOTION package 6 (deviations.md T65 (2)): the box's pairs (mesh–box, box–capsule) and the object pass's live rank lists (the ball, made during the zombie actor's update at rank 30, runs at its own rank 32 in the same pass, so its flight turns off its pairs with the spitter's ragdoll before the physics step; one frame later the step had met them in the hand and the ball burst there). `zombie_type_spitter`: the first ball, launched at 7.28 s, lands on the player at 7.53 s: the paf of 15 (100 → 85), the splash's projector, `Zmb_Spt_Sfx_Proj_Explo_Close` and the loop; the second at 13.0 s (85 → 70).
4. **Explosive** (6): the receiver's trigger, `Explode`, the `0x80000` dispatch (the kill's notice and credit, the entity manager's destroy list), `Effect_Explosion`'s type 1 and its damage pass (the line of sight, the 2D curves, the shake), `GFX_LightAnim`'s flash, behaviour `0xF` and the hit's explosion branch (the ejection, the limbs, [gore.md](gore.md) 5.2), the burn behaviour 10's start (12), the gas leak. Check: a body shot blows it up, the damage to the player by ring, a nearby zombie thrown and cut, a chain; a render of the explosion. **Done** (`bunny/bunny_actor_explosive.cpp`: the copy, the trigger, `Explode`, the gas leak; `behaviours/bunny/behaviour_hit_explosion.cpp`; the dispatch's `0x1000` and `0x80000` and the actor's draws `0x10254B90` / `0x10254A90` / `0x10254B40` in `entity/actor_damage.cpp`; `CharacterVFX::explode`, `0x102673F0`; the explosion's pass already mirrored with package 3; in the engine, a destroyed object's AI modifiers leave the world's callbacks, `0x6059A0`, which run for events 1, 2 and 6 only while their object is active, `0x6056B0`, and a sound follows its object's reference). Checks: `zombie_type_explosive` (M10's beach, `LD_SPW_Beach_000`..`003` applied, `_002` the explosive (and evolved), the player 3 m south of it: its gas leak and rumble from its take; a bullet's paf in its body at 0.5 s blows it up that frame: it's gone (its spawner's status 2), `Zmb_Xpl_Sfx_Explo_Close` with the death scream and `FleshAndBlood`, `PC_Sfx_Explo_Stun_Effect` on the player, the 7 m blood splat projected down; the next frame the pass's `0x1002` pafs: the player 40 (3.1 m, the 2.5–3.75 m ring), `_001` 294.1 (2.09 m), `_000` 300 (inside 2 m), both thrown by behaviour `0xF` (killed, the generics `0x10001A` / `0x100019` and their ragdolls), `VFX_Blood_Zombies_Smash` on `Spine1` and two limbs each cut; zombies within 35 m hear it); `zombie_type_explosive_head` (two bullets in its head: 240 each, its multiplier ×6 the evolved's, and no explosion); `zombie_type_explosive_chain` (M10's `LD_Spawner_Explosif` placed 3 m from it: 233.4 from the first explosion, its own two frames later, 25 on the player at 4 m); the render `zombie_explosive` (0.13 s after: the fireball, the dust, the debris). Against package 3's baselines (`b88cd88`, main merged in) every text is identical but the explosive's: `zombie_type_explosive` (the explosion where the bullet's hit was), `zombie_type_explosive_head` (the gas leak's line, its mix snapshot changing the other sounds' levels a little) and `zombie_type_explosive_chain` (new); of every render only `zombie_explosive` (the explosion where the shot zombie stood, its neighbour thrown). Against main at `135227b` (merged in) every text is identical but the spitter's and the explosive's, and every render but the three Palace ones of package 3, `zombie_explosive` and `zombie_hair_nurse` (M15's spitter in its background, smoking and turning as package 3 makes it). Left ([I], deviations.md T65 (3)): ~~the player's explosion damage~~ and ~~the Entity's teardown~~ (both since, below), the camera shake (it moves no view), the flash (`GFX_LightAnim`, with the weapons' feedback), the burn's start (the draw only), the kill's notice and credit. **Since**: the player's hit by a blast is behaviour `0x57` (6.4: the damage and the reaction; the zone's pafs push nothing); a destroyed zombie leaves the enemy manager's lists through its Entity's teardown ([zombies.md](zombies.md) 3.2), where before a corpse a blast destroyed stayed in its dead list, whose next update read its freed modifier (the viewer's crash). Checks: `zombie_type_explosive_corpse` (`_002` killed by a head shot at 0.5 s, its corpse in the dead list; the placed `LD_Spawner_Explosif` shot in the body at 2.0 s blows up, its blast sets off the corpse at 2.08 s, which goes through the entity manager's destroy list (its spawner's status 2, the enemy manager's lists empty); the player 25 from each (behaviour `0x57`); the run goes on 4 s); the render `zombie_explosive_corpse` (the same in the viewer's play, 8 s). Against main at `47d4bf9` (merged in) every text and render is identical but `zombie_type_explosive` and `zombie_type_explosive_chain` (the player's hit: 60 and 35 health left, behaviour `0x57`'s reaction, action 80, and its voice `ONO_ISHIT_EXPLO`; the view moving with the reaction shifts the other sounds' levels a little) and the two corpse cases (main's tools take one `--zpaf`). An AddressSanitizer build runs every headless case and the viewer's corpse scenario clean.
5. **Super zombie and the doctor** (7): the rush map (`0x10087170`), the red eyes and the smoke (`0x1026AA30`, `0x1026AA80`, `0x1026AAC0`); the doctor's callback edits (the eye's extraction needs the GamePad's mashing and the inventory: a stand-in or later). Check: the Safe House's super zombie (`--zapply SUPER_ZOMBIE`) rushing, 950 health, 70 a punch. **Done** (`bunny/bunny_puppet_super.cpp`: `0x10087170`; `vfx/character_vfx_specials.cpp`: `0x1026AA30`, `0x1026AA80`, `0x1026AAC0`, and the clear's super and spitter part, `0x10269930`; the take and the death's start call them). Checks: `zombie_type_super` (the Safe House's `LD_Spawner_Scripted_SUPER_ZOMBIE` started, the player 6.4 m east of it: 950 health, category 39 (RageB), `VFX_Zombies_Super_SmokeBody` on `Spine1` and `_SmokeArm` on both forearms at the take; it rushes with 606 then 605 at 3.5–4.2 m/s and punches for 70 twice, the second killing the player); `zombie_type_super_death` (a 1,000 paf in its body at 1.5 s kills it: the look off at the death's start, its smoke let go); the render `zombie_super` (1.7 s: rushing at the player through its red smoke). Against the fix's state (`61fbae8`) every text and render is identical but the new cases and the levels with a super zombie: `zombie_type_explosive` (M10's beach has one at (−249, −134): its smoke's spawns, the later effects renumbered), `zombie_type_spitter` (the Palace's doctor `Ch_Gen_MedOmega`), and the renders `palace_armored_helmet`, `palace_spitter_body`, `palace_spitter_spit`, `zombie_hair_band` (M06), `zombie_hair_nurse` (M15), `zombie_explosive` and `zombie_explosive_corpse` (M10): their smoke draws particle seeds, so the later effects' particles fall differently (the fireball, the sparks, the dust). The doctor's eye stays for the serum callback and the GamePad (deviations.md T65 (4)).
6. **Radar jammer** (8): the puppet's map 2 (`0x10086BF0`), her `CharacterVFX` parts (`0x10268420`, `0x10268530`, `0x10268370`, the ghost `0x10268630` / `0x10268930`, `0x102685F0`, the exploding death `0x102682B0` and the Death channel's clock, the puppet's list-4000 case `0x6C`), the health setter's counter (`0x10097500`), the tick's `0x1D` and state `0x1C`, behaviour `0x50` (the hide, the presence voice, the reappearance off-screen), the re-attack (`0x100B4590`), the receiver's skip, the hit's pivot (`+0x90`), the torch's flicker in vt+`0x50` (with every other zombie's clear), the enemy manager's `0x10098320`, the death's jammer phases and the script tests; the DRC manager's jamming and the BOUH's camera need the GamePad's applications (later). Check: the M15 nurses (`M15_PalacetoPalaceSAS1`) teleporting after 350 damage and reappearing off-screen; the torch's curve; a render of the ghost. **Done** (`bunny/bunny_puppet_jammer.cpp`: `0x10086BF0`; `vfx/character_vfx_jammer.cpp`: `0x10268420`, `0x10268530`, `0x10268630`, `0x10268930`, `0x102685F0`, `0x102682B0` and the update's Death channel; `bunny/bunny_actor_jammer.cpp`: the health setter `0x10097500`, `0x100B2540`, the points `0x100A5E40`, the draws, `0x10098320`, the torch part of vt+`0x50`; `bunny/bunny_controller_teleport.cpp`: state `0x1C` `0x100B7DD0` / `0x100B5430` and the re-attack `0x100B4590`; `behaviours/bunny/behaviour_teleport.cpp`: behaviour `0x50`; the receiver's skip, the hit's pivot (`+0x90`), the death's phase 1 and the signal `0x6C`, the enemy manager's count; in the engine, `CAM_View3Dto2D` (ABI 199) and the table's teardown at its object's deletion, `0x6A0AA0`). Checks: `zombie_type_jammer` (M15's `SPW_Zombie_Nurse` made omniscient, 400 in her body at 1.0 s: 900 left, over 350, so the brain's `0x1D` and state `0x1C`, behaviour `0x50` with the hit-teleport 602; gone at 1.55 s with `Zmb_Nrs_N1_Sfx_Teleport_Disappear`, her whispers from her points, back at 8.98 s at a point 13 m from the player, (−295.4, 94.0), with the flash and `…_Appear` / `…_Appear_Temp`, running back at him (586)); `zombie_type_jammer_death` (2,000 at 1.0 s: her BoohDeath 583, `…_Teleport_FinalDisappear` at its signal `0x6C` (2.8 s), her death handled and finished when it ends, a cadaver from 6.47 s); the render `zombie_jammer_ghost` (2.2 s: the ghost and its trail where she vanished). The torch's flicker starts but survives no frame in M15 (known-bugs.md #90: every other zombie clears it first). Against main (`3c43e7e`, then `37a1904` with MOTION's package 6) every text and render is identical but the new cases and `zombie_hair_nurse` (M15's nurses now carry their heat haze and particles); the explosive cases, whose zombie's body is the deletion with a table that goes through `0x6A0AA0` (five shape copies destroyed with it, one or two linked objects let go), and `zombie_type_jammer` (the ghost's table) are its users, all identical but the new. Left: deviations.md T69 (the jamming, the BOUH, the projection's viewport). **Since** (the verification against retail, 2026-10-08): the ghost runs at the player (8.2) by the engine's animation component, class 14, which wasn't implemented, so it stood in its bind pose where she vanished; the render `zombie_jammer_ghost_run` (2.67 s: the ghost 2 m into its run toward the camera, its trail behind it), and `zombie_jammer_ghost` differs from before (the ghost upright and running instead of lying flat). The weapons' head critical no longer reaches a special zombie (13; it did, at a 14 % chance within 3 m: a jammer died to one pistol shot, skipping her teleports; deviations.md T37 (16)). Against the merged package 7 (`f3845aa`, its own build's baselines) every text is identical and every render but those two: no other shipped `.ani` object is in a render's view. **And** (the user's look at it against retail, 2026-10-08: "barely noticeable", a shadow of the hands only): the ghost's one-entry `.mat` over the nurse's two-part bodies left the uniform undrawn, the renderer dropping a part whose material index passed its list's end where the exe clamps it to the last entry (`0x4EAAA0`); now the whole figure shows (8.2), and its shadow stays the skin's depth batch. The dark body lying on the hall's floor in those views is `SPW_Zombi_Sleeper($AFD)` (a beefeater sleeper at (−301.9, 109.8), applied at load), not the ghost or a hidden nurse: hidden, she draws in no pass (her visuals leave the render lists). Render `zombie_jammer_ghost_mid` (2.33 s: the ghost mid-run toward the camera). Against package 8 (its own build's baselines) every text and render is identical but the three ghost renders: the clamp changes no other view of the suite.
7. **Screamer** (9): the fields, the clock, the aura (`0x10269D50`, `0x10269D90`, `0x10269CC0`, `0x10269D20`), `0x100B29B0` and the tick's `0x20`, state `0x1E`, behaviour `0x5A` with the scream (the copies with `OBJ_DuplicatePosSet`, the sleepers, the paf `0x200000` and the player's shake 6), `Exec_Screamer_ForceScream`. Check: the M17 screamer (`--zapply LD_SPW_Screamer`, made to see) screaming, two copies spawning; a render of its aura. **Done** (`bunny/bunny_actor_screamer.cpp`: `0x100B29B0`, the rearm `0x100B68F0`, his spawners and copies (`0x100AD8C0`, `0x100AD830`), the actor update's part (`0x10094AC0`: his clock, his copies pruned through `AI_Spawner_Template` `0x100931F0` / `0x1023CEF0`, the aura's time), the sleeper's wake `0x100963E0`; `bunny/bunny_controller_scream.cpp`: state `0x1E`; `behaviours/bunny/behaviour_scream.cpp`: behaviour `0x5A` and the scream; `vfx/character_vfx_screamer.cpp`: the aura and the burst; the enemy manager's `0x10291D10`; the take's block, the death's start and the spawned zombie's aura). Checks: `zombie_type_screamer` (M02's `Spawn_Mission2_SuperScream`, the campaign's first screamer, started with `--zapply` and made omniscient, the player at (−19.5, 90.0), 17 m from him; M17's starts blind and deaf until a script we don't run restores his senses): his aura `VFX_Zombies_Screamer_Wave01` on `Spine2` at the take, 700 health, category `0x1A`; he walks up and, at 11.3 s (his clock past 6.5 + a draw × 8.5), state `0x1E` and behaviour `0x5A`: 525 with the burst `Wave02`, the cry 526 at 12.8 s with `Zmb_Screamer_Attack` and `Screamer_Attack.smx`, and on its signal at 13.37 s the scream: the paf `0x200000` on the player and two of his four spawners copied, the nearest (`ZombiSpawnTemplateScreamer05`, `…02`), whose zombies spawn a frame apart wearing his aura; the render `zombie_screamer_cry` (13 s: the cry and the arcs on his chest). Against main at `a2b8f4d` (its own build's baselines) every text and render is identical but the two new cases (main's screamer only walks: its text lacks the aura's lines, so the later effects' numbers shift). Left: deviations.md T65 (6).
8. **Stuck zombie** (10): the flag and type, the maps 4/5/6, the tick's branch and state 9, the finishing blow's type-2 rule. Check: the M02 shutter zombie waking and reaching out. **Done** (`bunny/bunny_actor_stuck.cpp`: the take's `0x10099340`; `bunny/bunny_puppet_stuck.cpp`: the maps `0x10086AE0`, `0x10086F50`, `0x10087060`; `bunny/bunny_controller_stuck.cpp`: state 9, `0x100B8D70` / `0x100B6A50` / `0x100B6080`, with the target's take `0x100B2CA0`; the tick's branch; the finishing blow's type-2 rule; the hits' `+0xE78` tests, already traced, now read the flag). Checks: `zombie_type_stuck` (M02's `Spawn_Mission_02UnderRideau` started with `--zapply` in the interior's state, `M02_SupermarketEXTtoSupermarketIN`, whose floor's render mesh is there (in `…SAS1` only the floor's collision object is, so the offer's ray, 10, finds nothing); the player 9.5 m away walks up to it, waits, walks back): at the take state 9 with 615 `Stuck_Init` (category 12, no ragdoll, 350 health) and the finishing blow offered at once (the shutter's type); it notices him at 4.03 s, 4.4 m away: 616 `Stuck_InitUp`, then 617 and at once 618 `…_WaitAggressive` (within 6 m); a 77 in its body at 5.0 s: level 2, `0x80043`, 620; back to 618 when the hit ends; 617 at 8.62 s once he's beyond 8 m; 400 at 10.0 s: `0x100020`, 621 `Death_Stuck`, where it lies; the render `zombie_stuck_reach` (5 s: the zombie on its belly at the shutter's foot, reaching up at the player, the finishing blow's prompt over it; the shutter's own state is the mission's, closed here). With the special types' criticals (13) two more cases: `pistol_critical_forced` (`pistol_critical` with `--local-second 0`, whose roll misses, and `--crit-roll`, a test switch that takes the roll as a success: the plain zombie takes 300,230.7 and dies) and `pistol_critical_jammer` (M15's nurse shot in the head 2.3 m away as she runs in, with `--crit-roll`: no critical, 154, 1,146 left, her teleport's count 154). Against main at `db888c4` (its own build's baselines) every text and render is identical but the new cases and the jammer cases' new line (her teleport's count after each hit: 400 in `zombie_type_jammer`; 0 in `zombie_type_jammer_death`, whose 2,000 kills her and so doesn't count). On main the shutter zombie went through the plain tick to its scripted phases (state `0xA`) and applied the spawner's `Stance` 29, dead at once (status 1 at 0.2 s): its text and render are the new cases' baselines only. Left: deviations.md T65 (7) (the fake player zombie).

Later, with their systems: burning (12: behaviours 10 and `0xB`, `CharacterVFX`'s flames and fade) with the molotov and the explosions' burn roll; electrocution (unreachable with the data); the doctor's extraction with the GamePad; the tank (no data); the player's zombie (`PlayerZombieSpawner`: evolved or super by its score, the fake stuck one).

## 15. Retail checks and open questions

Things only the real game can settle:

1. **Armored**: ~~what the sound instance parameter 10 (the helmet) changes~~ (its voice muffled, 4.2); whether a fast series of armoured hits can knock one down; what the two family-bodied armored zombies (church revisit) look like; whether the thrown helmet stays forever.
2. **Spitter**: whether the impact's splatter really stays for good (`m_CanBeDestroyed` 0); whether a shot can stop the slime ball in flight (`m_DeadIfShooting`); that standing in the puddle does nothing.
3. **Explosive**: whether shooting an explosive zombie's corpse (killed by a headshot) still blows it up; whether its corpse hisses until it rots; which surfaces block the blast.
4. **Screamer**: which get-up a woken sleeper plays; how the two electric effects look.
5. **Stuck**: that the shutter zombie stays in its pose (its `Stance` 29 unused).
6. **Evolved / super**: whether one ever paths through a ladder link and what it does there.
7. The doctor's eye (item 535) and what M15 does with it.
8. **Jammer**: whether her torch flicker shows with other zombies around (8.3: every other zombie clears it); what PC shows of the GamePad's jamming; where the camera ends after the BOUH; whether her teleport displaces a running hit reaction; ~~the ghost's pose (it has no action kit)~~ (it runs at the player by its animation component, 8.2: the user saw it in retail, 2026-10-08); the ghost's look: a white, grainy, flickering figure of the whole nurse, uniform included (since 2026-10-08; before, only her skin parts and head showed), and in the torch a shadow of her arms, hands and legs only (the skin's depth batch; the uniform's material has no shadow pass): shine the torch on it as it runs at you and compare the shadow's shape with the figure's.
9. **Burning**: a molotov on a zombie: it keeps walking normally, dies after about 7 s (Normal) with one burning death, turns black over 1.5 s; a riot zombie flames for half a second unharmed; whether a corpse catches fire (and decays into ashes).
10. **Survivability with the Browning** (Normal, the target within 12 m of the hand, so 77 a bullet, × the type's headshot multiplier on the head; 2.3, [firearms.md](firearms.md) 5.2; Easy halves every health, Survivor × 1.5). Body / head shots to kill: plain and stuck (350, ×3) 5 / 2; evolved (700, ×6) 10 / 2; spitter (700, ×4) 10 / 3; screamer (700, ×3) 10 / 4 (three heads leave 7); super and doctor (950, ×3) 13 / 5; explosive (350, ×3) a body shot sets it off / 2; armored (700, ×6; the body ×0.1, 7.7 a shot) 91 / 5: three on the helmet (7.7 each; it flies off on the third, its damage before it 154 ≥ 110) then two on the bare head (462); jammer (1,300, ×2) 17 / 9, teleporting after every 350 that doesn't kill her (after the 5th, 10th and 15th body shot; the 3rd and 6th head shot) and taking nothing while gone. The head critical (a 14 % chance within 3 m of the camera, + 99,999.9) only on a plain, evolved or stuck zombie (13); a hit that kills never counts toward her teleport (`0x10097500`).
