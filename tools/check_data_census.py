#!/usr/bin/env python3
"""The data censuses (docs/formats/census.md) against the engine: what the shipped data names, and what the
gamecode and the engine register or read.

  methods   every trigger method the data calls (the AI instances' and the event lists') is registered by the
            gamecode (`--script-methods`); every trigger finds an AI instance of its class on its target, but
            the seven that name a prefab model without one
  classes   the AI classes the gamecode doesn't register are the ones census.md 2 lists, none of which has a
            frame of logic a level reaches that the gamecode lacks (the six that had, CheckPoint,
            SFX_MaterialSetup, ProhibitedPlayerZombie, Section_LD, AimingHelper and AimingHelpManager, are registered)
  headers   the component classes whose files lack the header's apply or render bit, and the ones the engine
            reads it for (census.md 2)
  animation what the shipped animations and trees use (census.md 3): two animations with per-joint weights, no
            bit-packed or user channels, anim and mix nodes only
  weights   the per-joint weights through the animation job (`zd_dump --check-edge-weights`)
  movers    the AI_Mover instances' seven combinations (the live runs are tools/check_movers.py)
  bypass    the sequencers' whole-sequencer bypass fields and their sequences' own m_Skip (scripts.md 3)
  scr       no shipped library procedure holds a wait opcode (scripts.md 6)
  known bugs  the horde spawn point indices and the type 3 ladders' parts (known-bugs 111, 34)
  skeletons   every shipped .skn is version 21 with no morph targets, and the one .sld is version 6 (open-traces
            OT-1229, OT-1240)
  dead classes  no object of the data instances the gamecode classes only dead code reaches (GenericEnemy_Actor,
            which alone writes the Actor's six effect records, GenericAttack, NemesisActor, BunnyActorShield,
            AI_WolfTrap: open-traces OT-1225, OT-1227, OT-0686)
  zones     a CheckPoint's zone makes its object the player's spawn (ZD_CHECKPOINT_TRACE); a death inside a
            ProhibitedPlayerZombie zone puts the dead survivor's zombie at the zone's object

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

PYTHON = sys.executable

# census.md 2: the classes of the data the gamecode doesn't register, none of them with logic a level reaches
UNREGISTERED = {
    "rabbids::AutoTestPathNode",
    "rabbids::RTSPickableObject", "rabbids::TextDisplayer", "rabbids::SoundLimit",
    "rabbids::Crystal", "rabbids::CrystalPuppet", "rabbids::CrateItem", "rabbids::EnergyItem",
    "rabbids::AI_Spawner_Multiple", "rabbids::APPDefend", "rabbids::APPDoorHacking", "rabbids::APPOnline",
    "rabbids::APPPaintSpray", "rabbids::AppDRC", "rabbids::AppFPS",
    "rabbids::AppRadar", "rabbids::AsyncDownloadManager", "rabbids::BonjourMadame", "rabbids::CAM_DebugEntityCamera",
    "rabbids::ChillManager", "rabbids::ControlTuner", "rabbids::CoverManager", "rabbids::DifficultyManager",
    "rabbids::DoorInteraction", "rabbids::LeaderboardManager", "rabbids::Message", "rabbids::MessageManager",
    "rabbids::NetworkManager", "rabbids::OnlineNotificationManager", "rabbids::PlayerItemMineActor",
    "rabbids::PlayerItemMinePuppet", "rabbids::PlayerItemTurret", "rabbids::PlayerItemTurretPuppet",
    "rabbids::Projectile_Fluide", "rabbids::ProjectilesEffectsManager", "rabbids::Puppet", "rabbids::REDGlobalManager",
    "rabbids::RumbleManager", "rabbids::ScoreboardManager", "rabbids::TrackingGlobalManager",
    "rabbids::TrackingManager", "rabbids::TrapManager", "rabbids::ZombiFriendManager",
}


def run(*args, env=None, check=True):
    result = subprocess.run(args, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True,
                            env={**os.environ, **(env or {})})
    if check:
        assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def zombi(folder, *args, env=None):
    return run(*HEADLESS, str(DATA), *args,
               env={"ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config"), **(env or {})})


def census(folder):
    """Registries from the engine, then the censuses of the data (one index of the archives each)."""
    methods, _ = zombi(folder, "--wog", "M00_Nightmare", "--script-methods")
    (folder / "methods.txt").write_text(methods)
    classes, _ = zombi(folder, "--wog", "M00_Nightmare", "--script-classes")
    (folder / "classes.txt").write_text(classes)
    scripts = str(ROOT / "tools/level_scripts.py")
    out, _ = run(PYTHON, scripts, str(DATA), "--methods", "--registered", str(folder / "methods.txt"), "--bindings",
                 "--classes", "--registered-classes", str(folder / "classes.txt"))
    return out


def methods_and_bindings(out):
    called = re.search(r"^(\d+) methods, (\d+) calls \((\d+) in event lists\)$", out, re.M)
    assert called and tuple(map(int, called.groups())) == (169, 6600, 298), called and called.groups()
    assert re.search(r"^0 of them not registered by the gamecode$", out, re.M), "a called method isn't registered"
    bound = {m[1]: int(m[0]) for m in re.findall(r"^\s*(\d+) bound \((AI instances|event lists)\)$", out, re.M)}
    assert bound == {"AI instances": 6295, "event lists": 298}, bound
    unbound = re.findall(r"^\s*(\d+) rabbids::Door::(\w+): no AI on (\S+); e\.g\. (\S+)$", out, re.M)
    assert sum(int(n) for n, *_ in unbound) == 7, unbound
    assert {t for _, _, t, _ in unbound} == {"PFB_GPE_MetalShutterDoor.obj", "PFB_GPE_Door_WoodCardLock_80.obj"}, unbound
    assert "derives from the class" not in out and "has other AI classes" not in out, "a trigger needs a base-class walk"
    print("ok  methods: 169 called (6,600 calls, 298 in event lists), all registered; 6,295 + 298 triggers bind "
          "exactly, the 7 unbound name a prefab model without a Door (M02's shutter, two Nursery sound kits)")


def classes(out):
    listed = set(re.findall(r"^\s*\d+ objects \(\d+ applied at load\),\s+\d+ level states\s+(\S+)\s+e\.g\.", out, re.M))
    assert re.search(r"^43 of the classes are not registered by the gamecode$", out, re.M), out[-300:]
    assert listed == UNREGISTERED, (sorted(listed - UNREGISTERED), sorted(UNREGISTERED - listed))
    assert not listed & {"rabbids::CheckPoint", "rabbids::SFX_MaterialSetup", "rabbids::ProhibitedPlayerZombie",
                         "rabbids::Section_LD", "rabbids::AimingHelper", "rabbids::AimingHelpManager"}
    print("ok  classes: 169 in the data, 43 not registered (census.md 2); CheckPoint, SFX_MaterialSetup, "
          "ProhibitedPlayerZombie, Section_LD, AimingHelper and AimingHelpManager are")


def skeletons_and_music():
    """Open-traces OT-1229 and OT-1240: the loaders skip what no shipped file has.

    The skeleton loader (0x635D20) reads morph targets when b_HasMorph is set (0x636950) and the engine's reader
    stops with a warning there: all 54 shipped .skn parse (version 21, b_HasMorph 0). The music description's loader
    (0x81A1B0) reads a tail that versions below 6 have and the engine's drops: the one shipped .sld, ZombiU_Musics,
    is version 6."""
    sys.path.insert(0, str(ROOT / "tools"))
    from level_scripts import Data
    from zombi import skeleton
    from zombi.resource import Resource
    import data_census

    d = Data(DATA, DATA.parent)
    parsed = sum(1 for _, _, blob in data_census.entries(d, ".skn") if skeleton.parse_skeleton(blob))
    assert parsed == 54, parsed
    music = [(name, Resource(blob).version) for _, name, blob in data_census.entries(d, ".sld")]
    assert music == [("ZombiU_Musics.sld", 6)], music
    print("ok  skeletons and music: 54 .skn parse (version 21, no morph targets); the one .sld, ZombiU_Musics, is version 6")


def dead_classes():
    """The classes whose code nothing in the data reaches (open-traces OT-1225, OT-1227, OT-0686).

    GenericEnemy_Actor's update (0x100BB810) is the only caller of 0x100BBE10, whose only call is the Actor's effect
    record writer 0x10253D10 (+0x330..+0x344), so with no such object the six records stay empty; AI_WolfTrap alone
    sends the wolf trap's paf and enters the brain states 0x15 to 0x18 that no zombie enters otherwise."""
    out, _ = run(PYTHON, str(ROOT / "tools/level_scripts.py"), str(DATA), "--classes")
    pattern = r"^\s*\d+ objects \(\d+ applied at load\),\s+\d+ level states\s+(\S+)\s+e\.g\."
    listed = set(re.findall(pattern, out, re.M))
    assert len(listed) == 169, len(listed)
    dead = {"rabbids::GenericEnemy_Actor", "rabbids::GenericAttack", "rabbids::NemesisActor",
            "rabbids::BunnyActorShield", "rabbids::AI_WolfTrap"}
    assert not listed & dead, sorted(listed & dead)
    assert {"rabbids::BunnyActor", "rabbids::AI_Spawner_Template"} <= listed, "the class listing didn't parse"
    print("ok  dead classes: none of GenericEnemy_Actor, GenericAttack, NemesisActor, BunnyActorShield, AI_WolfTrap is "
          "instanced (169 classes, 553 level states): the Actor's effect records have no writer, the wolf trap's states "
          "are never entered")


