# Sound audit: the census

Part of [../sound_audit.md](../sound_audit.md). How every shipped sound feature is used, against what the engine does. Reproduce with `tools/sound_census/` (`parse.py`, `graph.py`, `report.py`, `names.py`; they use the engine's own format rules, `ZD_DATA` for the data, `ZD_CENSUS_OUT` for the cache; about 20 s). `zd_sound --scan-census` (main) counts the same for the pieces SLib does not apply; the numbers agree where they overlap.

Columns: **sets** is the number of unique resources (3,834 sets, parents' fields inherited), **reached** how many of them some level state loads (2,844 of 3,834 sets; the rest are played by name from the gamecode or are cut content), **states** how many of the 669 level states reach at least one. A state reaches a resource through the reference graph (`.wog` → `.wor` → objects → kits, fields, AI instances, reflection files → banks → multi-players → sets), so "states" says how common the feature is, not how loud. The parser reads all 3,834 sets, 480 multi-players, 228 banks and 120 scene mixes (116 complete: see SA-003) and 1,985 kits.

## Insert types in the sets (effective, with parents)

| Type | What | Sets | Reached | States | Engine |
|---|---|--:|--:|--:|---|
| 1 | pitch | 783 | 714 | 639 | applied |
| 2 | **Doppler** (SA-009) | 2 | 2 | 599 | not applied |
| 3 / 4 | fade in / out | 226 / 1,647 | 200 / 1,585 | 643 / 644 | applied |
| 5 | pan | 3,818 | 2,828 | 648 | applied (single micro) |
| 6 | 3D volume | 1,619 | 1,532 | 644 | applied; per-axis curves not (13 sets, SA-007) |
| 8..14 | user inserts (RTPC) | 659 / 374 / 29 / 4 / 2 / 2 / 2 (slots 8..14) | 609 / 327 / 28 / 4 / 2 / 2 / 2 | 622 / 606 / 589 / 579 / 578 / 578 / 578 | volume, pitch, low-pass applied; the others not (SA-008) |
| 24 | filter (low / high pass, propagation) | 1,874 | 1,814 | 644 | applied |
| 26 | cone / orientation | 7 | 7 | 582 | not applied (SA-009) |
| 27 | empty record (SA-026) | 861 (83 own) | 856 | 618 | nothing to run |
| 29 | signal | 83 | 83 | 592 | applied |
| 7, 25, 28 | | 0 | | | not in the data |

## User inserts: source and target (556 inserts, all version 0x1005)

Instances | sets | reached sets. The target names are SLib's (`0x5CB710`). **Bold** targets are not applied.

| Source | Target | Inserts | Sets | Reached | What it is |
|---|---|--:|--:|--:|---|
| instance parameter 10 | low-pass | 174 | 174 | 174 | the zombie helmet's muffling |
| instance parameter 10 | volume | 168 | 168 | 168 | the helmet's level (159 wait for `SND_InstanceInsertActivate`, which the DLL never calls) |
| instance parameter 5 | volume | 117 | 117 | 117 | the weapons' door-bind progression (`weapon_entity.cpp`, id `0x73`) and the breath's stamina |
| speed | volume / pitch | 110 / 89 | 107 / 89 | 106 / 88 | footsteps, foley |
| instance parameter 15 | volume / pitch | 49 / 23 | 28 / 23 | 7 / 0 | body falls, physics impacts (mostly played by name) |
| time | volume | 45 | 44 | 41 | slow swells of beds |
| global 15 | pitch | 38 | 38 | 37 | the weapons' reload sounds (`SND_InstanceParamSet` `0xA5`) |
| global 1 | volume | 34 | 24 | 24 | nearest zombie distance |
| global 11 | volume / pitch | 27 / 23 | 27 / 23 | 27 / 23 | the player's speed |
| global 10 | volume | 23 | 23 | 23 | landing strength |
| time | **child filter 4** / **3** | 19 / 10 | 19 / 8 | 19 / 8 | SA-008 |
| distance | volume / pitch / low-pass / **send 0** | 14 / 2 / 1 / 1 | | | |
| global 5 / 6 | volume | 13 / 13 | 13 / 13 | 13 / 13 | rain intensity / outside |
| global 22 | volume | 12 | 12 | 12 | aim (`0xAC`) |
| instance parameter 0 | volume / pitch | 11 / 7 | 10 / 7 | 10 / 6 | |
| global 3 | volume | 7 | 7 | 7 | the threats (anxiety music) |
| global 20 | volume | 6 | 6 | 6 | `SND_DistancePlayer` |
| time | pitch / low-pass / **send 0** / **send 1** / **per voice** | 6 / 3 / 2 / 2 / 1 | | | |
| global 18, 19, 26 | volume | 1 each | 1 | 1 | 19 is set by the menu (`0xA9`); **18 (the flashlight's buzz) and 26 (the pad's sonar static) are written by no DLL function** [V: the DLL's `slib::ai` +0x88 and `SND_InstanceParamSet` sites], so they stay at 0 in the original too |

Global parameters the DLL writes (`slib::ai` +0x88 sites in the 89 sound-using DLL functions): 0 (`0x96`, the sound zones' fade, read by no insert), 1 / 2 / 3 (`0x97`..`0x99`, the enemy manager), 5 / 6 (`0x9B`, `0x9C`, weather), 10 (`0xA0`, landing), 11 (`0xA1`, speed), 15 (`0xA5`, reload), 16 (`0xA6`, the bind progression), 19 (`0xA9`, menu), 20 (`0xAA`), 22 (`0xAC`, aim). All of them are written by our gamecode. Parameter 0 is the only one written that nothing reads.

User-insert flag bytes above the target: `0x81` (live on start, clamp): 374; `0x80` (waits for activation): 143; `0x11`: 31; others 8. Channel masks (`mu_InsertFlag`): 504 none, 52 per-channel.

## Filters, volume, pan

| Feature | Count |
|---|---|
| filter inserts with the propagation flag `0x40000000` | 881 (+ 1,045 without any flag; 1 with `0x80000000`, `GPE_Alarm_Warning`) |
| filter versions 5 / 4 | 1,825 / 102 |
| 3D volume inserts: spherical (flags 1) / the others (3, 5, 6, 8, 0xC, 0xE) | 1,661 / 49 |
| 3D volume with per-axis curve keys | 13 |
| sets with a pan insert | 3,818 (reached 2,828) |
| sets with a micro mask other than the FPS micro (4 / `0x80000004`, the pad) | 95 / 697 |

## Play modes, limits, categories, buses

| Feature | Count |
|---|---|
| play modes 0 / 1 / 2 / 3 / 4 / 5 / 6 / 7 | 1,116 / 1,693 / 13 / 1 / 33 / 45 / 56 / 877; **8 and 9: none** |
| mode 7 (voice by language) reached | 4 sets by the graph (the rest are played by name from dialogues) |
| mode flag `0x100` (stop lets the file end) | 87 |
| playing limitation 0 / 1 / 5 / 3 / 2 | 2,393 / 216 / 1,208 / 2 / 15 |
| set flags `0x4` / `0x0` / `0x2004` / `0x8` / `0x2000` / `0x1000` / `0x800` / `0x200` / `0x300` / `0x18` | 2,772 / 902 / 83 / 34 / 15 / 7 / 5 / 3 / 3 / 3 |
| categories (top) | none 1,341; `8B00FE44` 1,139; `Zmb_Bsc_Vox` 677; `B0D02A8F` 172; `C2D01FFF` 167 |
| buses (group ids) with most sets | 16 ZOMBIE_Voice 771; 36 DIAL_DUCK_DRC 686 (the dialogue lines; its parent 35 DIALOG_WITH_DUCKING carries the group state the ducking kit tests); 25 PC_Ono 338; 20 PC_Foleys 290; 11 GPE 283; 2 AMB_Sfx 217; 35 169; 21 WEAPON_PC_Shoot 157; 13 MUSIC_Off 155; 29 ZOMBIE Close 143 |
| aux sends by slot | slot 0: 3,140 sets; slot 1: 2,420; slots 2 and 3: **none** |
| multi-players: modes 0 / 1 / 2, with a scene-mix child | 303 / 5 / 172, 189; random history 0 in all five; no `follow` |

## Scene mixes (120)

| Feature | Count | Engine |
|---|--:|---|
| complete parse (the rest stop at tag 19 or at the project mix's EQ preset) | 116 | |
| tag 3 aux presets: slot 0 type 1 (reverb) / slot 1 type 0 (echo) / slot 0 type 3 (EQ) | 47 / 41 / 1 | reverb, echo applied; EQ not (SA-005) |
| tag 13 (near / far weighting) | 13 | applied |
| tag 14 excluded files | 2 | not applied (SA-004) |
| tag 17 per-file levels | 15 | not applied (SA-004) |
| tag 18 mix is overriding | 2 (`CINE_08_Doc_Needle_VI_*`) | not applied (SA-006) |
| tag 19 unsized object | 3 | the walk stops (SA-003) |
| tag 20 `m_autoExclusiveDucking` | 102 mixes carry the tag; **11 have it on** (+2 lost to tag 19) | not applied (SA-002) |
| group inserts type 0 / 1 / 2 / 3 | 2 / 23 / 2 / 0 | type 1 applied |
| groups sending on aux slot 0 / 1 | 12 / 15 | applied |
| mix flags `0x3` / `0x43` / `0x0` / `0x1` / `0x1b` / `0xb` | 106 / 6 / 2 / 2 / 2 / 1 | pause exemption bits applied |

Mixes with the exclusive ducking on: `Wea_Imp_Bullet_Zmb`, `Screamer_Attack`, `Zmb_Nurse_Focus`, `PC_ZmbGetClose_FX`, `ZMB_ATK_STD_Spitter_Menace_Warning`, `ZMB_ATK_STD_Spitter_Vomit`, `SMX_Dialog_Ducking_SpecialCircus`, `Focus_Chill`, `SMX_DIALOG_Ducking`, `SMX_Gun_Shoot`, `SMX_Gun_Automatic` (+ `Amb_Sfx_RainObject_Smx`, `Music_MusicOff_MusicRadioVolumeDrecrease`).

## Sound kits (1,985)

| Feature | Kits | Reached | States | Engine |
|---|--:|--:|--:|---|
| play mode 0 (bank only: the gamecode plays) | 1,259 | | | |
| play mode 1 (zone) / 2 (condition graph) / 3 (once) / 4 (always) / 5 / 6 (activation) / 7 (mix state) | 74 / 495 / 17 / 10 / 26 / 102 / 2 | all | 586 / 611 / 580 / 583 / 589 / 606 / 578 | all applied; mode 7's emitter is missing (SA-001) |
| stop mode 1 / 2 / 5 / 6 / 7 | 44 / 314 / 35 / 60 / 2 | | | applied |
| limit kind 3 / 1 / 2 (custom) | 74 / 5 / 2 | | | applied (`SND_Mus_Sfx_Reward_BunkerDiscovered`, `SND_Stinger` use the custom one) |
| re-trigger flag | 146 | | 597 | applied |
| negative play delay | 1 | | | applied |
| localizer mode 0 / 1 / 2 / 3 / 4 | 1,882 / 62 / 14 / 6 / 21 | | 586..599 | all applied on main (none of 5, 6, 7) |
| `mu_MaxInstance` 1 / 2 | 722 / 4 | | | applied |
| play / stop exec triggers | 13 / 4 | | | applied |
| sound by key (732) / by bank (1,253) | 732 / 1,253 | | | |
| kits only in kit worlds | `_kit_interne` 11 kits (`SND_Dialog_Ducking` mode 7, `SND_UpgradeWeapon` mode 6, voices, managers), `_kit_PC_weapons` 51, `_kit_fixe` 4, `_kit_PC_Puppet_Casual` 3, `_kit_PC_character` 4 | | all | bank-only except the two named (SA-011) |

## Fields and music

Sound fields: 53 `.snf` files, 1,222 field instances in the 669 states (1,202 with flags 3 (global manager), 20 with flags 2); bind shapes by type 0 / 2 / 4 / 5 / 6 / 7: 284 / 4,269 / 148 / 806 / 1,944 / 9,954, all version 9, transition flags 0 or 2 (sound.md). Music: 103 entries, 42 transitions, 13 with a stinger, none with a cue mode, a hold or an aux punch (sound.md Music).

## Config keys

`default.cfg` has 36 sound keys. Every key `0x5D0C70` reads is read by the engine and has its default (`parseConfig`; check `sound_voices`): `SND_SceneMix`, `SND_MicroConfig`, `SND_SoundVariablesFile`, `SND_Category`, `SND_PropagationConfigFile`, `SND_EmulationThreshold` (-6500; default -9000), `SND_VirtualizationTime` (absent: 1 s), `SND_ProjectOptions` (1: the emulation on, clustering off), `SND_UrgentFadeOutFrames` (2; default 4), `SND_PolyphonyThreshold[PC]` (90; default 96), `SND_MaxStream[PC]` (10; default 8; it sizes the stream request queue only), `SND_MemorySize[Total][PC]` (40,000,000) and `[Prefetch][PC]` (absent: 4 MB; the loader's pools, not a mix behaviour), `SND_OcclusionInitFreq` (402) and `SND_OcclusionInitUpdatePeriod` (4; default 20: the SNF lookup cache's life, not mirrored: T327 (8)), `SND_FilterResonanceFactor`, the pause curves, `SND_AutoSwitchCurveKey` (the output speakers 2..5: a stereo host has none). Absent from the file, so at the exe's defaults: `SND_Rolloff`, `SND_Doppler`, `SND_Surround`, `SND_MicAccMax` (10), the five `SND_Clustering_*` keys (off: the project option `0x80`; the exe's `SND_Clustering*` natives, abi_map 2490..2493, are called by no DLL function). **In the file but in no string of `ZOMBI.exe`, so read by nothing**: `SND_EmulationTime`, `SND_DefaultScp`, `SND_XtraReroute[...]` (and the other platforms' `SND_MaxStream[...]`, `SND_MemorySize[...]`, `SND_PolyphonyThreshold[...]`).
