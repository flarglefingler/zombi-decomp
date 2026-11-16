#!/usr/bin/env python3
"""The facelift's target map: where every file of engine/src goes (docs/after-finishing/target-structure.md).

The map is the committed CSV (docs/after-finishing/target-structure.csv). It was generated from the tree as it was
before wave 2 and reviewed on 2026-11-16 (target-structure.md, "Map review"); since then it is edited by hand and the
generator below (`csv`, `check`, `counts`, `areas`, `tree`, `small`, `modules`, `behaviours`) no longer runs: it reads
the lowercase folders `lyn rabbids host` that wave 2c renamed. What runs on the committed map:

    tools/cleanup_target_map.py moves LEVEL [--csv CSV] [--ledger FILE]
                                                    wave 2c: the file-level moves of one level, `old,new` lines for
                                                    `cleanup_move.py --moves-file`: LEVEL is `top` (the five top folders
                                                    take their PascalCase names), `dirs` (every file into its final folder,
                                                    its own file name kept), `files` (the `move` rows take their final
                                                    file names) or `relocate` (the files the 2026-11-16 review moved to
                                                    another folder or renamed after wave 2c: the pairs of the relocations
                                                    file, to be applied first in wave 4). `--ledger` names the moves made so
                                                    far, so a file is found where an earlier level left it
    tools/cleanup_target_map.py verify LEVEL [--csv CSV] [--relocations FILE|none]
                                                    the tree is what LEVEL says (exit 1 on a difference); files that the
                                                    relocations file still lists are expected at their `tree_path`
    tools/cleanup_target_map.py lint [--csv CSV]    the map's rules (exit 1 on an error): every target name PascalCase (an
                                                    underscore only in a class the gamecode registers), at most 8 source
                                                    stems per merged file, no target over 1,250 lines unless its row says
                                                    "documented giant", no case-insensitive collision, every `merge-into`
                                                    group numbered
    tools/cleanup_target_map.py report [--csv CSV]  files in and out, median and largest file per family, as markdown

Rows: `move` is a file that is, or will be after the relocation, named after its class (only its path changes);
`merge-into` is one of several files that become `new_path` (`merge_group` names the target, the note `merge K/N` is
its place in the merged file); `split` is a part of a file that becomes several (a part with the file's own final name
is a `move`, the new parts are `split`). The relocations file lists `tree_path,step0_path` for every file whose folder
or name changed after the map was last applied; wave 4 begins by applying it (`moves relocate`) and then empties it.
"""
import csv
import os
import re
import subprocess
import sys
from collections import OrderedDict, defaultdict

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = "engine/src"

# --------------------------------------------------------------------------------------------------
# 1. Module table: old folder under lyn/, new folder, LyN tag, original name evidence, note
# --------------------------------------------------------------------------------------------------
# (old, new, tag, original, note)
MODULES = [
    ("act", "Actions", "ACT", "`ACT_*` (JD4: 314 functions, `ACT_node_action.cpp`); engine object type `ViD_ENGTYPE_ACTions`",
     "action kits (.ack), actions (.act), the action tree, the ACT natives"),
    ("ai", "AiNative", "AI", "`ai::Engine`, `reflx::ClassRegistrator`; engine object type `ViD_ENGTYPE_AINATIVE`; the PC build's folder `AInative\\bin\\dll\\`",
     "loads the gamecode library and gives it the function table; the AI modifier"),
    ("ani", "Animation", "ANI", "`ANI_*` (JD4); component class 14", "the animation component (.ani) without an action kit"),
    ("big", "BigFile", "BIG", "`big::` (PC exe); log tag `[BIGfile]` (JD4); `BIG_read_buffer.cpp` (JD4)", ".bfz archives, key library, LZO, chunk cache"),
    ("bink", "Bink", "Bink", "RAD Bink; `bink::BinkPlayer` (PS4/PC exe), log tag `[Bink]`", "kept: a product name"),
    ("boot_environment", "BootEnvironment", "bootEnvironment", "`bootEnvironment::Implementation` (PS4 eboot, PC exe)", "boot splash and hand-off"),
    ("cam", "Camera", "CAM", "`CAM_*` (JD4)", "viewports, the view and field of view the gamecode sets"),
    ("cob", "CollisionObject", "COB", "`COB_*` (JD4: `COB_NavWall.cpp`), `GMAT`", "collision objects (.coi), collision meshes, game materials, the COB world"),
    ("crt", "CRuntime", "CRT (MSVCR110)", "the exe's import of `msvcr110.dll` (`abi/msvcr110.h`)", "libm and qsort as the VS2012 CRT does them"),
    ("dyn", "Dynamics", "DYN", "`DYN_*` (JD4: 142 functions)", "the character controller (.dyn)"),
    ("edgeanim", "EdgeAnimation", "Edge", "JD4 `edgeanim*` files; Sony's Edge Animation (a product name)", "track lists (.trl) and the Edge runtime"),
    ("eve", "Events", "EVE", "`EVE_*` (JD4); log tag `[EVE]`; `ViD_ENGTYPE_EVEnts`", "event track lists (.tre), the transport, the track classes"),
    ("fire", "FIRe", "FIRe", "`FIRe::FIRe_Interface` (PC exe, Wii U vtable `FIRe::FIRe_Interface`)", "kept: the exe's own name of its Flash player"),
    ("io", "Input", "IO", "`IO_*` (JD4: 621 functions)", "only the input half of LyN's IO exists here (the file natives live in `LyN/BigFile`)"),
    ("k3d", "K3D", "K3D", "`K3D_*` (JD4: 214 files); `LyN\\Contrib\\K3D\\Sources\\` (PS4 and Wii U paths)", "kept: a product name"),
    ("lyn", "UserManager", "LyN", "`LyNUserManagerInterface` / `LyNUserManagerImplementation`", "the folder `lyn/lyn` was a name clash with the top folder"),
    ("mot", "MotionLibrary", "mot", "the exe's `Motion` module (Wii U vtables `Motion::*`, `Motion::Module`)", "the physics library: bodies, shapes, narrowphase, solver"),
    ("motion", "Motion", "MOTION", "`MOTION_*` natives (108 in the table), `.mtn` files", "LyN's layer over the library: managers, `.mtn`, modifier"),
    ("mth", "Math", "MTH", "`MTH_*` (JD4: 484 functions); `mth::RandomSeedInterface`", "the exe's transform-block and vector helpers"),
    ("nav", "NavigationModifier", "NAV / NMOB", "`ViD_ENGTYPE_NAVigation`, `NavmeshMOB`; class 0x50 / 0x51", "the world modifier that carries a `.nav` into Pilot"),
    ("navigation", "Navigation", "navigation", "`navigation::Implementation`, `EditorImplementation`, `Interface` (PC, PS4, Wii U)", "kept: the exe's namespace"),
    ("net", "NodeNetwork", "NET", "`NET_*` natives (node graph: `NET_NearestNodeOfPos`)", "NET here is a node graph (ladder networks), not a network connection"),
    ("obj", "Objects", "OBJ / MDF", "`OBJ_*` (JD4: 263), `MDF_*`; `OBJ_Interface` (Wii U vtable)", "game objects and modifiers (components)"),
    ("physics", "Physics", "physics", "`physics::Interface` and the `physics::` query classes (Wii U vtables)", "kept: the exe's namespace"),
    ("pilot", "Pilot", "Pilot", "`Pilot::INavMesh` etc. (Wii U vtables); middleware name", "kept: a product name"),
    ("rdp", "RenderParams", "RDP", "`ViD_ENGTYPE_RenDerParams`, `K3D_RenderParamsManager`", "render-parameter blocks (.rdp)"),
    ("reflx", "Reflection", "reflx", "`reflx::ClassRegistrator`, `reflx::Introspector` (exe)", "the engine's reflection services"),
    ("res", "Resource", "res", "no direct name (file header / serializer)", "resource container reader"),
    ("savegame", "SaveGame", "SAV", "`savegame::SaveImplementation`, `SM_*` states; Wii U path `Contrib/Ambre/Sources/SAVeslot2/SAV_SaveImplementation.cpp`",
     "belongs to LyN's `Ambre` contrib (save slots `SAVeslot2`, file prefix `SAV_`)"),
    ("scr", "Script", "SCR", "`SCR_*` (JD4: 652); log tag `[Script]`; `SCR_AIDll_Model`", "the script evaluator and natives"),
    ("skl", "Skeleton", "SKL", "`SKL_*` (JD4); `ViD_ENGTYPE_SKeLeton`", "skeletons (.skn) and the skeleton modifier"),
    ("snd", "Sound", "SND / SLib", "`SND_*` natives, `SLib_*` (JD4: 137 files), `slib::`", "sub-folders keep the exe's names (`SLib`, `Snf`, `Snk`, `Snl`)"),
    ("str", "Strings", "STR", "`STR_*` natives (display groups, `STR_Display_W`)", "LyN's numbered-text store, separate from FIRe"),
    ("tbl", "Tables", "TBL", "`TBL_*` (15 natives), log tag `[TBL]`", "object groups (.grp), shapes (.shp), the outfit modifier"),
    ("time", "Time", "TIME", "`TIME_GetDT`, `TIME_Get`", "the frame clock"),
    ("txt", "Texts", "TXT", "`TeXTs::DialogSDK` (exe), `ViD_ENGTYPE_TeXTs`, `TXT_*`", "texts and dialogue files (.txd, .oli)"),
    ("vfx", "Particles", "PAR", "`PAR_*` (JD4: 12 files), `K3D_PARticule`", "particle systems (.par) and emitters (.pam); `vfx` was our word"),
    ("wor", "World", "WOR", "`WOR_*` (JD4), `WORld` log tag, `worldquery::`", "worlds, loading, object pass, callbacks"),
    ("zde", "Zones", "ZDE", "`ZDE_*` (JD4: 82 symbols), log tag `[ZON]`", "zones (.zde): sphere/box volumes and their queries"),
]
MOD = {m[0]: m for m in MODULES}

# sub-folder renames inside a module (old sub -> new sub), keyed by module
SUBFOLDERS = {
    "act": {"tree": "Tree"},
    "eve": {"tracks": "Tracks"},
    "fire": {"as": "ActionScript", "builtins": "Builtins", "tween": "Tween", "display_list": "DisplayList", "swf": "Swf",
             "tess": "Tessellation"},
    "k3d": {"gpu_sprite": "GpuSprite", "material_anim": "MaterialAnimation", "occluder": "Occluder", "visual": "Visual"},
    "mot": {"ccd": "Ccd", "collision": "Collision", "joints": "Joints", "queries": "Queries", "shapes": "Shapes",
            "convex": "Convex", "solver": "Solver"},
    "motion": {"mtn": "MotionSetup"},
    "nav": {"nmob": "Nmob"},
    "obj": {"group": "Group"},
    "snd": {"slib": "SLib", "snf": "Snf", "snk": "Snk", "snl": "Snl", "mixer": "Mixer"},
}
SUBNS = {  # (module, sub) -> namespace suffix
    ("fire", "as"): "FIRe::ActionScript",
    ("fire", "tess"): "FIRe::Tessellation",
}

ACRONYMS = {
    "ai": "AI", "fps": "FPS", "drc": "DRC", "gpe": "GPE", "ik": "IK", "ui": "UI", "uv": "UV", "vfx": "Vfx", "sdk": "SDK",
    "cctv": "CCTV", "dps": "DPS", "hdr": "HDR", "ao": "AO", "gpu": "Gpu", "cob": "COB", "mdf": "MDF", "obj": "Obj",
    "sfx": "Sfx", "gfx": "Gfx", "ldr": "LDR", "ccd": "Ccd", "gjk": "Gjk", "mpr": "Mpr", "sat": "Sat", "sdl": "SDL",
    "nmob": "Nmob", "tbl": "Tbl", "ld": "LD", "ik_": "IK", "fx": "Fx", "api": "API", "id": "Id", "pc": "PC",
    "nav": "Nav", "snd": "Snd", "snf": "Snf", "snk": "Snk", "snl": "Snl", "mtn": "Mtn", "mta": "MTA", "ack": "Ack",
}


def pascal(stem):
    out = []
    for tok in stem.split("_"):
        if not tok:
            continue
        out.append(ACRONYMS.get(tok, tok[0].upper() + tok[1:]))
    return "".join(out)


def norm(s):
    s = re.sub(r"^zd_", "", s)
    return re.sub(r"[^a-z0-9]", "", s.lower())


# --------------------------------------------------------------------------------------------------
# 2. Reading the tree
# --------------------------------------------------------------------------------------------------
def read_tree():
    files = {}
    for root, _dirs, names in os.walk(os.path.join(REPO, SRC)):
        for n in names:
            p = os.path.join(root, n)
            rel = os.path.relpath(p, REPO)
            with open(p, "rb") as f:
                data = f.read()
            files[rel] = (data.count(b"\n"), data.decode("utf-8", "replace"))
    return files


