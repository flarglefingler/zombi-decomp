# The game flow: level states, streaming and area changes

Part 3 of [../flow.md](../flow.md) (conventions there). Which level state is loaded when, the rooms streamed in behind doors (slots 1–7), the airlocks, lifts and shortcuts that change area, and what each load keeps and drops. The doors' side is [../../gpe/doors.md](../../gpe/doors.md) 11.3 and stage 5; the `.wog` format [../../formats/world.md](../../formats/world.md), World groups; the states per area [../../levels.md](../../levels.md).

## 1. Level states and slots [V]

A level state is a `.wog`: worlds and nested groups, each with a slot (`role >> 2`). Slot 0 is what a load creates; slots 1–7 name the rest of the area (the rooms behind doors, the airlocks), which another state of the same area has in its slot 0. 669 states: 323 mission states, 169 revisit states, the areas' Topo groups, the Common groups, kits and cinematics ([campaign.md](campaign.md) 3). Inside one area every state names all of the area's groups across its slots, so moving between them unloads nothing; the slots differ only in what's created now.

Examples [V data]: `M00_Nightmare` 45 worlds in slot 0 only; `M01M02_SafeHouseRoomSASS` 52 in slot 0 (the room, `SafeHouse_Common`, M01a's LD and its cinematics, the CCTV monitors), then the subway (slot 1, 5 worlds) and its three airlocks (slots 2–4); `M02_SupermarketSAS1` 47 in slot 0 (the airlock and the market's Common and mission worlds), the street (1), the supermarket's inside (2), its back room (3), the other two airlocks (4, 5).

## 2. Which state: `rabbids::KeyByMission` [V]

Every object that loads a state carries a table of {`m_FromMission`, `m_FromObjective`, `m_Key`} (`rabbids::KeyByMission::Entry`). The pick (`0x101B1B70`, through `0x101B1F40`) takes **the last entry whose mission and objective are active or done** (objective 0: the mission alone [I]), entry 0 when there's no mission manager; the data's order decides, not the mission numbers. So the data lists an area's states in mission order and the current progression selects one: `AI_DL_SafehouseRoomtoSafehouseSUB` has 9 entries (mission 1 → `M01M02_SafeHouseRoomToSUB`, mission 2 objective 5 → `REVISIT_…`, 2/12 → `M03M04_…`, 4/4 → `REVISIT_…`, 18/2 → `M09_…`, 9/3 → `REVISIT_…`, 10/14 → `M11_…`, 14/2 → `M15_…`, 16 → `M16_…`). The tables [V data]:

| Owner | Tables | Entries | What it loads |
|---|---|---|---|
| `rabbids::DynLoading` (`m_TargetMapByMission`) | 93 | 465 | the next state of the same area (3) |
| `rabbids::SynchroLoading` (`m_TargetMapByMission`, with `m_TargetMapId`) | 21 | 92 | another area's airlock state (4) |
| `rabbids::GameManager` ("GameManager shortcut list") | 1 | 46 | a shortcut's destination (4) |
| `rabbids::InteractiveBed` (`m_ResumeWogByMission`) | 4 | 25 | the state a save made there resumes (saves.md 1) |
| `rabbids::LoadingManager` (`m_RebirthWogByMission`), a `MapOverwriter`'s, `Exec_SetSpecificRebirthRule`'s | 1 + 3 | 9 + | the rebirth's Safe House state (death.md 3) |

4 entries name no file (`?`): the Safe House airlock exits' mission-16 entries; M16's sequences switch those exits' loading off (`SEQ_DesactivatePorte_SAS1`: the door's second AI modifier, the `SynchroLoading`, off; the door itself on) so that leaving plays the Prepper's ending instead ([campaign.md](campaign.md) 4) [V data]. An object with no entry for the current progression does nothing (`SynchroLoading` switches itself off, `0x101B46E0`).

## 3. Streaming inside an area: `rabbids::DynLoading` [V, [../../gpe/doors.md](../../gpe/doors.md) stage 5]

The 93 `AI_DL_*` objects (`0x101B13F0`): when their trigger fires (92 `Test_PivotInBV` on player 0 against their own zone, 55 on entering, 37 while inside), they ask the loading manager for their picked state (`0x101B2310(key, 3, 1)`); with a target, they wait while it loads and drop it once another state takes over. The loading manager (`U+0x58`, `0x101B2100` every frame) hands the request to the exe (`loading::Interface` vt+`0x10`, `0x6E42D0`): the state's slot-0 worlds loaded by the loading thread **keeping the current ones**; at the commit (`0x60DE30`) the worlds the new state's tree doesn't name in any slot are unloaded (`0x610FD0`), the new ones added with their sectors, their objects initialised 5 ms a frame (`0x60D9F0`). Play goes on meanwhile: the game flow isn't involved. The doors that name the object (`m_DynLoadingObject`, 52) wait in WaitLoading, with the HUD's loading text, until it's loaded, then open; they close once another state has taken over (`0x10154910`). While idle the loader prefetches slots 1–7 (files only).

Scripts also drive them: `Test_IsLoaded` (3), `Test_IsLoading` (1), `Exec_Load`; and the sequences switch them on (M02 makes the Safe House's room-to-subway one live) or keep doors shut until a load is over (the Safe House shutters' "CheckLoadingOverToOpenShutter").

## 4. Changing area [V]

An area change goes through the game flow's loading screen (event 9: [campaign.md](campaign.md) 2, states `0xD`–`0xF`, then the set-up `0x10` and the start `0x13`):

