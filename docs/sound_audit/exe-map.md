# Sound audit: the exe's sound subsystem, mapped

Part of [../sound_audit.md](../sound_audit.md). Written 2026-11-11 against main `c1b19fe1`. The exe has no symbols for its sound code (`list_functions` names none of the 2,048 functions in the sound ranges), so the map is built from the call graph, the vtables, the serializer labels, the decompiler (every function in the ranges was decompiled once and searched) and the repository's own address citations.

**Method.** The sound ranges of `ZOMBI.exe` are SLib `0x5C0000..0x600000` (1,300 functions), the sound-field runtime `0x69DE00..0x69F000`, the field layers `0x6DB300..0x6E0000`, the kit player `0x6E0000..0x6E2000`, the interface methods `0x6E5800..0x6E5D00`, the global field manager `0x737400..0x739000`, the kit modifier `0x75E100..0x760000`, the SNL `0x762380..0x763000` and `0x777000..0x77A000`, the field loader and natives `0x7A48D0..0x7A6500`, the kit conditions `0x7AC550..0x7AC900`, the zone and kit loaders `0x80B030..0x80C000`, the `SND_*` natives `0x80EB90..0x814000`, the `.sld` loader `0x819450..0x81AEC0`, the field body and bind shapes `0x835360..0x836000` and `0x84B000..0x85C000`, the curves `0xB61000..0xB62000` and the `slib::ai` implementation `0xC31000..0xC34000`: **2,048 functions**. Each is in [exe_functions.csv](exe_functions.csv) with its size, its cluster, a status, the first place the repository cites it and a note. A function is **cited** when its address appears in a source comment under `engine/src/` or `tools/` (as `0x5C9030`); `data/abi_map.csv` does not count (it lists every native, implemented or not).

**Statuses.** `MIRRORED+golden`: cited in code and the transcription is checked bit for bit against the exe's own code (the random draws, the gain tables, the mesh ray, the pitch draws). `MIRRORED`: cited in code (the regress case of its cluster covers it; below). `DOC-ONLY`: described in a doc, not cited in a comment (review the doc). `PARTIAL`, `MISSING`: a known gap, with its SA id. `UNREACHABLE`: no shipped data or script reaches it (census evidence) or it is a native no DLL function calls. `HELPER` / `TRIVIAL`: an uncited function under 0x60 bytes, or a container / constructor / accessor shape (no float maths, short, calls nothing cited): nothing to port by itself, but not individually traced. `UNATTRIBUTED`: uncited, 0x60 bytes or more, with float maths or cited callees: these need a person to say what they are. **Citation is evidence of work, not proof of exactness**: a cited function can still be a partial port, which is why the gap list, not this column, is the audit's result.

## The counts

| Status | Functions |
|---|--:|
| MIRRORED+golden | 17 |
| MIRRORED | 442 |
| DOC-ONLY | 36 |
| PARTIAL | 34 |
| MISSING | 22 |
| UNREACHABLE | 167 (147 are `SND_*` / `SNF_*` / `SNL_*` natives that no DLL function and no shipped script calls; 20 are data-dead features) |
| HELPER / TRIVIAL | 431 / 654 |
| UNATTRIBUTED | 245 (104 KB of code) |
| **Total** | **2,048** |