def class_names(text):
    names = []
    for m in re.finditer(r"^(?:class|struct)\s+(?:\[\[\w+\]\]\s+)?(\w+)\s*(?:final\s*)?(?::[^;{]*)?\{", text, re.M):
        names.append(re.sub(r"^zd_", "", m.group(1)))
    return names


# --------------------------------------------------------------------------------------------------
# 3. Rabbids (gamecode): area mapping and explicit merge groups
# --------------------------------------------------------------------------------------------------
# old folder under rabbids/  ->  new folder under Rabbids/
RAB_AREAS = OrderedDict([
    ("behaviours/bunny", "Behaviours/Zombies"),
    ("behaviours/player", "Behaviours/Player"),
    ("behaviours", "Behaviours"),
    ("bunny/horde", "Zombies/Horde"),
    ("bunny", "Zombies"),
    ("camera", "Camera"),
    ("dialog", "UserInterface/Dialogue"),
    ("drc/mounted_weapon", "UserInterface/GamePad/MountedWeapon"),
    ("drc/mission_recap", "UserInterface/GamePad/MissionRecap"),
    ("drc/cctv", "UserInterface/GamePad/Cctv"),
    ("drc/minimap", "UserInterface/GamePad/MiniMap"),
    ("drc/workbench", "UserInterface/GamePad/Workbench"),
    ("drc/game_manual", "UserInterface/GamePad/GameManual"),
    ("drc/digicode", "UserInterface/GamePad/Digicode"),
    ("drc/notebook", "UserInterface/GamePad/Notebook"),
    ("drc/door_picking", "UserInterface/GamePad/DoorPicking"),
    ("drc/macro_map", "UserInterface/GamePad/MacroMap"),
    ("drc", "UserInterface/GamePad"),
    ("entity", "Entity"),
    ("flow/main_menu", "UserInterface/Menus/MainMenu"),
    ("flow/developer_menus", "UserInterface/Menus/Developer"),
    ("flow/loading", "Flow/Loading"),
    ("flow/save_manager", "Save/SaveManager"),
    ("flow", "Flow"),
    ("gpe/mounted_weapon", "Gameplay/MountedWeapon"),
    ("gpe/mover", "Gameplay/Mover"),
    ("gpe/loot", "Gameplay/Loot"),
    ("gpe/minimap", "Gameplay/MiniMap"),
    ("gpe/raven", "Gameplay/Raven"),
    ("gpe/c4_wall", "Gameplay/Hazards"),
    ("gpe/section_ld", "Gameplay/Traversal"),
    ("gpe/zone_paf", "Gameplay/Hazards"),
    ("gpe/scanner", "Gameplay/Scanner"),
    ("gpe", "Gameplay"),
    ("hud", "UserInterface/Hud"),
    ("inventory", "UserInterface/Inventory"),
    ("managers/achievement_manager", "Managers"),
    ("managers/aiming_help", "Weapons/AimingHelp"),
    ("managers", "Managers"),
    ("missions", "Flow/Missions"),
    ("music", "Audio/Music"),
    ("player/human_puppet_third", "Player/HumanPuppetThird"),
    ("player/playable_actor", "Player/PlayableActor"),
    ("player", "Player"),
    ("projectiles", "Weapons/Projectiles"),
    ("puppet", "Puppet"),
    ("reflx", "Reflection"),
    ("save", "Save/Records"),
    ("scripts", "Triggers"),
    ("sondra", "Audio/Sondra"),
    ("sound", "Audio/Sound"),
    ("vfx", "Effects"),
    ("weapons", "Weapons"),
])

# Explicit merge groups.  "Target/Path/Name": "old stems..." (relative to engine/src/rabbids, no extension):
# header, source and .mm of every stem go to Target.h / Target.cpp / Target.mm.  A key with an extension takes only
# that kind of file.  Order is the order of the stems (the merged file's order).
GROUPS_RABBIDS = OrderedDict()


def G(target, stems):
    GROUPS_RABBIDS[target] = stems.split()


# ---- Behaviours (88 classes in 143 files -> 40 files) -------------------------------------------------
G("Behaviours/Behaviour", "behaviours/behaviour")
G("Behaviours/BehaviourManager", "behaviours/behaviour_manager")
G("Behaviours/BehaviourTable", "behaviours/behaviour_table")
G("Behaviours/ActionBehaviours", "behaviours/behaviour_action behaviours/behaviour_paired_action")
G("Behaviours/HitBehaviours", "behaviours/behaviour_hit behaviours/behaviour_hit_landing behaviours/behaviour_hit_surface")
G("Behaviours/DeathBehaviours", "behaviours/behaviour_death behaviours/behaviour_decay")
G("Behaviours/Player/PlayerLocomotion",
  "behaviours/player/behaviour_walk behaviours/player/behaviour_run behaviours/player/behaviour_stand_still "
  "behaviours/player/behaviour_forced_move behaviours/player/behaviour_uturn behaviours/player/behaviour_stamina_refill "
  "behaviours/player/behaviour_arms behaviours/player/behaviour_arms_aim behaviours/player/behaviour_fatal_fall")
G("Behaviours/Player/PlayerPosture",
  "behaviours/player/behaviour_crouch_in behaviours/player/behaviour_crouched behaviours/player/behaviour_slide "
  "behaviours/player/behaviour_sleep")
G("Behaviours/Player/PlayerTraversal",
  "behaviours/player/behaviour_ladder behaviours/player/behaviour_obstacle behaviours/player/behaviour_deep_water "
  "behaviours/player/behaviour_commode")
G("Behaviours/Player/PlayerCombat",
  "behaviours/player/behaviour_aim behaviours/player/behaviour_aim_end behaviours/player/behaviour_shoot "
  "behaviours/player/behaviour_shoot_release behaviours/player/behaviour_refire behaviours/player/behaviour_reload "
  "behaviours/player/behaviour_melee_attack behaviours/player/behaviour_push behaviours/player/behaviour_mounted_weapon "
  "behaviours/player/behaviour_weapon_switch behaviours/player/behaviour_weapon_current "
  "behaviours/player/behaviour_weapon_clear behaviours/player/behaviour_after_raise")
G("Behaviours/Player/PlayerInteraction",
  "behaviours/player/behaviour_interaction behaviours/player/behaviour_backpack behaviours/player/behaviour_scanner "
  "behaviours/player/behaviour_player_action")
G("Behaviours/Player/PlayerPaired", "behaviours/player/behaviour_paired_player behaviours/player/behaviour_finish_him")
G("Behaviours/Player/PlayerHit",
  "behaviours/player/behaviour_player_hit behaviours/player/behaviour_player_hit_explosion "
  "behaviours/player/behaviour_player_hit_third")
G("Behaviours/Zombies/ZombiePathMove",
  "behaviours/bunny/behaviour_path_move behaviours/bunny/behaviour_path_move_links")
G("Behaviours/Zombies/ZombiePursuit",
  "behaviours/bunny/behaviour_chase behaviours/bunny/behaviour_move_and_play behaviours/bunny/behaviour_scripted_move "
  "behaviours/bunny/behaviour_prepare_attack")
G("Behaviours/Zombies/ZombieActions",
  "behaviours/bunny/behaviour_play_action behaviours/bunny/behaviour_generic_action behaviours/bunny/behaviour_play_generic "
  "behaviours/bunny/behaviour_delayed_action behaviours/bunny/behaviour_wait_upright behaviours/bunny/behaviour_fall")
G("Behaviours/Zombies/ZombieGrabs",
  "behaviours/bunny/behaviour_grab behaviours/bunny/behaviour_environment_grab behaviours/bunny/behaviour_paired_bunny "
  "behaviours/bunny/behaviour_finish_him_freeze")
G("Behaviours/Zombies/ZombieHitReactions",
  "behaviours/bunny/behaviour_hit_reaction behaviours/bunny/behaviour_hit_reaction_down "
  "behaviours/bunny/behaviour_hit_reaction_ragdoll behaviours/bunny/behaviour_hit_explosion "
  "behaviours/bunny/behaviour_burn")
G("Behaviours/Zombies/ZombieSpecials",
  "behaviours/bunny/behaviour_punch behaviours/bunny/behaviour_spit behaviours/bunny/behaviour_scream "
  "behaviours/bunny/behaviour_teleport")
G("Behaviours/Zombies/ZombieBehaviourTable", "behaviours/bunny/bunny_behaviour_table")

# ---- Entity ---------------------------------------------------------------------------------------
G("Entity/Entity", "entity/entity entity/entity_handle")
G("Entity/EntityCommand", "entity/entity_command")
G("Entity/Actor", "entity/actor entity/actor_ground_material")
G("Entity/ActorDamage.cpp", "entity/actor_burn entity/actor_corpse entity/actor_damage entity/actor_fall")
G("Entity/ActorDetector", "entity/actor_detector entity/actor_detector_perception")

# ---- Puppet ---------------------------------------------------------------------------------------
G("Puppet/Puppet", "puppet/puppet")
G("Puppet/PuppetActions", "puppet/puppet_actions")
G("Puppet/PuppetEffects.cpp", "puppet/puppet_effects puppet/puppet_water")
G("Puppet/PuppetRagdoll.cpp", "puppet/puppet_ragdoll puppet/puppet_signals")
G("Puppet/ActionMaps", "puppet/generic_action_map bunny/hit_action_map")

# ---- Player ---------------------------------------------------------------------------------------
G("Player/PlayableActor/PlayableActor.cpp",
  "player/playable_actor/playable_actor player/playable_actor/playable_actor_behaviours "
  "player/playable_actor/playable_actor_burn player/playable_actor/playable_actor_breath "
  "player/playable_actor/playable_actor_attacked")
G("Player/PlayableActor/PlayableActorHealth.cpp",
  "player/playable_actor/playable_actor_health player/playable_actor/playable_actor_blood "
  "player/playable_actor/playable_actor_hit_indicators player/playable_actor/playable_actor_spit_screen "
  "player/playable_actor/playable_actor_water_screen player/playable_actor/playable_actor_shakes")
G("Player/PlayableActor/PlayableActorWeapons.cpp",
  "player/playable_actor/playable_actor_weapon player/playable_actor/playable_actor_reload "
  "player/playable_actor/playable_actor_inventory player/playable_actor/playable_actor_drop")
G("Player/PlayableActor/PlayableActorPuppets.cpp",
  "player/playable_actor/playable_actor_puppets player/playable_actor/playable_actor_landing "
  "player/playable_actor/playable_actor_reset player/playable_actor/playable_actor_stimuli")
G("Player/PlayableActor/PlayableActorSenses.cpp",
  "player/playable_actor/playable_actor_interaction player/playable_actor/playable_actor_explore "
  "player/playable_actor/playable_actor_flash_light player/playable_actor/playable_actor_hud")
G("Player/PlayableActor/PlayableActor.h", "player/playable_actor/playable_actor")  # header only (see SPLITS)
G("Player/PlayerController/PlayerController", "player/player_controller")
G("Player/PlayerController/PlayerControllerLook.cpp", "player/player_controller_look")
G("Player/PlayerController/PlayerControllerWeapon.cpp", "player/player_controller_weapon")
G("Player/PlayerManager/PlayerManager",
  "player/player_manager player/player_cameras player/player_drc_level")
G("Player/PlayerManager/PlayerManagerInput.cpp",
  "player/player_manager_keys player/player_manager_pad player/player_manager_touch")
G("Player/PlayerManager/PlayerManagerMiniMap.cpp", "player/player_manager_minimap player/player_manager_cinematic")
G("Player/PlayerManager/PlayerManagerItems.cpp", "player/player_items_seen player/player_manager_item_discovery")
G("Player/PadRumble", "player/pad_rumble")
G("Player/HumanPuppetFPS/HumanPuppetFPS",
  "player/human_puppet_fps player/human_puppet_fps_arms player/human_puppet_fps_generic_actions "
  "player/human_puppet_fps_effects player/human_puppet_fps_lower_body player/human_puppet_fps_hand_ik")
G("Player/HumanPuppetFPS/HumanPuppetFPSMotion.cpp",
  "player/human_puppet_fps_crouch player/human_puppet_fps_footsteps player/human_puppet_fps_idle_variations "
  "player/human_puppet_fps_recoil")
G("Player/HumanPuppetThird/HumanPuppetThird",
  "player/human_puppet_third/human_puppet_third player/human_puppet_third/human_puppet_third_effects "
  "player/human_puppet_third/human_puppet_third_generic_actions")
G("Player/HumanPuppetThird/HumanPuppetThirdIK.cpp", "player/human_puppet_third/human_puppet_third_ik")

# ---- Zombies (bunny) ---------------------------------------------------------------------------------
G("Zombies/BunnyActor/BunnyActor",
  "bunny/bunny_actor bunny/bunny_actor_sound bunny/bunny_actor_stuck bunny/bunny_actor_decay "
  "bunny/bunny_actor_difficulty bunny/bunny_actor_burn bunny/bunny_actor_push")