- **Airlock exits and lifts** (`rabbids::SynchroLoading`, hash `0x252D3313`, registration `0x101B4910`; 21: the `GPE_DoorSAS_Loading*` exits of the airlock rooms, `GPE_LiftCallSwitch` the Palace lift, the Nightmare's door): its `m_TriggerTest` (`Test_DoorIsOpened` on its door, `Test_SubSeqOver` on the lift's timer sequence, `Test_AlwaysTrue` in the Nightmare) fires, a fade (`GPE_DoorSAS_SEQfade`), then `0x101B46E0`: the picked state; the save's snapshot (`0x101C0020`) unless a life has ended; `0x101A0C00(state, m_TargetMapId, 5 or 6 with m_NoEllipseCine, post)`. The loading cinematic (`m_LoadingCine`) plays during the load [I: which mode skips it].
- **Shortcuts** (`rabbids::ShortcutLoading`, 10 manholes, `GPE_ShortcutManhole`: an interaction (2.5 m, 30°, the third-person camera `CineCam_manhole`), a text to unlock and one to travel, `m_ShortcutId`, the closed and activated visuals): unlocked once, then usable (the profile's `shortcuts.unlockedShortcuts` keeps it) [I: from which side; the unlock's code isn't traced]; travelling (`0x10217C30`) takes the game manager's shortcut list's pick, the snapshot, and `0x101A0C00(…, mode 3)`; `Test_PlayerComeFromShortcut` (4) tests it on arrival; `Exec_ShortcutLoadingLocking` (18) locks them per mission.
- **The rebirth, a continue, `Exec_ReloadWorldBeforeDying`** load the same way (saves.md 4, death.md 3).

**What a change keeps**: the new state's request (`0x101B2310(key, 3, 1)`) keeps the current worlds while loading, and the commit drops every world the new state doesn't name: the previous area, its kits and its cinematics. The loading state adds to the request (`0x1019DB90`) the session's kits: the player character's (enum `0xC` of `38D018F8`), the survivor's voice kit (`CharactersCyclingManager`'s `m_CharacterMaleSoundBankWogs`, one of three drawn at the first load when the save has none: `0x101BE880(rand % 3)`), the dead survivor's zombie's character kit (`0x101BCD00`), and a manager's list (`DAT_1038D7B4 +0x98`) [I: which]. Going back to the front end requests `_kit_outgame.wog` with mode 1, which drops the session (state `0x1E`).

**Player sound-bank dependency for the game-flow port** [V DLL + data]: load the selected `_kit_PC_SoundBank_Male/Female_01..03` world before the player puppet is constructed, and let its `SoundBankObject` set `CharactersCyclingManager+0xF4`. `0x102BC930` copies that object's sound-kit IDs 0 and 1 onto the survivor copy, then `0x10039B30` binds them as effects rank 0 and voice rank 1. Every selectable voice world supplies the same rank-0 `Pc_SoundBank_Commun.skm` banks (`PC_Gen_Sfx.snk`, `PC_Weapon.snk`); the character world supplies no competing sound kit on the survivor template. The tools currently load `PC_SoundBank_Male_01.obj` directly as the session stand-in ([deviations.md](../../deviations.md) T10), so their rank-0 item mapping already matches a loaded retail session. See [player.md](../../player.md#sounds).

## 5. A state's map, its player start and its overrides [V data]

- **`rabbids::MapOverwriter`** (74, a world's own AI modifier in its `.mdf`, not an object): the world's map id (`m_MapId`: 1 Safe House, 2 Buckingham front, 3 Nursery, 4 Gas station, 5 Brick Lane market, 6 Church, 7 Ravens Flat, 8 Buckingham bunker, 9 Palace, 10 Tower), `m_MapType`, `m_priority` (the highest of the loaded ones wins [I]), the level manager's struct (`m_Spawns_Player`), the enemy and achievement managers' structs, `m_WeatherManager_State`, the rebirth's overrides (`m_RebirthMapId`, `m_RebirthWogByMission`, `m_RebirthRule`: none set in the campaign's worlds, death.md 2), `m_Mission_Forced2`, and a `m_FakeSave` with `m_HasFakeSave` (a developer's start profile per mission world, unread, [../firearms.md](../firearms.md) 2.3). The map id becomes `GF+0xA8` and keys the save's per-map record (saves.md 3).
- **`rabbids::MapOverwriter_PlayerStart`** (36: every airlock's, room's and shelter's `_LD` world): `m_PlayerStart`, the object the start state (`0x1019D320`) places the player at (`Player_Start_LD`, `ES_SAS_*`, `Player_Start_Shelter`…). The engine's `--play` stands in with the first `Player_Start_LD` it finds ([../../player.md](../../player.md), open questions, 1).
- **`rabbids::CheckPoint`** (140, in the revisit and some mission worlds): a zone; the player entering it makes it the level manager's current checkpoint (`0x10286F70`, the manager's `+0x94`). What reads it isn't traced [I: `Exec_ReloadWorldBeforeDying`'s restart point].
- **`rabbids::Section_LD`** (62): `Test_Section_LD_PathChosen`, a path choice (M10's maze [I]).

## 6. In the engine

Nothing of this exists yet: `zd_viewer --wog` loads a state's slot 0 (and `--all-slots` everything) once at start, and the player spawns at the first `Player_Start_LD`. [../../gpe/doors.md](../../gpe/doors.md) stage 5 is the plan for the streaming inside an area (the run-time world set, `loading::Interface`, `DynLoading`, the door's gates); this spec adds the game flow's loading screen for the area changes, the `KeyByMission` pick with the mission manager, `SynchroLoading`, `ShortcutLoading` and the map's overrides (plan.md 2, packages 1, 3, 4 and 5).