def data_censuses():
    out, _ = run(PYTHON, str(ROOT / "tools/data_census.py"), str(DATA), "animation", "modifiers", "zones", "fields",
                 "movers", "skips", "scr", "hordes", "ladders", "dynamics", "groups", "controls", "worldmods", "fauna")
    assert "bit-packed channels (header +0x26 != 0): 0" in out
    assert "per-joint weight bytes (+0x28 != 0): 2" in out
    assert "constant user channels: 0; animated user channels: 0" in out
    assert "node types: {'mix': 212, 'anim': 320}" in out and "mix modes: {0: 212}" in out
    print("ok  animation: 1,542 animations (two with per-joint weights, none bit-packed or with user channels), "
          "1,695 actions whose trees hold anim and mix (mode 0) nodes only")

    wanted = {"ZDE": ("19 ZDE zone", 2607, 208, 0), "MTN": ("68 MTN motion", 18780, 28, 0),
              "AI": ("69 AI", 8034, 202, 0), "TRG": ("39 TRG trail", 4, 2, 2), "SKM": ("22 SKM sound kit", 2023, 1291, 3)}
    for name, (label, files, no_apply, no_render) in wanted.items():
        m = re.search(rf"^{re.escape(label)}\s+(\d+)\s+(\d+)\s+(\d+)\s", out, re.M)
        assert m and tuple(map(int, m.groups())) == (files, no_apply, no_render), (name, m and m.groups())
    # M003 (OT-0178): the sound manager's zones are the zone modifiers of ID 5, and no shipped .zde has that ID
    assert "zone IDs (header mu16_ID): {0: 2435, 4: 8, 11: 8, 13: 45, 14: 91, 15: 20}" in out
    print("ok  headers: files without the apply bit: 208 of 2,607 zones, 28 of 18,780 motion modifiers, 202 of 8,034 AI "
          "instances, 2 of 4 trails (the engine reads it for every one)")
    m = re.search(r"^104 AI_Mover instances$", out, re.M)
    assert m, "the AI_Mover census"
    print("ok  movers: 104 AI_Mover instances in 7 (reach, cycles, rotation, start) combinations")
    # census.md 5: the combinations and their sizes, the live checks of tools/check_movers.py
    combos = re.search(r"\(reach type, cycles, continuous rotation, automatic start\): (\{.*\})", out)
    assert combos and eval(combos[1]) == {(1, -1, 1, 1): 39, (1, 0, 0, 0): 33, (1, 0, 0, 1): 16, (0, 0, 0, 0): 11,
                                          (0, 1, 0, 1): 2, (1, -1, 0, 1): 2, (0, 0, 0, 1): 1}, combos and combos[1]
    print("ok  movers: (1,-1,1,1) 39, (1,0,0,0) 33, (1,0,0,1) 16, (0,0,0,0) 11, (0,1,0,1) 2, (1,-1,0,1) 2, (0,0,0,1) 1")

    # scripts.md 3: the whole-sequencer bypass fields in 92 of the 797 sequencers (75 objects, 116 execs in 57) and the
    # sequences' own m_Skip (80 objects to apply, 39 to hide, 374 execs): both replay at a restore
    assert re.search(r"^797 Sequencer_LD instances, 1614 sequences$", out, re.M)
    for field, count in (("sequencers with any", 92), ("m_SkipTriggers (sequencers)", 57)):
        m = re.search(rf"whole-sequencer {re.escape(field)}\s+(\d+)$", out, re.M)
        assert m and int(m[1]) == count, (field, m and m[1])
    assert "sequences' m_Skip entries: {'m_ExecTriggers': 374, 'm_ToDeactivate': 39, 'm_ToActivate': 80}" in out
    print("ok  bypass: 92 of 797 sequencers hold a whole-sequencer bypass, 1,614 sequences' own m_Skip hold 80 + 39 objects "
          "and 374 execs")

    # known-bugs 111: every spawn point index of every horde's waves is inside its horde's point list; 34: both
    # type 3 ladders have both parts
    assert "25 AI_Horde instances, 32 waves" in out and \
        "waves with a spawn point index filter: 29, 76 indices, 0 at or past the horde's point list" in out, "hordes"
    assert len(re.findall(r"type 3 \S+: parts \['[^']+', '[^']+'\], missing 0", out)) == 2 and \
        "39 Ladder instances by type: {0: 19, 1: 15, 3: 2, 5: 3}" in out, "ladders"
    print("ok  known bugs: the 76 spawn point indices of 29 waves in 25 hordes are inside their lists (111); both type 3 "
          "ladders have both parts (34)")

    # open-traces A1 (census.md 7.4): what the DYN, the group natives, the object control flags and the worlds' own
    # modifiers never reach. The DYN's flag 2 (local frame) and the contact turn for a shape off the object's axis:
    # 11 .dyn files, 16 spheres, none off the axis; OBJ_PosSetCut's flag 8 stays
    assert "11 .dyn files, shapes {'sphere': 16}" in out and \
        "shapes whose centre is off the object's vertical axis: 0" in out, "dynamics"
    # the group exclusion of the aim scan's sight ray: no object with a group component has an AI instance
    assert "objects with a group component: 804, of them with an AI instance: 0" in out, "groups"
    # obj+0x14 bit 26 ('initialised already', 0x632250) is in no file; the header bit 6 (modifier flag 0x40) only in
    # sound kits, which are no world's own modifiers: a world's init sets 0x40 on its own (0x6A2C40)
    assert "41326 objects; with control flag 0x4000000 (obj+0x14 bit 26, 0x632250's 'initialised already'): 0" in out
    assert "{'SKM sound kit': 38, 273: 87}" in out, "controls"
    # physics.md 8: an object applies its modifiers in the list's order, so the AI tick is before the DYN's by data
    assert "objects with a DYN and an AI instance: 10, the AI listed first in 6" in out, "frame order"
    # the worlds list RDP, AI, SCR (loaded), NET, NAV_ and LML modifiers: the gamecode asks for class 0x28 (RDP) only
    assert "world modifiers by tag: {'AI': 111, 'LML': 52, 'NAV_': 120, 'NET': 3, 'RDP': 141, 'SCR': 23}" in out, "worldmods"
    # open-traces OT-0394: no animal has a zone, so no zone paf reaches one (the zone queries answer zone pairs only);
    # OT-0388: no object starts in the engine's list 2 (the AI director's update waits on one) or 1, 3, 4
    assert "GPE_Raven objects: 237, with a ZDE zone (role 19): 0" in out, "fauna"
    assert "41326 objects; list bits set (m_ListFlagInit): {0: 307, 5: 92, 6: 29, 7: 9, 15: 2}" in out, "list bits"
    print("ok  fauna: none of the 237 animals has a zone (no zone paf reaches one); no object starts in the object lists "
          "1 to 4 (the AI director's update never runs)")
    print("ok  open traces: 11 .dyn files hold 16 spheres on their axis; 804 group objects carry no AI instance; no "
          "object has control bit 26; header bit 6 only in sound kits; worlds list 141 RDP, 111 AI, 23 SCR (loaded) "
          "and 120 NAV_, 52 LML, 3 NET modifiers")

    # scripts.md 6: no shipped library procedure holds a wait opcode, so no wait is ever nested in a call
    assert re.search(r"library procedures: 149, with a wait opcode: 0$", out, re.M), "a library procedure waits"
    assert re.search(r"script functions: 6, with a wait opcode: 3$", out, re.M) and \
        re.search(r"rules: 85, with a wait opcode: 52$", out, re.M)
    print("ok  scr: the 149 library procedures hold no wait opcode (only 3 of 6 script functions and 52 of 85 rules wait)")


