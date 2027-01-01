# The game flow: death and rebirth

Part 5 of [../flow.md](../flow.md) (conventions there). The death sequence, waking as a new survivor in the Safe House, the previous survivor becoming a zombie, the survivor's name and profession, and Survival mode. The death itself (behaviour 2, the death actions and the view) is [../../player.md](../../player.md), The death's view; the HUD's part [../../formats/fire.md](../../formats/fire.md) 7.

## Implementation and checks

The flow's death screen, bookkeeping, next-survivor selection, wake-up,
former-survivor body/loot and saved identity are implemented. `tools/check_death.py`,
`tools/check_survivor_sequence.py`, `tools/check_survivor_look.py` and
`tools/check_survivor_arms.py` exercise them with isolated save/config folders.
`--survivor-look` and `--survivor-visuals` expose resolved objects/materials and
copy ownership. Remaining host integration differences are T10, T88, T100,
T102 and T103 in [../../deviations.md](../../deviations.md).

### Retail comparisons still open

- Survival: die to a zombie's grab, confirm through the credits, then open the Survival slot: it should read "SURVIVAL MODE / You are dead" and choosing it should ask "This game is over" (the traced chain, §5); a death by a punch or a fall should read the same.

- Death in a `ProhibitedPlayerZombie` zone (mirrored, [census](../../formats/census.md) 2.1): the former survivor's zombie should wait at the zone's object (the Safe House subway's `LD_ZDE_NoPlayersZombies*`), not where the survivor fell.
- Visually compare former survivors at scores **499, 500, 1999 and 2000**;
  classification/stat checks do not establish the retail appearance at each boundary.
- Compare recap/Continue timing, fade, generated name/age and the real loot screen.
- The human trader's definitions omit the garment override; whether his retained
  `.mat` defaults look stained in retail still needs a capture. Authored dirty
  human variants alone do not settle that default-material question.
- A camera-dependent arm disappearance beyond the verified sector/lifecycle fixes
  needs its own render reproduction; the earlier report is not proof of a current cause.

### Session character kits

[V] DLL `0x1019DB90` requests the survivor's character kit (`0x102DB6C0`) and
voice kit. EXE `0x610F30` → `0x60F430` retains the full array and `0x6137F0`
visits each requested group before world loading (`0x60E940`). The host includes
these groups' objects, prefab members and table members in lookup, preserving
them during state-only preloads. Missing session membership previously made
valid police/trader/chav/military templates fall back to casual bodies.

[V data] `Mng_Player.reflx` (`F6000B6D`) gives lives 1–6 family/template pairs
**12/1, 12/2, 26/1, 30/1, 22/2, 61/1**. The first three heads are fixed;
later entries allow choices or use their outfit's head list. Reused compatible
heads are valid. `survivor_sequence` checks all six lives, skin/voice agreement
and all five former survivors in one process. A copied fifth-survivor save
also resolves the matching female chav body, head and skin.

### The former survivor's kit

[V] `0x1019DB90` calls `0x101BCD00`: with a nonzero matching current map, it
appends the last-survivor record's character kit after the current survivor and
voice kits. A family without a kit is replaced through `0x101BE8A0` →
`0x102FE270` by `{12, 38D018F8}`, then uses the casual kit. Without this request,
changing outfit families left the former survivor's correct DNA/loot record
with no template to instantiate. `0x10237C10` counts the local record without
a random draw; `0x10237D60` applies the manager/template gates. A record for
another map does not spawn.

### Shared DNA, materials and puppet lifetime

[V] `0x101BFE90` records the old DNA **before** `0x101BB790` replaces the current
state. `0x1026DED0` copies SpawnData into the actor's `+0xFB4`; `SetupPuppets`
(`0x100E47B0`) uses that actor-owned data for both puppets, including a death
that is the first third-person view. The preview (`0x102D9470`) resolves the
whole third-person SpawnData through `0x1027B0D0` / `0x10278FD0`, then writes it
back through `0x1027B930` / `0x101BFCC0` before the playable puppets are made.
The first camera-bind ordering remains T100. The preview's displayed model is T102.

[V] A puppet's outfit is set up only when newly made; `+0xF0` is a pending
material-channel flag, not an outfit-setup flag. Copied heads are released by
`0x1027AF40` during `0x1025C270` teardown, including the cached inactive puppet.
Third-person setup while unplaced keeps outfit parts in sector 0: `TBL_SetShape`
(`0x63D960`) copies the owner's current sector and `0x63E1E0` does not re-place
those parts. Lazily making them in the spawn sector left only the linked head
visible after walking away. Obsolete voice-bank objects and unowned duplicates
are removed before reinit (`0x610FD0`, `0x601CF0` → `0x601BC0`), preventing
cross-life voice rebinding and accumulated physics bodies.

[V] Material selection is shared with zombies. `0x10279880` looks up the
head/upper/lower skin material via `0x102BD130`, `0x102C7070` and
`MATANIM_CreateInstanceAnimSpec` (`0x7D5420` → `0x4D0C90`).
`0x1027A0C0` applies skin colour (`VIS_InstanceColorSet`, `0x7DB1E0`);
`0x10279D90` and `0x102794E0` apply garment material/colour. The part's
`m_SubTab` (`0x1027AA10`) selects skin entry 0 and garment entry 1; a missing
garment definition means no override, rather than arbitrarily using submaterial 1.
Dirty trader garments can be authored human-family choices; a dirty appearance
alone does not establish an infected material.

[V data] The second survivor's head 10519 uses accessory list 170 → ID 301 →
`ChGen_Nak_H_F_Reg_Hair00_Blonde.obj`. Her skin set 25 selects head material 100,
`05D19E0B` (`ChCom_F_Head01_Skin_CA_H__D.mta`), with blonde scalp hair.
Her body's `05D1A2B9` diffuse is lighter by design. The head's `USE_UV2DETAILS`
AO uses UV0 when skinned geometry has no UV2 (`CommonReg.fxh` /
`VERTEX_HAS_UV2 0`); the Metal skinned path mirrors that fallback rather than
sampling the AO corner. The same correction applies to Sondra's head.

[V] First-person arms get the DNA colour, not a selected skin material.
For a skin set whose head material is 11, upper-body region 4 gets
RGBA(0x89,0x79,0x75,0xFF); other valid colours use `0x102C60A0`'s RGBA.
The sixth survivor's military table links his arms on Hips/id 2 while the
shared definitions ask for Spine2/id 1, so his arms stay white even with a dark
third-person skin: original bug **#135**, reproduced by `survivor_arms`.

[V] Former survivors use family+2 after a noninfected death or family+3 when
infected (`0x10236ED0`). Skin selection converts human material IDs through
`0x102BD320` → `MaterialAssociationManager` (`0x102C89F0`), 63 shipped pairs
including 10 → 50. Garments do not use this converter. `0x102373B0` shows bag
part 8 with the saved level (`0x1027B7F0`, `0x1027B660`). Human third-person
outfits also have a separate flashlight mesh; infected outfit groups do not.

## 1. The death sequence [V]

1. **Health 0** starts the player's behaviour 2; its start (the actor's vt+`0x1A8`, `0x100DD790`) clears the HUD (the crosshair, the loot log, the hit screen, the player manager's HUD flags `+0x11E8` `& ~2 | 4`), empties the mission banners (`0x102E8FC0`), sets the death's flag (`0x10191E10`: the loading sound bank's item 10 and music `0x29`) and, in single player, **posts the game flow's event `0x15`** (`0x1019F8B0`, the same as `Exec_GameOver`). The death action plays on ([../../player.md](../../player.md)).
2. **The death screen** (game flow state `0x1B`, a child of `0x1A`; enter `0x1019EB40`): the bookkeeping `0x101A03E0` (2) runs once (`GF+0x14` guards it); with rule bit 6, `displayJammingEvent` to the GamePad's player and the DRC manager's sound item 10 (`0x102ABFE0(10)`: its `+0x468` helper, tracked). Before that the HUD's active text slots are emptied (`0x1012DF20`) and `GF+0x84` loses `0x4000` and takes `0x2000` unless `GF+0xD8`; after the bookkeeping the inventory's four hotkeys are reset again (`0x101F3E20`, whatever the rule). The world isn't paused in single player.

The live player slot's `+0x448` double counts `TIME_GetDT()` while its actor is alive (`0x100DB340`). `0x101BFD50` copies it as a float to `PlayerState.playTime` (`+0xB8C`) with the slot's `+0x450` kill count (`PlayerState.kills`, `+0xB88`) and `+0x458` score (`PlayerState.score.currentScore`); `0x101BE380` restores all three. The host now carries these fields across a save and area load. Kill credit and score awards (`0x1025FDE0` / `0x10255510` → `0x102A80E0`) are implemented; [../score.md](../score.md) lists the remaining unconnected award producers.
3. **After 3 s** (update `0x1019E870`): with rule bit 6, once (`GF+0x84` bit `0x4000`), the recap (`0x101A3D30`: the survivor's score against the best, `U+0xC70`, or in Survival the survivor high score `U+0x3B4`, which it raises and saves `0x101BCDE0`; the stats from the player `+0x448`/`+0x450`), then **a confirm** (the menu's confirm `0x101A13A0(1)` or the keys `0x65` / `0x63`): in Survival mode event `0x1B` (→ the credits, 5); else with rule bit 0 **the rebirth loading** (`0x101A0C70`, 3), without it **back to the main menu** (`0x101A0760`). Without bit 6 (rules 2 and 3, below) the screen has no confirm: it waits for a script (`Exec_StartRebirthLoading`, a cinematic's stop list, another load) [I: what M10's rule-3 death does next].
4. Its exit (`0x1019EE40`): the GamePad's jamming off, and outside the rebirth, continue and reload modes black at once (the SFX manager's fade `{2, 0, black}`, its SMX ID unwritten, T166); the start state's fade in from black takes 2 s ([../../formats/postprocess.md](../../formats/postprocess.md), The fades).

## 2. The rebirth rule and the bookkeeping [V]

**The rule** is `GF+0xE0`, a set of bits: 0x6F by default (the constructor, `0x1019B040`) and in the whole campaign; `0x10`'s set-up makes it 4 for the post-credits M17 (`GF+0xDC` 7) and `0x44` in Survival mode. A world's `MapOverwriter` (`m_RebirthRule`) or a script (`Exec_SetSpecificRebirthRule` `0x10022910`: `m_SpecificRebirthRule`, `m_ExecutionTriggers` into `GF+0xE8`, `m_RebirthMapId` with `m_RebirthWogByMission` into `GF+0xB4`) set it from a rule number (`0x102439D0`: 1 → `0x75`, 2 → `0xA3`, 3 → `0x2F`, 4 → `0x4F`); `Exec_CancelSpecificRebirthRule` (`0x1019CB80`) drops the triggers and the state. Uses [V data]: M14's `SEQ_Mission_14` (rule 1, the Church's map 6 and its rebirth states: reborn in the church, `CineEVT_RTC_RebirthChurch`), M15's `SEQ_QuestItemDestruction` (rule 4), M10's `SEQ_CineEnd_NoRespawn` (rule 3 once the helicopter has started, with an objective validated in silence at the death), cancelled by M10's `SEQ_CINE_End`; no campaign world sets `m_RebirthRule`. The special-rule methods and backpack cancellation are implemented. `GF+0xB4` is the override map's EnumRef, not a state key; `+0xBC` is its `KeyByMission` table (`0x101A0BD0`). `0x101A03E0` runs the copied execution triggers before the snapshot, then uses this override map/table when the map is nonzero. Cancellation always clears the override, but resets the flags to `0x6F` and clears death triggers only outside Survival (`0x1019CB20`). `MapOverwriter` replaces the override only with a nonzero map and a nonempty table (`0x10243DE4`). `0x101A03E0` with rule bit `0x10` calls `0x101BDE40` before the snapshot: arena death clears any earlier survivor zombie as well as omitting a record of this death. The old port omitted that clear; a saved fake John Doe record stayed on map 1 after arena death. `circus_campaign` now checks a nonzero prior record becoming zero. `circus_campaign` checks arena rule `0x75`, church rebirth, confiscated loot through continue, and return to ordinary Safe House rebirth after bag recovery.

