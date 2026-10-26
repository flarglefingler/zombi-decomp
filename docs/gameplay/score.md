# The survivor's score

What the current survivor's score counts and when it goes up: the score manager's events, the kills' credit (the score, the kill count and the weapon kills that feed the weapon skills), and the parts of the same code that only go to the platform or the telemetry. The identity card ([character_id.md](character_id.md)) and the death's recap ([flow/death.md](flow/death.md) 3) show the score; the death's record keeps it as the former survivor's `ScoreWhenDead`, which decides whether that zombie comes back evolved or super ([flow/death.md](flow/death.md), the spawn). Conventions as [flow.md](flow.md): [V] read in the DLL, [I] inferred.

## 1. The events

`rabbids::ScoreManager` (the AI manager's `+0x64`, `0x10024280`; `Mng_Score.reflx`) holds `m_ScoreIncreasePerEvents` (`+0x30`, nine `u32`s). The game manual's MY ID CARD page lists the same nine in the same order [V data, run]:

| Event | Increase | What it is | Who awards it |
|---|---|---|---|
| 0 | 100 | an objective | no caller in the DLL: an objective's reward is its own points (§4) |
| 1 | 10 | an infected killed | the kills' credit (§2) |
| 2 | 50 | a special one killed (`0x10054120`: explosive, jammer, armoured, spitter, screamer, super; not the evolved, [zombie_types.md](zombie_types.md)) | the kills' credit |
| 3 | 150 | a manhole opened | a shortcut discovered (`0x101B38D0`), each active player |
| 4 | 150 | a CCTV junction box hacked | the scanner's analysis of a type `0xD` target (`0x101DBA40`), player 0 |
| 5 | 50 | a weapon upgrade found | the inventory's add of a weapon perk (`0x1C3`..`0x1C8`, `0x101F31E0`) |
| 6 | 100 | new gear | the inventory's add of a quest item that the quest items' add took (`0x10210870` true) and of a gear type (`0x101FFDE0`: `0x1F8`, `0x1FB`, `0x1FF`, `0x200`, `0x208`, `0x209`, `0x20A`, `0x20B`, `0x214`..`0x216`, `0x218`) |
| 7 | 50 | a playable character become infected killed (the zombie's `+0xE7A`: a former survivor's zombie, John Doe included) | the kills' credit |
| 8 | 50 | a weapon skill's level gained | the weapon kills' add (§3) |

**The award** (`0x102A80E0(player, event)`) [V]: `0x101BB530` (its result unused); the players list's game player of that index (`0x102DBCF0`: its slot `+0x10C8` + 8 × index) gets its score (`0x1019A170`, `+0x458`) plus the event's increase (`+0x30` + 4 × event), set (`0x1019A8D0`); then `0x102A81E0` with the new score, the platform's (§5). The DLL bounds neither the event nor the game player [I: here an event past the nine or no game player does nothing].

Of the gear types, the backpacks (`0x214`..`0x216`) and `0x209` never score: `0x10210870` returns false for them (the backpack's branch returns after `0x10211450`, [inventory.md](inventory.md) 9.1). The perk's award is outside the versus modes, whatever the add placed; the gear's needs the survivor not naked (the quest items' path). With the rebirth loadout's start, the Prepper pad (`0x208`) given scores 100 at once: the identity card's best score after the first survivor's death is 100 (`character_id_card`).

## 2. The kills' credit

Three places credit a kill to its player:

- **The hit** (the end of `rabbids::zd_BehaviourHit`'s apply, `0x1025FDE0`) [V]: after the damage done (vt+`0x164`), with the attacker a player's playable actor (the sender's vt+`0xAC`), a kill (`+0x81`), the owner a zombie (`0x10049490`: its object's `rabbids::BunnyActor`), outside the versus modes (the game flags' bit 6, taken as 0, T18) and the attacker's game player (`+0x328`): the score's event 7 for a former survivor's zombie, else 2 for a special one, else 1 (`0x10024280` → `0x102A80E0` with the game player's `+0x1C`); the paf's weapon type (`+0x48`) its handling category (`0x10009250` → `0x10059710`, [firearms.md](firearms.md) 12) a kill more (`0x1019AB40`, §3); the game player's kills (`+0x450`) one more.
- **The kill paf** (`0x80000`, the dispatch `0x10255510`) [V]: an actor killed outright and taken away; with health left (`0 < +0x1B4`) and a sender with a playable actor (vt+`0xAC`): event 1 (never 2 or 7), the weapon kills (the paf's weapon type, `+0x28`, its category unless −1) and the kill count as the hit's; no versus test.
- **The grab's thrown-off kill** (`0x100A3440`, the bite) [V]: a struggle won kills the grabber; with the player alive (`+0x1B4`) and its game player: events 7 / 2 / 1 as the hit's and the kill count, no weapon kill, no versus test. [I] The struggle's press isn't mirrored yet ([zombies.md](zombies.md), the grab), so this credit is not reached.

## 3. The weapon kills and the level gained

`0x1019AB40(category, n)` [V]: (`0x101BB530`, unused) the level before (`0x10289C40` on the category's kills, [weapon_level.md](weapon_level.md)), the category's kills (`+category × 4`) `n` more, the level after; for each level gained the score's event 8 (`0x102A80E0` with `+0x1C`). The DLL doesn't bound the category; its callers pass 0..5 (`0x10059710`'s −1, a type without a category, is tested by the hit before). The cricket bat (weapon type 6) has no category: its kills score but add no weapon kill. The HUD's notices of the weapon level ("almost", the level gained and its loot log line) follow the kills ([weapon_level.md](weapon_level.md)).

## 4. Not wired yet

The award exists; these callers don't call it yet [I, each noted at its site]:

- the shortcut's discovery (`0x101B38D0`, `rabbids/managers/game_manager_shortcuts.cpp`): event 3 for each active player (`0x102DBCF0`, the slot's `+0x10C8` set);
- the scanner's analysis (`0x101DBA40`, `rabbids/drc/app_aim_scan.cpp`): for a scanned target of type `0xD` when `0x101E0570` passes, after its sound (`OBJ_MDFGet(…, 0x16)`, `SND_Play`) and with the players list: event 4 for player 0 when it has a game player (`0x10024240(0)`) (and the platform's award `0xF`, §5);
- **an objective's reward** (`0x102A8160(player, points)`: the same award with the points given instead of an event's): the mission manager's validation (`0x102E71B0`, "Objective reward") gives each active player the objective's own points (`+0x34` of its record), `rabbids/missions/mission_manager.cpp`; and the script's `Exec_AddSurvivorScorePoints` (`0x1001F420`) its argument to player 0.

## 5. Achievements and external services

The saved achievement mask is mirrored by `rabbids::AchievementManager` (`0x102B1770`): the kills’ 50, 100 and 200 thresholds (`0x102B13D0`), special weapon kills and qualifying head hits (`0x1025FDE0`, `0x10255510`), CCTV scan (`0x101DBA40`) and score threshold (`0x102A81E0`). A qualifying head hit awards index 3 without a fatal-hit test (known-bugs #214). The other producers and snapshot/restore calls are listed in [flow/saves.md](flow/saves.md), Save operations and achievement producers.

The external platform and telemetry parts remain separate (T128):

- award delivery through `g_award_ManagerInterface` (`0x464D00` → `0x462F30`, Steam/UbiServices); the DLL updates its saved mask regardless of delivery success;
- `0x102A81E0`’s players-list `+0x1020` UbiServices action (`0x102DCA50(1)`);
- **`rabbids::TrackingGlobalManager`** (`DAT_10395FF4`): `0x102E1280(kind, …)` counts telemetry events; it is not an AI director and gameplay does not read it;
- `0x10272340` and `0x1019F8A0(7)`, which do nothing.

## 6. In the engine

`rabbids/managers/score_manager.{h,cpp}` (`ScoreManager::award`, `instance`), `rabbids/player/player_manager.{h,cpp}` (`zd_Player::weaponXpAdd`), the credits in `rabbids/behaviours/behaviour_hit.cpp`, `rabbids/entity/actor_damage.cpp` (the kill paf) and `rabbids/behaviours/bunny/behaviour_grab.cpp`; the gear's and the perk's in `rabbids/drc/app_inventory_add.cpp`. `ZOMBI --headless --score` prints the game player 0's score, kills, deaths and six weapon kills whenever one changes ([../engine.md](../engine.md)).

`kill_credit` (`tools/check_kill_credit.py`) in the subway: new gear (the lock pick kit, 100) and a perk (50); four handgun kills: 10, 10, 10, then John Doe's 50 with the handgun's level 1's 50, the handgun's kills 1..4, the weapon level's "almost" after the third and the level gained with "LEVEL UP! Level 1" after the fourth; then a bat's kill (10, no weapon kill) and a kill paf's (10, a handgun kill).
