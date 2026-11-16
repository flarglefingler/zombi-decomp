#!/usr/bin/env python3
"""The world volumes (marker-sweep lane L5; open-traces OT-0010, OT-0066, OT-0073, OT-0081; docs/formats/census.md 7.2).

  hidden     the 264 objects whose visual lacks the 'rendered at start' bit (506 visuals): 184 are named by an AI
             instance's object field, an event track, a group or a table (the engine takes such an object into its
             world when it is first named, wor::Objects::levelObject, so its hidden visuals are shown where a script
             shows them), 80 are named by nothing that can act on an object (a world, a prefab group, a navigation
             net or a sound kit only places or points at it), 8 of those have an AI instance and are run anyway; the
             gamecode has no native that finds an object by name or key (no DLL call site), and the six objects of an
             object list are the rain splash spawners. So nothing a shipped script does shows a hidden visual of an
             object the engine does not run (the Safe House's crossable part, the DayRain fog volumes among the 72)
  particles  the 737 objects with a sector mask and a particle system, by their apply bits, and no .par without a slot
  scene      the Safe House's VFX world in its sector world (`zd_scene` with ZD_PARTICLE_VOLUMES=1): of 67 objects with a
             particle system 24 are prepared by the object pass (applied, the .par applies: their volume is the item's
             box, Particles/particle_volume.h) and 8 of them reach more sectors by their box than by their position; the
             others are placed as the volume object was made, a point

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import csv
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT

PYTHON = sys.executable


def run(*args, env=None):
    result = subprocess.run(args, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True,
                            env={**os.environ, **(env or {})})
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def census(*which):
    out, _ = run(PYTHON, str(ROOT / "tools/data_census.py"), str(DATA), *which)
    return out


def hidden():
    out = census("hidden")
    assert "objects with a visual whose header lacks the render bit: 264 (506 visuals)" in out, out[:400]
    assert "named by something that can show them: 184; named by nothing that can: 80" in out
    assert "of those named by nothing: 8 have an AI instance" in out and "72 are in no script's reach" in out
    assert re.search(r"^  unnamed DEC_MAP_SafeHouse_MC_Home_crossablepart\.obj\s+DAD037AB ", out, re.M), "the crossable part"
    for name in ("VFX_Fog_VolumeBig_1", "VFX_Fog_VolumeBig_2", "VFX_Fog_VolumeBig_3", "VFX_Fog_ShapeBig_1",
                 "VFX_Fog_ShapeBig_2", "VFX_Fog_ShapeBig_3"):
        assert re.search(rf"^  unnamed {name}\.obj\s", out, re.M), name
    assert "hidden-visual objects in an object list (m_ListFlagInit): 6 [('VFX_Rain_Buck_SurfaceSpawner.obj', '0x20')" in out
    assert "named objects by the referrer's kind: {'eve': 9, 'reflx': 178, 'tre': 2}" in out
    # the natives that would find an object by name or key have no call site in the DLL
    with open(ROOT / "data/abi_map.csv") as f:
        sites = {row["name"]: int(row["dll_call_sites"]) for row in csv.DictReader(f)}
    for native in ("SCR_ObjByKeyGet", "LST_ObjectSearch", "OBJ_ChildrenGet"):
        assert sites[native] == 0, (native, sites[native])
    print("ok  hidden visuals: of the 264 objects whose visual lacks the render-at-start bit, 184 are named by an AI "
          "instance, an event track, a group or a table (taken into the world when named), 80 by nothing that can act on "
          "them (the Safe House's crossable part and the DayRain fog volumes among them): no shipped script shows an "
          "object the engine does not run")


def particles():
    out = census("particles")
    assert ".par files: 763, with no sub-system slot: 0" in out, out[:300]
    assert "objects with a particle system: 758, with a sector mask: 737" in out
    wanted = {"430 masked: object applied, .par applies, object rendered, no other volume class",
              "186 masked: object not applied, .par applies, object not rendered, no other volume class",
              "55 masked: object applied, .par applies, object rendered, other volume classes too",
              "43 masked: object not applied, .par applies, object not rendered, other volume classes too",
              "19 masked: object applied, .par does not apply, object rendered, other volume classes too"}
    for line in wanted:
        assert line in out, line
    print("ok  particles: 737 objects with a sector mask and a particle system, 485 applied with a .par that applies "
          "(the object pass prepares their system, so the item's box is their volume), 252 not; no .par without a slot")


def scene():
    sys.path.insert(0, str(ROOT / "tools"))
    from level_scripts import Data
    d = Data(DATA, DATA.parent)
    keys = {name: key for key, (name, _) in d.worlds.items()}
    dump = Path(os.environ.get("ZD_DUMP", ROOT / "engine/build/zd_dump"))
    tool = dump.parent / "zd_scene"
    assert tool.is_file(), "build zd_scene (ZD_DUMP selects the build)"
    with tempfile.TemporaryDirectory(prefix="zd-world-volumes-") as tmp:
        folder = Path(tmp)
        out, _ = run(str(tool), str(DATA), "%08X" % keys["MSafeHouse_Topo_VFX.wor"], "%08X" % keys["MSafeHouseSu_Topo_SECTO.wor"],
                     env={"ZD_PARTICLE_VOLUMES": "1", "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")})
    assert ("particle objects with a mask: 67, prepared (applied, the .par applies): 24, box differs from position: 8, "
            "as made differs from position: 0, outside every sector by position: 44") in out, out[-400:]
    differs = re.findall(r"^particles (\S+).* applied 1 .* by position \[([\d,]+)\].* by box \[([\d,]+)\] scene \[([\d,]+)\] DIFFERS-BY-BOX$",
                         out, re.M)
    assert len(differs) == 8, differs
    for name, position, box, placed in differs:
        assert placed == box and position != box, (name, position, box, placed)  # the scene places by the box
    assert {n for n, *_ in differs} >= {"VFX_Vapor01.obj", "PFB_VFX_Flies_Cloud1.obj", "PFB_VFX_Flies_NeonLight1.obj"}
    # an object that is not applied keeps the volume object as made: its sectors are those of its position
    assert not re.search(r"^particles \S+.* applied 0 .*\[(\d+(?:,\d+)*)\] by box \[[\d,]+\] scene \[(?!\1\])", out, re.M)
    print("ok  scene: the Safe House's VFX world has 24 prepared particle objects, 8 of which (the vapour, the "
          "flies' clouds, the cockroach spreads) reach more sectors by the item's box than by their position")


def main():
    hidden()
    particles()
    scene()


if __name__ == "__main__":
    try:
        main()
    except AssertionError as e:
        print("FAIL", e)
        sys.exit(1)