def weights():
    out, _ = run(os.environ.get("ZD_DUMP", str(ROOT / "engine/build/zd_dump")), str(DATA), "--check-edge-weights")
    assert "FAIL" not in out, out
    print("ok  weights: " + "; ".join(l.split("  ", 1)[1].strip() for l in out.splitlines() if l.startswith("ok")))


def zones(folder):
    # LD_Checkpoint($95D)_0 (MBukPa_M04M05_LD) at -40.34,-31.54,1.25: a player standing there takes it as the spawn
    _, err = zombi(folder / "in", "--wog", "M04M05_FrontGatesSASsheltertoFrontGates", "--start", "-40.34,-31.54,1.25,0",
                   "--input", "30 .", "--every", "1000", env={"ZD_CHECKPOINT_TRACE": "1"})
    taken = re.findall(r"^checkpoint t=([\d.]+) at (-?[\d.]+),(-?[\d.]+),(-?[\d.]+)$", err, re.M)
    assert len(taken) == 1 and abs(float(taken[0][1]) + 40.34) < 0.01, taken
    # (Not the world's origin: a zone whose object has just entered the world has its body at the origin until the first
    # step carries it, so a player standing exactly there is in every such zone for that frame, as in the exe)
    _, err = zombi(folder / "out", "--wog", "M04M05_FrontGatesSASsheltertoFrontGates", "--start", "20,20,0,0",
                   "--input", "30 .", "--every", "1000", env={"ZD_CHECKPOINT_TRACE": "1"})
    assert "checkpoint t=" not in err, err[-400:]
    print(f"ok  CheckPoint: the player in its zone makes it the level manager's spawn at {taken[0][0]} s, once; none elsewhere")

    # LD_ZDE_NoPlayersZombies($ADD)_1 (the Safe House's subway) at -35.369,-37.670,60.960, a box -3.6..2.07 x
    # -17.95..-3.33 x -0.5..3.05 in its space: a death at -36.14,-48.31 (inside) puts the zombie at the object, a
    # death in the hall at -11,-14.278 (outside) where it happened
    for name, start, expected in (("inside", "-36.14,-48.31,60.96,180", "-35.369 -37.670 60.960"),
                                  ("outside", "-11,-14.278,60.92,180", "-11.000 -14.278 60.913")):
        out, _ = zombi(folder / name, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", start, "--give",
                       "WPN_HandGunBrowningMP_Entity,6,9", "--input", "500 .;2 Enter;100 W;75 .", "--every", "20",
                       "--paf", "0x1008001,1000,2", "--paf-count", "1", "--flow", "--loot-zombie", "9.3")
        spawned = re.findall(r"flow death: player zombie spawned at (\S+ \S+ \S+), fake 0", out)
        assert spawned == [expected], (name, spawned)
    print("ok  ProhibitedPlayerZombie: a death inside a zone puts the survivor's zombie at the zone's object, "
          "outside it where the survivor died")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-data-census-") as tmp:
        folder = Path(tmp)
        out = census(folder)
        methods_and_bindings(out)
        classes(out)
        dead_classes()
        skeletons_and_music()
        data_censuses()
        weights()
        zones(folder)


if __name__ == "__main__":
    main()
