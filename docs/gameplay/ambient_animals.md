# The ambient animals: crows and rats

What the game's crows and rats are, what they do and what runs them. [V] verified (exe, DLL or data, addresses given), [I] inferred (logged in [deviations.md](../deviations.md) as T293–T295).

## 1. What they are [V]

Crows and rats are **cinematic props, not AI creatures**. The DLL has one animal class, `rabbids::GPE_Raven` (hash `0xE6D23CD1`, registration `0x10182C70`, `0x3F8` bytes, field `m_AnimalType`: 0 crow, 1 rat, 2 pigeon [no pigeon object ships]), and it has no brain: no steering, perception, flight or navigation code exists anywhere (no animal class besides it; no other registered class names an animal; `CROWANDRATSUSED=%u&` at `0x1034F194` is the stats string of the pickup below). Everything an animal does while alive is **authored in event tracks** that play when the player enters a zone. The flight paths are baked into the animations (the root bone), and the DLL's class handles only being shot, the corpse and the pickup.

| Part | Crow | Rat |
|---|---|---|
| objects | `Cine_ChSpe_Raven01…39`, `Cine_ChSpe_RavenLand01…03` (`.skl` skeleton, `.skm` sound kit, `.mtn`, `.tbl`, `.aci`, two `.ai`: `rabbids::SoundAction` and `GPE_Raven`) | `PFB_Cn_Rat01…29` (skeleton, sound kit, kit `Rats1.ack`, one `.ai`: `GPE_Raven`, `m_AnimalType` 1) |
| action kits | 24 kits, `RavenAnimType01…11`, `raven12…16`, `RavenAnimLandType01…03`: 0 idle, 10 takeoff, 20 landing (Land kits), e.g. `CBukPaOut_CROWS_CINE_Idle01_Exp.PC.trl`, `…TakeOff01_Exp.PC.trl` (about 9 s of baked flight) | `Rats1.ack`: 0, 1 idle, 10 run, 11 run start, 12 run stop, 13, 14 turns, 20 stand idle, 21 stand up, 22 sit down, 30, 31 eat, 50 death |
| death kit | the model `AnimalResource_Raven` (`5AD05AD0`, `_kit_GPE_AnimalResource.wor`, kit `RavenGamePlay.ack`): 50 (`0x32`) Hit Idle, 51 (`0x33`) Hit Fly, 52 (`0x34`) Fall, 53 (`0x35`) Crash; the pickable corpses' kits `RavenGamePlay_Pickable.ack` (0: Crash), `RavenSmallGamePlay_Pickable.ack` | in the rat's own kit (50) |
| ACI header | `0x170005` / `0x170025` / `0x160005` / `0x160025`: applied, rendered, **signal callbacks `0x10000`, the root action node `0x20000`, root motion `0x40000` + `0x100000`** | `0x30005`: applied, rendered, `0x10000`, `0x20000` |
| sound kit | bank `Crow.snk`: 0 caw close, 1 flap medium, 2 flap hard, 3 flap land, 4 flap take-off, 6 flap loop, 8 caw (no sil), 10 bullet impact | bank `Rats.snk`: 0 crawl, 1 move, 2 squeak, 3 squeak death |

## 2. Inventory [V data, 2026-11-10]

141 crows and 96 rats, in 13 worlds (a level state loads the worlds of its area; the table counts the states that load each):

