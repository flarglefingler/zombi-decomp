#!/usr/bin/env python3
"""The Palace vent's grab: two frames of no level, reproduced from the original (known-bugs.md #248).

The player crawls into the Palace's vent (M06_PalaceSAS1toPalace, the "CROUCH IN" area at -321.5, -12.6, 6.0) and
the zombie beside it grabs. The crouch-area grab's three paired actions (405, 406, 407) follow one another with
a gap, and the first of them has no way to keep the crouch's hips curve off for it:

  - action 405 plays with custom flags 0x7150 and its clip (0A1044BE, 2.7 s) carries one signal of list 6009 (0x1779)
    from 0 to the clip's end: the crouch's hips curves are off for it (0x10075D00: no 6009 signal, no flag 0x40);
  - the clip ends at frame N and holds its last pose; its flags read 0 once it is finished and its signal goes with
    the last advance, but the next paired action starts two frames later (each phase's pair starts on the next
    manager update, `0x100A3E8E..0x100A4174`: `updates + 1`);
  - for those two frames the hips curves lower the held last pose 0.80 m (the crouched Down curve, then, the crouch
    released, the Up curve's first sample): the eye goes from 0.17 above the feet to 0.63 under them, out of the
    room (the Palace room's floor is open from below) into a sector that reaches none of its objects, so the level
    isn't drawn: the zombie, the arms and the HUD are.

Actions 406 and 407 play with flags 0x7150 / 0x7050 and the player is standing by then (the hips curves have
nothing left to add), so their gaps (three frames each) show nothing. The Tower's first crouch-area grab (400 to 401)
has the same two frames.

This check pins what the trace says the original does, in two parts: headless (the signal, the eye and the
action on each frame of the grab) and the live loop's own frames rendered offscreen (the level's pixels on each
frame, a coarse statistic: the mean luminance). Isolated saves and configuration. If the game's own behaviour is
ever changed here (the enhancements branch), this is the check to change with it.
"""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from check_saves import run
from zombi_app import ZOMBI

WOG = "M06_PalaceSAS1toPalace"
START = "-321.543,-12.556,6,89.6"
LEAD = "30 .;2 E;180 W"  # the prompt, E (crouch in), the walk to the grab: frame 212 of the run

# The player's row: frame, time, behaviour, gait, speed, feet x y z, eye x y z, eye height, yaw ...
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[\d.]+\s+(?:-?[\d.]+\s+){3}(?:-?[\d.]+\s+){3}(-?[\d.]+)\s+(-?[\d.]+)")
ACTION = re.compile(r"anim act (\d+) .*? tree A\d+\[([\d.e-]+)")
SIGNALS = re.compile(r"signals 6009 live (\d+)")


def frames_of(log):
    """{frame: {eyeH, act, ratio, sig}} from a --anim --anim-signals 6009 --every 1 run."""
    rows = {}
    frame = None
    for line in log.splitlines():
        m = ROW.match(line)
        if m:
            frame = int(m.group(1))
            rows[frame] = {"eyeH": float(m.group(2))}
        elif frame is not None and (a := ACTION.search(line)):
            rows[frame]["act"], rows[frame]["ratio"] = int(a.group(1)), float(a.group(2))
        elif frame is not None and (s := SIGNALS.search(line)):
            rows[frame]["sig"] = int(s.group(1))
    return rows


def headless(folder):
    log = run(folder, "--wog", WOG, "--start", START, "--input", f"{LEAD};200 .", "--zpaf", "0x100,1000,1,6,7.9,0,1",
              "--every", "1", "--interact", "--anim", "--anim-signals", "6009", "--melee")
    rows = frames_of(log)
    acts = [rows[f].get("act") for f in sorted(rows)]
    assert all(a in acts for a in (405, 406, 407)), "the grab's three paired actions didn't play"
    first = {a: min(f for f in rows if rows[f].get("act") == a) for a in (405, 406, 407)}
    assert first[405] < first[406] < first[407]
    # 405: its signal lives while it plays, and the eye is where the animation puts it
    playing = [f for f in range(first[405], first[406]) if rows[f]["ratio"] < 1.0]
    assert playing and all(rows[f]["sig"] == 1 for f in playing[:-1]), "action 405 has no 6009 signal while it plays"
    # the held last pose: the signal is gone, and for the frames before 406 the eye is under the feet
    held = [f for f in range(first[405], first[406]) if rows[f]["ratio"] >= 1.0]
    assert len(held) == 3 and rows[held[0]]["sig"] == 0, f"405 holds its last pose for {held}"
    dips = [f for f in sorted(rows) if first[405] <= f < first[407] and rows[f]["eyeH"] < 0.0]
    assert dips == held[1:], f"the eye under the feet on {dips}, the held frames are {held}"
    assert all(rows[f]["eyeH"] < -0.5 and rows[f]["sig"] == 0 for f in dips), [rows[f] for f in dips]
    assert all(rows[f]["eyeH"] > 0.1 for f in range(first[405], first[407]) if f not in dips), "another dip in the grab"
    # 406 and 407 hold their last pose too and don't dip
    assert all(rows[f]["eyeH"] > 0.1 for f in range(first[406], max(rows) + 1) if rows[f].get("act") in (406, 407))
    print(f"ok  vent grab (headless): 405 from frame {first[405]}, signal 6009 until its end, the eye 0.80 m lower on "
          f"{dips} (act 405 held, no signal), 406 from {first[406]}, 407 from {first[407]}: no other dip")
    return dips


def frame_luminance(path):
    from PIL import Image, ImageStat
    return ImageStat.Stat(Image.open(path).convert("L")).mean[0]


def rendered(folder, dips):
    try:
        import PIL  # noqa: F401
    except ImportError:
        print("skip vent grab (rendered): no PIL for the frame statistic")
        return
    frames = dips[-1] + 4
    shots = folder / "shots"
    shots.mkdir()
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "rsave"), "ZD_CONFIG_DIR": str(folder / "rconfig")}
    result = subprocess.run([str(ZOMBI), "--data", str(DATA), "--wog", WOG, "--play", "--play-start", START,
                             "--front-end-play", f"{LEAD};{frames - 212} .", "--front-end-play-shots", "1",
                             "--size", "160x90", "--screenshot", str(shots / "f.png")],
                            cwd=ROOT, env=env, text=True, errors="backslashreplace", stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    mean = {f: frame_luminance(shots / f"f_{f}.png") for f in range(dips[0] - 3, dips[-1] + 4)}
    around = [mean[dips[0] - 1], mean[dips[0] - 2], mean[dips[-1] + 1], mean[dips[-1] + 2]]
    # the frames with no level are the sky's flat pale teal behind the zombie, many times as bright as the dark
    # room's frames on both sides of them
    assert all(mean[f] > 3.0 * max(around) for f in dips), (mean, around)
    assert all(m < 20.0 for m in around), around
    print("ok  vent grab (rendered): frames " + ", ".join(f"{f} (mean {mean[f]:.1f})" for f in dips) +
          f" show the sky behind the zombie, the frames around them {min(around):.1f} to {max(around):.1f}")


def main():
    assert ZOMBI.is_file(), f"build ZOMBI.app first: {ZOMBI}"
    with tempfile.TemporaryDirectory(prefix="zd-vent-grab-") as temp:
        folder = Path(temp)
        (folder / "headless").mkdir()
        dips = headless(folder / "headless")
        rendered(folder, dips)


if __name__ == "__main__":
    main()
