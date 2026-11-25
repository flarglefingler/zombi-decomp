#!/usr/bin/env python3
"""The crosshair's frames for a hostile target (docs/formats/fire.md 7.5, OT-0356).

A weapon with an owner rays along its aim every update (0x10052220: four hits at most, the first with a penetrating
coefficient above 0); a zombie's hit shape (query flag 0x10000) under the crosshair that is alive and not in
category 6 makes the HUD's current crosshair take its second set of frames (the movie's frame + 400, the red dot,
0x10052C60 -> the crosshair's vt+0x1C). The Subway's SAS1 room, the pistol in hand, the view pitched down 30 mouse
counts so the line crosses the zombies of the room; a control run turns the other way. `ZOMBI --headless --hud`
prints the viseur's frame.

  - facing the room's zombies the crosshair's frame goes past 400 (the red frames);
  - facing the wall behind the player it never does;
  - and a frame that is red goes back to the ordinary one when the target leaves the line.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
PITCH = "20 .;1 . 0,30;80 ."


def frames(folder, yaw):
    """The viseur 0 frames the HUD sent, in order."""
    log = run(folder, "--wog", WOG, "--start", f"3.99,7.3,55.5,{yaw}", "--give", "WPN_HandGunBrowningMP_Entity",
              "--input", PITCH, "--every", "30", "--hud")
    return [int(m.group(1)) for m in re.finditer(r"hud \d+ viseur0\.frame = (\d+)", log)]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-crosshair-") as scratch:
        folder = Path(scratch)
        toward = frames(folder / "toward", 270)
        away = frames(folder / "away", 90)

        assert toward, "no crosshair frame was sent"
        assert any(frame > 400 for frame in toward), f"no red frame facing the zombies: {toward}"
        assert any(frame < 400 for frame in toward[toward.index(next(f for f in toward if f > 400)):]), \
            f"the red frame never went back: {toward}"
        assert away and all(frame < 400 for frame in away), f"a red frame facing the wall: {away}"
        print(f"ok  crosshair: {sum(frame > 400 for frame in toward)} red frames facing the zombies, none facing the wall")


if __name__ == "__main__":
    main()
