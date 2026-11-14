#!/usr/bin/env python3
"""The spot shadow filter's jitter is the screen UV, not the pixel's parity (known-bugs.md 259; lighting.md, Spot shadow
maps, Lookups): the Church Sewer's plank is lit smoothly.

The plank in the Church Sewer (world `M14_ChurchSewerSASStoChurchSewer`, `Church_Ca_WoodBeams_01.obj`) lies at a grazing
angle to the shadowed 256-texel spot `LGT_beam_01($E0)_1` (the depth batch draws it into that map, so it shadows
itself). With the jitter as a per-pixel parity (the engine's first reading of `f_ComputeJitteringLow(VPOS)`, until
2026-11-14) the four-tap grid alternated between two positions pixel to pixel and the plank showed hard, banded steps
of brightness with alternate rows lit and dark. The PC cache's shader (file 10, technique 1) reads TEXCOORD2, which the
shadowed vertex shader fills with the screen UV, so the grid moves smoothly across the screen and the plank has a
continuous gradient.

The check renders the view from the player's eye at the top of the plank (feet at 90.44, -3.64, -9.10, pitch -42), twice:
as the game draws it, and with `ZD_NO_SHADOWS=1` (every spot unshadowed: the smooth light the plank is meant to have),
and measures the plank's row-to-row roughness: along the plank's centre line, the mean of |L(y) - (L(y-1) + L(y+1)) / 2|
over L(y), over a strip 80 pixels wide at 1600 x 900 (as many in proportion at the 1280 x 720 the check renders). The
banded version measured 2.5 times the unshadowed one's mean and 3.6 times its 95th percentile (1280 x 720), the
screen-UV version 1.0 and 1.0. The limits are 1.5 and 1.6 times.

  python tools/check_spot_shadow_banding.py        (ZD_ZOMBI selects the build, ZD_DATA the Data folder)

Prints `ok` lines; the regression compares them.
"""

import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_saves import DATA, ROOT
from zombi_app import ZOMBI

WOG = "M14_ChurchSewerSASStoChurchSewer"
SIZE = (1280, 720)
FEET = "90.44,-3.64,-9.10"
CAMERA = "90.44,-3.64,-7.5,0,-42"  # the eye 1.6 m over the feet, yaw 0 (towards +y), pitch -42: down at the plank


def render(folder, name, extra_env):
    env = dict(os.environ, ZD_HIDE_GAME_HUD="1", **extra_env)
    env.setdefault("ZD_SAVE_DIR", str(folder / "save"))
    env.setdefault("ZD_CONFIG_DIR", str(folder / "config"))
    path = folder / f"{name}.png"
    args = [str(ZOMBI), "--data", str(DATA), "--wog", WOG, "--play", "--play-torch-full", "--play-start", FEET + ",0",
            "--play-input", "60 .", "--play-camera", CAMERA, "--size", f"{SIZE[0]}x{SIZE[1]}", "--screenshot", str(path)]
    result = subprocess.run(args, env=env, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0, f"ZOMBI failed:\n{result.stdout[-1500:]}\n{result.stderr[-1500:]}"
    return np.asarray(Image.open(path).convert("RGB")).astype(float)


def roughness(image):
    """Mean and 95th percentile, over the plank's rows, of the second difference of the luminance along y relative
    to the luminance, in a strip around the plank's centre line (which runs from (0.525, 0.167) to (0.570, 0.917) of
    the 16:9 frame at this pose)."""
    luminance = image @ [0.299, 0.587, 0.114]
    scale = SIZE[0] / 1600.0
    values = []
    for y in range(int(300 * scale), int(860 * scale)):
        centre = int((672 + (730 - 672) * (y / scale - 150) / 750) * scale)
        strip = slice(centre - int(40 * scale), centre + int(40 * scale))
        row, above, below = luminance[y, strip], luminance[y - 1, strip], luminance[y + 1, strip]
        values.append(abs(row - (above + below) / 2).mean() / max(row.mean(), 1.0))
    return float(np.mean(values)), float(np.percentile(values, 95))


def main():
    with tempfile.TemporaryDirectory(prefix="zd_spot_shadow_banding_") as tmp:
        folder = Path(tmp)
        shadowed = roughness(render(folder, "shadowed", {}))
        unshadowed = roughness(render(folder, "unshadowed", {"ZD_NO_SHADOWS": "1"}))
    mean_ratio = shadowed[0] / unshadowed[0]
    p95_ratio = shadowed[1] / unshadowed[1]
    assert mean_ratio <= 1.5, f"the plank is banded: mean roughness {shadowed[0]:.4f} against {unshadowed[0]:.4f}"
    assert p95_ratio <= 1.6, f"the plank is banded: 95th percentile {shadowed[1]:.4f} against {unshadowed[1]:.4f}"
    print("ok  the plank under the shadowed spot has a smooth gradient: its row-to-row roughness is within 1.5 times "
          "(mean) and 1.6 times (95th percentile) the unshadowed light's")


if __name__ == "__main__":
    main()