G("Zombies/BunnyActor/BunnyActorDamage.cpp",
  "bunny/bunny_actor_damage bunny/bunny_actor_finish_him bunny/bunny_actor_gamer_tag bunny/bunny_actor_player_zombie")
G("Zombies/BunnyActor/BunnyActorSpecials.cpp",
  "bunny/bunny_actor_specials bunny/bunny_actor_explosive bunny/bunny_actor_jammer bunny/bunny_actor_screamer "
  "bunny/bunny_actor_spitter bunny/bunny_actor_virucide bunny/bunny_actor_loot bunny/bunny_actor_links")
G("Zombies/BunnyController/BunnyController",
  "bunny/bunny_controller bunny/bunny_controller_finish_him bunny/bunny_controller_scream bunny/bunny_controller_spit")
G("Zombies/BunnyController/BunnyControllerStates.cpp", "bunny/bunny_controller_states")
G("Zombies/BunnyController/BunnyControllerStuck.cpp", "bunny/bunny_controller_stuck bunny/bunny_controller_teleport")
G("Zombies/BunnyPuppet/BunnyPuppet",
  "bunny/bunny_puppet bunny/bunny_puppet_super bunny/bunny_puppet_effects bunny/bunny_puppet_stuck "
  "bunny/bunny_puppet_jammer bunny/bunny_puppet_helmet")
G("Zombies/BunnyPuppet/BunnyPuppetActions.cpp", "bunny/bunny_puppet_generic_actions bunny/bunny_puppet_anti_penetration")
G("Zombies/BaseEnemy_Puppet","bunny/base_enemy_puppet bunny/base_enemy_puppet_look_at")
G("Zombies/ZombieNavigation", "bunny/compass_rose bunny/obstacle_avoidance")
G("Zombies/Spawning/AI_Spawner_Template", "bunny/ai_spawner_template bunny/ai_spawner_template_methods")
G("Zombies/Spawning/ZombiTunning", "bunny/zombi_tunning")
G("Zombies/Horde/AI_Horde", "bunny/horde/ai_horde bunny/horde/ai_horde_methods bunny/horde/wave")
G("Zombies/Horde/EnemyInWave", "bunny/horde/enemy_in_wave bunny/horde/enemy_in_wave_filter bunny/horde/enemy_in_wave_spawn")

# ---- Weapons -------------------------------------------------------------------------------------
G("Weapons/Weapon_Entity/Weapon_Entity",
  "weapons/weapon_entity weapons/weapon_entity_puppets weapons/weapon_entity_perks weapons/weapon_entity_trap")
G("Weapons/Weapon_Entity/Weapon_Entity_Reload.cpp", "weapons/weapon_entity_reload weapons/weapon_entity_special_reload")
G("Weapons/Weapon_Entity/Weapon_Entity_Hits.cpp",
  "weapons/weapon_entity_press_hits weapons/weapon_entity_crosshair weapons/weapon_entity_disposable")
G("Weapons/Weapon_Entity/Weapon_Entity_Disposable.h", "weapons/weapon_entity_disposable")
G("Weapons/Weapon_Entity/Weapon_EntityHandToHand",
  "weapons/weapon_entity_hand_to_hand weapons/weapon_entity_hand_to_hand_sweeps")
G("Weapons/WeaponData",
  "weapons/attack_type weapons/weapon_hits weapons/weapon_stats weapons/weapon_handling_upgrade "
  "weapons/weapon_perk_for_upgrade")
G("Weapons/Weapon_Puppet", "weapons/weapon_puppet weapons/weapon_puppet_cartridges weapons/weapon_puppet_idle")
G("Weapons/Projectiles/ProjectileBase", "projectiles/projectile_base")
G("Weapons/Projectiles/ProjectileKinds",
  "projectiles/projectile_ray projectiles/projectile_bullet projectiles/projectile_arrow projectiles/projectile_throwing")
G("Weapons/Projectiles/ProjectileSentFromHand", "projectiles/projectile_sent_from_hand")
G("Weapons/Projectiles/EffectBase", "projectiles/effect_base projectiles/effect_zone")
G("Weapons/Projectiles/EffectBulletImpact", "projectiles/effect_bullet_impact")
G("Weapons/Projectiles/EffectExplosion", "projectiles/effect_explosion projectiles/effect_explosion_molotov")
G("Weapons/AimingHelp/AimingHelpManager", "managers/aiming_help/aiming_help_manager managers/aiming_help/obj_owner")
G("Weapons/AimingHelp/AimingHelper",
  "managers/aiming_help/aiming_helper managers/aiming_help/aiming_helper_sight managers/aiming_help/aiming_helper_snap")
G("Weapons/DamageInfo", "paf")  # the gamecode's `paf` message (zd_PafBodyPart): see the naming table

# ---- Gameplay (gpe) ----------------------------------------------------------------------------------
G("Gameplay/Doors/Door", "gpe/door gpe/door_methods")
G("Gameplay/Doors/DoorStates.cpp", "gpe/door_states gpe/door_zombies gpe/door_locks")
G("Gameplay/Doors/DoorBlocker", "gpe/door_blocker")
G("Gameplay/Interactive/InteractiveTemplate", "gpe/interactive_template")
G("Gameplay/Interactive/InteractiveCallback", "gpe/interactive_callback")
G("Gameplay/Interactive/InteractiveObjects", "gpe/interactive_objects gpe/interactive_objects_manager")
G("Gameplay/Interactive/InteractiveBed", "gpe/interactive_bed")
G("Gameplay/Loot/AI_InteractiveObjectCallback",
  "gpe/loot/ai_interactive_object_callback gpe/loot/ai_interactive_object_callback_parts "
  "gpe/loot/ai_interactive_object_callback_use gpe/loot/loot_trace")
G("Gameplay/Traversal/MovementAreas", "gpe/ladder gpe/crouch_area gpe/slide_area gpe/obstacle_low")
G("Gameplay/Traversal/CrossableGen", "gpe/crossable_gen gpe/crossable_gen_methods")
G("Gameplay/Traversal/SectionLD",
  "gpe/section_ld/section_ld gpe/section_ld/section_ld_methods gpe/section_ld/section_ld_path")
G("Gameplay/Hazards/Destructible", "gpe/destructible")
G("Gameplay/Hazards/Traps", "gpe/mine_trap gpe/trap")
G("Gameplay/Hazards/C4Wall", "gpe/c4_wall/c4_wall")
G("Gameplay/Hazards/Paffable", "gpe/ai_paffable gpe/zone_paf/zone_paf")
G("Gameplay/Scanner/ScannerPickable",
  "gpe/scanner/scanner_pickable gpe/scanner/scanner_pickable_mark gpe/scanner/scanner_pickable_marker "
  "gpe/scanner/scanner_pickable_result gpe/scanner/scanner_pickable_type")
G("Gameplay/Scanner/MiniMapObjective", "gpe/scanner/minimap_objective")
G("Gameplay/MiniMap/MiniMapElements",
  "gpe/minimap/minimap_sector gpe/minimap/minimap_area_text gpe/minimap/minimap_danger gpe/minimap/nav_geometry_ghost "
  "gpe/minimap/sonar_actor gpe/minimap/sonar_actor_mdl")
G("Gameplay/MountedWeapon/MountedWeapon",
  "gpe/mounted_weapon/mounted_weapon gpe/mounted_weapon/mounted_weapon_heat gpe/mounted_weapon/mounted_weapon_target")
G("Gameplay/Mover/AI_Mover", "gpe/mover/ai_mover")
G("Gameplay/Raven/GPE_Raven",
  "gpe/raven/gpe_raven gpe/raven/gpe_raven_damage gpe/raven/gpe_raven_fall gpe/raven/gpe_raven_pickup")
G("Gameplay/Props/PickableObject", "gpe/pickable_object")
G("Gameplay/Props/Stations", "gpe/workbench gpe/check_point gpe/prohibited_player_zombie gpe/ressource_spawner")
G("Gameplay/Props/Cctv", "gpe/cctv_office gpe/hub_cctv")
G("Gameplay/Props/Lights", "gpe/torch_light gpe/radar_jammer")

# ---- Managers ----------------------------------------------------------------------------------------
G("Managers/GameManager",
  "managers/game_manager managers/game_manager_items managers/game_manager_markers "
  "managers/game_manager_prohibited_zones managers/game_manager_scanner managers/game_manager_shortcuts "
  "managers/game_manager_weapons")
G("Managers/AIManager", "managers/ai_manager managers/ai_director")
G("Managers/EnemyManager", "managers/enemy_manager managers/enemy_manager_methods")
G("Managers/EntityManager", "managers/entity_manager")
G("Managers/InterestManager", "managers/interest_manager managers/interest_point")
G("Managers/ItemsDropManager", "managers/items_drop_manager")
G("Managers/GameMaterialManagers", "managers/gmat_manager managers/material_association_manager")
G("Managers/EnumManagers",
  "managers/enum_color_manager managers/enum_list_enum_manager managers/enum_mta_manager "
  "managers/enum_object_manager managers/enum_skin_set_manager managers/enum_textile_set_manager")
G("Managers/ShapeManager", "managers/shape_manager managers/shape_manager_channels")
G("Managers/ViewportManager",
  "managers/viewport_manager managers/viewport_manager_display managers/viewport_manager_layout")
G("Managers/CharactersCyclingManager", "managers/characters_cycling_manager")
G("Managers/LevelManager", "managers/level_manager managers/outgame_manager managers/score_manager")
G("Managers/RessourcesManager", "managers/ressources_manager")
G("Managers/TutorialManager", "managers/tutorial_manager")
G("Managers/WeatherManager", "managers/weather_manager")
G("Managers/AchievementManager", "managers/achievement_manager/achievement_manager")
G("UserInterface/GamePad/DrcManager/DrcManager",
  "managers/drc_manager managers/drc_manager_jamming managers/drc_manager_loot_trace managers/drc_manager_macro_map "
  "managers/drc_manager_methods managers/drc_manager_scanner managers/drc_manager_touch")
G("UserInterface/GamePad/DrcManager/DrcManagerCarousel.cpp", "managers/drc_manager_carousel")

# ---- Flow, missions, save ------------------------------------------------------------------------------
G("Flow/GameFlow/GameFlow",
  "flow/game_flow flow/game_flow_credits flow/game_flow_ending flow/game_flow_front flow/game_flow_level "
  "flow/game_flow_players flow/game_flow_rebirth_rules")
G("Flow/GameFlow/GameFlowDeath.cpp", "flow/game_flow_death flow/game_flow_debug_pause")
G("Flow/GameFlow/GameFlowSession.cpp", "flow/game_flow_session")
G("Flow/Cheats", "flow/cheat_gate flow/cheat_modes")
G("Flow/FlowGlobals", "flow/basic_global flow/key_by_mission flow/flow_log flow/macromap_state")
G("Flow/Universe", "flow/universe")
G("Flow/MapOverwriter", "flow/map_overwriter")
G("Flow/PlayerZombieSpawner", "flow/player_zombie_spawner")
G("Flow/Loading/LoadingManager", "flow/loading_manager")
G("Flow/Loading/LoadingKinds", "flow/loading/dyn_loading flow/loading/shortcut_loading flow/loading/synchro_loading")
G("Flow/Missions/MissionManager", "missions/mission_manager")
G("Flow/Missions/Mission", "missions/mission missions/mission_display")
G("Save/SaveManager/SaveManager", "flow/save_manager/save_manager flow/save_manager/profile_difficulty "
  "flow/save_manager/save_manager_operations")
G("Save/SaveManager/SaveManagerOptions.cpp", "flow/save_manager/save_manager_options flow/save_manager/save_manager_world")
G("Save/SaveManager/SaveManagerPlayer.cpp", "flow/save_manager/save_manager_player")
G("Save/SaveManager/SaveManagerRecords.cpp", "flow/save_manager/save_manager_records")
G("Save/SaveManager/SaveRecordNodes", "flow/save_manager/save_record_nodes")
G("Save/Records/Records.h", "save/records")
G("Save/Records/RecordReaders.cpp", "save/record_constructors save/record_read")
G("Save/Records/RecordsProfile.cpp", "save/records_profile")
G("Save/Records/RecordsWorld.cpp", "save/records_world save/records_options")