| World | Crows | Rats | Level states | Events | What |
|---|---|---|---|---|---|
| `MBrkLnSM_M02_Crows` | 17 | | 47 | 14 | supermarket exterior (M02, M08, M11…): takeoffs, three landings |
| `BrickLane_GasStation_RTC_Crows` | 22 | | 21 | 12 | gas station |
| `BrickLane_Nursery_RTC_Crows` | 35 | | 20 | 15 + a circle | nursery |
| `Buckingham_FrontSwamp _RTC_Crows` | 41 | | 53 | 16 | the swamp |
| `Buckingham_FrontGates _RTC_Crows` | 3 | | 21 | 1 | the gates: `LD_ZDE_FlyCorbak` (sequencer: when `WP_MotionCorback` is shot, switches `LD_ZDE_FlyCorbakStart` on, which the event's second test reads) |
| `CThaToCI_RTC_TOWER_CROWS_CINE` | 23 | | 12 | 10 | Tower: `CineEVT_RTC_Raven_Fly_Circle` (always true: 11 crows circle from the load) |
| `SafeHouse_RTC_Rats_cine` | | 19 | 79 | 8 | Safe House |
| `MBrkLnSM_M02_SupermarketINT_Rats_RTC` | | 13 | 9 | 5 | supermarket interior |
| `BrickLane_Nursery_RTC_Rats` | | 8 | 13 | 5 | nursery |
| `Buckingham_FrontMissions_RTC_Rats` | | 29 | 88 | 9 | front |
| `CThaToCI_RTC_TowerIN_Rats_CINE` | | 9 | 33 | 3 | Tower interior |
| `MBrkLnChCa_RATS_CINE` | | 18 | 46 | 9 | church catacombs |

**How each starts.** Every animal is applied and rendered from the load (control `0x…CD7` / `0x…ED7`). Its event is a `rabbids::ActivatorEvent` (107 in all) with its own zone (`.zde`, a local box that sometimes doesn't hold the object's origin), a `Test_PivotInBV` start test (the player in the zone; two tests for some, also the `CineBV_*` volumes), an `.eve` of tracks and a bypass `m_Skip` that deactivates the animal. The tracks (frame delay 1/60 s): type 13 action cues (frame 0 action 0, a takeoff 10 after 13 to 91 frames, action 0 at the end; Land kits 20; rats 21/20/22 stand, 10 run, 30 eat), type 2 / 14 position and Euler tracks (the circling crows, the rats' paths), type 17 animation tracks with signals (the Tower circle), type 1 script cues (the last hides the animal, about 9.2 s for a crow), type 11 comments, one type 22 trigger. **Bypass:** `m_SkipProba` (10 to 80, most 30 to 70; `m_Save` 1) is a percentage drawn at the event's init from the DLL's generator (`0x1014E529`): the animal is deactivated and the event never plays, so on a visit **many animals are simply not there** (40 of the 107 events were bypassed in a headless sweep, matching the data's average of about 45 %). The draw is the DLL's running sequence, so which ones depends on what drew before.

## 3. What an animal does [V code, see 4 for ours]

1. **Load / idle.** The action kit component's init (`0x75B7C0`) gives the tree its root action node (header `0x20000`) and, with the runtime applied bit (`+0xC & 2`, set by `0x63EBC0` from the header's bit 0) and a skeleton and kit, plays action 0 at once (`0x77BE50(0, 0)`): crows perch in their idle (a few add nothing), rats stand idle. `GPE_Raven::zd_Init` (`0x10182930`) then (crow only) merges actions `0x32..0x37` of the model's kit into its own (`ACT_KitMerge`, flags 1) and, if the current action is -1, would start `0x32`; the current action is 0, so this never runs.
2. **Event.** The player enters the zone: action 0 at frame 0, the takeoff (10) a few frames later; the baked animation carries the bird away; its signals play the flap, caw and flap-loop sounds; the last script cue hides it. Landing events (kits with 20) fly a crow in and land it; walking kits, rats' runs and stand-ups likewise.
3. **Shot.** The animal's `Paf_CB` (registered on the object's first modifier, `0x101819C0`) kills any live animal (no damage or type threshold): the impact effect (`VFX_Impact_Generic_Crow` / `_Rat`) at the hit, then `die` (`0x10181620`): the object stops rendering and applying, a copy at the body bone (`0xDED10611`) takes over with the death action: rat 50; crow 51 (`0x33`) when its current action isn't 0 (flying), 50 (`0x32`) when it is (perched). The copy falls (`0x10181B60`: gravity-like speed up to 14, a motion ray and five ground rays, context 2, water material sounds), plays `0x34` then lands in `0x35`, and becomes a scanner-marked destructible.
4. **Corpse pickup.** Once `dead_` (the crash finished), the pickable (range 30, point 0.2 above) takes it into the backpack as item 211 (crow), 212 (rat), 213 (pigeon) with the prompt text `0xA6D027CE` (full: row `0x24`).
5. **The sonar / scanner.** Alive, an animal is a sonar entry (`0x101828A0`: the bone `0x530EC1CB`), removed when applied off.

