# Sound audit

The completeness audit of everything sound-related: what the exe and the DLL do, what the data uses, what the engine does about each, and what is left. Written 2026-11-11 against main `c1b19fe1`, from reading the exe and the DLL (Ghidra), the data (a census of every shipped sound resource) and the repository. Nothing was built or run beyond read-only tools; the engine is unchanged. It is the input for the implementation agents, one per area ([the split](#the-agent-split)); it does not replace the format doc ([formats/sound.md](formats/sound.md)), which stays the spec of what is implemented.

| File | What |
|---|---|
| [sound_audit/exe-map.md](sound_audit/exe-map.md) | the exe's sound subsystem, mapped: 2,048 functions in 77 clusters, then every feature with its address, status, our file and regress case |
| [sound_audit/exe_functions.csv](sound_audit/exe_functions.csv) | every function in the sound ranges: address, size, cluster, status, first citation, note, gap id |
| [sound_audit/dll-map.md](sound_audit/dll-map.md) | the gamecode's sound classes and the four ways the DLL reaches the sound system |
| [sound_audit/dll_functions.csv](sound_audit/dll_functions.csv) | the 89 DLL functions that call a sound native or interface, with status |
| [sound_audit/census.md](sound_audit/census.md) | how every shipped sound feature is used (3,834 sets, 480 multi-players, 228 banks, 120 scene mixes, 1,985 kits, 669 level states) |
| [sound_audit/gaps.md](sound_audit/gaps.md) | the 36 gaps SA-001..SA-036: where, what is missing, size, audible impact with its reason |
| [sound_audit/retail-checks.md](sound_audit/retail-checks.md) | 27 things to listen for in the retail game |
| `tools/sound_census/` | the census programs (`parse.py`, `graph.py`, `report.py`, `names.py`); `ZD_DATA=... python tools/sound_census/parse.py` and so on, about 20 s |

Confidence marks: **[V]** was read in the exe, the DLL or the data in this audit; **[I]** is inferred. A claim without a mark is the repository's own earlier verified statement, cited.

## Counts

**Exe, 2,048 functions in the sound ranges** (statuses defined in [exe-map.md](sound_audit/exe-map.md)):

| Status | Functions |
|---|--:|
| MIRRORED, golden-checked against the exe's own code | 17 |
| MIRRORED (cited in code, regress-covered) | 442 |
| DOC-ONLY | 36 |
| PARTIAL | 34 |
| MISSING | 22 |
| UNREACHABLE (147 natives no DLL function or shipped script calls; 20 features no data reaches) | 167 |
| HELPER / TRIVIAL (container, constructor, accessor shapes under 0x60 bytes) | 431 / 654 |
| UNATTRIBUTED (uncited, 0x60 bytes or more: 104 KB, to be identified) | 245 |

**DLL, 89 functions that call the sound system**: 77 mirrored, 6 unreachable (King of Zombies multiplayer), 4 not users, **2 unmapped**, closed 2026-11-12 (SA-017: no shipped object reaches either).

**Gaps, 36**: impact **high** 1 (SA-001) and 1 of high uncertainty (SA-024); **medium** 6 (SA-002, 003, 004, 005, 016, 020) and 1 medium-low (SA-007); **low-medium** 5 (SA-008, 009, 012, 021, 023); **low** 13; **none** 2 (SA-014, 027); **unknown** 4 (SA-017, 018, 026, 034; 017, 018 and 034 closed 2026-11-12: the data never reaches them); and SA-011, the enabler of SA-001. Sizes: S 17, S-M 3, M 10, L 3 (SA-001 / 011, SA-024), 1 permanent (SA-031).

**What the census settled** (so it is not work): the play modes 8 and 9, a chain's `0x100` stop, insert types 7, 25 and 28, group-insert type 3, random multi-player history and follow variables, aux slots 2 and 3 and the effect types 2, 6, 7, 8, 13 are used by **no shipped resource**; global parameter 0 (the sound zones' fade) is read by no insert; the DLL never writes global parameters 18 and 26; the DLL's propagation switch (`m_SoundPropagation_IsUsed`) is 1 everywhere; the language slot 0 is English; `PC_Fs_Male_Walk_Wood.set` and `PC_Sfx_Male_Jump.set` load.

**Area A status (2026-11-11):** SA-002, 003, 004, 005, 006 (types 0 and 2), 007, 009 and 022 (the snapshot's timer) are closed, SA-008 for targets 3 and 5..8; SA-024 is documented (the exact parameter mapping: [formats/sound.md](formats/sound.md), The reverb's platform parameters) and waits for a retail capture, SA-025 is open. See [sound_audit/gaps.md](sound_audit/gaps.md).

**Areas E and F status (2026-11-12):** SA-020 (the event tracks follow the sound's playback position), SA-023 (every config key the exe reads is read and used: the urgent fade, the 90-channel voice budget, the emulation), SA-032 (no stream limit) and SA-033 (SLib's wall clock apart from its frame time) are closed; SA-025 is documented (what the platform layer defines is mirrored, what is XAudio2's own is the host's) and SA-031 is decided permanent. Three of the gap's keys were not the exe's: `SND_EmulationTime` and `SND_XtraReroute[...]` are in the file but in no string of the exe. See [sound_audit/gaps.md](sound_audit/gaps.md), "Status of areas E and F".

## Update, areas B and C (2026-11-12)

The kits, emitters, triggers, fields, propagation and micros pass is in [sound_audit/gaps.md](sound_audit/gaps.md), "Status of areas B and C": **SA-011 and SA-001 closed** (run-time kit emitters are stepped in the object pass; the dialogue ducking plays and measures at the audit's numbers), **SA-012, 013, 015 closed**, the mode 1 localizer's random zone offset closed (T322), **SA-016 partly** (the keyed probes and their grace list; the followers by angle and the perceived point are traced and open) and **SA-010 open**. **SA-026 was wrong in the audit's favour of "inert"**: the sets' insert type 27, in the 861 sets (1,673 with the parents' inserts) of the zombie voices, steps and cloth, is the micros' angle insert (`0x5F6450`): a source behind the listener is 12 dB quieter and low-passed to 5 kHz, a real and now mirrored effect ([formats/sound.md](formats/sound.md), Micros). The set flags `0x800` / `0x1000` are SLib's object events (SA-012); `0x4` still has no consumer. [Retail checks](sound_audit/retail-checks.md) R23 to R26 are the listens for these.

## The top 15 audible gaps

Ranked by what a player hears, and how often. "Reached" is the share of the 669 level states that load the feature.

| # | Gap | Why it is audible | Size | Area |
|---|---|---|---|---|
| 1 | **SA-001 Dialogue ducking never plays.** The kit that ducks the other buses while any dialogue plays (`SND_Dialog_Ducking`, mode 7, `_kit_interne`) has no emitter, because kits of run-time objects are not taken into the sound world | Every spoken line should lower the music 3.0 dB, the ambience 1.9, the zombies 4.3, GPE 5.2 and weapons 3.1, and release over 3 s. Here the music and ambience stay at full level under every Prepper call and cinematic voice (the kit world is loaded in 578 of 669 states by the reference graph) | L (SA-011) | B |
| 2 | **SA-024 The reverb and echo are not XAPOFX.** The preset, the levels and the blending are the exe's; the DSP is a delay / comb model | The room tail of the Safe House, the Subway, the Nursery and every interior differs in decay shape, density and tone; the largest approximation touching most of the game. Needs a retail capture to improve (retail checks R04, R18) | L | A |
| 3 | **SA-016 Propagation's keyed probes, followers and perceived point (closed 2026-11-12, T334).** 881 filter inserts (zombie voices, door and fence bangs, growls; parents counted) are muffled through a probe; the keyed pool, the followers by angle, the perceived point and the bone keys are ported, as are the exe's deferred starts (SA-035) | The wall and door muffling of several zombies at once; the "muffling" the maintainer hears most. Whether it changes later cutoffs is untested (R08) | M | C |
| 4 | **SA-002 The exclusive-ducking cap.** 13 snapshots (gun shot, automatic fire, bullet impact on zombies, screamer, spitters, dialogue) must not add up above one instance's weight | Overlapping shots stack: two shots in 0.3 s duck the ambience 8 dB here, 4 in the original; a gunfight over-ducks ambience and music (R02) | S | A |
| 5 | **SA-005 The reverb-to-equaliser transition and the equaliser.** [I: `0x5DE620` untraced] | A room's reverb tail may hang on after leaving the room (R04) | M | A |
| 6 | **SA-003 Scene-mix tag 19.** The heavy-rain bed's mix, the object-rain mix and the radio-music dip are cut at that tag and lose what follows (their exclusive-ducking flag among it) | Rain and radio music levels in storms (R03) | S | A |
| 7 | **SA-004 Per-file mix levels.** 15 snapshots (animals during a scare, the helicopter interior, the rain in a container, Dee's pages) boost or quiet chosen sounds only | A bus level acts on everything on it here | M | A |
| 8 | **SA-020 Cinematic tracks slaved to the sound clock** (closed 2026-11-12). The exe advances the picture's event tracks by the voice track's playback position | Events and subtitles stay locked to the audio in the original, now here too: a late or paused sound holds the picture (R11) | M | E |
| 9 | **SA-007 The 3D volume's per-axis curves.** 13 sets, among them the seven zombie body-fall sets (reached in 593 states), both helicopter loops and the nightclub music | A corpse's fall and the helicopter are heard with the generic roll-off instead of the authored curve (R05) | M | A |
| 10 | **SA-012 Object notifications to SLib.** A followed object's destruction or deactivation stops or pauses the sounds that follow it, by set flags `0x100` / `0x200` / `0x400` | The shutter slide loop, the neon buzz, the menu music start: a sound can outlive its owner here (R09) | S-M | B |
| 11 | **SA-009 The Doppler insert (type 2) and the cone insert.** `0x5F44E0` reads `SND_Doppler` | The M10 / M17 helicopter should pitch up and down as it passes; the spitter's projectile likewise; the neon buzzes are directional (R06) | M | A |
| 12 | **SA-008 User-insert targets 3, 4, 5..8, 0x12.** Time-driven filter sweeps and send swells | The bag-on foley, the M01 climb sounds, the title music's start, the choir radio (R07) | M | A |
| 13 | **SA-023 The urgent fade and the config keys the engine ignores** (closed 2026-11-12). A stolen voice fades over three updates in the exe (6 ms here before); the polyphony threshold 90 and the virtualisation time were not read | No click when a horde steals voices; the 91st channel of waves plays nothing (R10) | S-M | F |
| 14 | **SA-021 The door shake's first-frame `slib::ai` call** (`vt+0x150`) | **Closed 2026-11-12** (`System::keyedWarm`: the door's propagation probe made ahead of its sounds) | S | D |
| 15 | **SA-026 Insert type 27 and the set flags `0x4`, `0x800`, `0x1000`.** The type-27 record is in 861 sets, the zombie voices and footsteps; no consumer found | Probably nothing, but these are the most common sounds in the game, so confirm | S | B |

Not in the top because it is fixed or answered: the kit localizers (the nightclub, the rain and the pipes: on main), the cut Front Gates scream (known bug 240, the exe's), the underground ambience (R14: the rule is the exe's; the maintainer's observation is the fate of one-shot sets after an airlock, to be checked against retail), the helmet pop (another agent's bisect).

## The agent split

Six areas, each a self-contained brief; the gap ids are in [gaps.md](sound_audit/gaps.md). Sequencing notes are about shared files and order, not size.

| Area | Gaps | First steps and sequencing |
|---|---|---|
| **A. Mixer, DSP, snapshots, inserts** (`LyN/Sound/SLib/Resources/Smx.cpp`, `Smx.h`, `SLibSystem.cpp` updateSnapshot, `aux_bus`, `reverb`, `echo`, `Set.cpp` inserts) | 003, 002, 004, 006, 005, 007, 008, 009, 022, 025, (024) | **003 first** (decode `0x5F7250`; it decides what 002 and 004 see), then **002** (a ten-line change in `updateSnapshot`: the `+0x70` sum), 004, 006. 005 starts with a trace of `0x5DE620` / `0x5DDF90` (does the exe keep or swap the effect?). 007, 008, 009 are independent per-insert additions (curves, targets, Doppler). 022 re-baselines the sound goldens: do it alone, last. 024 waits for retail captures |
| **B. Kits, emitters, triggers** (`LyN/Sound/SoundWorld.cpp`, `SoundWorld.h`, `snk/*`, `LyN/World/Objects.cpp`, `Objects.h`) | 011, 001, 012, 013, 015, 026 | **011 first**: a `KitModifier` entering the world adopts an `Emitter`, updated at its object's turn (also closes OT-0170 / 0176 / 0177); 001 is then a check (play a dialogue, watch bus 12 fall 300 mB, 3 s release). 012 adds the engine-to-SLib object notifications (codes 4..0x12) next to `setSoundPause`. 026 is a short trace |
| **C. Fields, binds, propagation, micros** (`Sound/Snf/*`, `propagation.*`, `pan.*`) | 016, 010, 014, 027 | 016 closed (keyed pool, followers, perceived point, bone keys: T334); a retail listen at a door with several zombies remains. 010 only after retail checks R17 / R20. 014, 027 are no-ops to close in the docs |
| **D. Gamecode sound classes, music, chill** (`Rabbids/Audio`, `music`, `managers`, `gpe`) | 017, 018, 019, 021, 028, 029, 030, 034 | **All eight closed 2026-11-12** ([gaps.md](sound_audit/gaps.md), Status of area D): SA-017, 018, 028, 030, 034 by the census (the data never reaches them), 019 (the sound areas' BeforeDestroy_CB), 021 (`slib::ai +0x150`) and 029 (the unguarded end of a sound signal) in code |
| **E. Voices, dialogue, cinematics, video audio** (`eve/*`, `dialog`, `video`) | 020, 031 | 020 needs the SLib instance's play position (a `System` accessor) and the track advance of `0x770B90` / `0x770770`; test with a long dialogue cinematic |
| **F. Formats, streaming, output, config** (`LyN/Sound/SLib/SLibStream.cpp`, `SLibStream.h`, `mixer.*`, `Audio.cpp`) | 023, 025, 032, 033 | 023's config keys and the 2-frame fade are small; trace the polyphony threshold (`config +0x78`) before changing the voice cap |

Cross-area order: A003 → A002 → B011 → (B001 verify) are the changes with audible payoff soonest. A, B and C touch `Sound/SLib/System/SLibSystem.cpp` (1,740 lines, one file): agents A and B should not edit it at once; give B the `System::groupActive` / notification hooks and A the `updateSnapshot` / inserts.

## Retail checks

[27 checks](sound_audit/retail-checks.md), in the order that pays most: R01 dialogue ducking (SA-001), R02 gunfire ducking (SA-002), R04 reverb tail on leaving a room (SA-005), R08 several zombies behind a wall (SA-016), R11 cinematic sound sync (SA-020), R14 underground ambience, R15 the nightclub, R16 the armored helmet.

## How this was done, and what it cannot say

- The exe has no sound symbols; the ranges were found from the cited addresses, the vtables and the call graph, every function was decompiled once and searched (for the offsets of the group states `0x2F14`, the exclusive-ducking registry `0x2FA0`, the set flag bits, the config offsets), and unexplained clusters are marked, not guessed. 245 functions remain unattributed. **A cited function is not necessarily a complete port**; the gap list is the result, the statuses are the index.
- The census parses with the engine's own format rules, so a resource the engine mis-parses is mis-counted the same way; the four scene mixes that do not parse completely are listed (SA-003, SA-005). Its "states" are reference-graph reach, not play time.
- Ghidra had no function at some addresses the docs cite (`0x10243D30`); counts of DLL users are a lower bound.
- Nothing here was heard. Every audible-impact line is reasoned from levels and data; the retail checks are how to turn them into facts.