# ---- User interface ---------------------------------------------------------------------------------------
G("UserInterface/Dialogue/Dialog", "dialog/dialog")
G("UserInterface/Dialogue/DialogManager", "dialog/dialog_manager dialog/dialog_manager_line dialog/dialog_manager_subtitles")
G("UserInterface/Inventory/Inventory", "inventory/inventory")
G("UserInterface/Hud/Hud", "hud/hud hud/hud_reset hud/hud_recap hud/hud_cctv_log")
G("UserInterface/Hud/HudLogs", "hud/hud_loot_log hud/hud_gamertag hud/hud_subtitle hud/hud_hit_screen")
G("UserInterface/Hud/HudBagItem", "hud/hud_bag_item")
G("UserInterface/Hud/HudCrosshair", "hud/hud_crosshair")
G("UserInterface/Hud/HudDrc", "hud/hud_drc hud/hud_drc_minimap hud/hud_drc_scanner")
G("UserInterface/Hud/HudElement", "hud/hud_element hud/string_format")
G("UserInterface/Hud/FireManager", "hud/fire_manager hud/fire_localizer")
G("UserInterface/Menus/MainMenu/MainMenu", "flow/main_menu/main_menu flow/main_menu/main_menu_launcher flow/main_menu/main_menu_loading")
G("UserInterface/Menus/MainMenu/MainMenuOptions.cpp", "flow/main_menu/main_menu_options")
G("UserInterface/Menus/MainMenu/MainMenuSlots.cpp", "flow/main_menu/main_menu_slots")
G("UserInterface/Menus/MainMenu/MenuControls", "flow/main_menu/menu_input flow/main_menu/menu_list")
G("UserInterface/Menus/Developer/DeveloperMenus",
  "flow/developer_menus/developer_menus flow/developer_menus/debug_input flow/developer_menus/debug_text "
  "flow/developer_menus/cheat_menu flow/developer_menus/debug_menu")
# GamePad (DRC) apps
G("UserInterface/GamePad/DrcApplication", "drc/drc_application drc/drc_application_icons")
G("UserInterface/GamePad/AppAim/AppAim", "drc/app_aim drc/app_aim_view")
G("UserInterface/GamePad/AppAim/AppAimScan.cpp", "drc/app_aim_scan drc/app_aim_scan_target")
G("UserInterface/GamePad/AppAim/AppAimScanner.cpp", "drc/app_aim_scanner drc/app_aim_scanner_hud")
G("UserInterface/GamePad/AppCharacterID", "drc/app_character_id")
G("UserInterface/GamePad/AppMashing", "drc/app_mashing drc/app_slider")
G("UserInterface/GamePad/AppQuestItems", "drc/app_quest_items drc/app_quest_items_screen")
G("UserInterface/GamePad/AppWeaponLevel", "drc/app_weapon_level")
G("UserInterface/GamePad/AppInventory/AppInventory",
  "drc/app_inventory drc/app_inventory_methods drc/app_inventory_load drc/app_inventory_naked drc/app_inventory_remove "
  "drc/app_inventory_throwables")
G("UserInterface/GamePad/AppInventory/AppInventoryItems.cpp",
  "drc/app_inventory_add drc/app_inventory_loot drc/app_inventory_use")
G("UserInterface/GamePad/AppInventory/AppInventoryDrag.cpp", "drc/app_inventory_drag drc/app_inventory_icons")
G("UserInterface/GamePad/AppInventory/AppInventoryScreen.cpp", "drc/app_inventory_screen drc/app_inventory_keys")
G("UserInterface/GamePad/Cctv/AppCCTV", "drc/cctv/app_cctv")
G("UserInterface/GamePad/Digicode/AppDigicode", "drc/digicode/app_digicode drc/digicode/app_digicode_input")
G("UserInterface/GamePad/DoorPicking/AppDoorPicking", "drc/door_picking/app_door_picking drc/door_picking/app_door_picking_input")
G("UserInterface/GamePad/GameManual/AppGameManual",
  "drc/game_manual/app_game_manual drc/game_manual/app_game_manual_screen drc/game_manual/app_game_manual_update")
G("UserInterface/GamePad/MacroMap/AppMacroMap",
  "drc/macro_map/app_macro_map drc/macro_map/app_macro_map_methods drc/macro_map/app_macro_map_life "
  "drc/macro_map/app_macro_map_save")
G("UserInterface/GamePad/MacroMap/AppMacroMapScreen.cpp", "drc/macro_map/app_macro_map_screen drc/macro_map/app_macro_map_input")
G("UserInterface/GamePad/MacroMap/AppMacroMapTables.h", "drc/macro_map/app_macro_map_tables")
G("UserInterface/GamePad/MiniMap/MiniMap",
  "drc/minimap/minimap drc/minimap/minimap_camera drc/minimap/minimap_trust drc/minimap/minimap_doors "
  "drc/minimap/minimap_exits drc/minimap/minimap_floors drc/minimap/minimap_dangers")
G("UserInterface/GamePad/MiniMap/MiniMapIcons.cpp",
  "drc/minimap/minimap_icons drc/minimap/minimap_markers drc/minimap/minimap_sonar")
G("UserInterface/GamePad/MissionRecap/MissionRecap",
  "drc/mission_recap/mission_recap drc/mission_recap/mission_recap_list drc/mission_recap/mission_recap_update")
G("UserInterface/GamePad/MountedWeapon/AppMountedWeapon",
  "drc/mounted_weapon/app_mounted_weapon drc/mounted_weapon/app_mounted_weapon_animation "
  "drc/mounted_weapon/app_mounted_weapon_camera drc/mounted_weapon/app_mounted_weapon_control "
  "drc/mounted_weapon/app_mounted_weapon_effects drc/mounted_weapon/app_mounted_weapon_fire "
  "drc/mounted_weapon/app_mounted_weapon_hud drc/mounted_weapon/app_mounted_weapon_look")
G("UserInterface/GamePad/Notebook/AppNotebook",
  "drc/notebook/app_notebook drc/notebook/app_notebook_screen drc/notebook/app_notebook_update")
G("UserInterface/GamePad/Workbench/AppWorkbench", "drc/workbench/app_workbench drc/workbench/app_workbench_carousel")
G("UserInterface/GamePad/Workbench/AppWorkbenchPerks.cpp", "drc/workbench/app_workbench_perks")

# ---- Scripts -> Triggers --------------------------------------------------------------------------------
G("Triggers/Trigger", "scripts/trigger scripts/methods")
G("Triggers/ActivatorEvent", "scripts/activator_event")
G("Triggers/SequencerLD", "scripts/sequencer_ld")
G("Triggers/TriggerExec",
  "scripts/trigger_exec scripts/trigger_exec_dialog scripts/trigger_exec_display_text scripts/trigger_exec_inventory "
  "scripts/trigger_exec_minimap scripts/trigger_exec_missions scripts/trigger_exec_rebirth scripts/trigger_exec_scanner "
  "scripts/trigger_exec_score scripts/trigger_exec_shortcuts")
G("Triggers/TriggerExecObjects.cpp",
  "scripts/trigger_exec_objects scripts/trigger_exec_physics scripts/trigger_exec_paf scripts/trigger_exec_zombies")
G("Triggers/TriggerExecPlayer.cpp", "scripts/trigger_exec_player scripts/trigger_exec_events")
G("Triggers/TriggerTest",
  "scripts/trigger_test scripts/trigger_test_dialog scripts/trigger_test_door_picking scripts/trigger_test_drc "
  "scripts/trigger_test_inventory scripts/trigger_test_missions scripts/trigger_test_scanner scripts/trigger_test_sound "
  "scripts/trigger_test_spawners")
G("Triggers/TriggerTestObjects.cpp", "scripts/trigger_test_actors scripts/trigger_test_objects")

# ---- Effects, camera, audio ------------------------------------------------------------------------------
G("Effects/CharacterVfx",
  "vfx/character_vfx vfx/character_vfx_burning vfx/character_vfx_specials vfx/character_vfx_screamer "
  "vfx/dismemberment vfx/fade_params vfx/hit_entry vfx/gore_log")
G("Effects/CharacterVfxHits.cpp",
  "vfx/character_vfx_cut vfx/character_vfx_decay vfx/character_vfx_hits vfx/character_vfx_jammer")
G("Effects/SfxManager", "vfx/sfx_manager vfx/sfx_material_setup")
G("Effects/GfxLightAnim", "vfx/gfx_light_anim")
G("Effects/SfxParticuleAutoDestroy", "vfx/sfx_particule_auto_destroy")
G("Effects/SynchronizedBlink", "vfx/synchronized_blink")
G("Camera/BaseCameras", "camera/cam_base_camera camera/cam_cinematic_camera camera/cam_mode_params")
G("Camera/CAM_PlayableActorCamera",
  "camera/cam_playable_actor_camera camera/cam_playable_actor_camera_collision camera/cam_playable_actor_camera_custom "
  "camera/cam_playable_actor_camera_modes camera/cam_playable_actor_camera_third")
G("Audio/Sound/SoundManager", "sound/sound_manager")
G("Audio/Sound/SoundPlayers",
  "sound/snd_distance_player sound/sound_kit_player sound/sound_action sound/sound_area_for_manager sound/sound_bank_object")
G("Audio/Sondra/Sondra", "sondra/sondra sondra/sondra_aim")
G("Audio/Music/MusicManager", "music/MusicManager")
G("Audio/Music/MusicPlayer", "music/MusicPlayer")

# ---- root files of rabbids/ ---------------------------------------------------------------------------------
G("Library/Library", "library")
G("Library/Interfaces", "interfaces")
G("Library/ClassRegistration", "class_registration")
G("Library/StateMachine", "state_machine")
G("Library/LocalTime", "local_time")
G("Library/StringStruct", "string_struct")
G("Library/Tuning", "tuning")
G("Library/MsvcAlgorithm", "msvc_algorithm")
G("Library/Random", "random")
G("Library/Tools.cpp", "tools")  # the tools export (wave 3 moves it)
G("Math/Matrix", "matrix")
G("Math/Vector", "vector")
G("Math/Curves", "curves")
G("Math/InverseKinematics", "ik_chain ik_arm")
G("Effects/MatAnimGroup", "mat_anim_group")
G("Reflection/Reflection", "reflx/reflection")

# Big headers that the plan splits by responsibility (old file -> extra parts); the first target is the main one.
SPLITS = {
    "engine/src/rabbids/player/playable_actor/playable_actor.h": (
        ["Rabbids/Player/PlayableActor/PlayableActor.h", "Rabbids/Player/PlayableActor/PlayableActorState.h"],
        "1,238 lines: the class interface and the state records it owns split in two (wave 4)"),
    "engine/src/rabbids/player/player_manager.h": (
        ["Rabbids/Player/PlayerManager/PlayerManager.h", "Rabbids/Player/PlayerManager/PlayerManagerState.h"],
        "989 lines, 16 types: the manager and its record types split in two (wave 4)"),
    "engine/src/rabbids/player/human_puppet_fps.h": (
        ["Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"], ""),
}

# --------------------------------------------------------------------------------------------------
# 4. LyN (engine) explicit groups; targets relative to engine/src/LyN/, stems relative to engine/src/lyn/
# --------------------------------------------------------------------------------------------------
GROUPS_LYN = OrderedDict()


def L(target, stems):
    GROUPS_LYN[target] = stems.split()


# MotionLibrary (mot): 190 files -> grouped by what the original routine family is
L("MotionLibrary/Body", "mot/body mot/body_contacts mot/body_overlaps mot/material")
L("MotionLibrary/RigidBody", "mot/rigid_body")
L("MotionLibrary/Entity", "mot/entity")
L("MotionLibrary/World", "mot/world mot/world_desc")
L("MotionLibrary/Rotation", "mot/rotation")
L("MotionLibrary/Math", "mot/math mot/v4")
L("MotionLibrary/Ccd/CcdPass", "mot/ccd/ccd_pass")
L("MotionLibrary/Collision/Broadphase", "mot/collision/broadphase")
L("MotionLibrary/Collision/Narrowphase",
  "mot/collision/narrowphase mot/collision/narrowphase_overlaps mot/collision/collision_dispatcher "
  "mot/collision/collision_filter mot/collision/collision_pair")
L("MotionLibrary/Collision/CollideSphere",
  "mot/collision/collide_sphere_sphere mot/collision/collide_sphere_box mot/collision/collide_sphere_capsule "
  "mot/collision/collide_sphere_hull")
L("MotionLibrary/Collision/CollideBox",
  "mot/collision/collide_box_box mot/collision/collide_box_capsule mot/collision/collide_box_hull")
L("MotionLibrary/Collision/CollideConvex",
  "mot/collision/collide_capsule_capsule mot/collision/collide_capsule_hull mot/collision/collide_hull_hull")
L("MotionLibrary/Collision/CollideMesh",
  "mot/collision/collide_mesh_box mot/collision/collide_mesh_capsule mot/collision/collide_mesh_hull "
  "mot/collision/collide_mesh_sphere mot/collision/mesh_patch_filter")
L("MotionLibrary/Collision/CollideTriangle",
  "mot/collision/collide_triangle_box mot/collision/collide_triangle_capsule mot/collision/collide_triangle_hull "
  "mot/collision/collide_triangle_sphere mot/collision/closest_point_triangle")
L("MotionLibrary/Collision/Overlaps",
  "mot/collision/overlap_tests mot/collision/overlap_record mot/collision/overlap_mesh_box "
  "mot/collision/overlap_mesh_sphere mot/collision/overlap_mesh_filter mot/collision/overlap_triangle_box")
L("MotionLibrary/Collision/Gjk",
  "mot/collision/gjk mot/collision/gjk_simplex mot/collision/gjk_hull mot/collision/gjk_box_segment mot/collision/gjk_sides")