## 4. What ours did wrong and what changed

Failure classes found by running every one of the 107 events headless (`--fauna`, the player started in each event's zone; 2026-11-10), counts over 141 crows and 96 rats:

| Class | Animals | Cause | Fix |
|---|---|---|---|
| **No idle: T-pose or frozen** | all 237 (the Tower circle's crows, which have no action track, circled in the bind pose too) | the engine's action kit init created the root node but never played action 0: it took the runtime applied bit `+0xC & 2` for a header flag no kit has ("2 as well"), so the node stood at -1, the skeleton kept its bind pose (wings out) until an event gave an action | `act::Modifier::enterWorld` plays action 0 of an applied kit (`0x75B7C0`); verified 17 of 17 supermarket crows, 19 of 19 Safe House rats at action 0 at frame 20 |
| **Silent** | all 96 rats; the crows whose `SoundAction` has its header bit 0 clear (97 of 141: its modifier starts off and nothing switches it on) | the DLL's `SoundAction` is the second consumer of the sound signals; the first is the action kit component itself with the `0x10000` flag (`0x805DE0` → `0x835A10` → `0x84BDA0`: a crossed type-1 signal plays on the owner's sound kit, its end stops it), which we only had for EVE animation tracks | `act/signal_sounds.cpp` plays them through `snd::zd_SignalSoundPlay` (`0x812720`, bank and channel kept); rats crawl and squeak, crows flap and caw |
| **Shot crows fell without an animation** | all 141 | the model's table stays empty (T42 (1): kit worlds aren't entered), so the crow's merge from `5AD05AD0` copied nothing and the corpse's `CurSet(0x32/0x33)` found no action | `Modifier::merge` reads an unbuilt model's kit (T293) |
| **"Stop Animals" never ran** | the four `SND_AnimalsManager*` sequencers (swamp, Thames, gas station, supermarket) | `Test_SoundSignal` (`0x1002EAC0`) wasn't registered, and SLib had no signal tracks | `snd/slib/signal_tracks.*`, the set insert 29, `slib::ai::zd_SoundSignalTest`, `trigger_test_sound.cpp`: see 6 |
| bypassed events | 40 of 107 in a sweep | the original's design (2) | none |
| zone boxes | 4 events of 107 never started with the player at their object's origin | their boxes (or a second `CineBV` test) don't contain it | none (a harness limit) |

Root motion (`0x805FD3` → `0x7F56F0`: with header `0x40000` / `0x100000` and a nonzero dt, the root action's magic box moves and turns the owner) was missing too; it is mirrored in `act::Modifier::apply` (the crows' and the quest auto-injector's headers), though the shipped crow flights are baked into the root *bone* (the magic box is zero), so nothing visible changes.

## 5. The sounds [V]

Per animal (signals of the animations, lists 2000): a takeoff plays flap take-off (item 4, 0.07 s), caw (item 8, 0.33 s), flaps (item 1, 0.5 and 0.7 s) and a flap loop (item 6, 0.87 s for 12.5 s, stops when the signal ends); landing flap land; the death actions: Hit Idle / Hit Fly the bullet impact (item 10, 0.033 s) with the effect's cry `Amb_Sfx_Crow_Die`, Crash the hard flap (item 2, 0.13 s); a rat's run plays crawl (0.1 s), run start move (0.27 s), stand up and eat squeaks (items 2), death squeak death (3) and crawl. Two consumers: the action kit's `0x10000` flag (every animal) and `rabbids::SoundAction` (`0x1024D780`, only where its modifier is applied: 44 crows of 141; where both exist a signal plays twice, as retail's code does). Ambient caws are separate field sounds (`SND_Amb_Crow*`, `SND_Animals_Crow*`, …) that `SND_AnimalsManager*` switch.

