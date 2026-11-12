# Sound audit: the gamecode's sound code, mapped

Part of [../sound_audit.md](../sound_audit.md). The DLL (`Rabbids.win32.f.dll`, 12,188 functions in Ghidra's list) reaches the sound system in exactly four ways, and the audit enumerated them all.

1. **The AI function table** (`g_AIFunctionTable` `0x1035C308`, slot = index × 4): `SND_Play` (14 call sites in the DLL's code, 13 in `abi_map.csv`), `SND_InstanceIsPlaying` 14, `SND_InstanceStop` 12, `SND_InstanceParamSet` 10, `SND_InstanceRqPlay` 5, `SND_Stop` 3, `COB_GMATGetSound` 10 and the five `ACT_CurSignalSound*` readers. Nothing else of the 52 `SND_*` / `SNF_*` / `SNL_*` natives is called: the engine's table fills exactly these (`ai/function_table.cpp:183..234`). Found by scanning the DLL's code for `call [reg + index×4]`; the counts match `abi_map.csv`.
2. **`slib::ai`** (`g_slib_ai` `0x1039A0DC`, exe vtable `0xD20FB0`): about 20 of its 88 methods (play `+0x64`, bank item `+0xEC`, parameters `+0x88`, follow `+0x90`, stop / pause / resume `+0x68` / `+0x6C` / `+0x70`, switch `+0x4C`, listeners `+0x110` / `+0x118` / `+0x148`, duration `+0x34`, signal test `+0x154`, output mute `+0x2C`, bank merge `+0xF0`, and `+0x24`, `+0x30`, `+0x74`, `+0x150`).
3. **`snk::Interface`** (`0x1039A11C`), **`snf::Interface`** (`0x1039A120`), **`snl::Interface`** (`0x1039A124`).
4. **Data**: reflection fields that name banks, kits and sets (the footstep, impact and voice tables), read by the classes below.

The 89 DLL functions that touch (1) to (3) are in [dll_functions.csv](dll_functions.csv) (address, size, natives, interfaces, status, first citation): **77 mirrored**, 6 unreachable (the King of Zombies multiplayer classes, `0x10116720`..`0x1011C820`: the data holds no instance), 4 not users (byte-pattern false positives and a one-line helper), **2 unmapped**: `0x102510F0` (a camera-control class stops the instance at `+0x30`) and `0x10291050` (an enemy-manager-sized destructor stops the instances at `+0x27C` / `+0x280`): SA-017. Ghidra has no function at `0x10243D30` (the MapOverwriter init); the bytes were attributed to the previous function, `0x10243BC0` (mirrored). The method is a lower bound: a class that plays a sound only through the sound-kit player helper (item 4 below) is not in the list but is reached through the helper's functions, which are.

## The sound classes

| Class / area | DLL addresses | Does | Our code | Status | Check |
|---|---|---|---|---|---|
| `rabbids::SoundManager` | `0x102A51A0` update, `0x102A5370`, `0x102A46C0`, `0x102A4800`, `0x102A4F10`, `0x102A5BC0` registration | the fields' list, global parameters 0 and 16, the weapons' reverb switch by area, the door bind's pair class, the impact sounds with their per-frame limits | `rabbids/sound/sound_manager.*` | MIRRORED; global 0 not set (no reader, SA-014); `Weapon_Level` switch source (SA-019) | `pistol_shot`, `player_door`, firearms checks |
| `rabbids::SoundAreaForManager` | `0x102A5F00` | gives its field to the manager | `sound_area_for_manager.*` | MIRRORED; BeforeDestroy not hooked (SA-019) | |
| `rabbids::SoundBankObject`, `SoundAction` | | an object that names a bank / plays signals' banks | `sound_bank_object.*`, `sound_action.cpp` | MIRRORED | `fauna_ambient` |
| `rabbids::SND_DistancePlayer` | `0x10250D40`, `0x10250DC0` | global parameter 20 | `snd_distance_player.*` | MIRRORED | `script_methods` |
| `rabbids::MusicManager`, `MusicPlayer` | `0x102BBA80`..`0x102BBB50`, `0x10250520` | the music priority and the 153 players' tests | `rabbids/music/*` | MIRRORED (bugs 158, 159 reproduced) | `sound_music_*` |
| Sound-kit player helper (the puppet's `+0x148`, the kits' list play) | `0x10039B30`, `0x10039F00`, `0x1003A1C0`, `0x1003A4C0`, `0x10039D40`, `0x10039E00`, `0x10039E60` | plays a kit's bank item into an instance list, sets the switch and the helmet parameter | `zd_SoundKitPlayer` | MIRRORED; one play, not per viewport (T14) | `player_footsteps`, `zombie_voices` |
| Footsteps and foley (player) | `0x10075D60` speed-timed, `0x10271420` animation signals | the walk / run / land / crouch sounds with the Material switch and global 10 / 11 | `player/human_puppet_fps_footsteps.cpp`, `playable_actor_landing.cpp` | MIRRORED | `player_*_sound`, `sound_steps` |
| Zombie voices, footsteps (signals) | `0x10274E90`, the voice kit by role (spawner merge `0x1023D390`) | growls, attacks, deaths, the helmet parameter | `bunny/*`, `ai_spawner_template.cpp` | MIRRORED; which voice-kit rank each item uses is [I] (OT-0353) | `zombie_voices`, `zombie_kit_families` |
| `rabbids::EnemyManager` | `0x10292110`, `0x10292D70` | globals 1, 2, 3, `MC_State`, `Weapon_Level` | `managers/enemy_manager.cpp` | MIRRORED; its destructor's stops (SA-017) | `zombie_chase_voice` |
| `rabbids::WeatherManager` | `0x102BB140` | globals 5, 6 (rain, outside) | `managers/weather_manager.cpp` | MIRRORED | `weather_*` |
| Weapons | `0x10053020`, `0x100531C0`, `0x10055FB0`, `0x10056E20`, `0x100550F0` | the shot's bind progression (instance parameter 5), reload speed (global 15), aim (global 22) | `weapons/weapon_entity*.cpp`, `playable_actor_weapon.cpp` | MIRRORED | `pistol_shot`, `rifle_shot_reload` |
| `rabbids::SFXManager`, material tables | `0x1028E610`.., `0x1005D8F0` | impact and material sounds (`GMat_Sound.gms`), fade-out kit | `vfx/sfx_manager.cpp`, `managers/gmat_manager.cpp` | MIRRORED (bug 59 reproduced) | `pistol_shot` |
| `rabbids::DialogManager`, `Dialog` | `0x10298420`..`0x102992D0`, `0x1001F5D0` | voice lines, subtitles, the pad radio, ducking-bus choice | `rabbids/dialog/*` | MIRRORED; the ducking kit itself is SA-001 | `dialogs_*`, `dialogue_sources` |
| Viewports / listeners | `0x102E0C10` | listener position, object, environment listener; the split-screen layout sound | `managers/viewport_manager*.cpp` | MIRRORED | |
| Main menu, options, loading, pause | `0x101AF840`, `0x101AB600`, `0x101AE530`, `0x1018E490`.., `0x1018E2C0`, `0x101A0D00` | menu music, button sounds, volume, mute, loading kit | `flow/main_menu/*`, `save_manager_options.cpp`, `player_manager.cpp` | MIRRORED | `ui_menu_credits_music`, `ui_pause_sounds`, `video_front_end_start_music` |
| Pad apps | `0x101DBA40`, `0x1022FB10`, `0x101ED8F0`, `0x102DF440` | aim / scan / mash / sonar sounds on the Prepper's pad | `drc/*` | MIRRORED | `scanner_lowered_sound`, `minimap_*` |
| Doors, commodes, mines, destructibles | `0x101563C0`, `0x10156F50`, `0x10101A60`, `0x101655F0`.., `Sound_Idle` fields | door shake / bind / bash sounds, commode loops, mine beeps | `gpe/*` | MIRRORED; the shake's first-frame `slib::ai` call is SA-021 | `player_door*`, `zombie_door_bash`, `mine_*` |
| `rabbids::ChillManager`, `Chill_Effect` | not registered by us | the chill sounds' delays (`m_chill_SND_Play_Delai`, `m_chill_SND_Stop_Delai`) | none | **unknown** (SA-018) | |
| King of Zombies multiplayer | `0x10116380`..`0x1011D100` | multiplayer intro / flag / countdown lines | none | UNREACHABLE (no instance in the data) | |

## Data fields the DLL names with no reader in our gamecode

Searched in `engine/src/gamecode` and `engine/src/abi` (word match): `m_chill_SND_Play_Delai`, `m_chill_SND_Stop_Delai`, `m_Sfx_FeverImpact_Gen`, `m_Sfx_FeverImpact_Freaks`, `m_EndScreenSFX`, `m_KeepDialogAtTheEnd`, `m_Footstep_StepDistBySpeed`, `SkipMusic`, `m_SoundPropagation_IsUsed`, `m_DbgGmat_Sound`. The last two are settled: `m_SoundPropagation_IsUsed` is a `MapOverwriter` field whose `.rflxi` default is 1 and which none of the 74 instances overrides [V: `rabbids_MapOverwriter.rflxi`], so retail runs the propagation on every map as the engine does; `m_DbgGmat_Sound` is a debug display. The others are SA-034 (trace which class reads them; the "fever" pair are likely the Wii U's feverish-zombie sounds, unreachable).

## What the DLL does not do for sound

It never calls `SND_InstanceInsertActivate` (so 159 helmet volume inserts and 143 attack / voice inserts that wait for activation stay off, as the engine's), never `SND_SwitchGetValue`, never the SNL natives, never the clustering natives (`SND_Clustering*`: the exe's own `SND_Clustering_*` config keys are absent from `default.cfg`, so the exe's clustering, if any, runs on its defaults [I, untraced]).