L("MotionLibrary/Collision/Mpr", "mot/collision/mpr")
L("MotionLibrary/Collision/Polytope",
  "mot/collision/polytope mot/collision/polytope_contacts mot/collision/polytope_sat mot/collision/polytope_segment "
  "mot/collision/polygon_clip mot/collision/box_polytope")
L("MotionLibrary/Collision/Contacts",
  "mot/collision/contact mot/collision/contact_record mot/collision/contact_reduction mot/collision/manifold")
L("MotionLibrary/Joints/Constraint", "mot/joints/constraint mot/joints/joint_point_to_point")
L("MotionLibrary/Joints/JointHinge", "mot/joints/joint_hinge")
L("MotionLibrary/Joints/JointSpherical", "mot/joints/joint_spherical mot/joints/cone_limit")
L("MotionLibrary/Joints/JointRows", "mot/joints/joint_rows mot/joints/joint_ccd")
L("MotionLibrary/Queries/Rays",
  "mot/queries/ray_box mot/queries/ray_capsule mot/queries/ray_hull mot/queries/ray_mesh mot/queries/ray_near "
  "mot/queries/ray_sphere")
L("MotionLibrary/Queries/Sweeps",
  "mot/queries/sweep_shapes mot/queries/sweep_convex mot/queries/sweep_mesh mot/queries/conservative_advance "
  "mot/queries/world_sweeps")
L("MotionLibrary/Queries/ContactQueries",
  "mot/queries/contact_query mot/queries/contact_box mot/queries/contact_mesh mot/queries/contact_polytope "
  "mot/queries/contact_round mot/queries/contact_shapes mot/queries/box_descriptor mot/queries/mesh_candidates")
L("MotionLibrary/Queries/WorldQuery",
  "mot/queries/world_query mot/queries/world_overlaps mot/queries/query_filter mot/queries/query_record")
L("MotionLibrary/Shapes/Shape", "mot/shapes/shape")
L("MotionLibrary/Shapes/PrimitiveShapes", "mot/shapes/shape_box mot/shapes/shape_capsule mot/shapes/shape_sphere")
L("MotionLibrary/Shapes/ShapeConvex", "mot/shapes/shape_convex")
L("MotionLibrary/Shapes/ShapeMesh", "mot/shapes/shape_mesh mot/shapes/mesh_data")
L("MotionLibrary/Shapes/MeshTree", "mot/shapes/mesh_tree mot/shapes/mesh_tree_walk")
L("MotionLibrary/Shapes/Convex/ConvexPolytope",
  "mot/shapes/convex/convex_polytope mot/shapes/convex/face_planes mot/shapes/convex/point_box "
  "mot/shapes/convex/support_map mot/shapes/convex/mass_properties")
L("MotionLibrary/Shapes/Convex/Quickhull", "mot/shapes/convex/quickhull")
L("MotionLibrary/Solver/Islands", "mot/solver/island mot/solver/island_manager")
L("MotionLibrary/Solver/Solver", "mot/solver/solver mot/solver/solver_contacts mot/solver/solver_rows")

# Motion (engine layer)
L("Motion/PhysicsWorld", "motion/physics_world motion/physics")
L("Motion/PhysicsBody", "motion/physics_body motion/physics_body_ignore motion/body_box_query")
L("Motion/PhysicsEntity", "motion/physics_entity motion/physics_shape")
L("Motion/Joint", "motion/joint")
L("Motion/ContactReports", "motion/contact_report motion/overlap_report motion/contact_analysis motion/sound_play")
L("Motion/HitSurface", "motion/hit_surface motion/game_materials motion/geometry motion/collision_group")
L("Motion/Zones.cpp", "motion/zone_door motion/zone_floating motion/zone_repulsive")
L("Motion/Extraction", "motion/extraction")
L("Motion/MotionSetup/MtnEffector", "motion/mtn/effector motion/mtn/mtn_constraint")

# K3D
L("K3D/Lights", "k3d/light k3d/light_modifier")
L("K3D/LensFlare", "k3d/lensflare k3d/lensflare_modifier")
L("K3D/Textures", "k3d/texture k3d/lightmap")
L("K3D/TextureProjector", "k3d/texture_projector k3d/texture_projector_manager")
L("K3D/RenderList", "k3d/render_list k3d/display_viewport")
L("K3D/GpuSprite/ShapeSpriteGen",
  "k3d/gpu_sprite/shape_sprite_gen k3d/gpu_sprite/shape_sprite_gen_file k3d/gpu_sprite/shape_sprite_gen_modifier")
L("K3D/GpuSprite/SpritePack", "k3d/gpu_sprite/sprite_pack k3d/gpu_sprite/sprite_pack_manager")
L("K3D/MaterialAnimation/MaterialAnimation",
  "k3d/material_anim/material_anim k3d/material_anim/material_anim_commands k3d/material_anim/material_anim_layer")
L("K3D/MaterialAnimation/MaterialAnimationProjector",
  "k3d/material_anim/material_anim_natives k3d/material_anim/material_anim_projector")
L("K3D/Occluder/Occluder", "k3d/occluder/occluder k3d/occluder/occluder_file k3d/occluder/hull")
L("K3D/Occluder/OccluderNarrow.cpp", "k3d/occluder/occluder_narrow")
L("K3D/Occluder/OccluderSelect", "k3d/occluder/occluder_select k3d/occluder/occlusion_view")
L("K3D/Visual/Visual", "k3d/visual/visual k3d/visual/skin")
L("K3D/Visual/VisualModifier", "k3d/visual/visual_modifier k3d/visual/visual_modifier_mat_anim k3d/visual/natives")

# FIRe: the ActionScript builtins by family, the tessellator's fixed-point maths
L("FIRe/ActionScript/Builtins/BuiltinClasses.cpp",
  "fire/as/builtins/array fire/as/builtins/boolean_class fire/as/builtins/error fire/as/builtins/function_class "
  "fire/as/builtins/number_class fire/as/builtins/object_class fire/as/builtins/string_class "
  "fire/as/builtins/global_functions fire/as/builtins/math")
L("FIRe/ActionScript/Builtins/Builtins", "fire/as/builtins/builtins fire/as/builtins/as_broadcaster fire/as/builtins/color "
  "fire/as/builtins/fire_globals fire/as/builtins/sound")
L("FIRe/ActionScript/Builtins/MovieClipBuiltins",
  "fire/as/builtins/movie_clip fire/as/builtins/movie_clip_methods fire/as/builtins/text_field "
  "fire/as/builtins/text_field_properties fire/as/builtins/text_format")
L("FIRe/Tessellation/Fix16Math", "fire/tess/fix16 fire/tess/scale fire/tess/trig")
L("FIRe/Tessellation/Mesh", "fire/tess/mesh fire/tess/coverage")

# Sound
L("Sound/SLib/Mixer/Mixer", "snd/slib/mixer/kernel snd/slib/mixer/stats snd/slib/mixer/commands")

# Events: the tracks that are a few lines each
L("Events/Tracks/SimpleTracks",
  "eve/tracks/action eve/tracks/parameter eve/tracks/script eve/tracks/trigger eve/tracks/video eve/tracks/sound")

# Misc engine modules with two-line classes
L("Particles/ParticleEmitterDefinition", "vfx/pam")
L("Particles/ParticleSystemDefinition", "vfx/par")
L("Particles/ParticleSystem", "vfx/particles")
L("SaveGame/SaveImplementation", "savegame/files savegame/jobs")
L("Texts/DialogTexts", "txt/text_file")
L("Events/Tracks/CinematicTrack", "eve/tracks/cina")
L("Resource/ResourceContainer", "res/resource")
L("Zones/Zone", "zde/zone zde/zone_point")
L("AiNative/LibraryLoading", "ai/library ai/interface_registry ai/msvcr110 ai/function_table")
L("AiNative/UniverseConfig", "ai/universe ai/config ai/curves ai/reflection_files")
L("Pilot/Pathfinder", "pilot/pathfinder pilot/path_request pilot/path_cost_filter")
L("Pilot/NavLinks", "pilot/nav_index pilot/nav_link_id pilot/global_nav_links_manager pilot/nav_link_builder")
L("Pilot/NavMesh", "pilot/nav_mesh pilot/nav_mesh_frame pilot/nav_mesh_query")
L("Sound/SLib/Mix", "snd/slib/mix_files snd/slib/mix_ducking snd/slib/mix_group_inserts snd/slib/mix_param_volume")
L("Sound/SLib/Volume", "snd/slib/volume snd/slib/attenuation snd/slib/pan")
L("Sound/SLib/System.h", "snd/slib/system snd/slib/modifier_owner")
L("Sound/Snk/Kit", "snd/snk/kit snd/snk/kit_localizer snd/snk/kit_player snd/snk/kit_modifier")
L("Script/Modifier", "scr/modifier scr/world_reinit")
L("EdgeAnimation/AnimationTrackList", "edgeanim/track_list edgeanim/signal")
L("BootEnvironment/BootEnvironment", "boot_environment/implementation boot_environment/boot_sequence")
L("FIRe/Manager", "fire/manager fire/manager_file fire/localizer")
L("K3D/WorldVisuals", "k3d/world_visuals k3d/natives")
L("Camera/CameraModifier", "cam/modifier cam/natives cam/display_interface")
L("NodeNetwork/NodeNetwork", "net/modifier net/natives")
L("Tables/TableGroups", "tbl/group tbl/shape")
L("Objects/Modifier", "obj/modifier obj/modifier_header")
L("Math/Float", "mth/float mth/float_curve mth/float_math")
L("Math/Vectors", "mth/vec_math mth/vec_angle")
L("Math/Matrices", "mth/matrix mth/matrix_interp mth/quaternion")
L("Objects/Group", "obj/group obj/group/modifier")
L("NavigationModifier/Nmob/Nmob", "nav/nmob nav/nmob/modifier nav/nmob/delayed_placement")

# --------------------------------------------------------------------------------------------------
# 5. Host groups; stems relative to engine/src/host
# --------------------------------------------------------------------------------------------------
GROUPS_HOST = OrderedDict()


def H(target, stems):
    GROUPS_HOST[target] = stems.split()


H("Tools/Play/PlayerSession.cpp", "tools/player_session")
H("Tools/Play/PlayerSession.h", "tools/player_session")
H("Tools/Play/PlayerSessionLevel.cpp", "tools/player_session_level")
H("Tools/Play/PlayerTool.cpp", "tools/player")
H("Tools/Play/PlayerTool.h", "tools/player")
H("Tools/Play/InputScript", "tools/input_script")
H("Tools/Play/Checks", "tools/aim_snap_check tools/kit_triggers")
H("Tools/Play/Listings", "tools/motion_listing tools/navigation_listing")
H("Tools/Dump/Dump", "tools/dump")
H("Tools/Dump/GeometryChecks",
  "tools/edge_weights_check tools/occluder_check tools/render_sort_check tools/view_pointer_check "
  "tools/particle_follow_check tools/particle_volume_check")
H("Tools/Dump/WorldChecks", "tools/world_natives_check tools/item_spans_check tools/save_stream_check tools/str_timed_check")
H("Tools/Physics/Physics", "tools/physics")
H("Tools/Physics/Censuses", "tools/motion_census tools/cob_census tools/gmat_census tools/motion_ignore_census")
H("Tools/Physics/MotionChecks", "tools/motion_drop tools/motion_chain tools/motion_overlap")
H("Tools/Physics/MotionPairChecks", "tools/motion_pairs tools/motion_tribox tools/motion_mesh tools/motion_ignore")
H("Tools/Physics/MotionCcd", "tools/motion_ccd")
H("Tools/Physics/RayChecks", "tools/geo_ray_check tools/reaper_check")
H("Tools/Fire/Fire", "tools/fire")
H("Tools/Fire/FireChecks", "tools/fire_matrix tools/fire_number tools/fire_ramp tools/fire_tess")
H("Tools/Nav/Nav", "tools/nav")
H("Tools/Nav/NavChecks", "tools/nav_edge_check tools/nav_nmob_check")
H("Tools/Sound/Sound", "tools/sound")
H("Tools/Sound/SoundChecks", "tools/sound_mixer_check tools/sound_voices_check")
H("Tools/Scene/Scene", "tools/scene")
H("Tools/Scr/Scr", "tools/scr")
H("Tools/Bink/Bink", "tools/bink")
# renderer (Metal)
H("Render/Metal/Renderer", "render/metal/renderer")
H("Render/Metal/RendererImpl.h", "render/metal/renderer_impl")
H("Render/Metal/Device", "render/metal/device render/metal/encoder_state")
H("Render/Metal/Resources", "render/metal/resources render/metal/resource_sweep")
H("Render/Metal/FrameBuffers", "render/metal/frame_buffers render/metal/frame_pool render/metal/gbuffer")
H("Render/Metal/Lights", "render/metal/lights")
H("Render/Metal/Shadows", "render/metal/shadows render/metal/sun")
H("Render/Metal/Forward", "render/metal/forward")
H("Render/Metal/PostProcessing",
  "render/metal/postprocess render/metal/post_process_mask render/metal/ldr_bloom render/metal/ambient_occlusion "
  "render/metal/effects")
