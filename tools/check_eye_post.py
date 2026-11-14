#!/usr/bin/env python3
"""The Nightmare fall's eyelid: remanence and the vignette's cross-fade between two textures.

`Eye.rdp` (priority 255, fades 0 / 1 s, groups 0x4001081: the viewports, bloom, remanence and the vignette) is
applied at tick 556 of M00's fall (`CineEVT_RTC_MNm__M01_Nightmare_Fall`) and switched off at tick 864. Its vignette
texture is `Reveil07bis_DA.tex`, the world's block (`MNightmare_Topo_LGT.rdp`) has `LGT_vignette.tex`. This checks, on
the window's offscreen frames of that run (`--play-history K` renders the last K frames, as the window would):

  - the vignette group's fade-out (ticks 864 to 924): `0x6A94F0` keeps the outgoing texture as the old one and blends the
    two by the group's factor, the factor rising by one frame's share of the 1 s fade each frame (`ZD_LOG_VIEW`'s
    "view vignette" line), its strength, centre and width on the clamped one; the old texture is let go when it is done
    (`0x6A8950`); the picture differs from the old single-texture draw (`ZD_NO_VIGNETTE_BLEND`) while it runs and not
    after;
  - remanence (slot 6, `0x5202E0`): its group's values lerp to the neutral block's 0 over the same second (weight,
    cap, scale); on the frame the accumulation buffer is made nothing is drawn (alpha 0), so a run that renders
    only its last frame is the same picture as without the effect (`ZD_NO_REMANENCE`), and with frames before it the
    moving picture is mixed with its accumulation (a ghost).

Isolated state: the saves and config go to a temporary folder.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_saves import DATA, ROOT, ZOMBI

# The Nightmare fall as the regress cinematic_blink_* cases: M00's opening, the player moved to the cell at frame 7
ARGS = ["--wog", "M00_Nightmare", "--play", "--play-opening", "--play-teleport", "7,-2.81,-25.82,0.7,180"]
VIGNETTE = re.compile(r"view vignette: (\S+) \(strength ([\d.]+), centre ([\d.-]+), width ([\d.]+)\) old (\S+) blend ([\d.]+); "
                      r"remanence (\S+) weight ([\d.]+) cap ([\d.]+) scale ([\d.]+)")
FADE_START = 864  # the tick Eye.rdp is switched off (render params group 0x4000000 Eye.rdp -> MNightmare_Topo_LGT.rdp over 1 s)
FRAME = 1.0 / 60.0


def frame(folder, name, tick, history=1, **env):
    """The window's frame after `tick` frames of the fall, with its log."""
    out = folder / f"{name}.png"
    run_env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config"), **env}
    result = subprocess.run(
        [str(ZOMBI), "--data", str(DATA), "--size", "1280x720", *ARGS, "--play-input", f"{tick} .",
         *(["--play-history", str(history)] if history > 1 else []), "--screenshot", str(out)],
        cwd=ROOT, env=run_env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    return np.asarray(Image.open(out).convert("RGB"), dtype=np.int32), result.stdout + result.stderr


def differing(a, b):
    return int((np.abs(a - b).max(axis=2) > 2).sum())


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-eye-post-") as scratch:
        folder = Path(scratch)

        # The fade-out, frame by frame: ticks 865 to 894
        blended, log = frame(folder, "blend", FADE_START + 30, history=30, ZD_LOG_VIEW="1")
        rows = [m.groups() for m in VIGNETTE.finditer(log)]
        assert len(rows) == 30, f"30 frames rendered, {len(rows)} logged"
        for i, (new, strength, centre, width, old, blend, rem, weight, cap, scale) in enumerate(rows):
            t = (i + 1) * FRAME  # the fade's own clock, one frame in at the first
            assert new == "LGT_vignette.tex" and old == "Reveil07bis_DA.tex", (i, new, old)
            assert abs(float(blend) - t) < 2e-3, (i, blend, t)
            # the remanence's group goes from Eye's 0.1 / 0.1 / 1 to the neutral block's 0 by the same factor
            assert rem == "on" and abs(float(weight) - 0.1 * (1 - t)) < 2e-3 and abs(float(cap) - 0.1 * (1 - t)) < 2e-3 \
                and abs(float(scale) - (1 - t)) < 2e-3, (i, weight, cap, scale)
        print("ok  the vignette cross-fades Reveil07bis_DA.tex to LGT_vignette.tex by the group's factor over 1 s (%d frames), "
              "the remanence's weight, cap and scale to 0" % len(rows))

        single, _ = frame(folder, "single", FADE_START + 30, history=30, ZD_NO_VIGNETTE_BLEND="1")
        n = differing(blended, single)
        assert n > 5000, f"the cross-fade left the picture as the single texture's: {n} pixels differ"
        print("ok  the picture differs from the single-texture vignette while the fade runs (%d pixels)" % n)

        # After the fade (tick 924 is its end): the old texture is let go and the blend is 1
        done, log = frame(folder, "done", FADE_START + 90, history=2, ZD_LOG_VIEW="1")
        last = [m.groups() for m in VIGNETTE.finditer(log)][-1]
        assert last[0] == "LGT_vignette.tex" and last[4] == "-" and abs(float(last[5]) - 1.0) < 1e-6 and last[6] == "off", last
        print("ok  after the fade the old texture is let go (blend 1) and remanence is off")

        # Remanence: the frames before the shot are what makes the ghost
        moving, _ = frame(folder, "moving", 700, history=30)
        plain, _ = frame(folder, "plain", 700, history=30, ZD_NO_REMANENCE="1")
        n = differing(moving, plain)
        assert n > 100000, f"remanence changed {n} pixels of the moving picture"
        print("ok  remanence mixes the moving picture with its accumulation (%d pixels)" % n)
        first, _ = frame(folder, "first", 700)
        plain1, _ = frame(folder, "plain1", 700, ZD_NO_REMANENCE="1")
        n = differing(first, plain1)
        assert n < 300, f"the frame the accumulation buffer is made changed {n} pixels"
        print("ok  the frame that makes the accumulation buffer draws nothing of it (%d pixels differ)" % n)


if __name__ == "__main__":
    main()