The 245 unattributed are the audit's honest remainder. By size the largest groups are the bind shape classes' unused variants (`0x84EB60`, `0x8502E0`, `0x84FBB0`, `0x84F4A0`, `0x85A200`: about 16 KB, the shapes the data does not reach or editor code, [I]), the other aux effect classes (`0x5EE5F0`..`0x5F0050`, `0x5F9CF0`..`0x5FAE30`: types 2, 3, 6, 7, 8, 13, SA-005), the propagation helpers (`0x5CE2E0`, `0x5CEE90`, `0x5CF2C0`, `0x5D01C0`, `0x5D0790`: the perceived point and follower paths, SA-016), the fade-out and filter insert helpers (`0x5F6450`, `0x5F5AD0`, `0x5F5E30`), the file-instance duration (`0x5C9580`, 0x930 bytes: the set instance's vt+0x14, per play mode), `0x5E8170` (0x800 bytes, float maths with a 50 / 0.45 clamp, unidentified), `0x5F1990` (0x9B0, a loader with a 1 KB local buffer, next to the `.spo` loader) and the `slib::ai` side helpers `0xC31260`, `0xC33B70`, `0xC33880` (a header parser with a `0xE1` test: a compression codec, probably not sound logic [I]). The first thing the next trace session should do with them is the cheap grep that this audit used: callers, data references, constants (`20000.0`, `300.0`, `SND_` strings).

## Clusters

Counts are functions per cluster and status (`M` mirrored with the golden-checked in brackets). Each cluster's code and checks are in the feature table below.

| Cluster | Addresses | Fns | Mirrored (golden) | Doc-only | Partial | Missing | Unreachable | Helper / trivial | Unattributed |
|---|---|--:|--:|--:|--:|--:|--:|--:|--:|
| SLib boot, world reset, config processing, the hole | `0x5c0010`..`0x5c10f0` | 30 | 4 (0) | 0 | 0 | 0 | 0 | 24 | 2 |
| SLib engine object (ctor, interface table) | `0x5c1150`..`0x5c1660` | 11 | 0 (0) | 1 | 0 | 0 | 0 | 7 | 3 |
| XAudio2 init thread | `0x5c1700`..`0x5c1c10` | 18 | 1 (0) | 0 | 0 | 0 | 0 | 17 | 0 |
| SLib instance API (create / destroy / stop), propagation config | `0x5c1c20`..`0x5c1e70` | 13 | 4 (0) | 0 | 0 | 0 | 0 | 9 | 0 |
| SLib per-frame update and helpers | `0x5c1ec0`..`0x5c23c0` | 9 | 1 (0) | 0 | 0 | 0 | 0 | 6 | 2 |
| Instance walker, admit test, weight and linearToMb | `0x5c24e0`..`0x5c2d90` | 19 | 5 (1) | 0 | 0 | 0 | 0 | 12 | 2 |
| Resource factory by SLib type, instance list teardown | `0x5c2e10`..`0x5c37d0` | 17 | 7 (0) | 0 | 0 | 0 | 0 | 5 | 5 |
| SLib play (instance creation) | `0x5c3860`..`0x5c3860` | 1 | 1 (0) | 0 | 0 | 0 | 0 | 0 | 0 |
| World pause / resume levels, reinit pieces | `0x5c3a00`..`0x5c4810` | 18 | 5 (0) | 3 | 0 | 0 | 0 | 6 | 4 |
| Load-as-type, handles, log10 table, category tables | `0x5c4880`..`0x5c54a0` | 16 | 4 (1) | 0 | 0 | 0 | 0 | 8 | 4 |
| Engine state: categories, outputs, stream tables (unattributed) | `0x5c5500`..`0x5c61a0` | 20 | 1 (0) | 0 | 0 | 0 | 0 | 13 | 6 |
| Streams free, playing-limit stealing, insert activation | `0x5c6350`..`0x5c6e50` | 15 | 5 (0) | 0 | 0 | 0 | 0 | 8 | 2 |
| Set instance core (volume add, release, sequence pool, file start) | `0x5c6eb0`..`0x5c7900` | 16 | 5 (0) | 0 | 0 | 0 | 0 | 9 | 2 |
| Set instance start (play modes entry) | `0x5c7980`..`0x5c8110` | 3 | 3 (1) | 0 | 0 | 0 | 0 | 0 | 0 |
| Set instance events, stop, update | `0x5c81a0`..`0x5c9010` | 22 | 9 (0) | 1 | 0 | 0 | 1 | 10 | 1 |
| Playing limits and priorities | `0x5c9030`..`0x5c94c0` | 6 | 3 (0) | 0 | 0 | 0 | 0 | 3 | 0 |
| File instance / voice (delay, duration, sends, voice start, weighted draw) | `0x5c9510`..`0x5cac30` | 31 | 6 (2) | 0 | 0 | 0 | 0 | 22 | 3 |
| Switch manager, category counts, follow lists | `0x5cac40`..`0x5cb540` | 23 | 10 (0) | 1 | 0 | 0 | 0 | 9 | 3 |
| User inserts (RTPC) instance | `0x5cb570`..`0x5cc7c0` | 19 | 11 (0) | 1 | 1 | 0 | 0 | 4 | 2 |
| Propagation (probes, paths, cutoffs) | `0x5cc7f0`..`0x5d0c00` | 70 | 13 (0) | 2 | 1 | 4 | 0 | 39 | 11 |
| default.cfg parser | `0x5d0c70`..`0x5d1520` | 4 | 1 (0) | 0 | 0 | 0 | 0 | 1 | 2 |
| SoundHeaders loader, resource lists, containers | `0x5d15f0`..`0x5d30e0` | 47 | 1 (0) | 1 | 0 | 0 | 0 | 35 | 10 |
| Signal tracks | `0x5d3130`..`0x5d3850` | 15 | 5 (0) | 0 | 0 | 0 | 0 | 10 | 0 |
| Streaming thread | `0x5d3900`..`0x5d3980` | 2 | 1 (0) | 0 | 0 | 0 | 0 | 1 | 0 |
| Speaker level tables and pan matrices | `0x5d39c0`..`0x5d4e30` | 32 | 3 (0) | 0 | 0 | 0 | 1 | 23 | 5 |
| Bank merge | `0x5d4e80`..`0x5d5380` | 8 | 2 (0) | 0 | 0 | 0 | 0 | 6 | 0 |
| Instance base (commit, pause, stop request, cue, delay, speed, exemptions) | `0x5d5390`..`0x5d65f0` | 36 | 13 (0) | 2 | 0 | 0 | 2 | 12 | 7 |
| Scene-mix resource | `0x5d6640`..`0x5d7000` | 26 | 3 (0) | 1 | 0 | 4 | 0 | 14 | 4 |
| Switch-variable resource, effect parameter classes | `0x5d7010`..`0x5d7320` | 10 | 1 (0) | 1 | 0 | 0 | 0 | 5 | 3 |
| Aux effect platform copies and XAPOFX wrappers (echo, reverb, EQ ...) | `0x5d73b0`..`0x5dacf0` | 65 | 0 (0) | 0 | 3 | 4 | 0 | 48 | 10 |
| Multi-player instance, the hole instance | `0x5dad30`..`0x5db8e0` | 23 | 10 (0) | 0 | 0 | 0 | 0 | 9 | 4 |
| Scene-mix instance (snapshot) | `0x5db9c0`..`0x5dca20` | 25 | 7 (0) | 0 | 0 | 0 | 0 | 17 | 1 |
| Mix manager buses / aux structures (unattributed) | `0x5dca60`..`0x5ddf60` | 34 | 1 (0) | 0 | 0 | 0 | 0 | 27 | 6 |
| Aux bus (preset blending, fades) | `0x5ddf90`..`0x5de9d0` | 12 | 5 (0) | 0 | 0 | 1 | 0 | 4 | 2 |
| Output gain, project mix | `0x5dea00`..`0x5deff0` | 14 | 2 (0) | 0 | 0 | 0 | 0 | 11 | 1 |
| Group buses (sends, group chain) | `0x5df0b0`..`0x5dff80` | 9 | 4 (0) | 0 | 1 | 0 | 0 | 2 | 2 |
| Micros (listeners), weights | `0x5e0130`..`0x5e1230` | 27 | 5 (0) | 3 | 0 | 4 | 0 | 13 | 2 |
| Insert factory, pan store, misc | `0x5e1250`..`0x5e21a0` | 32 | 3 (0) | 2 | 1 | 0 | 0 | 20 | 6 |
| Play mode 2 / 3: chains | `0x5e2250`..`0x5e39b0` | 8 | 6 (0) | 0 | 0 | 0 | 2 | 0 | 0 |
| Play mode 5 / 6: sequences | `0x5e3c50`..`0x5e46b0` | 12 | 8 (0) | 0 | 0 | 0 | 0 | 1 | 3 |
| Play mode 9 (cross-fade) | `0x5e47b0`..`0x5e4d70` | 7 | 0 (0) | 0 | 0 | 0 | 4 | 3 | 0 |
| Set duration, misc | `0x5e4e80`..`0x5e5230` | 12 | 1 (0) | 0 | 0 | 0 | 0 | 10 | 1 |
| Switch values | `0x5e5290`..`0x5e62b0` | 31 | 3 (0) | 1 | 0 | 0 | 0 | 22 | 5 |
| User-insert data class, object-event notifications | `0x5e6310`..`0x5e7800` | 37 | 3 (0) | 1 | 17 | 0 | 0 | 7 | 9 |
| Probe reset, voice buffers, chain queues | `0x5e7860`..`0x5e8110` | 19 | 3 (0) | 0 | 0 | 0 | 0 | 14 | 2 |
| Sound-set instance helpers (unattributed) | `0x5e8170`..`0x5e9010` | 14 | 0 (0) | 0 | 0 | 0 | 0 | 11 | 3 |
| Set resource (inheritance, loader) | `0x5e9040`..`0x5ea430` | 7 | 3 (0) | 1 | 0 | 0 | 0 | 2 | 1 |
| Scene-mix, multi-player, switch-variable loaders | `0x5ea460`..`0x5ebdc0` | 26 | 8 (2) | 2 | 0 | 0 | 0 | 14 | 2 |
| Aux presets (factory, echo, reverb, other effect classes) | `0x5ebe20`..`0x5f1010` | 109 | 8 (0) | 1 | 0 | 0 | 0 | 73 | 27 |
| Propagation config (.spo) loader | `0x5f1280`..`0x5f24b0` | 14 | 1 (0) | 0 | 0 | 0 | 0 | 12 | 1 |
| Group-insert factory, pan and 3D volume inserts | `0x5f24d0`..`0x5f4cc0` | 39 | 7 (1) | 1 | 3 | 3 | 0 | 22 | 3 |
| Fade-out, filter, cone inserts | `0x5f4d00`..`0x5f6aa0` | 39 | 4 (0) | 0 | 1 | 0 | 0 | 28 | 6 |
| Pitch, signal, aux-send classes | `0x5f6ad0`..`0x5f6ea0` | 16 | 6 (1) | 0 | 0 | 0 | 0 | 10 | 0 |
| Mix group and mix object classes | `0x5f7000`..`0x5f7d00` | 12 | 3 (0) | 0 | 0 | 1 | 0 | 5 | 3 |
| Aux preset loaders (echo EA5x, reverb EA5x) | `0x5f8260`..`0x5fb720` | 47 | 8 (0) | 0 | 0 | 0 | 0 | 31 | 8 |
| Insert loaders (pan, 3D volume, filter, cone, pitch, signal) | `0x5fb740`..`0x5fd120` | 17 | 5 (0) | 0 | 1 | 0 | 0 | 10 | 1 |
| Other loaders and nested objects (unattributed) | `0x5fd150`..`0x5fe3c0` | 27 | 0 (0) | 0 | 0 | 0 | 0 | 23 | 4 |
| Group-insert classes (types 0..3) | `0x5fe520`..`0x5fea00` | 8 | 3 (0) | 0 | 3 | 0 | 0 | 2 | 0 |
| World reinit gate / SLib shutdown | `0x5fea10`..`0x5fea10` | 1 | 1 (0) | 0 | 0 | 0 | 0 | 0 | 0 |
| SNF field object (update 0x69DE00 / 0x69DF10, alone-update, class) | `0x69de00`..`0x69ef20` | 29 | 14 (0) | 0 | 0 | 0 | 0 | 14 | 1 |
| SNF layers: area ray, binds, slots, progressions, loader lookup | `0x6db370`..`0x6dff30` | 68 | 28 (5) | 2 | 0 | 0 | 2 | 32 | 4 |
| Sound-kit player (state machine, conditions, localizers) | `0x6e0020`..`0x6e1cf0` | 18 | 10 (0) | 0 | 0 | 0 | 2 | 5 | 1 |
| snf / snk / snl interface methods | `0x6e5830`..`0x6e5ce0` | 26 | 14 (0) | 0 | 0 | 0 | 0 | 11 | 1 |
| Global SNF manager | `0x737480`..`0x738d50` | 22 | 9 (1) | 0 | 0 | 0 | 0 | 11 | 2 |
| Sound-kit modifier (component 22, apply / reset) | `0x75e150`..`0x75ff90` | 31 | 8 (0) | 3 | 0 | 0 | 0 | 19 | 1 |
| SNL modifier (ctor, init, release callback, reinit) | `0x762390`..`0x762f90` | 11 | 5 (0) | 0 | 1 | 0 | 0 | 3 | 2 |
| SNL apply / StartRq / transitions | `0x777090`..`0x7791f0` | 24 | 17 (0) | 0 | 0 | 0 | 4 | 3 | 0 |
| SNF bind shape base class | `0x779210`..`0x779fc0` | 25 | 3 (0) | 1 | 0 | 0 | 0 | 21 | 0 |
| SNF component loader and SNF_* natives | `0x7a48d0`..`0x7a6490` | 27 | 2 (1) | 0 | 0 | 0 | 23 | 1 | 1 |
| KUHC condition stock (kit triggers) | `0x7ac550`..`0x7ac8f0` | 5 | 3 (0) | 0 | 0 | 0 | 0 | 2 | 0 |
| Event-zone and sound-kit loaders | `0x80b030`..`0x80b8b0` | 9 | 4 (0) | 0 | 0 | 0 | 1 | 3 | 1 |
| SND_* natives, kit-player reset | `0x80eb90`..`0x813fe0` | 140 | 11 (0) | 0 | 0 | 0 | 115 | 8 | 6 |
| SNL link (.sld) loader and natives | `0x819450`..`0x81ae90` | 17 | 5 (0) | 0 | 0 | 0 | 9 | 3 | 0 |
| SNF field body loader, bind factory, bind-space tree | `0x835360`..`0x835f40` | 14 | 7 (1) | 0 | 0 | 0 | 0 | 7 | 0 |
| SNF bind shape classes and shape-stream loader | `0x84b020`..`0x85bd20` | 157 | 45 (0) | 1 | 0 | 0 | 1 | 94 | 16 |
| k3d curve load / evaluate (shared with sound) | `0xb61010`..`0xb61dc0` | 18 | 8 (0) | 0 | 0 | 0 | 0 | 9 | 1 |
| slib::ai implementation (vtable 0xD20FB0) and the engine interface (0xC31AA0) | `0xc310c0`..`0xc33e70` | 107 | 20 (0) | 3 | 1 | 1 | 0 | 70 | 12 |

## The features, one by one

What each piece of the exe does, where we mirror it, and what checks it. "Check" is a regress case (`tools/regress.sh --only NAME`) or a tool. The status is the feature's, judged with the gap list, not the function counts above. Names of regress cases: `sound_*` unless written out.

### SLib: engine, instances, volumes

| Feature | Exe | Status | Code | Check |
|---|---|---|---|---|
| Engine object, create / destroy / stop an instance, factory by SLib type (3 set, 4 hole, 5 mix, 6 micro, 7 multi-player, 8 variables, 10 wave) | `0x5C0700`, `0x5C1150`, `0x5C1C20`..`0x5C1CD0`, `0x5C2E10` | MIRRORED | `LyN/Sound/SLib/System/` | all sound cases |
| Per-frame update and its order (probes, user inserts, commit) | `0x5C1EC0`, `0x5C24E0`, `0x5D5390` | MIRRORED (order as the exe since 2026-11-11) | `System::update` | `sound_propagation_*`, `sound_pitch_steps`, `sound_steps` |
| Volumes in millibels, the bus chain, `linearToMb`, the 512-entry log table, clamp −10000..+600 | `0x5C2C30`, `0x5C4BB0`, `0x5C2B20`, `0x5C6EB0` | MIRRORED+golden | `Sound/SLib/Mixer/Volume.h`, `Volume.cpp` | `sound_rng` |
| Random draws from the shared table (volume, slot, delay, pitch, pan spread, multi-player child) | `0x5C7980`, `0x5CA5E0`, `0x5C9510`, `0x5F6C10`, `0x5F2980`, `0x5EB6F0` | MIRRORED+golden | `random_draws.*` | `sound_rng` (8,259 results) |
| Set instance: modes 0, 1, 4 (files at once), 2 / 3 chains, 5 / 6 sequences, 7 voice by language | `0x5C7980`..`0x5E4B50` | MIRRORED | `PlayModes.cpp`, `chain_source.*` | `sound_play_modes`, `sound_chain_source`, `sound_sequence_stop` |
| Play mode 9, chain stop `0x100` | `0x5E47B0`..`0x5E4B50`, `0x5E2530`, `0x5E3120` | UNREACHABLE | not mirrored | `sound_census` |
| Playing limits: set count 1..4, category 5, steal order, priorities | `0x5C9030`, `0x5C90D0`, `0x5CB200`, `0x5C6C40` | MIRRORED; the stolen set's urgent fade `0x5C8500` and the 90-channel budget `0x5D18B0` too (SA-023) | `category.*`, `System::admitSet` | `zombie_voices`, `sound_play_modes` |
| Switch variables per owner, global variables, Material / MC_State / Weapon_Level / Stamina | `0x5CAC40`..`0x5CAEC0`, `0x5E5DE0`, `0x5E5F10` | MIRRORED | `System::setSwitch`, `SLibSystem.h` | `sound_steps`, `player_footsteps`, `sound_walk_wood` |
| Instance and global parameters (16 + 32) | `0xC32B90` | MIRRORED; global 0 is written by the DLL and read by nothing | `System::setParam` | `sound_door_hack_pitch` |
| World pause levels 0..2, fades, exemptions, reinit | `0xC31AA0` codes 0..3, `0x5C4070`, `0x5C4230`, `0x5C4440`, `0x5C3E60`, `0x5FEA10` | MIRRORED | `System::worldPause`, `worldReinit` | `sound_play_modes`, `ui_pause_sounds`, `video_loading_sounds`, `wake_resume` |
| Engine-to-SLib object notifications (codes 4..0x12: followed object destroyed / unapplied, flags `0x100` / `0x200` / `0x400`) | `0xC31AA0`, `0x5E6C10`..`0x5E7570` | **PARTIAL** (SA-012) | none | none |
| Voice virtualisation below `SND_EmulationThreshold`, flag `0x2000`, `SND_VirtualizationTime` | `0x5C8CC0` | MIRRORED (SA-023): the timer, the exemptions, the budget it frees; the voice is silenced, not released | `System::virtualise` | `sound_voices` |
| default.cfg | `0x5D0C70`, `0x5C0990` | MIRRORED (SA-023): every key read with its default and scaling | `parseConfig` | `sound_voices` |

### SLib: inserts

| Insert | Exe | Status | Check |
|---|---|---|---|
| 1 pitch (+ draw rules) | `0x5F6AD0`, `0x5F6B90`, `0x5F6C10` | MIRRORED+golden | `sound_pitch_steps`, `sound_door_hack_pitch` |
| 2 Doppler (2 sets) | `0x5F4350`, `0x5F44E0` | **MISSING** (SA-009) | |
| 3 / 4 fade in / out | `0x5F48E0`, `0x5F4BA0`, `0x5F4D00` | MIRRORED | `sound_sequence_stop` |
| 5 pan (positioned, 2D, spread) | `0x5F2590`, `0x5F26E0`..`0x5F3310`, `0x5FB740` | MIRRORED (single micro) | `sound_steps`, the pan checks |
| 6 3D volume (spherical, per axis, rolloff) | `0x5F3580`, `0x5F3830`, `0x5F3C30`, `0x5F3DC0` | MIRRORED; per-axis curves not (SA-007) | `sound_filter_distance` |
| 8..23 user inserts: sources time, speed, distance, 16 + 32 parameters; targets volume, pitch, low-pass, high-pass | `0x5CB570`..`0x5CC650`, `0x5E6310` | MIRRORED for four targets; **PARTIAL** for 3, 4, 5..8, 0x12 (SA-008) | `sound_pitch_steps`, `zombie_type_armored_voice` |
| 24 filter (low / high pass, propagation registration, field cutoff) | `0x5F50D0`, `0x5F5250`, `0x5F52A0`, `0x5FC690` | MIRRORED | `sound_propagation_*`, `sound_lab_fence` |
| 26 cone / orientation (7 sets) | `0x5F5790`, `0x5FC770` | **PARTIAL** (SA-009) | |
| 27 empty record (861 sets) | `0x5F6270` | nothing to run [V grep] (SA-026) | |
| 29 signal | `0x5F6D20`, `0x5F6DA0`, `0x5C83C0` | MIRRORED | `fauna_ambient`, `sound_mix_state` |
| 7, 25, 28 | `0x5F69F0`, `0x5F6840`, `0x5E5050` | UNREACHABLE (no shipped set) | `sound_census` |

### SLib: scene mixes, buses, aux effects

| Feature | Exe | Status | Check |
|---|---|---|---|
| Bus tree (36 groups) and chain levels | `0x5D6640`, `0x5F7000`, `0x5DF210`, `0x5DFEA0` | MIRRORED | all |
| Snapshot instance: fades, timer, weight curve, near / far | `0x5DB9C0`..`0x5DC530`, `0x5DBB80`, `0x5E6650` | MIRRORED; stop timer a frame early (SA-022) | `sound_room_mix`, `tower_audio` |
| Group levels (additive), type-1 group inserts, aux sends | `0x5DFB20`, `0x5DF0B0`, `0x5CA040` | MIRRORED | `sound_room_reverb`, `zombie_screamer_bus_filter` |
| `m_autoExclusiveDucking`, per-file levels, excluded files, tag 19, group inserts 0 / 2 | `0x5D68F0`, `0x5E04B0`, `0x5E0190`, `0x5E0130`, `0x5F7250`, `0x5EF6D0`, `0x5F26E0`, `0x5FB4D0` | MIRRORED 2026-11-11 (SA-002, 003, 004, 006; `sound_mixer`, `sound_scene_mix_tags`); override groups `0x5DF0B0` and group insert 3 are in no shipped mix | `sound_mixer` |
| The slot's class change and the no-effect class 3 | `0x5DDF90`, `0x5DE620`, `0x5DE520`, `0x5DE5A0`, `0x5F7840`, `0x5D8E70` | MIRRORED 2026-11-11 (SA-005) | `sound_mixer` |
| Doppler insert, cone insert, the micro's velocity, 3D per-axis curves | `0x5F44E0`, `0x5F5AD0`, `0x5E0880`, `0x5F3830` | MIRRORED 2026-11-11 (SA-007, 009) | `sound_mixer` |
| Scene-mix group states and mode 7 | `0x5C8A20`, `0x5DF210`, `0x6E1770` | MIRRORED (the kit has no emitter: SA-001) | `sound_mix_state` |
| Aux bus slot 0: reverb (type 1) preset selection, blending, fades | `0x5DDF90`, `0x5DE740`, `0x5DE5A0`, `0x5DE6B0`, `0x5ECC90` | MIRRORED; DSP approximate (SA-024) | `sound_room_reverb`, `sound_room_mix` |
| Aux bus slot 1: echo (type 0) | `0x5EC5B0`, `0x5D73B0` | MIRRORED; DSP approximate | `sound_echo` |
| Equaliser (type 3) and the reverb-to-equaliser transition, types 2 / 6 / 7 / 8 / 13, slots 2 / 3 | `0x5DE620`, `0x5D7620`, `0x5EBE20` | **MISSING** (SA-005; types 2 / 6 / 7 / 8 / 13 and slots 2 / 3 are in no shipped mix) | |
| Output gain / mute (the options) | `0x5DEA00`, `0xC320B0` | MIRRORED | `sound` options (T276) |

### SLib: propagation and micros

| Feature | Exe | Status | Check |
|---|---|---|---|
| Probe registration, 64-probe cap, the mute and the first cutoff, the 0.07 s cycle | `0x5CE550`, `0x5CFBA0`, `0x5E7860`, `0x5CF1F0` | MIRRORED (async job is synchronous) | `sound_propagation_clear`, `_wall`, `_door_closed`, `_door_open`, `sound_lab_fence` |
| Ray query, path request, turn sums, cutoff table, `.spo` | `0x5CF860`, `0x5CF760`, `0x5CD990`, `0x5CDD10`, `0x5CF0D0`, `0x5F1280` | MIRRORED | `sound_navlinks`, `sound_propagation_flags` |
| Keyed probes, followers, perceived point | `0x5CFC50`, `0x5CF960`, `0x5CD610`, `0x5D0310` | **MISSING** (SA-016) | |
| Micros: the first FPS micro, the cosine thresholds, weights across micros | `0x5E0CC0`, `0x5E0D00`, `0x5E0830` | MIRRORED for one micro; many micros, channel positions not (SA-010) | pan checks |

### Sound fields (SNF), kits (SKM), zones

| Feature | Exe | Status | Check |
|---|---|---|---|
| Field loader, binds, areas, shapes | `0x7A48D0`, `0x835360`, `0x84BAD0`, `0x859860` | MIRRORED | `sound_snf_binds_*` |
| Bind shape types 0, 2, 4, 5, 6, 7: inside, progression, side points | `0x84CA00`..`0x857AE0`, `0x852460`, `0x8512A0` | MIRRORED (transcribed, scanned over their boxes) | `sound_snf_binds_*`, `sound_snf_perimeter` |
| The mesh ray | `0x512940`, `0x6DD790` | MIRRORED+golden | `geo_ray` |
| Field update, the global manager, states 0..3, layers | `0x69DE00`, `0x7380B0`, `0x737800`, `0x6DE8F0`, `0x6DBDC0` | MIRRORED (placed after the objects: SA-011) | `sound_snf_global`, `ambience_area_boundaries` |
| Stopped beds cut at once (−10000 mB), a bed's first update | `0x6DF4A0`, `0x6DF3A0` | MIRRORED (known bug 230) | `sound_snf_global` |
| Surround volumes, door angle, shape type 3, bed positions | `0x6DCB10`, `0x84E2C0`, `0x6DD3A0` | UNREACHABLE (SA-027) | `sound_snf_binds_*` |
| `snf::Interface` (the doors, the sound manager, the weapons) | `0x6E59C0`..`0x6E5B90` | MIRRORED | `player_door`, `pistol_shot` |
| Sound kits: loader, the player's state machine, play / stop conditions, delays, limits, re-trigger | `0x80B8B0`, `0x6E0240`, `0x6E0C20`, `0x6E15C0`, `0x6E1770`, `0x6E19C0` | MIRRORED | `sound_kit_triggers`, `sound_trigger_nightmare_foley`, `circus_cage_sound` |
| Zone-mode activator (micro 100 / object / none) | `0x771630`, `0x775D90` | MIRRORED (zone's applied test and body test: SA-013) | `sound_zone_activator` |
| Localizers modes 0..4 | `0x6E0D70`, `0x6E10C0`, `0x6E1CF0` | MIRRORED (5, 6, 7 are in no kit) | `sound_ravens_music` |
| Custom play limit, condition graphs (KUHC) | `0x6E1690`, `0x7AC550`, `0x7AC660`, `0x7AC8F0` | MIRRORED | `sound_mix_state`, `sound_kit_triggers` |
| Kit modifier: apply, activation callback, reset, retained across a commit | `0x75EFC0`, `0x75F340`, `0x813BE0` | MIRRORED (deletion order: SA-015) | `spitalfields_window_audio`, `tower_audio`, `sound_underground_ambience` |
| Run-time kits (kit worlds' objects) | | **MISSING** (SA-011, SA-001) | |
| Event zones (class 19) | `0x80B220`, `0x775D90` | MIRRORED | `zone_pairs` |

### Music (SNL), `slib::ai`, natives

| Feature | Exe | Status | Check |
|---|---|---|---|
| SNL modifier: StartRq, apply, transitions, stingers, the hole, reinit | `0x762390`, `0x778D20`, `0x7771C0`, `0x5C0E40` | MIRRORED | `sound_music_*` |
| Cue-synchronised transitions, held sound, aux punch, SNL natives | `0x7786A0`, `0x7782E0`, `0x777E70`, `0x7779F0`, `0x819630` | UNREACHABLE (the 42 transitions use none) | `sound_census` |
| `.sld` loader and lookups | `0x81A1B0`, `0x81AE20` | MIRRORED | `sound --music` |
| `slib::ai` (88 methods; the DLL calls about 20) | vtable `0xD20FB0` | MIRRORED for the 20 the DLL calls; vt+`0x150` (`0xC33640` -> `0x5CD200`) is `System::keyedWarm` (SA-021) | |
| `SND_*` natives (52 in the exe's table; the DLL calls 6 of them) | `0x80EB90`..`0x812880` | MIRRORED for Play, InstanceRqPlay, InstanceIsPlaying, InstanceStop, InstanceParamSet, Stop; the others are called by nothing shipped | `circus_cage_sound` |

### Streaming, decoding, output

| Feature | Exe | Status | Check |
|---|---|---|---|
| `.son` waves, headers, `SoundHeaders.bin` | `0x5D15F0` | MIRRORED | all |
| Streaming thread, 32 KB reads, request queue sized by `SND_MaxStream` | `0x5D3900`, `0x5D3850`, `0x5D24A0`, `0x5D4790` | host form; no stream limit (SA-032) | `LyN/Sound/SLib/SLibStream.cpp`, `SLibStream.h` | `sound_voices` |
| Platform output: XAudio2 2.7, 48 kHz, mastering voice | `0x5C1700`, `0x5D86A0`..`0x5DA830` | host form: CoreAudio, own mixer (SA-025) | |
| Bink 1 audio | `binkw32.dll` | host form, permanent (SA-031) | `video_audio_tracks` |