H("Render/Metal/Particles", "render/metal/particles render/metal/trails render/metal/gpu_sprites")
H("Render/Metal/Projectors", "render/metal/projector_material render/metal/texture_projection")
H("Render/Metal/UserInterface", "render/metal/fire render/metal/fire_pass render/metal/str render/metal/video")
H("Render/Metal/Scene", "render/metal/scene")
H("Render/Metal/ViewSettings", "render/metal/view_settings")
H("Render/Metal/VisualItems", "render/metal/visual_items")
H("Render/Metal/Debug", "render/metal/debug")
H("Render/Metal/GpuProfiler", "render/metal/gpu_profiler")
H("Render/Metal/BenchSupport", "render/metal/bench_support")
H("Render/Renderer", "render/renderer")
H("Render/DebugCollision", "render/debug_collision")
H("Render/FramePool.h", "render/frame_pool")
H("Overlay/StatusOverlay", "overlay/status_overlay overlay/status_overlay_draw")
H("Overlay/TextRenderer", "overlay/text_renderer")
H("Overlay/BuildInfo", "overlay/build_info")
H("App/Bench", "app/bench_run app/bench_stats")
H("App/DataFolder", "app/data_folder app/bundle")
H("App/Main", "app/main")
H("App/Viewer", "app/viewer")
H("App/MouseLog.h", "app/mouse_log")

# gear and abi: names only (files are single-class), plus a folder split of gear by Gear's own areas
GEAR_MAP = {
    "types": "Core/Types", "bytes": "Core/Bytes", "inline_vec": "Core/InlineVec", "thread_qos": "Core/ThreadQos",
    "perf": "Core/Perf", "math": "Math/Math", "random": "Math/Random", "crt_rand": "Math/CrtRand",
    "log": "Logging/Log", "fatal": "Logging/Fatal", "debug_switches": "Logging/DebugSwitches", "nan_trace": "Logging/NanTrace",
}
ABI_NAMES = {
    "ai_engine_interface": "AiEngineInterface", "ai_function_table": "AiFunctionTable", "ai_model": "AiModel",
    "boot_environment": "BootEnvironment", "display": "Display", "fire": "FIRe", "handles": "Handles", "io": "Input",
    "library": "Library", "loading": "Loading", "lyn_user_manager": "UserManager", "msvcr110": "Msvcr110",
    "navigation": "Navigation", "physics": "Physics", "reflx": "Reflection", "reflx_identifiable": "ReflectionIdentifiable",
    "reflx_value": "ReflectionValue", "savegame": "SaveGame", "slib_ai": "SLibAi", "snf_interface": "SnfInterface",
    "snk_interface": "SnkInterface", "snl_interface": "SnlInterface", "texts": "Texts",
    "texture_projector": "TextureProjector", "tools": "Inspection",
}
HOST_AREA = {"app": "App", "platform": "Platform", "render": "Render", "tools": "Tools", "overlay": "Overlay",
             "debugfeatures": "DebugFeatures"}
HOST_NS = {"App": "Host::App", "Platform": "Host::Platform", "Render": "Host::Render", "Tools": "Host::Tools",
           "Overlay": "Host::Overlay", "DebugFeatures": "Host::DebugFeatures"}

# A file name that two LyN modules would share (Modifier.h in sixteen of them) gets its module's word in front, so
# that an editor tab or a stack trace says which one it is; LyN does the same with its `<TAG>_<name>` file names.
FILE_PREFIX = {
    "Actions": "Action", "AiNative": "AiNative", "Animation": "Animation", "BigFile": "Big", "Camera": "Camera",
    "CollisionObject": "Collision", "Dynamics": "Dynamics", "EdgeAnimation": "Edge", "Events": "Event", "FIRe": "FIRe",
    "Input": "Input", "K3D": "K3D", "Motion": "Motion", "MotionLibrary": "Mot", "Math": "Math",
    "NavigationModifier": "Nav", "Navigation": "Navigation", "NodeNetwork": "Node", "Objects": "Object",
    "Particles": "Particle", "Physics": "Physics", "Pilot": "Pilot", "RenderParams": "RenderParams",
    "Reflection": "Reflection", "Script": "Script", "Skeleton": "Skeleton", "Sound": "Sound", "Strings": "String",
    "Tables": "Table", "Texts": "Text", "World": "World", "Zones": "Zone", "Bink": "Bink", "Resource": "Resource",
}

# --------------------------------------------------------------------------------------------------
# 6. The mapping
# --------------------------------------------------------------------------------------------------
EXTS = (".h", ".cpp", ".mm")


def split_ext(p):
    for e in EXTS:
        if p.endswith(e):
            return p[:-len(e)], e
    return p, ""


def build(files):
    rows = []        # dicts
    claimed = {}     # old path -> list of (target, group)
    stem_to_files = defaultdict(list)
    for p in files:
        s, e = split_ext(p)
        stem_to_files[s].append(p)

    def claim(old, new, group, note=""):
        claimed.setdefault(old, []).append((new, group, note))

    # explicit groups (rabbids / lyn / host)
    def canonical(target, stems, root_old):
        """A group named after its main class takes the class's exact spelling (DRCManager, not DrcManager)."""
        t_stem, t_ext = split_ext(target)
        base = os.path.basename(t_stem)
        for st in stems[:1]:
            for ext in (".h",):
                hp = os.path.join(SRC, root_old, st + ext)
                if hp in files:
                    for c in class_names(files[hp][1]):
                        if norm(c) == norm(base) and c != base:
                            return os.path.join(os.path.dirname(t_stem), c) + t_ext
        return target

    def apply_groups(groups, root_old, root_new):
        for target, stems in groups.items():
            if root_old == "rabbids":
                target = canonical(target, stems, root_old)
            t_stem, t_ext = split_ext(target)
            for st in stems:
                found = stem_to_files.get(os.path.join(SRC, root_old, st), [])
                if not found:
                    raise SystemExit("group %s: no files for stem %s" % (target, st))
                for old in found:
                    _s, e = split_ext(old)
                    if t_ext and e != t_ext:
                        continue
                    claim(old, os.path.join(SRC, root_new, t_stem + e), target)
    apply_groups(GROUPS_RABBIDS, "rabbids", "Rabbids")
    apply_groups(GROUPS_LYN, "lyn", "LyN")
    apply_groups(GROUPS_HOST, "host", "Host")

    # automatic rules for everything else
    for old in sorted(files):
        if old in claimed:
            continue
        rel = old[len(SRC) + 1:]
        top = rel.split("/")[0]
        stem, ext = split_ext(rel)
        if top == "gear":
            n = os.path.splitext(os.path.basename(rel))[0]
            claim(old, os.path.join(SRC, "Gear", GEAR_MAP[n] + ext), "")
        elif top == "abi":
            n = os.path.splitext(os.path.basename(rel))[0]
            claim(old, os.path.join(SRC, "Abi", ABI_NAMES[n] + ext), "")
        elif top == "host":
            parts = rel.split("/")
            area = HOST_AREA[parts[1]]
            rest = parts[2:]
            sub = [pascal(x) if x not in ("macos", "sdl", "metal") else {"macos": "MacOS", "sdl": "Sdl", "metal": "Metal"}[x]
                   for x in rest[:-1]]
            base = rest[-1]
            if base.endswith(EXTS):
                b, e = split_ext(base)
                name = pascal(b) + e
            else:
                name = base
            claim(old, os.path.join(SRC, "Host", area, *sub, name), "")
        elif top == "lyn":
            parts = rel.split("/")
            m = MOD[parts[1]]
            subs = []
            for x in parts[2:-1]:
                subs.append(SUBFOLDERS.get(parts[1], {}).get(x, pascal(x)))
            base = parts[-1]
            if base.endswith(EXTS):
                b, e = split_ext(base)
                name = pascal(b) + e
            else:
                name = base
            claim(old, os.path.join(SRC, "LyN", m[1], *subs, name), "")
        elif top == "rabbids":
            claim(old, rabbids_default(old, rel, files), "")
        else:
            raise SystemExit("unmapped top folder: " + rel)
    # unique LyN file names: where two modules (or sub-folders) would share a name, the module's word goes in front
    owners = defaultdict(set)
    for old, lst in claimed.items():
        for new, _g, _n in lst:
            if new.startswith(os.path.join(SRC, "LyN")):
                owners[os.path.basename(new)].add(new)
    rename = {}
    for base, paths in owners.items():
        if len(paths) > 1:
            for pth in paths:
                parts = pth[len(SRC) + 1:].split("/")
                pre = parts[-2] if len(parts) > 3 else FILE_PREFIX.get(parts[1], parts[1])
                stem, ext = split_ext(base)
                if not stem.startswith(pre):
                    stem = pre + stem
                rename[pth] = os.path.join(os.path.dirname(pth), stem + ext)
    for old, lst in claimed.items():
        claimed[old] = [(rename.get(n, n), g, note) for n, g, note in lst]
    return claimed


def rabbids_default(old, rel, files):
    rel = rel[len("rabbids/"):]
    stem, ext = split_ext(rel)
    for src, dst in RAB_AREAS.items():
        if stem.startswith(src + "/"):
            base = stem[len(src) + 1:]
            area = dst
            break
    else:
        base, area = stem, "Library"
    leaf = os.path.basename(base)
    text = files[old][1]
    cls = None
    if ext == ".h":
        for c in class_names(text):
            if norm(c) == norm(leaf):
                cls = c
                break
    else:
        hp = os.path.join(SRC, "rabbids", stem + ".h")
        if hp in files:
            for c in class_names(files[hp][1]):
                if norm(c) == norm(leaf):
                    cls = c
                    break
    name = cls or pascal(leaf)
    return os.path.join(SRC, "Rabbids", area, name + ext)


# --------------------------------------------------------------------------------------------------
# 7. Output
# --------------------------------------------------------------------------------------------------
def namespace_for(new_path, old_path):
    rel = new_path[len(SRC) + 1:]
    top = rel.split("/")[0]
    if top == "Abi":
        return "(the exe's own: unchanged)"
    if top == "Gear":
        return "Gear"
    if top == "Rabbids":
        return "Rabbids"
    if top == "Host":
        area = rel.split("/")[1]
        return HOST_NS.get(area, "Host")
    if top == "LyN":
        mod_new = rel.split("/")[1]
        old_rel = old_path[len(SRC) + 1:].split("/")
        sub = old_rel[2] if len(old_rel) > 3 else None
        ns = SUBNS.get((old_rel[1], sub))
        if ns:
            return "LyN::" + ns
        return "LyN::" + mod_new
    return ""


def make_rows(files, claimed):
    # group sizes per new path
    by_new = defaultdict(list)
    for old, lst in claimed.items():
        for new, group, note in lst:
            by_new[new].append(old)
    rows = []
    for old in sorted(files):
        lst = claimed[old]
        for new, group, note in lst:
            n_src = len(by_new[new])
            if old in SPLITS:
                action = "split"
            elif n_src > 1:
                action = "merge-into"
            else:
                action = "move"
            if old[len(SRC) + 1:].lower() == new[len(SRC) + 1:].lower():
                action = "keep" if old == new else action
            ns = namespace_for(new, old)
            rows.append(dict(old_path=old, new_path=new, action=action, merge_group=(group if n_src > 1 else ""),
                             new_namespace=ns, notes=""))
    # the splits' extra parts
    for old, (targets, note) in SPLITS.items():
        for i, t in enumerate(targets):
            tp = os.path.join(SRC, t)
            if i == 0:
                for r in rows:
                    if r["old_path"] == old:
                        r["new_path"] = tp
                        r["action"] = "split" if len(targets) > 1 else "move"
                        r["notes"] = note
            else:
                rows.append(dict(old_path=old, new_path=tp, action="split", merge_group="",
                                 new_namespace="Rabbids", notes=note))
    # tool mains that split by command
    for old, note in BIG_TOOL_SPLITS.items():
        for r in rows:
            if r["old_path"] == old:
                r["action"] = "split"
                r["notes"] = note
    # notes: case-only folders, non-source
    for r in rows:
        extra = []
        if r["old_path"].endswith((".cmake", ".in")):
            extra.append("build file: moves with its folder; CMake lists are rewritten by the mover")
        if r["old_path"].lower() == r["new_path"].lower() and r["old_path"] != r["new_path"]:
            extra.append("case-only rename: two steps through a temporary name")
        if r["action"] != "split" and files[r["old_path"]][0] > 1500:
            extra.append("%d lines: split by responsibility in its folder's wave (one class: may stay whole if it mirrors one original routine)" % files[r["old_path"]][0])
        if extra:
            r["notes"] = (r["notes"] + "; " if r["notes"] else "") + "; ".join(extra)
    return rows


