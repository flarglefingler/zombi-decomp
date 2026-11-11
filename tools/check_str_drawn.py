#!/usr/bin/env python3
"""The STR text the game submits afresh every frame is drawn: the menu's pointer and the minimap's dots.

STR_DisplayViewport_W entries with a time of at most one frame (the menu pointer's /FFFFFFFF/+,
0x10009A60, passes 1e-5 s; the sonar's dots, 0x101ECBE0, pass 0) are freed by the frame's count
(0x4AAF70) and drawn once more (flag 8, 0x4AA9A0). The window's offscreen renders of the live
loop show them: the front end's main menu after a key press (the pointer is a white "+" where the
mouse is) and the Safe House's manual sonar (a zombie's red dot in the picture in picture). Both
vanished when the layout skipped the entry that was no longer "in use". Isolated state; the
pictures are written to a temporary folder.
"""

import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np
from PIL import Image

from check_saves import DATA, ROOT, ZOMBI

# the menu after Enter (the start screen), a Down key (the code that shows the pointer), then the mouse
# at (0.3, 0.55): the glyph's origin is the mouse less (0.01, 0.04)
MENU = "200 .\n1 Enter\n100 .\n1 Down\n40 . pointer=0.3,0.55"


def render(folder, name, *args):
    out = folder / f"{name}.png"
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / name), "ZD_CONFIG_DIR": str(folder / name / "config")}
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--size", "1280x720", *args, "--screenshot", str(out)],
                            cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and out.is_file(), result.stdout[-1500:] + result.stderr[-1500:]
    return np.asarray(Image.open(out).convert("RGB"), dtype=np.int32)


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-str-drawn-") as scratch:
        folder = Path(scratch)

        menu = render(folder, "menu", "--front-end-play", MENU)
        # the "+" is about 20 px across, white (128 pixels over 200 in all channels in the window)
        window = menu[360:420, 355:415]
        white = int(np.count_nonzero(window.min(axis=2) > 200))
        assert white >= 60, f"the menu's pointer is not drawn at the mouse ({white} white pixels)"
        print(f"ok  the menu's pointer is drawn at the mouse ({white} white pixels)")

        sonar = render(folder, "sonar", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play",
                       "--play-torch-full", "--play-start", "-3.31,-17.5,60.95,270", "--play-drc-level", "2,10",
                       "--play-input", "200 .\n2 t\n24 .")
        corner = sonar[480:700, 860:1280]  # the picture in picture
        red = int(np.count_nonzero((corner[..., 0] > 180) & (corner[..., 1] < 80) & (corner[..., 2] < 80)))
        assert red >= 10, f"the sonar's zombie dot is not drawn on the minimap ({red} red pixels)"
        print(f"ok  the minimap draws the sonar's zombie dot ({red} red pixels)")


if __name__ == "__main__":
    main()
