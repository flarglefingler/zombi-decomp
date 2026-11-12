#!/usr/bin/env python3
"""The Nursery kitchen's burner glows as a ring, not as four arcs: the halo's texture is sampled mirrored.

VFX_Gazprom (the burner, 12 flame jets plus a halo under them) draws its glow with three horizontal
squares (VFX_Halo.PC.geo) whose UVs run 0..2 in U and -1..1 in V over the 0.19 m square, and a
quarter-circle arc texture (VFX_Fire_GazFlameHalo_01_DA.tex, 256 x 256). The texture's address bytes
(.tex +0x4E, +0x4F: 2 and 2, mirror, 0x54D430 -> 0x54D970) turn the four tiles into a ring. Sampled with
the engine's one repeat sampler the four tiles were four copies of the same arc, an X of four
diagonal arcs, and the flame ring around them looked broken (the playtest report: "the particles aren't
rotated right around the burner"; the 12 jets are placed and aimed right).

Isolated state. The renders (burner seen from above, the halo alone and the flames with it) are written
to a temporary folder; the glow's pixels must lie on a circle (the spread of their radii about their
centre, and how evenly the eight sectors of the circle share them).
"""

import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_saves import DATA, ROOT, ZOMBI

LEVEL = "M12_NurserySAS1toNursery"
# the kitchen counter: the player stands by the hob; the free view looks straight down on the burner
# (VFX_Gazprom, 37.446 195.306 -15.086) from 1.1 m above it
START = "36.853,195.368,-16.097,-6.9"
ABOVE = "37.446,195.306,-14.2,-6.9,-89"


def render(folder, name, extra_env, camera):
    out = folder / f"{name}.png"
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config"),
           "ZD_HIDE_GAME_HUD": "1", **extra_env}
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--size", "1600x900", "--wog", LEVEL, "--play",
                             "--play-start", START, "--play-input", "300 .", "--play-camera", camera,
                             "--screenshot", str(out)],
                            cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    return np.asarray(Image.open(out).convert("RGB"), dtype=np.float64)


def ring(image, threshold):
    """(spread of the radii / mean radius, smallest sector / largest sector, pixels) of the blue glow."""
    window = image[300:600, 650:950]  # the burner is at the middle of the view
    glow = window[..., 2] - window[..., 0]
    ys, xs = np.nonzero(glow > threshold)
    assert len(xs) > 1000, f"the burner's glow isn't drawn ({len(xs)} pixels)"
    centre = (xs.mean(), ys.mean())
    radius = np.hypot(xs - centre[0], ys - centre[1])
    angle = np.arctan2(ys - centre[1], xs - centre[0])
    sectors = np.histogram(angle, bins=8, range=(-np.pi, np.pi))[0]
    return radius.std() / radius.mean(), sectors.min() / sectors.max(), len(xs)


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-burner-halo-") as scratch:
        folder = Path(scratch)
        # measured: the repeat sampler gave a spread of 0.31 and sectors 0.26 (halo alone), the mirrored 0.08, 0.83
        for name, env, spread_max, sector_min in (("halo", {"ZD_NO_PARTICLES": "1"}, 0.15, 0.6),
                                                  ("flames", {}, 0.2, 0.5)):
            spread, even, pixels = ring(render(folder, name, env, ABOVE), 60)
            assert spread < spread_max and even > sector_min, \
                f"the burner's {name} isn't a ring: radius spread {spread:.2f}, sectors {even:.2f}"
            print(f"ok  the burner's {name} form a ring (radius spread {spread:.2f}, sectors {even:.2f}, {pixels} pixels)")


if __name__ == "__main__":
    main()