BIG_TOOL_SPLITS = {
    "engine/src/host/tools/player.cpp": "4,697 lines (headlessMain 3,772): split by command into one file per command behind a command table (wave 6)",
    "engine/src/host/tools/sound.cpp": "2,411 lines: split by command (wave 6)",
    "engine/src/host/app/viewer.cpp": "2,434 lines (viewerMain 1,221): split into window, input, frame loop and status line (wave 6)",
    "engine/src/host/render/metal/renderer_impl.h": "1,952 lines, 71 types: one header per owning .mm (Device, Lights, Shadows, Forward, ...), RendererImpl.h keeps the shared core (wave 6)",
}


def write_csv(path):
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["old_path", "new_path", "action", "merge_group", "new_namespace", "notes"])
        w.writeheader()
        for r in rows:
            w.writerow(r)
    return rows


def check():
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    errors = []
    # every file covered once (split rows may repeat)
    covered = {r["old_path"] for r in rows}
    for p in files:
        if p not in covered:
            errors.append("uncovered: " + p)
    # collisions: one new path built from different groups
    by_new = defaultdict(set)
    for r in rows:
        by_new[r["new_path"]].add((r["merge_group"] or r["old_path"]))
    for n, g in by_new.items():
        if len(g) > 1 and not all(x == next(iter(g)) for x in g):
            errors.append("collision at %s from %s" % (n, sorted(g)[:3]))
    # case-insensitive collisions
    low = defaultdict(set)
    for r in rows:
        low[r["new_path"].lower()].add(r["new_path"])
    for k, v in low.items():
        if len(v) > 1:
            errors.append("case collision: %s" % sorted(v))
    # sizes
    size = defaultdict(int)
    for r in rows:
        if r["action"] == "split":
            continue
        size[r["new_path"]] += files[r["old_path"]][0]
    big = [(n, s) for n, s in size.items() if s > 1500 and n.endswith((".cpp", ".mm", ".h"))]
    for n, s in sorted(big, key=lambda x: -x[1]):
        print("note: %5d lines  %s" % (s, n))
    small = [(n, s) for n, s in size.items() if s < 60 and n.endswith((".cpp", ".mm"))]
    print("%d source files under 60 lines after the merge" % len(small))
    for e in errors:
        print("ERROR", e)
    return 1 if errors else 0


def counts():
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    def area_old(p):
        parts = p[len(SRC) + 1:].split("/")
        return parts[0].lower()

    def area_new(p):
        parts = p[len(SRC) + 1:].split("/")
        return parts[0].lower()
    old_count = defaultdict(int)
    for p in files:
        old_count[area_old(p)] += 1
    new_by_area = defaultdict(set)
    for r in rows:
        new_by_area[area_new(r["new_path"])].add(r["new_path"])
    print("old files %d  new files %d" % (len(files), len({r["new_path"] for r in rows})))
    tot = defaultdict(lambda: [0, 0])
    for a, n in old_count.items():
        top = a.split("/")[0]
        tot[top][0] += n
    for a, s in new_by_area.items():
        tot[a.split("/")[0]][1] += len(s)
    for k, v in sorted(tot.items()):
        print(k, v)


def small(prefix, limit):
    """Pairs (header + source of one stem) under `limit` lines in total, after the merge, below `prefix`."""
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    size = defaultdict(int)
    for r in rows:
        if r["action"] != "split":
            size[os.path.splitext(r["new_path"])[0]] += files[r["old_path"]][0]
    out = [(s, k) for k, s in size.items() if s < limit and prefix in k]
    for s, k in sorted(out):
        print(s, k[len(SRC) + 1:])
    print(len(out), "stems")


def areas_md():
    """Files before and after per old area (a merged file counts once for each old area that feeds it)."""
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    olds = defaultdict(set)
    news = defaultdict(set)
    lines = defaultdict(int)
    for p, (n, _t) in files.items():
        parts = p[len(SRC) + 1:].split("/")
        a = "/".join(parts[:2]) if parts[0] in ("lyn", "rabbids", "host") else parts[0]
        olds[a].add(p)
        lines[a] += n
    for r in rows:
        parts = r["old_path"][len(SRC) + 1:].split("/")
        a = "/".join(parts[:2]) if parts[0] in ("lyn", "rabbids", "host") else parts[0]
        news[a].add(r["new_path"])
    print("| old area | files before | files after | lines |")
    print("|---|---|---|---|")
    for a in sorted(olds):
        print("| `%s` | %d | %d | %s |" % (a, len(olds[a]), len(news[a]), format(lines[a], ",")))
    tb = sum(len(v) for v in olds.values())
    allnew = {r["new_path"] for r in rows}
    print("| all | %d | %d | %s |" % (tb, len(allnew), format(sum(lines.values()), ",")))


def top_tree(depth):
    """The new tree to `depth` folders below engine/src, with file counts."""
    files = read_tree()
    claimed = build(files)
    rows = make_rows(files, claimed)
    cnt = defaultdict(set)
    for r in rows:
        parts = r["new_path"][len(SRC) + 1:].split("/")
        for d in range(1, min(depth, len(parts) - 1) + 1):
            cnt["/".join(parts[:d])].add(r["new_path"])
    for k in sorted(cnt):
        print("%s%s/  %d" % ("  " * k.count("/"), k.split("/")[-1], len(cnt[k])))


# what each behaviour class does, in a few words (from the header comments and docs/player.md, docs/gameplay/zombies.md)
WHAT = {
    "Behaviour": "the base: enter, update (running/done/failed/aborted), stop, exit; priority, channels, blocked channels",
    "BehaviourAction": "base of the behaviours that play an action or a generic action on the puppet",
    "BehaviourDeath": "the death: ragdoll, rebirth hand-off, the death screen's timing",
    "BehaviourDecay": "the corpse's decay after death",
    "BehaviourHit": "base of every hit reaction (the hit's action, its landing)",
    "BehaviourHitLanding": "the landing after a knock-back",
    "BehaviourHitSurface": "the reaction to the surface that was hit",
    "BehaviourHandle": "a started behaviour as the manager keeps it",
    "BehaviourManager": "enters, updates, stops behaviours by priority and channel; the per-actor scheduler",
    "BehaviourPairedAction": "base of a paired animation between two actors (grab, finisher)",
    "BehaviourTable": "an actor's slots: id, factory, priority, channels, blocked channels (player 0x60 slots, zombies')",
    "BehaviourBurn": "the zombie burning",
    "BehaviourBurnDeath": "the burning zombie's death",
    "BehaviourChase": "the zombie runs at its target",
    "BehaviourDelayedAction": "a generic action played after a delay",
    "BehaviourEnvironmentGrab": "base of the grabs through the environment (paired phases)",
    "BehaviourCrouchGrab": "a zombie grabs the player out of a crouch area",
    "BehaviourLadderGrab": "a zombie grabs the player on a ladder",
    "BehaviourFall": "the zombie falling",
    "BehaviourFinishHimFreeze": "the zombie held still during the player's finisher",
    "BehaviourGenericAction": "plays a generic action on the zombie's puppet",
    "BehaviourGrab": "the grab-bite on the player",
    "BehaviourHitExplosion": "the zombie's reaction to an explosion",
    "BehaviourHitReaction": "the zombie's hit reaction (standing, by hit kind)",
    "BehaviourHitReactionDown": "the zombie knocked down",
    "BehaviourHitReactionRagdoll": "the zombie thrown into a ragdoll",
    "BehaviourMoveAndPlay": "path move that plays an action on arrival",
    "BehaviourPairedBunny": "the zombie's side of a paired action",
    "BehaviourPathMove": "the zombies' path follower (steering, links, doors, 0x300 bytes)",
    "BehaviourPlayAction": "base: play one action",
    "BehaviourPlayGeneric": "play one generic action",
    "BehaviourPrepareAttack": "walk to attack range and prepare",
    "BehaviourPunch": "the zombie's punch",
    "BehaviourScream": "the screamer's scream",
    "BehaviourScriptedMove": "a move ordered by a script",
    "BehaviourSpit": "the spitter's spit",
    "BehaviourJammerTeleport": "the radar jammer's teleport",
    "BehaviourWaitUpright": "wait until the zombie stands again",
    "BehaviourAfterRaise": "what follows raising a weapon",
    "BehaviourAim": "aiming (arms up, camera)",
    "BehaviourAimEnd": "lowering the aim",
    "BehaviourArms": "the arms' locomotion action layer",
    "BehaviourArmsAim": "the arms while aiming",
    "BehaviourBackpack": "opening the backpack",
    "BehaviourCommode": "hiding in a commode/wardrobe (enter, stay, leave)",
    "BehaviourCrouchIn": "going into a crouch",
    "BehaviourCrouched": "staying crouched",
    "BehaviourDeepWater": "wading and swimming in deep water",
    "BehaviourFatalFall": "the fall that kills",
    "BehaviourFinishHim": "the finisher on a downed zombie",
    "BehaviourForcedMove": "a move forced by a script or a zone",
    "BehaviourForcedMoveEnd": "the end of a forced move",
    "BehaviourInteraction": "using an interactive object (slot 0x34)",
    "BehaviourInteraction35": "the same with another slot (0x35)",
    "BehaviourExtractVirucide": "extracting the virucide from a body",
    "BehaviourLadder": "climbing a ladder",
    "BehaviourMeleeAttack": "the melee swing (a Shoot specialisation)",
    "BehaviourMountedWeapon": "using a mounted weapon",
    "BehaviourObstacle": "vaulting a low obstacle",
    "BehaviourPairedPlayer": "the player's side of a paired action (being grabbed)",
    "BehaviourPlayerAction": "plays one action on the player",
    "BehaviourPlayerHit": "the player's hit reaction, first person",
    "BehaviourPlayerHitExplosion": "the player's explosion reaction",
    "BehaviourPlayerHitThird": "the player's hit reaction, third person",
    "BehaviourPush": "the shove",
    "BehaviourRefire": "the delay before the next shot",
    "BehaviourReload": "the reload",
    "BehaviourRun": "running",
    "BehaviourScanner": "using the scanner",
    "BehaviourShoot": "the shot",
    "BehaviourShootRelease": "releasing a continuous attack",
    "BehaviourSleep": "sleeping in a bed",
    "BehaviourSlide": "sliding under an obstacle",
    "BehaviourStaminaRefill": "stamina refilling",
    "BehaviourStandStill": "standing still",
    "BehaviourUTurn": "the quick turn",
    "BehaviourWalk": "walking",
    "BehaviourWeaponClear": "putting the weapon away",
    "BehaviourWeaponCurrent": "selecting the current weapon",
    "BehaviourWeaponSwitch": "switching weapons",
}


def behaviours_md():
    """One row per class declared under rabbids/behaviours: size, slot id, vtable, base, and its family file."""
    files = read_tree()
    target_of = {}
    for target, stems in GROUPS_RABBIDS.items():
        if target.startswith("Behaviours/"):
            for s in stems:
                target_of[s] = split_ext(target)[0]
    rows = []
    for p, (n, txt) in sorted(files.items()):
        rel = p[len(SRC) + 1:]
        if not rel.startswith("rabbids/behaviours/") or not rel.endswith(".h"):
            continue
        stem = rel[len("rabbids/"):-2]
        cpp = p[:-2] + ".cpp"
        nc = files[cpp][0] if cpp in files else 0
        for m in re.finditer(r"^class\s+(\w+)(?:\s+final)?\s*(?::\s*public\s+(\w+))?\s*\{", txt, re.M):
            name, base = re.sub(r"^zd_", "", m.group(1)), re.sub(r"^zd_", "", m.group(2) or "")
            pre = txt[:m.start()]
            lm = re.search(r"((?://[^\n]*\n)+)\s*$", pre)
            cc = " ".join(l.strip()[2:].strip() for l in lm.group(1).strip().split("\n")) if lm else ""
            fm = re.search(r"((?://[^\n]*\n)+)", txt)
            fc = " ".join(l.strip()[2:].strip() for l in fm.group(1).strip().split("\n")) if fm else ""
            multi = len(re.findall(r"^class\s", txt, re.M)) > 2
            rx_id = r"[Bb]ehaviours?\s+(0x[0-9A-Fa-f]+|\d+)|slot\s+(0x[0-9A-Fa-f]+)"
            idm = re.search(rx_id, cc) or (None if multi else re.search(rx_id, fc))
            vt = re.search(r"vtable\s+(0x[0-9A-Fa-f]+)", cc) or (None if multi else re.search(r"vtable\s+(0x[0-9A-Fa-f]+)", fc))
            rows.append((name, base, stem, n, nc, (idm.group(1) or idm.group(2)) if idm else "", vt.group(1) if vt else "",
                         target_of.get(stem, "?")))
    print("| class | base | slot | vtable | lines (h + cpp) | what it does | family file |")
    print("|---|---|---|---|---|---|---|")
    for name, base, stem, nh, nc, sid, vt, tgt in rows:
        print("| %s | %s | %s | %s | %d + %d | %s | %s |" % (name, base or "-", sid or "-", vt or "-", nh, nc, WHAT.get(name, ""), tgt))
    print(len(rows), "classes")