## 6. The animals managers and SLib's sound signals [V]

The start is kept on the crossed signal itself (`zd_CurSignal::soundStarted`, deviations.md T305), not in a table by its address: a signal made where a dropped one had been took the old one's entry and played nothing, which varied from run to run (the crows' take-offs, then every later random draw). `mine_bullet`, `mine_catacombs`, `circus_cage_sound`, `tower_glyph_first` and the `zombie_*` cases now give one output on every run.

Each `SND_AnimalsManager*` (`rabbids::Sequencer_LD`) has "Stop Animals" (`Test_SoundSignal {m_Track 0, m_Id 1}`, sometimes `Test_SNF_ActivatorInArea`; `Exec_GaoControlFlagSet` the animal sound objects and `SND_SMX_Animals` off) then "Play Animal" 10 s later (back on). `Test_SoundSignal` (`0x1002EAC0` → `0x10034320`): the mask of the ticked tracks of `m_Track` (none: `0xFFFF`) and `m_Id` into `slib::ai` vt+`0x154` (`0xC32380` → `0x5D35F0`): whether the signal is raised on any of those tracks (id 0: whether any holds a signal). SLib keeps 16 tracks, each a map of signal id to a use count (`DAT_00D9C8F0`, made by `0x5D3570`). A **set's insert type 29** (class `0xC8DA10`, `0x5F6D20`; data: u32 track mask, u32 signal id) raises its signal while its instance plays: the insert's event 4 (the set instance's start) adds (`0x5F6DA0` → `0x5D3130`: an owner counted once, the count per track up), event 5 removes (`0x5D32D0`, the id leaves a track at 0). Our start is the set instance's start; the end is [I] (the sender of event 5 isn't traced: taken as the set instance finishing or being released, T294). The pistol's shots (the shipped gun sets carry the insert) raise track 0 id 1 in the swamp: `--seq` shows sequence 0 at frame 123 and sequence 1, 1200 frames later (`check_fauna.py`).

## 7. Checks and tools

`tools/check_fauna.py` (`fauna_ambient`): 17 crows idle and silent at load; a crow takes off in its zone (action 0 → 10, 40 m in 8 s) with its flap, caw and loop sounds; a shot crow's corpse plays to the crash with its sounds; 19 rats idle at load, run, crawl and squeak; the pistol silences the managers' animals (sequence 0) and brings them back (1). `ZOMBI --headless --fauna NAME[,NAME…]` prints each animal's current action (-1 none), crossed list-2000 signals, position and body-bone position every `--every` frames (`copies` selects the death copies); `ZD_EVE_TRACE=1` also logs each event's cues and a bypass at init. Spot renders: a perched crow idle (folded wings) and mid-takeoff (wings out), in scratch.

## 8. Not traced and retail checks

- **Retail check, the perched crow before an event.** Ours: action 0, idle, silent. The exe code (`0x75B7C0`) leaves no other reading; compare a crow on the supermarket's Underground sign (−113.5, 67.1, 3.9).
- **Retail check, the shot crow.** Ours: the corpse plays 0x33 or 0x32, 0x34, 0x35 with the impact, `Amb_Sfx_Crow_Die` and flap sounds. The model's table (T293) is the one stand-in: shoot a perched and a flying crow.
- **Retail check, double sounds** on the crows with an applied `SoundAction` (35 nursery crows, the Land crows): two flaps per signal. Ours does what the code does.
- **Not traced:** the sender of SLib event 5 (T294); `rabbids::GPE_Raven`'s `m_VFX_Impact_*` effect sounds beyond the two sets named; the 20 % bypass's `m_Save` storage ([saves.md](flow/saves.md)); the pigeon (`m_AnimalType` 2: no object).
