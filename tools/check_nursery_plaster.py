#!/usr/bin/env python3
"""The Nursery's fall cinematic places its plaster and plank objects, which only an event track names.

`CineEVT_RTC_BrKLnNur_A_M01_FallInNursery` (the M01 cinematic of the Nursery's collapsing floor, `.eve` 9090053C)
binds 26 `Nursery_Planck*` and 15 `Nursery_Plaster*` objects (BrKLnNur_A_M01_FallInNursery_RTC_CINE.wor and
GPEcollapseFloor.wor, in the level state M12_NurserySAS1toNursery) and moves each along its nested CINA (position,
rotation and scale tracks). The plasters' visuals lack the render-at-start bit (`tools/data_census.py hidden`,
docs/formats/visual.md, Rendered at start): nothing but a script or an event reaches them, and the engine's world takes
an object in when it is first named (`wor::Objects::levelObject`). This plays the cinematic (`--play-event`) and reads
the renderer's own account of the objects' visuals (ZD_LOG_HIDDEN, Render/Scene/Scene.cpp: the object's scene draws
that show, as its hidden visuals change):

  - without the event no plaster object is placed (it is in no script's reach), the planks are (the level places them);
  - with it the planks and the plasters the track names are taken into the world and placed (Plaster07 has no object
    file); what shows of their visuals is printed, as the engine leaves them. The event's tracks hold no render cue for
    them (the nested CINAs have only position, rotation and scale tracks, and only the type-22 triggers of three bound
    objects run gamecode stocks), and the engine shows none of the event's objects' draws after the event takes them in
    (OT-1213: what shows the cinematic's props in the exe isn't found; deviations.md T25 (4)).

Isolated state: the saves and config go to a temporary folder.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT, ZOMBI

LEVEL = "M12_NurserySAS1toNursery"
EVENT = "CineEVT_RTC_BrKLnNur_A_M01_FallInNursery"
FRAMES = "300 ."
# the collapsed floor's debris, from above (the plasters lie around 59, 201, -20)
CAMERA = "59.5,200.5,-15.5,0,-89"
LINE = re.compile(r"hidden visuals: (Nursery_P\w+)\.obj shows (\d+) of its (\d+) scene draws")


def play(folder, name, event):
    out = folder / f"{name}.png"
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config"),
           "ZD_HIDE_GAME_HUD": "1", "ZD_LOG_HIDDEN": "Nursery_P"}
    args = [str(ZOMBI), "--data", str(DATA), "--size", "320x180", "--wog", LEVEL, "--play"]
    if event:
        args += ["--play-event", EVENT]
    args += ["--play-input", FRAMES, "--play-camera", CAMERA, "--screenshot", str(out)]
    result = subprocess.run(args, cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    objects = {}
    for line in (result.stdout + result.stderr).splitlines():
        found = LINE.search(line)
        if found:
            objects[found.group(1)] = (int(found.group(2)), int(found.group(3)))
    return objects


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-nursery-plaster-") as scratch:
        folder = Path(scratch)
        without = play(folder, "without", False)
        assert not any(n.startswith("Nursery_Plaster") for n in without), \
            f"plaster objects are placed without the cinematic: {sorted(without)[:3]}"
        print(f"ok  without the cinematic no Nursery_Plaster object is placed ({len(without)} Nursery_Planck objects are: "
              "the level's own world places them, their visuals being rendered at start)")
        played = play(folder, "played", True)
        planks = {n: v for n, v in played.items() if n.startswith("Nursery_Planck")}
        plasters = {n: v for n, v in played.items() if n.startswith("Nursery_Plaster")}
        assert len(planks) == len(without) and len(plasters) == 14, \
            f"{len(planks)} planks and {len(plasters)} plasters placed"
        print(f"ok  the cinematic takes {len(plasters)} of its 15 plaster objects into the world and places them "
              f"(Plaster15, whose bound object also has a trigger track, isn't placed by then), and its {len(planks)} planks")
        # What the renderer shows of them as the event leaves them. Measured, not asserted as the exe's: the event's
        # objects show none of their draws here (their object isn't rendered), where the level's own placement of a
        # plank shows them all; docs/open-traces/a-rendering.md OT-1213
        for what, group in (("planks", planks), ("plasters", plasters)):
            print(f"    {what}: {sum(s for s, _ in group.values())} of {sum(t for _, t in group.values())} draws show "
                  f"after {FRAMES.split()[0]} frames")


if __name__ == "__main__":
    main()