| Bit | In 0x6F | Effect in `0x101A03E0` / the death screen |
|---|---|---|
| 0 | yes | **rebirth**: the rebirth state and loading (below); without it the profile is marked over (`0x101BFB60(1)`: `gameover`, `deaths` + 1, the state's health 0: the slot's `dead`, §5) |
| 1 | yes | the GamePad's macro map's shelter the Safe House (`0x10215A10(0)` on application `0x18`, [macro_map.md](macro_map.md) 7) |
| 2 | yes | **a save request** (`0x101BE7D0`) |
| 3 | yes | **the player zombie's record** (`0x101BFE90`, 4) and the macro map's zombie at the current place (`0x10215980(0)`) |
| 4 | no | instead of 3: `0x101BDE40` and the macro map's zombie nowhere (`0x10215980(1)`) |
| 5 | yes | passed to `0x10210D20(position, bit)`: the mission items lost are kept as a bag (4.1), the macro map's lost items' place the current place (`0x10215910(1)`) |
| 6 | yes | the death screen's recap and confirm (1) |
| 7 | no | the rebirth takes the default profile's player state instead of `m_RebirthState` |

**The bookkeeping** (`0x101A03E0(kind, infected)`, once per life; the death state (`0x1019EB40`) passes the player's actor's kind and infection: vt+`0x158` (killed by a paf type with `0x210000`: 2, else 1) and vt+`0x154` (killed by `0x1210000`: a zombie's punch or grab, `0x1008001`; a fall, `0x400000`, isn't), on the paf type that killed it (`+0x358`, PlayableActor's vtable `0x103292B0`); the zombie's grab calls it with (0, 1) and the playable actor itself with (2, 0) at `0x100ED727` [I: neither mirrored; the grab's kill type gives the same infection]; nothing in multiplayer or with the Buddha cheat `U+0x106C`): the AI director told; the death's triggers (`GF+0xE8`) run; with bit 0: the death position (the player's, `0x1019A150`), moved to a prohibited zone's object when it falls in one (`0x10288EA0`: the game manager's list `+0x4FC`; inside one of an object's applied zones (ZDE modifiers `0x13`), the position becomes the object's) [V: the list holds the 98 `rabbids::ProhibitedPlayerZombie` objects, `LD_ZDE_NoPlayersZombies…`/`AI_NoRespawn`: the class's init (`0x1018D870`) adds its object, its destructor removes it; mirrored 2026-11-11, `Rabbids/Bunnies/Spawning/PlayerZombieSpawner.cpp`, `GameManager.cpp`; checked by `data_census`: a death at -36.14,-48.31 in the Safe House subway puts the survivor's zombie at -35.369,-37.670,60.960, the zone's object, one at -11,-14.278 where it fell; the zombie's record, the lost quest items and the map's pin take the moved position], the inventory application's four hotkeys reset (`0x102AABF0(0xC)` → `0x101F3E20`), bits 3/4, 1, 5 as above, a rumble (`0x102C3140(4, 2, 1)`); then the snapshot (`0x101C0020`); then with bit 0 the rebirth state (`0x101BB790`) and the rebirth's resume state (a script's `GF+0xB4`, else the loading manager's pick: `0x101B22C0` its map `LM+4`, `0x101B22D0` the last `m_RebirthWogByMission` entry active or done, entry 0 otherwise) stored as the profile's resume state (`0x101BFC20`), without it `gameover`; bit 2's save request; two statistics (`0x1019A960` unless Easy, `0x1019A780`); `GF+0x14` = 1.

**The loading manager's rebirth states** (`U+0x58`'s `m_RebirthWogByMission`, [V data]): mission 19 → `M01M02_SafeHouseRoomSASS`, 2/5 → `REVISIT_SafeHouseRoomSASS`, 2/12 → `M03M04_…`, 4/4 → `REVISIT_…`, 9 → `M09_…`, 9/3 → `REVISIT_…`, 10/14 → `M11_…`, 14/2 → `M15_…`, 16 → `M16_SafeHouseRoomSASS`: always the Safe House's room, in the version of the current progression.

## 3. Waking as a new survivor [V; I where marked]

- **The rebirth state** (`0x101BB790(1, !bit 7)`, once per survivor: guarded by the player state's `newCharacter`, `SM+0xB00`): the statistics carried over (`deaths` + 1, the best score, the combined play time), the dead survivor's identity kept aside, **the player state replaced by `m_RebirthState`** (`SM+0xA30`, the universe's data: the torch on (503, 1), the bat (6, 1), the Browning with 6 rounds (1, 6), 10 slots, 6 holsters; [../firearms.md](../firearms.md) 2.3) or the default profile's (`SM+0x348`) with bit 7, `0x101BDDF0` (every torch item of the new state's layout, `0x1F7` or `0x1F6`, set to count and maximum 99: the reborn survivor's torch is full, not the template's 1; [../inventory.md](../inventory.md) 3.3), `newCharacter` = 1, and the **next survivor's identity** (`0x102D8FB0`, below).

The player manager clears its spawn latch for every new actor request, even
when the loader's unowned-copy sweep already removed the previous actor.
Otherwise `0x100E2BD0` skipped `0x101BE380`'s new inventory load. The repeated
rebirth check verifies torch 503, bat 6 and Browning 1 with six rounds each life.

- **The rebirth loading** (`0x101A0C70`, the death screen's confirm or `Exec_StartRebirthLoading`): `GF+0xDC` = 2, the state = the stored rebirth state, event 9 → the loading screen (`0xE`, `m_LoadingCine`), the set-up, the start at the room's player start.
- **The new character's flag** is cleared by the player manager's start (vt+`0x18`, `0x102DD1E0`: the first apply after each load with the loaded state's mode 3, `U+0x8C`): with `newCharacter` (`0x101BD1A0`), the new survivor's DNA from the name database (`0x1007EE30`, `0x102DA4C0`) into the player state and the flag cleared (`0x101BFCC0`). The next death's rebirth state is then taken again; without the clear, the second death's reload kept the dead state (health 0) and died at once, forever. The preview resolves and writes back the selected DNA before clearing the flag (the shared-DNA path above).
- **The new survivor's body**: the actor's puppets come from the players list's `0x102DB3C0` (the name database's `m_FirstKey` / `m_ThirdKey`, 0 in every entry) through the characters manager's outfit managers (`0x102BD420`: the manager of the spawn data's family plus the kind, 1 first person and 2 third person, and its outfit of the template, or a weighted pick for 0): the first survivor family 12 template 1 (`Casual_First_H_M_Reg_Test`), the casual woman template 2 (`Casual_First_F_M_Reg`), the third the police family (`COP_H_M_First_Reg_Test`). Each puppet's `rabbids::Shape_Manager` then takes the actor's spawn data, the new survivor's DNA's (`SetupPuppets` `0x100E47B0` → `0x1027B0D0(data, 0)` → `0x1026DE50`: shape, head, skin set and colour, upper and lower body materials and colours, accessory, hat), before its set-up (`0x10278FD0`), so both the first- and the third-person bodies (the backpack's kneel, the loot's third-person use) are the new survivor's whole body, head included [V: read from the actor-owned SpawnData; see the shared-DNA path above].
- **The rebirth video**: `REBIRTH_Total.wog` (nested in every Safe House state through `SafeHouse_Common.wog`, and the Nightmare's) holds `CineEvt_RebirthVIDEO` (`REBIRTH_Total.wor`, a `rabbids::ActivatorEvent` whose start test is `Test_PlayerRebirth`: `GF+0xDC` is 2) and `CineEVT_RTC_Rebirth_Load` (`REBIRTH_Cine.wor`, `Test_PlayerResumeSavedGame` and the survivor model `CinePj_Survivor`'s custom bit: the player manager's `m_KeyRebirthCinePlayerModel`). The first survivor's own wake-up is M01's `CineEVT_RTC_Rebirth_FirstSurvival` (`LD_MissionObj_SEQ_M01`'s "cine rebirth": the player teleported to `Player_Start_LD_M01`). `0x102DD1E0` calls `0x102D9470` for every single-player mode-3 load with the model present, whether or not `newCharacter` is set. That function copies modifier classes 6, 7 and `0x45` from the chosen third-person puppet into the placed `CinePj_Survivor.obj`, then resolves its look. The PC data has **two files with that name**: the player's key `A6D02886` is in `_kit_PC_character.wor`; `A6D02E4C` belongs to `CBukBunker_DocPiqure_CINE.wor`. Loading the latter by name left the player's cinematic object absent. A frame-120 render of the first-survival wake now shows the survivor's body and hands on the bed; the prior render showed only the bed. M03's and the revisit's sequences test `Test_PlayerRebirth` for their own lines (4 uses). The trigger bodies are mirrored from `0x1002E9A0` → `0x10033A30` and `0x1002E9D0` → `0x10033AA0`; a headless death and confirm starts the placed event in mode 2. Its remaining event script and presentation gaps are in [video.md](../../formats/video.md).
- **The wake-up after the video** [V data, V code]: `CineEvt_RebirthVIDEO`'s track 2 switches `CineEVT_RTC_Rebirth.obj` on at frame 633 (`00140000 00000001 1902FFFF`, `OBJ_ControlApplySet`); its own start test is `Test_AlwaysTrue`. The wake event (`REBIRTH_Cine.wor`) binds `CineCam_Rebirth`, `CinePj_Survivor` and the bed's two mats. Frame 0: `OBJ_Resurrect` (`0x1BEFFFFF`) on the survivor, `Exec_StartCinematicCamera(CineCam_Rebirth)`, `Exec_ActivatorEventHidePlayer` 1 and `Exec_ActivatorEventLockInputs` 1, the minimap off; frames 0–191 `Safehouse_Rebirth_ThirdPerson_ExpSleep.PC.trl` and 191–272 `…_ExpWakeUp.PC.trl` on the survivor's skeleton; frame 50 `Exec_DisplayRebirthMessage(1, 12)` (§6); the camera holds four shots, cutting at frames 50, 90 and 130 (its position and quaternion keys are all flagged `0x10`, [formats/video.md](../../formats/video.md), Key-to-key transitions); frame 210 `Exec_StartPlayersound(0, 42, 1)`; frame 270 `Exec_Teleporter(Teleport_PJ_Rebirth)` and `Exec_StartPlayerAction(0, 500)`; 272 `OBJ_DestroyRequest` (`0x19D2FFFF`) on the survivor and the camera stopped; 273 the player shown; 519 the inputs unlocked. The first survival's `CineEVT_RTC_Rebirth_FirstSurvival` and the continue's `CineEVT_RTC_Rebirth_Load` are the same at frames 193/199–200. `Exec_StartPlayerAction` (`0x1001BD30` → `0x10022D20` → `0x100242E0`) starts the player's behaviour `0x23` (vtable `0x1031A89C`) with action 500: its enter (`0x100F8170`) puts the weapon away at once (`0x100E5A40(-1)`) and plays the action on the puppet (`0x1025BF60`), its update (`0x10103090`) ends with the action (`0x1025BE80`), its exit (`0x100FA1C0`) raises the weapon with behaviour `0x48` (`0x100E5870(1)`) and, for action 500, gives achievement 6 (the mask only; the platform delivery is T128). Action 500 is the first-person get-up whose root motion walks the survivor out of the bed: a headless death moves the feet from the teleport's (−83.43, −7.14) to (−83.14, −5.44) by the action's end. `OBJ_DestroyRequest` (`0x6CDCF0`) destroys only a copy (`+0x18 & 0x10000200 == 0x10000000`); a placed or kit object such as `CinePj_Survivor` is switched off (apply, render, callbacks `0xCFFFF`, control `0x1000000`) and the next event's `OBJ_Resurrect` brings it back. The port used to destroy every object, so the first survival's frame 199 deleted the cinematic survivor and every later wake-up and the bug-out bag cinematic played without it.
- **The mission state** isn't reset: the profile's missions, the maps' records and the active objectives stay; the HUD's banners use the objective's `m_OasisRank_VoiceRebirth` line when set [I: where it's chosen]. The lost bag's generic objective ("Get Back Lost Mission Items", item 516) is added at the missions' restore while the save holds lost mission items (4.1).

## 4. The previous survivor's zombie [V; I where marked]

- **The record** (`0x101BFE90`, rule bit 3; the profile's `player.lastZombie`, `rabbids_save::PlayerZombie`, around `SM+0xC18`): its map (`SM+0xC18`, the current `GF+0xA8`) and state (`zombifiedMapId` / `zombifiedWog`), the death position (adjusted, 2), the character (`CharacterDNA`: the dead survivor's `PlayerDna`, its name and body), `ScoreWhenDead`, `m_IsInfected` (`+0xCB8`: the bookkeeping's `infected`), `backpackLevel`, `fakePlayerZombie` (0), and **the inventory** (`InventoryContent`, copied by `0x101F9BF0(record.inventory, true)`). Its true flag skips item types 1 (Browning), 6 (bat), `0x1F6` and `0x1F7` (the flashlight states); the ordinary inventory save passes false and keeps them. The former survivor's loot still keeps other items and their counts. With the record's flag set (`0x102CCEE0` on `SM+0xB00`) [I: what it adds].
- **The spawn**: `rabbids::PlayerZombieSpawner` (`PlayerZombieSpawner.obj`, `_kit_interne`: `m_ZombiActor` and `m_Model` `Zombie_Actor.obj`, `m_FamilySet` [2], `m_Trigger_StartSpawn` empty; update `0x10237C10`) on its first update after a load, outside network games: the record counts when its map is the current one (`0x101BCD00`); with the player manager's other zombies (`+0x7C`, the "friends'" zombies: `Exec_AllowFriendZombies`, the profile's `allowFriendZombies`; offline on PC [I]); none → the spawner destroys itself. A zombie is a `Zombie_Actor` copy (`0x10236ED0`) in the dead survivor's body (his character kit is loaded with the state, streaming.md 4): the character kit's outfit manager of the DNA's family plus 3 when infected, plus 2 when not, its template's copy wearing the DNA's spawn data (`0x102BD4A0`: `0x1027B0D0(spawn, 0)`, then `0x10278FD0(0, body, infected ? 0 : 2, 0)`); infected, it walks; not infected (a fall), mode 2's stationary tuning (stance `0x12`, ragdoll, the cadaver kept) leaves a body on the floor with the loot; on spawn (`0x102373B0`) [../firearms.md](../firearms.md) 2.3 and [../zombie_types.md](../zombie_types.md) 10. `ScoreWhenDead` below `Mng_Score.reflx`'s `m_MinScoreToSpawnEvolvedZombi` (500) leaves it ordinary; 500–1999 calls `0x100960D0(1)` (evolved), and 2000 or higher calls `0x100993E0(1)` (super). The fake John Doe follows the stuck branch before these tests. `0x100967B0` reads the resulting live evolved flag for door breaking (the shipped `Zombie_Actor.reflx` coefficient is 2, against 1 for a super zombie). The tool's save round trips check both boundaries, health and that door rate.
- **John Doe**, the first game's "previous survivor", is the default profile's `lastZombie` (`fakePlayerZombie` 1, map 1, next to the bat's pickup): the stuck zombie's code with `A+0xE79` (100 health, type 1: so no finishing blow, `0x1009A930`), and his loot is taken without the loot screen: the body's callback (`0x10177B70`, loot types 2 and 9) on a fake player zombie calls `0x10097C80`: it gets the corpse puppet's `Shape_Manager` through `0x100717C0`, then `0x1027B7F0(8, 0)` hides body part 8 (the backpack in the shipped outfit tables); **item `0x214` (532, the bug-out bag: M01's objective 7)** and every item of his `m_itemsToLoot` move into the player's inventory (`0x100DC1E0`). The mirrored handover now hides that part before transferring the inventory. The player's pickup animation is a separate interaction path and is not established by this function. A real dead survivor's body gives the loot screen (type 9) [I].
- `Exec_RemoveAllPlayerZombies` (`0x102908A0`, M14's `SEQ_Mission_14`) removes them; `Test_IsLooting` (5) tests the loot screen.

### 4.1 The mission items lost (the bag) [V]

The quest items' application holds the mission items in its entries 15..17 (inventory.md 9.1; the save's
`questItemsState.missionItems`, `SM+0xBE0`, written at each add and remove, `0x101C00E0`). The death
(`0x101A03E0`, rule bit 0, after the zombie's record) calls the application's `0x10210D20(position, bit 5)`:
`0x101BD2C0` needs a map (`GF+0xA8`) and mission items whose first isn't −1; with the bit it appends a
**lost record** (`rabbids_save::QuestItemLost`, `0x4C23AD8F`, registration `0x101B6E10`: `items` the mission
items, `world` the map's `data::EnumRef`, `position` the death's (adjusted, 2), `id` the last record's + 1, 0
for the first) to `questItemsState.lostItems` (`SM+0xBF0`); without it they're gone. Either way the mission
items are emptied, the application's three entries lose their type, and the macro map marks its lost items'
place (`+0x7C0` = its current place, `0x10215910(1)`).

**The bag.** When the application gets ready in a map (`0x10210C10`, after the restore), `0x102119D0`
(outside multiplayer) takes the map's records (`0x101BB610`) and makes each a bag, item `0x204` (516), as a
drop makes a pickup (inventory.md 7.3, `0x100DECD0`): a ray from 1 m above the record's position straight
down 0.75 m, the copy laid where it meets the ground, count 1, its maximum the record's `id`; each mission
item goes into the bag's loot container once (vt+`0x54(type, 1)`). The bag is a copy: it's made again at each
load of the map while the record lasts.

**Taking it back.** The pickup's use gives `0x204` with its maximum to the inventory, which hands it to the
application (`0x10210870`): `0x101BCB10(id)` appends the record's items to the mission items and drops the
record; then the entries are restored from the save (`0x101BE550` → `0x102111E0`), the macro map's mark
cleared (`+0x7C0` 20) and the generic objective done (`0x102E68E0(1)`: the validation's sound, each active
mission's objective of generic type 1 validated, the mission's `+0x26` cleared and its other active
objectives started again).

**The generic objective.** At the missions' restore (`0x101BE270` → `0x102E7600`, from the mission manager's
init) the save's lost records (`0x101BCE00`) add a copy of `m_genericObjectives`' type-1 objective ("Get
Back Lost Mission Items") to the active mission that has an item objective (`m_type` 1) active or validated
(the last one, mission 0x12 only alone; else the first active mission), with the mission's index and its
place, set the mission's `m_HasGenericObjective_GetBackLostMissionItems` (`+0x26`: only the generic
objective's banners show) and start it; the reset (`0x102E6810`) takes it out again.

Not mirrored: the restore's placement bound (T162 (1): the DLL writes past 18 entries; here they are dropped). The bag's minimap marker and the missions' restore are mirrored. Check: `inventory_lost_items` (`tools/check_lost_items.py`: a mission item (0x1F9) given in the airlock, a death at
frame 123 keeps it in record 0 at (−11, −14.278, 60.913), which the death's save holds; after the rebirth the
banner "Recover previous survivor's mission items." at 601 and the bag (`PFB_Pick_Quest_LostMissionItems`, 1/0)
laid at the death's position; the player taken there picks it up at 1824: the record found, the item back, the
objective validated).

## 5. Survival mode and game over [V]

The PC game has it: the profile's `survivorMode` (`SM+0xAFE`, `0x101BD280`), `Test_IsSurvivorMode` (2 uses: the Nightmare's title and M10's death cinematic), the global `survivorHighScore`, `progressionMaskSurvival`, the difficulty's ×1.5 health and punches ([../zombies.md](../zombies.md) 3.1). In Survival the set-up's rule is `0x44`: no rebirth, the profile marked over and saved; the death screen's confirm posts `0x1B`: **the credits**, then (no `0x8000`) back to the main menu. A Survival profile with `gameover` can't be continued: the menu's slot update (`0x101A79A0`) tests the slot's `gameover` and asks the finished-game popup instead (below). A Survival game is started from the menu's slot page: slot 1 (the confirm `0x101A79A0`: `newGame(1)` and the Survival profile `0x101BE8F0`, `MainMenu::slotChosen`), driven by `survival_death_slot`.

### The Survival game over, end to end [V DLL, headless `survival_death_slot`]

1. **The death.** A lethal paf takes the health to 0; a zombie's lethal grab calls the bookkeeping at the *start* of its bite phases (`0x101A03E0(0, 1)`, §2), so the health the snapshot (`0x101C0020`) saved is still positive. Rule `0x44` has bit 0 clear: no rebirth state, no zombie record (bit 3 clear), the save request (bit 2). Bit 0 clear takes `0x101BFB60(1)`.
2. **`0x101BFB60(1)`** (the profile's `SaveManager`): `SM+0xAFC` (`gameover`) = 1; with the argument, `SM+0xBC4` (`PlayerStats.deaths`) + 1 **and `SM+0xB84` (`PlayerState.health`) = 0**. It does not touch the score (`SM+0xBC0`, `PlayerState.score.currentScore`; the death recap reads it before, `0x101A3D30`). `Exec_SaveAndGoToMainMenu` calls it with 0 (`gameover` only, [campaign.md](campaign.md) 4).
3. **The summary** (`0x101BF100`): `ProfileInfo.gameover` = `SM+0xAFC`, **`dead` = (`SM+0xB84` == 0)**, `easyMode`, `survivorMode`, play time, `score` = `SM+0xBC0`, `deaths` = `SM+0xBC4`. This is why the health write in step 2 exists: for a grab death the snapshot still held the living health, and the zero marks the survivor dead.
4. **The screen** (confirm after 3 s: `0x1019E870`, Survival → event `0x1B`; the credits state `0x1019E560`, which without `0x8000` goes back to the menu with `0x101A0760`): the profile is as the death left it; nothing marks it again.
5. **The slot** (`0x10008830` → mode `0x10009480(info)`: `gameover` false → 2, or 4 for Chicken; survivor mode and `dead` → **3**, survivor mode and alive → **4**; otherwise 3, or 5 for Chicken): slot 1's text is rank `0xA5` for mode 3, `0xA4` for mode 4, `0x10` otherwise; slot 0's `0xA3` for mode 3, `0xAF` for 4, `0xB0` for 5, `0xF` otherwise.

| Slot | Profile | Mode | Slot text | Choosing it |
|---|---|---|---|---|
| 0 | campaign in progress | 2 / 4 (Chicken) | `0xF` / `0xAF` | continue |
| 0 | campaign finished (`Exec_SaveAndGoToMainMenu`, or M17's death) | 3 / 5 (Chicken) | `0xA3` "NORMAL MODE / Game completed" / `0xB0` | popup `0x103` "This game has been completed. Do you want to delete the previous save and start a new game?", or `0x106` ("This game is over. …") when `dead`; no continue |
| 1 | Survival in progress | 2 | `0x10` | continue |
| 1 | **Survival over, survivor dead** (every Survival death) | **3** | `0xA5` "SURVIVAL MODE / You are dead" | popup `0x106` "This game is over. Do you want to delete the previous save and start a new game?"; no continue |
| 1 | Survival over with health left (nothing in the data produces it [I]) | 4 | `0xA4` "SURVIVAL MODE / Game completed" | popup `0x103` |

`0x101A79A0` picks the popup from the slot's flags: `gameover` present and set → `0x103`, or `0x106` when `dead` (`+5`); a present, not-over slot is read (`0x101BD290`) and continues; an empty slot starts a game. **The old port zeroed the score in `0x101BFB60(1)` instead of the health**, so a Survival death by a grab (health still positive in the snapshot) saved `dead` 0 and read "Game completed" with the `0x103` popup. Fixed (`SaveManager::gameOver`); `survival_death_slot` kills a Survival game with the subway's roamer's grab and reads the saved summary, the profile's health and the front end's slot 1 and popup. `check_death.py` still covers the paf death (health 0 already) and the credits.

Outside Survival a game ends the same way only in the post-credits M17 (rule 4: death there shows the end video and returns to the menu, [campaign.md](campaign.md) 4; the death's own bookkeeping already snapshotted, marked the profile over with `0x101BFB60(1)` and asked for the save, so `Exec_SaveAndGoToMainMenu` skips those three because `GF+0x14` is set. The sequencer that plays the video, `SEQ_Dialog_Death`, fires on `Test_PlayerHealthRatio` (`m_HealthRatio` 0, [scripts.md](scripts.md) 3, Methods registered late)) and through `Exec_GameOver` (no data uses it besides what the death already does).

`0x102D9470` builds the cinematic survivor on the placed `CinePj_Survivor`: it
first removes the modifiers an earlier preview inserted (vt+`0xAC`, `0x631100`:
the copies `0x631CF0` flags `0x10`), copies the third-person template's
skeleton (6), table (7) and `Shape_Manager` (`0x45`) to positions 0–2, and the
characters manager's sound bank object's sound kits of ID 0 and 1 (class
`0x16`, `0x102BCE30`) to 3 and 4, so the cinematic survivor speaks with the
survivor's voice; then `OBJ_ControlOldPosSet(1)` and vt+`0xB0` (`0x710CD0`: the object
initialised, `0x6306C0` then `0x632560` → `0x632250`, which among the rest puts it back in sector 0
and queues its change flags, so the flush places it again). The outfit set up next copies its
body parts from it (`0x6A0760`), each with the object's sectors (`0x63D960`), and a table's shape
object is never placed again (`0x63E1E0` skips `+0x18 & 0x200`): the parts stay in sector 0 and
are seen from anywhere. Without that reset, a survivor the bag cinematic had left at the shutter
(sector 6) took sector 6 into her parts, and the wake-up in the bed (sector 2) showed her head
only (`tools/check_rebirth_wake.py`). It hooks
`RenderControlChange_CB` (`0x102788D0` → `0x1027B090`) on its own AI modifier
for `0x17FFFF` and `0x16FFFF`, which the AI modifier runs when the object's
rendered state changes (vt+`0xA0`, `0x7030C0`): the linked head and accessory
take the object's applied and render bits (`0x10278EB0`), so the head follows
the cinematics' resurrect and destroy cues. The look comes from the DNA
(`0x1026E7C0`, `0x1027B0D0(data, 1)`, `0x10278FD0(0, object, 2, newCharacter)`,
`0x1027B930`), body part 1 is hidden (`0x1027B7F0(1,0)`), the backpack is shown
at the saved quest items' backpack size (`0x101BCCE0` → `0x10210B00` →
`0x102DCDC0`), the head hidden (`0x10278EB0(0,0)`) and `+0xF1` set (no channel
call queued, no rain). It does not call the manager's release (`0x1027AF40`),
which destroys that linked head. The host keeps the head and re-prepares the
`Shape_Manager` after `WOR_Reinit` clears its assignment, even if the object
pointer is the same. `check_survivor_look.py` verifies one hidden, linked
cinematic head at frame 120. The manager-reset guard is a host lifetime
adaptation [I, T120].

**The bag in cinematics (the bug-out bag).** `0x10288AD0`, every cinematic
refresh, ends outside multiplayer with the cinematic survivor's backpack
(`0x102DCDC0`): hidden (−1) while the current event has
`m_DisplayBackpackInCine` (`+0x30`) clear, else at the quest items' backpack
size (the DRC manager's `+0x284`, `0x10210AD0`). The quest items' slot update
(`0x10211BA0`) does the same when the held backpack changes, then the player's
own (`0x100E35F0`). M01's `CineEVT_RTC_SafeHouse_M01_BOB` (start test
`Test_IsItemInInventory` item 1, the Browning John Doe hands over) resurrects
`CinePj_Survivor` and `CineBackPack_SafeHouse_BOB.obj` at frame 0, animates the
survivor with `MC1_ACT_STD_PickBag.PC.trl` for 278 frames under
`CineCAM_RTC_SafeHouse_M01_BOB`'s camera track, then destroy-requests both.
With the cinematic survivor deleted by the first survival's frame 199 (above),
only the bag object was left: the reported floating bag.

## 6. The survivor's name and profession [V; I where marked]

The player manager (`Mng_Player.obj`, `_kit_fixe`; registration `0x102DE340`): `m_NameDatabase` (`+0x8C`, 29 entries: a body variation name, gender, job, `m_CanBeReUsed`, the spawn data's tables: family, template, shape, head, skin set and colour, body materials and colours, the job's text ids in a `.txd` (88)), `m_cFemaleFirstNameTab` / `m_cMaleFirstNameTab` / `m_cLastNameTab` (100 each), `m_YoungAgeMin` 24 (and the class's defaults for the rest), `m_PlayerProfileDefaultName` "Unnamed Player", `m_KeyRebirthCinePlayerModel` (`CinePj_Survivor.obj`).

- **The next survivor** (`0x102D8FB0`): the database entry after the dead survivor's (`(index + 1) % 29`), skipping entries already used unless reusable (the first three aren't: the casual male, the casual female and the policeman, `m_CanBeReUsed` 0; every later entry is 1); marked used; the body drawn from the entry's tables, one draw of the gamecode's generator `DAT_1035C010` per table (`0x1026E3A0`), and a last draw `% 3` [I: the voice of three]. So the survivors follow the database's order: a casual man, a casual woman, a policeman, a trader, an unemployed woman, a soldier… [V data order]. The first survivor is entry 0: it is the only entry the data ships with `m_HasBeenUsed` 1 [V data]. **The first three always look the same** [V data]: each of their spawn tables holds a single choice (the casual man: family 12, template 1, shape 18, head 10518, skin colour 11; the casual woman: family 12, template 2, shape 19, head 10519, skin set 25, skin colour 13; the policeman: family 26, template 1, shape 0, head 3, skin set 11, skin colour 13), so the generator's draws can only pick that one, whatever its seed. From the fourth on the tables hold several choices or are empty (the family's whole range: the trader's five heads, the unemployed woman's empty tables, the soldier's five heads), and the looks vary. The name and age draws are traced below. See the identity audit for the host's consecutive-life and continue checks.
- **The name, the age and the job** (`rabbids::CharacterIdInfos`, `0x1026EAE0`: `m_FirstName` +0, `m_LastName` +4, `m_Job` +8, `m_Age` +0xC, `m_IsWoman` +0x10) are drawn by `0x102DA4C0`, which the player manager's start (`0x102DD1E0`) runs after the preview (`0x102D9470`) only while `newCharacter` is set: `m_IsWoman` from the spawn template (1 and 3 a man, 2 and 4 a woman), then four draws of the gamecode's generator (`DAT_1035C010`): the first name modulo the gendered table's size (100), the last name modulo 100, the job modulo the entry's `m_cJobTabIdInTxd` size (else `m_cJobTab`'s; no draw with neither), and the age, `r % |max − min| + min`, from `m_OldAgeMin`..`m_OldAgeMax` (45, 60) when the entry's `m_SpawnData.m_Age` is 1, else `m_YoungAgeMin`..`m_YoungAgeMax` (24, 35). `0x101BFCC0` writes them to the DNA with the name index and clears `newCharacter`. The getters: the name `0x102DA810` (the profile name, else the first name, a space and the surname; "Unknown" past a table), the age `0x102DA650` (`%d`), the job `0x102DA720` (the entry's `m_cJobTabIdInTxd[m_Job]` text in `Mng_Player`'s own text file 1 [I: `JobList.txd`, the second file of its list], else `m_cJobTab[m_Job]`, else `m_cJob`; "Unknown" past the database). The Prepper pad's character page shows them too (`rabbids::APPCharacterID`, `setCharacterIDEvent` to FIRe's GamePad player 2); `Exec_IntroducePlayerCharacterName` (`0x10020BB0`, a subtitle) has no data use.
- **The survivor's introduction** at the wake-up's frame 50: `Exec_DisplayRebirthMessage` (`0x1001B5E0` → `0x1001F7A0`, `{m_Display, m_Time}`; every shipped cue is `{1, 12.0}`: the wake-ups after a death, the continue's, the first survival's, the church's and the three shelters') writes the HUD's (the game manager's `+0x508`) state `+0x1C` (1, or 0 to hide) and duration `+0x28`. The HUD's update (`0x10130020`) in state 1 calls `0x1012FD00(1)` every frame and counts the time (`+0x24`, 0 on the first frame) until it passes the duration; state 0 sends `dps_rebirth_message` to frame 45 (its `OFF` label) and returns to −1. `0x1012FD00` needs a local player with an actor (`0x102DB610`) and sends `SetRebirthLogEvent` to FIRe's player 4 (`HUD.feu`) with seven strings: the slot's survivor name, the menu bank's text 7/`0x26`, the age, 7/`0x27`, the job, 7/`0x28` and the slot's alive time (`+0x448`, truncated, `%02d:%02d:%02d`); its first call shows the element (`0x10098A80(1)`) and sends it to frame 2 (`ON`). `HUD.feu`'s `MessageRebirth` draws only the name, the job and the time; the age and the labels are sent but not shown [V data]. The alive time is the new survivor's own: at the actor's spawn `0x101BE380` restores the play time, the kills and the score from the player state, which the rebirth state replaced (it has no play time), so the clock restarts from zero; the health is restored only without a new character. The continue's and the first survival's events hide the HUD (`m_HideHUD`; `0x10288AD0` limits FIRe to players 6 and 9 while one plays), so their message appears when the event ends, within its 12 s [I]. A headless death sends `SetRebirthLogEvent("Laila STEVENS", …, "33", …, "Design Engineer", …, "00:00:10")` at the wake-up's frame 50; the first survivor is Oliver SMITH, a student. The host reads the slot's copy, the same record used by the Prepper Pad's identity card and the death recap.
- The survivor's voice: one of three kits for the selected gender, drawn at the first load when the save has none (streaming.md 4). The loading request names the voice kit after the character kit, and the kit's `rabbids::SoundBankObject` (`PC_SoundBank_<voice>.obj`) gives the characters manager its sound kits at its init (`0x102BDD50` → `+0xF4`), which the puppets copy (`0x102BC930`): the new survivor speaks with her own kit (the casual woman `_kit_PC_SoundBank_Female_01`, `ONO_*_SRVW1`) [I: the tools take in the kits' bank objects only, deviations.md T10].

### Active identity and survivor order audit

`0x101BE380 → 0x101BE800` copies the profile's DNA into the live slot at `+0x3D0`. Both death recaps (`0x1019EB40 → 0x102DA810` and `0x1019E870 → 0x100241D0 → 0x102DA810`), the rebirth HUD (`0x1012FD00`) and the Pad identity card (`0x1021D4E0`) read that copy. The crouch-area bite can replace the profile first (`0x100A4217 → 0x101A03E0 → 0x101BB790`). Lethal ordinary grabs also enter bookkeeping from `0x100A1BD0` or `0x100A20A0` when there is no counter or its window ends. The death-screen call is guarded once that has happened. In the Subway fixture the old host displayed a woman on both recap panels while the casual male was dying. The player slot now owns its DNA until it is replaced, and both recaps name the dying survivor. That fixture now correctly takes the nonlethal push-off after the `0x100A3C50` correction (zombies.md 4.4); the active-DNA ownership remains the same. Ordinary grab and survivor-sequence checks cover death/rebirth identity.

The replacement guard in `0x101BB790`, the 29-entry selection in `0x102D8FB0` and the used flags copied by `0x101BFD30 → 0x102DC8F0` explain legitimate skips. Shipped entries 0–2 are the only non-reusable entries. A fresh campaign starts with entry 0 marked used, then advances to 1 and 2. After the list wraps, all three can be skipped once marked used. `tools/check_survivor_sequence.py` checks the first six consecutive lives and all five previous survivors. A separate scratch fixture moves the cursor to the last entry while retaining the used flags from those six lives. Continue and the next death select entry 3. The look and death checks exercise a fresh-process continue, skin and voice selection, and the new life's inventory. An unexpected skip before wrap was not reproduced.

`0x100DD790` calls the weapon's vt+`0x15C`, which resolves to the empty `0x101FFEF0` in the base, hand-to-hand and disposable vtables. Weapon removal follows authored signal 1012 in `0x10071D10 → 0x100E5A40(-1)`. The shipped `FPS_DTH_W00_Hit.PC.trl` (`0A10443F`) emits it from the start and the armed grab entry `FPS_GRBD_W01_STD_Enter.PC.trl` (`97D024B1`) emits it at 0.2 s.

### The used flags across a new game [V DLL, corrected by retail]

The next survivor (`0x102D8FB0`) reads the player manager's flags (`m_NameDatabase[i].m_HasBeenUsed`, byte `+0xDD` of each `0x148` row). They are written there (`0x102D8FB0`), copied to the save's `playerManager.characters` (`0x101BFD30` -> `0x102DC8F0`) and restored from it at each manager reinit (`0x102DD2B0` -> `0x101BE360` -> `0x102DC840`: the smaller of the two counts). No other function in the player-manager, save-manager or game-flow ranges writes them. A new game (`0x101BB750` -> `0x101BB160`) copies the shipped default profile, whose `characters` list is empty, so nothing is restored and the flags stay what the process left them (the manager is a kit object, loaded at the boot). After an earlier campaign in the same process (Continue a save at survivor 1, quit, delete the slot, new game) the Nightmare death skips entry 1 and wakes the player as entry 2, the police officer (the live report of 2026-11-18, known-bugs.md #262). `new_game_survivor` plays both (a clean process: entry 1). Here a new game resets the flags to the data's (deviations.md 19), so the second case also gives entry 1. A first run, a Continue (the save's list is restored) and a death in the Safe House are unaffected.

**Retail check 2026-11-23.** The reading above (the flags stay what the process left them across a new game) predicted that, after Continue, quit and delete the slot, a new game's Nightmare death gives the police officer. The maintainer played exactly that in the retail game and woke up as the casual woman: retail does not leak the flags. The mechanism in the exe is not traced (the `Mng_Player` kit object may be reloaded when the slot is deleted or a new game starts); the port resets the flags in `SaveManager::newGame` ([deviations.md](../../deviations.md) 19), which gives the retail result. Known-bugs.md #262 is withdrawn.

### Nightmare death route [V DLL/data]

The life-end parent enters at `0x1019E860` by setting GameFlow flag 8. The shipped
`SEQ_SpawnsEvent_LD` tests `Test_GameflowOutro` (`0x1002E340` → `0x10030C20`, that flag,
no inversion) and `Test_IsSurvivorMode` (`0x1002E550` → `0x10031200`, inverted by
`m_invertTest`). Outside Survival it activates `CineEvt_TITRE`; that event's ending
activates `GPE_DoorSAS_Loading`'s AI, which loads the Safe House in mode 6. M00's
MapOverwriter selects rule 2 (`0xA3`), so death replaces the survivor without a recap
confirmation. The rule setter itself ignores changes in Survival (`0x101A0BA0`).
These two tests and the parent entry were missing. `nightmare_death` checks the real
title/airlock/wake-up route, the unlit room omni, and Survival's separate game-over path.

### John Doe returning after M02: reproduction check

Not reproduced in `john_doe_persistence`: a real lethal PAF, corpse loot, an M02 Supermarket area round trip, a bed save and a fresh-process continue keep him absent. `BunnyActor::playerZombieKilled` (`0x10098600`, called by death `0x10095D50`) clears the last-zombie record through `0x101BDE40`; `PlayerZombieSpawner` (`0x10237C10`) then finds no matching map through `0x101BCD00`. The check inspects the saved zero map and empty corpse inventory. The live report remains open: retain a save before the return if he appears again; this fixture accelerates the kill and area changes, rather than replaying every M02 objective.

### Uninfected former-survivor retirement [V DLL]

Death `0x10095D50` skips retirement for an already-dead stance (`+0xE8A`). Instead,
loot-open `0x10177D70` and loot-close `0x10177610` call `0x10099060`: former survivor
`+0xE7A` and dead stance `+0xE8A` enter the one-shot `0x10098600`. Damage callbacks
`0x10097F00` (vt+0x164) and `0x100974E0` (vt+0x168) use the same guards. Actor
`0x10253210` calls vt+0x168 with the largest PAF damage after a nonempty dispatch batch.

`0x101BDE40` clears the cached and persisted last-zombie map, position, inventory,
score and zombified-player location. It does not empty the live loot container:
opening the screen retires the record before any item is taken. Mode-2 spawning
`0x10236ED0` sets `keepCadaver`, so retirement does not force the visible body to
disappear on a new timeout. With the saved map cleared, `0x101BCD00` prevents another
spawn on area return or continue.

These search and damage calls were missing. Before the fix, a real loot drag emptied
the container, but an area round trip recreated the body with its medkit; the next
save still held the old map and inventory. The maintainer's copied Tower record has the
same uninfected-body condition. `survivor_corpse_retirement` checks looting, area
return, bed save and fresh-process continue, plus an untouched-body control and
damage retirement. The separate infected-kill `john_doe_persistence` check remains
unchanged.

**Airborne fatal-fall fallback [V]:** controller `0x100ED9B0` tests the authored minimum drop and the fall-damage curve against health, then `0x100ED710` calls bookkeeping `(2, 0)` directly before behavior `0x29`. It never posts the normal death-screen event: the live actor keeps falling with action 10 while its saved state already belongs to the next survivor. This is not a world-Z kill plane. The zombie actor (`0x10094AC0` → `0x10253210`), controller (`0x100B2E20`), and enemy manager (`0x10292D70`) have no equivalent fatal-height bookkeeping branch in the audited paths; their existing behavior `0x15` (`0x10091670` / `0x100917D0`) supplies the airborne pose and rights it, with landing handled by `0x10261630`. No zombie kill plane is added. `fatal_fall` covers the player fallback; `zombie_high_fall` covers zombie airborne/landing recovery.
