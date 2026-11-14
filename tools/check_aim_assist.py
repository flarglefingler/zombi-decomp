#!/usr/bin/env python3
"""The aim assist of the look input (0x100EFA70; docs/gameplay/firearms.md 7.4) and who can reach it.

The Subway's SAS1 room with a roaming zombie placed 2.3 m ahead of the player (its body's rabbids::AimingHelper
lists itself with the rabbids::AimingHelpManager; the manager's best target is the helper whose box holds the
crosshair), against a control run with the zombie far away. `ZOMBI --headless --assist` prints the controller's
assist state per sample row. Headless runs with isolated saves; run after building ZOMBI.app.

  - the helpers list themselves (the manager exists, as the zombies' bodies do);
  - the strafe tracking turns the view with the KEYBOARD (a key makes the move stick, a target is in the crosshair);
  - the slow-down scales the PAD's turn only (the pad turns less than the control's with the target, the mouse's
    turn is the same);
  - the snap is the PAD's: the aim button's pad half (LT) starts its timer, the mouse's right button never does.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
START = ("--start", "3.99,7.3,55.5,270", "--give", "WPN_HandGunBrowningMP_Entity")
NEAR = ("--zplace", "Roaming_00,3.99,5,55.5,270", "--zapply", "Roaming_00")  # 2.3 m ahead
FAR = ("--zplace", "Roaming_00,3.99,-30,55.5,270", "--zapply", "Roaming_00")  # out of view


def sample(folder, zombie, script, every=5):
    """The (yaw per row, assist per row) of a run: yaw in degrees, the assist row as a dict."""
    log = run(folder, "--wog", WOG, *START, *zombie, "--input", script, "--every", str(every), "--assist")
    header = None
    yaws, assists = [], []
    for line in log.splitlines():
        words = line.split()
        if words[:2] == ["frame", "t"]:
            header = words
        elif header and re.match(r"^\s*\d+\s+[0-9.]+\s+\d+\s+\d+\s+[0-9.]+\s", line) and len(words) == len(header):
            yaws.append(float(words[header.index("yaw")]))
        elif words[:2] == ["assist", "helpers"]:
            assists.append({"helpers": int(words[2]), "target": int(words[4]), "ratio": float(words[8]),
                            "strength": float(words[10]), "strafe": float(words[14]), "snap": int(words[18]),
                            "snapTime": float(words[20])})
    assert yaws and len(yaws) == len(assists), "no sample rows"
    return yaws, assists


def main():
    with tempfile.TemporaryDirectory(prefix="zd-assist-") as scratch:
        folder = Path(scratch)

        # 1. The keyboard: D strafes right with the zombie in the crosshair. The strafe tracking takes the yaw
        # (the bearing change of the target from the player's own move) where the control run, with no target, keeps it.
        yaws, assists = sample(folder / "keys", NEAR, "50 .;60 D", every=10)
        control_yaws, control = sample(folder / "keys_control", FAR, "50 .;60 D", every=10)
        assert max(a["helpers"] for a in assists) >= 1, "no aiming helper listed with the manager"
        assert any(a["target"] for a in assists), "the zombie in the crosshair was no target"
        assert any(abs(a["strafe"]) > 1e-3 for a in assists), "the strafe tracking never took a bearing"
        assert all(a["strafe"] == 0.0 for a in control), "the strafe tracking turned with no target"
        turned = abs(yaws[-1] - yaws[0])
        # (How far depends on the zombie's idle pose, which the gamecode's generator picks: the target stays in the
        # crosshair for 6 degrees of strafe in some draws and leaves it after 1.4 in others)
        assert turned > 1.0 and abs(control_yaws[-1] - control_yaws[0]) < 0.01, \
            f"keys: the view turned {turned:.2f} degrees with the target, {control_yaws[-1] - control_yaws[0]:.2f} without"
        print(f"ok  keys: strafing with a zombie in the crosshair turns the view {turned:.1f} degrees, none without")

        # 2. The pad: the stick's turn is slowed by exp(-100 h dt) while a target holds the crosshair; the same stick
        # turns more with no target. (A stick this light never runs the ramps' 0.95 threshold.)
        script = "50 pad:on;25 pad:rx=14000"
        yaws, assists = sample(folder / "slow", NEAR, script)
        control_yaws, _ = sample(folder / "slow_control", FAR, script)
        with_target = abs(yaws[-1] - yaws[9])
        without = abs(control_yaws[-1] - control_yaws[9])
        assert any(a["target"] and a["strength"] > 0.01 for a in assists[9:]), "no assist strength while turning"
        assert 0.4 * without < with_target < 0.95 * without, \
            f"pad: {with_target:.2f} degrees with the target, {without:.2f} without: not slowed"
        print(f"ok  pad: the stick turns {with_target:.2f} degrees with a target, {without:.2f} without")

        # 3. The mouse is not slowed (its counts join after the assist): the same mouse turn with and without
        # the target.
        script = "50 . 0,0;20 . 40,0"
        yaws, _ = sample(folder / "mouse", NEAR, script)
        control_yaws, _ = sample(folder / "mouse_control", FAR, script)
        assert abs(abs(yaws[-1] - yaws[9]) - abs(control_yaws[-1] - control_yaws[9])) < 0.01, \
            "the mouse's turn changed with a target"
        print("ok  mouse: the turn is the same with and without a target")

        # 4. The snap is the pad's: LT held, aiming, starts its timer; the mouse's right button, aiming too, never does.
        _, assists = sample(folder / "snap_pad", NEAR, "50 pad:on;60 pad:lt=255", every=10)
        assert any(a["snap"] and a["snapTime"] > 0 for a in assists), "LT never started the snap"
        _, assists = sample(folder / "snap_mouse", NEAR, "50 .;60 RMB", every=10)
        assert all(not a["snap"] and a["snapTime"] == 0 for a in assists), "the mouse's aim started the snap"
        print("ok  snap: the pad's aim button starts it, the mouse's never does")


if __name__ == "__main__":
    main()