def modules_md():
    print("| old folder | new folder | new namespace | LyN tag | what the original calls it | notes |")
    print("|---|---|---|---|---|---|")
    for old, new, tag, orig, note in MODULES:
        print("| `lyn/%s` | `LyN/%s` | `LyN::%s` | %s | %s | %s |" % (old, new, new, tag, orig, note))


# --------------------------------------------------------------------------------------------------
# Wave 2c: the moves of the committed map, level by level (the file-level plan for tools/cleanup_move.py)
# --------------------------------------------------------------------------------------------------
TOP_FOLDERS = {"abi": "Abi", "gear": "Gear", "lyn": "LyN", "rabbids": "Rabbids", "host": "Host"}


def read_map(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def file_name(row):
    """The name the file has in the tree before its merge: its old name, or the `file=NAME` of the row's notes (a file
    that was a `move` in wave 2c is named after its class already and is merged into another file later)."""
    m = re.search(r"file=([^;]+)", row.get("notes", ""))
    return m.group(1).strip() if m else os.path.basename(row["old_path"])


def map_destinations(rows):
    """{old path: the path the file has once folders are final (`dirs`) and once names are final (`files`)}.
    A `move` row takes its new path; a `merge-into` or `split` row goes to the new path's folder and keeps its own
    file name (the merge is wave 4 or 5; a split's second row is the same file). Two files that would take one name in
    one folder (`obj/modifier.h` and `obj/group/modifier.h` both go to `LyN/Objects`) keep the name of the one in the
    parent folder; the other takes its old folder's name in front (`group_modifier.h`)."""
    dirs, final = {}, {}
    for r in rows:
        old, new, action = r["old_path"], r["new_path"], r["action"]
        if old in final:
            continue  # a split's later rows
        if action == "move":
            dirs[old] = os.path.dirname(new) + "/" + os.path.basename(old)
            final[old] = new
        else:
            dirs[old] = final[old] = os.path.dirname(new) + "/" + file_name(r)
    by_name = defaultdict(list)
    for old, d in dirs.items():
        by_name[d.lower()].append(old)
    for name, olds in by_name.items():
        if len(olds) > 1:
            olds.sort(key=lambda o: o.count("/"))
            for o in olds[1:]:
                parent = os.path.basename(os.path.dirname(o))
                new = os.path.dirname(dirs[o]) + "/" + parent + "_" + os.path.basename(o)
                dirs[o] = new
                if final[o] == name or final[o].lower() == name:
                    final[o] = new
    return dirs, final


def read_ledger(path):
    step = {}
    if path and os.path.exists(path):
        for line in open(path):
            line = line.strip()
            if line:
                a, b = line.split(",")
                step[a] = b
    return step


def where_now(old, step):
    seen = 0
    while old in step and seen < 20:
        old = step[old]
        seen += 1
    return old


def level_target(level, old, dirs, final):
    if level == "top":
        parts = old.split("/")
        parts[2] = TOP_FOLDERS.get(parts[2], parts[2])
        return "/".join(parts)
    return dirs[old] if level == "dirs" else final[old]


def moves_cmd(level, csv_path, ledger):
    if level == "relocate":
        for tree_path, step0 in read_relocations(RELOCATIONS).values():
            print("%s,%s" % (tree_path, step0))
        return 0
    rows = read_map(csv_path)
    dirs, final = map_destinations(rows)
    step = read_ledger(ledger)
    out = []
    for old in dirs:
        now = where_now(old, step)
        if level == "top":
            new = level_target("top", now, dirs, final)
        elif level == "dirs":
            new = dirs[old]
        else:
            new = final[old]
        if new != now:
            out.append((now, new))
    for a, b in out:
        print("%s,%s" % (a, b))
    return 0


RELOCATIONS = os.path.join(REPO, "docs/after-finishing/target-structure-relocations.csv")


def read_relocations(path):
    """{old path: (tree path, step-0 path)} of the files the 2026-11-16 review moved or renamed after wave 2c."""
    if not path or path == "none" or not os.path.exists(path):
        return {}
    with open(path, newline="") as f:
        return {r["old_path"]: (r["tree_path"], r["step0_path"]) for r in csv.DictReader(f)}


def tree_paths(rows, level, reloc):
    """{old path: where the file is in the tree for LEVEL}: a file with a pending relocation is at its tree path."""
    dirs, final = map_destinations(rows)
    out = {}
    for old in dirs:
        out[old] = dirs[old] if level == "dirs" else final[old]
        if old in reloc:
            out[old] = reloc[old][0]
    return out


def line_count(path):
    try:
        with open(os.path.join(REPO, path), "rb") as f:
            return f.read().count(b"\n")
    except OSError:
        return None


def registered_classes():
    """The class names the gamecode registers (`kClassName`), the only names that may keep an underscore."""
    out = subprocess.run(["grep", "-rhoE", r'kClassName *= *"[A-Za-z_]+::[A-Za-z0-9_]+"', os.path.join(REPO, SRC)],
                         capture_output=True, text=True).stdout
    return set(re.findall(r'"[A-Za-z_]+::([A-Za-z0-9_]+)"', out))


# registered by the DLL without a creator (abstract), so no `kClassName` in our code
ABSTRACT_REGISTERED = {"BaseEnemy_Puppet"}
LINE_CAP = 1250
PASCAL = re.compile(r"^[A-Z][A-Za-z0-9]*$")


def distinct_targets(rows):
    """{new path: [old paths]} for every row but a split's later parts of the same new path."""
    out = OrderedDict()
    for r in rows:
        lst = out.setdefault(r["new_path"], [])
        if r["old_path"] not in lst:
            lst.append(r["old_path"])
    return out


def lint_cmd(csv_path, reloc_path):
    rows = read_map(csv_path)
    reloc = read_relocations(reloc_path)
    where = tree_paths(rows, "files", reloc)
    targets = distinct_targets(rows)
    registered = registered_classes() | ABSTRACT_REGISTERED
    errors = []
    lowered = defaultdict(set)
    for new in targets:
        lowered[new.lower()].add(new)
        base = os.path.splitext(os.path.basename(new))[0]
        if base.endswith(".plist"):
            base = base[:-6]
        if not PASCAL.match(base) and not (base in registered and re.match(r"^[A-Z][A-Za-z0-9_]*$", base)):
            errors.append("name is not PascalCase and not a registered class: " + new)
        for part in os.path.dirname(new)[len(SRC) + 1:].split("/"):
            if not PASCAL.match(part) and part not in registered:
                errors.append("folder name is not PascalCase: " + new)
    for k, v in lowered.items():
        if len(v) > 1:
            errors.append("case collision: " + ", ".join(sorted(v)))
    notes = {r["new_path"]: r["notes"] for r in rows}
    stems = defaultdict(set)
    for r in rows:
        if r["action"] in ("merge-into", "move"):
            stems[os.path.splitext(r["new_path"])[0]].add(os.path.splitext(where[r["old_path"]])[0])
    for stem, srcs in stems.items():
        if len(srcs) > 8:
            errors.append("%d source stems in one merged file: %s" % (len(srcs), stem))
    for new, olds in targets.items():
        if not new.endswith((".cpp", ".mm", ".h")):
            continue
        if any(r["new_path"] == new and ("part " in r["notes"] and "/" in r["notes"]) for r in rows):
            continue  # the planned parts of a split file: their sizes are the rewrite's
        lines = [line_count(w) for w in sorted({where[o] for o in olds})]  # a merged file's rows all name it: count it once
        total = sum(n for n in lines if n)
        if total > LINE_CAP and not any("documented giant" in r["notes"] for r in rows if r["new_path"] == new):
            errors.append("%d lines (cap %d), not a documented giant: %s" % (total, LINE_CAP, new))
    groups = defaultdict(list)
    for r in rows:
        if r["action"] == "merge-into":
            groups[r["merge_group"]].append(r)
    for g, rs in groups.items():
        for r in rs:
            if not g:
                errors.append("merge-into row without a merge_group: " + r["old_path"])
    for e in errors:
        print("ERROR", e)
    print("lint: %d target files, %d rows, %d errors" % (len(targets), len(rows), len(errors)))
    return 1 if errors else 0


def family_of(path):
    parts = path[len(SRC) + 1:].split("/")
    if parts[0] in ("LyN", "Rabbids", "Host") and len(parts) > 2:
        return parts[0] + "/" + parts[1]
    return parts[0]


def report_cmd(csv_path, reloc_path):
    """Per family: source files in, target files out, target stems (a header and its source are one stem), the median
    and the largest stem in lines, and the stems and the .cpp/.mm files under 150 lines. The planned parts of a split
    file and the CMake and plist files have no size and are left out of the line columns."""
    rows = read_map(csv_path)
    reloc = read_relocations(reloc_path)
    where = tree_paths(rows, "files", reloc)
    targets = distinct_targets(rows)
    fam_in = defaultdict(set)
    for r in rows:
        fam_in[family_of(r["new_path"])].add(r["old_path"])
    fam_files = defaultdict(int)
    stem_lines = defaultdict(int)
    cpp_small = defaultdict(int)
    for new, olds in targets.items():
        fam = family_of(new)
        fam_files[fam] += 1
        parts = [r for r in rows if r["new_path"] == new]
        if any("part " in r["notes"] and "/" in r["notes"] for r in parts) or not new.endswith((".cpp", ".mm", ".h")):
            continue
        n = sum(line_count(w) or 0 for w in sorted({where[o] for o in olds}))
        stem_lines[(fam, os.path.splitext(new)[0])] += n
        if new.endswith((".cpp", ".mm")) and n < 150:
            cpp_small[fam] += 1
    print("| family | files in | files out | stems | median stem | largest stem | stems under 150 | .cpp under 150 |")
    print("|---|---|---|---|---|---|---|---|")
    tot = [0, 0, 0, 0, 0]
    for fam in sorted(fam_files):
        st = sorted((n, k) for (f, k), n in stem_lines.items() if f == fam)
        med = st[len(st) // 2][0] if st else 0
        big = st[-1] if st else (0, "")
        small = len([1 for n, _ in st if n < 150])
        print("| `%s` | %d | %d | %d | %d | %d (`%s`) | %d | %d |" % (fam, len(fam_in[fam]), fam_files[fam], len(st), med, big[0],
                                                                  os.path.basename(big[1]), small, cpp_small[fam]))
        for i, v in enumerate((len(fam_in[fam]), fam_files[fam], len(st), small, cpp_small[fam])):
            tot[i] += v
    print("| all | %d | %d | %d | | | %d | %d |" % tuple(tot))
    return 0


def verify_cmd(level, csv_path, reloc_path=RELOCATIONS):
    rows = read_map(csv_path)
    reloc = read_relocations(reloc_path)
    dirs, final = map_destinations(rows)
    tree = set(subprocess.check_output(["git", "ls-files", SRC], text=True, cwd=REPO).split("\n")) - {""}
    tree = {p for p in tree if not p.endswith("/README.md")}  # the READMEs of step 6 are not source files of the map
    want = set()
    for old in dirs:
        if level == "top":
            parts = old.split("/")
            parts[2] = TOP_FOLDERS.get(parts[2], parts[2])
            want.add("/".join(parts))
        elif old in reloc:
            want.add(reloc[old][0])
        else:
            want.add(dirs[old] if level == "dirs" else final[old])
    errors = 0
    for p in sorted(want - tree):
        print("missing  " + p)
        errors += 1
    for p in sorted(tree - want):
        print("unexpected  " + p)
        errors += 1
    print("%s: %d files expected, %d in the tree, %d differences (%d relocations pending)"
          % (level, len(want), len(tree), errors, len(reloc)))
    return 1 if errors else 0


GENERATOR_COMMANDS = ("csv", "check", "counts", "behaviours", "areas", "tree", "small", "modules")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    args = sys.argv[3:] if cmd in ("moves", "verify") else sys.argv[2:]
    opts = {"--csv": os.path.join(REPO, "docs/after-finishing/target-structure.csv"), "--ledger": "",
            "--relocations": RELOCATIONS}
    for i in range(0, len(args) - 1, 2):
        if args[i] in opts:
            opts[args[i]] = args[i + 1]
    if cmd in GENERATOR_COMMANDS:
        print("the generator reads the tree as it was before wave 2 (lyn, rabbids, host); the committed CSV is the "
              "record now (see the top of this file)")
        sys.exit(2)
    elif cmd == "moves":
        sys.exit(moves_cmd(sys.argv[2], opts["--csv"], opts["--ledger"]))
    elif cmd == "verify":
        sys.exit(verify_cmd(sys.argv[2], opts["--csv"], opts["--relocations"]))
    elif cmd == "lint":
        sys.exit(lint_cmd(opts["--csv"], opts["--relocations"]))
    elif cmd == "report":
        sys.exit(report_cmd(opts["--csv"], opts["--relocations"]))
    else:
        print(__doc__)
        sys.exit(2)
