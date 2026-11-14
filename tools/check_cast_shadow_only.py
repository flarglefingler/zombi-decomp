#!/usr/bin/env python3
"""K3D_material_CastShadowOnly (OT-1211, docs/formats/material.md, CastShadowOnly): the nursery's invisible nurse.

The three nurse cinematic parts (`ChGen_*_CINE_1.obj`, in `CINE_Nurse.grp`, which the `CINENurse_*.tbl` tables name) have
one layer of this class: pass mask 2, so the spot shadow maps only (0x4FB2E0, 0x4FAFA0), drawn through the shadow
pass's own shader, solid with flags 0 (0x5A8A00, 0x4FADE0). The check applies the nurse of the M12 nursery
(`CINENurse_Z_F_Third_app2`, as the cinematic would) and reads the renderer's own log of her parts (ZD_LOG_ITEMS):
they are run-time items, the shadowed spot `PFB_VFX_Neon_Blink_1` draws them into its map solid, and no colour pass
draws them; a run without her has none of it. (Her silhouette is not in that map's texels: the nursery's own lights see
her through nearer geometry, or outside their frustum, at the placement the world gives her; ZD_SHADOW_DUMP of all
15 maps with and without her differ only by a spinning fan.)

  python tools/check_cast_shadow_only.py        (ZD_ZOMBI selects the build, ZD_DATA the Data folder)

Prints `ok` lines; the regression compares them.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import ZOMBI

WOG = "M12_NurserytoNurserySASS"
APPLY = "CINENurse_Z_F_Third_app2,1"
LIGHT = "PFB_VFX_Neon_Blink_1.obj"  # the shadowed spot at (36.94, 202.45, -12.76), a shadow map of 512 texels
PARTS = ["ChGen_Nak_H_F_Reg_Head00_skA_CINE_1.obj", "ChGen_Nrs_Z_F_Reg_LoBody00_CINE_1.obj",
         "ChGen_Nrs_Z_F_Reg_UpBody00_CINE_1.obj"]


def render(folder, with_nurse):
    env = dict(os.environ, ZD_HIDE_GAME_HUD="1", ZD_LOG_ITEMS="CINE_1")
    env.setdefault("ZD_SAVE_DIR", str(folder / "save"))
    env.setdefault("ZD_CONFIG_DIR", str(folder / "config"))
    args = [str(ZOMBI), "--data", str(DATA), "--wog", WOG, "--play", "--play-start", "41.3,196.0,-16.0,90"]
    if with_nurse:
        args += ["--play-obj-apply", APPLY]
    args += ["--play-input", "60 .", "--play-camera", "41.3,199.5,-14.5,90,-5", "--size", "320x180",
             "--screenshot", str(folder / "view.png")]
    result = subprocess.run(args, env=env, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0, f"ZOMBI failed:\n{result.stdout[-1500:]}\n{result.stderr[-1500:]}"
    return result.stdout + result.stderr


def main():
    with tempfile.TemporaryDirectory(prefix="zd_cast_shadow_only_") as tmp:
        folder = Path(tmp)
        log = render(folder, True)
        control_log = render(folder, False)

    # the three parts are run-time items of the applied nurse; none without her
    items = set(re.findall(r"^item (\S+_CINE_1\.obj) \(", log, re.M))
    assert items == set(PARTS), items
    assert not re.search(r"^item \S+_CINE_1\.obj", control_log, re.M), "the control run has the nurse's parts"
    print("ok  the applied nurse brings her three invisible parts (ChGen_Nak_H_F_Reg_Head00_skA, Nrs_Z_F_Reg_LoBody00, "
          "Nrs_Z_F_Reg_UpBody00, each _CINE_1: the CastShadowOnly material) as run-time items")

    # each part is drawn into the light's shadow map, solid (the layer's own flags 0: no mask)
    for part in PARTS[1:]:
        drawn = re.findall(rf"^shadow map of {re.escape(LIGHT)} \(512 texels\): item {re.escape(part)} part \d+ \(solid\) drawn$",
                           log, re.M)
        assert drawn, (part, [ln for ln in log.splitlines() if "shadow map of" in ln and part in ln][:4])
    assert not re.search(r"\(masked\)", log), "a CastShadowOnly part drawn through a mask"
    print("ok  the LoBody and UpBody parts are drawn solid into the shadowed spot's map (their parts' casters, "
          "(solid) drawn: the shadow pass's own shader, no mask with flags 0)")

    # no colour pass draws them: a run-time item's draw in the view logs "(pass): drawn" lines (logItemDraw)
    assert not re.search(r"^item \S+_CINE_1\.obj part \d+ .* layer \d+ \(", log, re.M), "a colour pass drew a part"
    print("ok  no colour pass draws the parts: the layer's pass mask is 2 (0x4FB2E0), never the scene colour")


if __name__ == "__main__":
    main()
