#!/usr/bin/env python3
"""M14's second-area cages by their trigger volumes, and the button event's picture.

The campaign route (check_circus.py) never enters the second area's three trigger volumes, so
this run stands in each: the cage and the grille they raise must stay up. Then the window's
offscreen render of CineEVT_RTC_CBrkLnChurch_PrezButton: the cinematics' bars (the render
settings' border, exe 0x4B9C20) over the button camera's view, and none once the event is over.
Isolated state; the picture is written to a temporary folder.
"""

import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_circus import WOG, stays
from check_saves import DATA, ROOT, ZOMBI, run

# The player stands in CG_Trig_lift_TheGrille_0, CG_Trig_lift_TheGrille_5, then
# SEQ_Default_Close_Zone2_2 (their placements).
VOLUMES = ("2,132.934,18.018,2.5,270", "4,128.809,28.838,3.3,270", "16,133.043,16.878,0.8,270")
# CG_New_ZombiCage_2 by CineEVT_RTC_Open_CG_New_ZombiCage_2's CINA list; the two others by
# AI_Mover_Zone2_Vague2_TiteCage1 and AI_Mover_GrilleSep_2_Up (0x10149370)
RAISED = {"CG_New_ZombiCage_2": 4.0, "CG_New_ZombiTiteCage": 4.5, "CG_Grille_Separative_2": 3.5}


def picture(folder, name, frames):
    """The window's offscreen frame after `frames` of the button event, HUD hidden."""
    out = folder / f"{name}.png"
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config"),
           "ZD_HIDE_GAME_HUD": "1"}
    result = subprocess.run(
        [str(ZOMBI), "--data", str(DATA), "--size", "1280x720", "--wog", WOG, "--play",
         "--play-start", "99.5,12,-0.6,270",
         "--play-obj-apply", "CineEVT_RTC_CBrkLnChurch_PrezButton,1",
         "--play-obj-apply", "SEQ_LightsBouton,1",
         "--play-input", f"{frames} .", "--screenshot", str(out)],
        cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    return np.asarray(Image.open(out).convert("RGB"), dtype=np.int32)


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-circus-presentation-") as scratch:
        folder = Path(scratch)
        args = ["--wog", WOG, "--start", "99.5,12,-0.6,270", "--profile", "rebirth",
                "--mission", "activate,14,1,0.1"]
        for volume in VOLUMES:
            args += ["--teleport", volume]
        volumes = run(folder / "volumes", *args, "--input", "2100 .", "--every", "30", "--seq",
                      "--placement", "CG_")
        for name in ("CG_Trig_lift_TheGrille_0", "CG_Trig_lift_TheGrille_5", "SEQ_Default_Close_Zone2_2"):
            assert f"seq {name}.obj all complete" in volumes, name
        for name, rise in RAISED.items():
            stays(volumes, name, rise)
        print("ok  the second area's trigger volumes raise their cage, small cage and grille, which stay up")

        # 0x4B9C20: two bars, each min(size, 50) % of the height: 4 % of 720 rows is 28.8
        shot = picture(folder, "button", 150)
        height = shot.shape[0]
        bar = int(height * 0.04)
        assert shot[:bar].max() == 0 and shot[height - bar:].max() == 0, "no black bars at the top and bottom"
        assert shot[bar + 2:height - bar - 2].max() > 100, "nothing lit between the bars"
        # The button's post under its spot, right of the centre: the button camera's view, not
        # the survivor's from the arena's far end
        post = shot[int(height * 0.6):int(height * 0.9), int(shot.shape[1] * 0.62):int(shot.shape[1] * 0.72)]
        assert post.mean() > 120, f"the button's lit post is not in view (mean {post.mean():.1f})"
        print("ok  button event: black bars over the top and bottom 4 %, the lit button post in the camera's view")

        over = picture(folder, "over", 300)
        assert over[:bar].max() > 0, "the bars stay after the event"
        print("ok  the bars are gone once the event is over")


if __name__ == "__main__":
    main()
