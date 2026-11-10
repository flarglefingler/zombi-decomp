#!/usr/bin/env python3
"""Shipped credits scrolling/completion and the campaign's confirm-to-menu path."""
from pathlib import Path
import os
import re
import subprocess
import tempfile

from check_saves import DATA, ZOMBI, run


def movie(folder, japanese, seconds):
    tool = Path(os.environ.get("ZD_FIRE", ZOMBI.parents[3] / "zd_fire"))
    result = subprocess.run([str(tool), str(DATA), "--run", "HUD_MENU.feu", "--frames", "2",
                             "--event", "displayCreditsEvent", "1", "4", "CREDITS", str(japanese), "7500",
                             "--seconds", str(seconds), "--tree", "_root.mc_credits_container"], text=True, capture_output=True,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")})
    assert result.returncode == 0, result.stderr
    assert "script errors: 0" in result.stdout, result.stdout[-1000:]
    return result.stdout


CONTAINER_Y = 359.5   # mc_credits_container's stage y
ORIGIN = 360          # CreditManager.ORIGIN: every label and logo's `_y` tween starts here


def first_visible(folder, seconds):
    """Each credits clip's `_y` on the first frame its container lists it (one frame a step)."""
    tool = Path(os.environ.get("ZD_FIRE", ZOMBI.parents[3] / "zd_fire"))
    steps = []
    for _ in range(seconds * 60):
        steps += ["--frames", "1", "--tree", "_root.mc_credits_container"]
    result = subprocess.run([str(tool), str(DATA), "--run", "HUD_MENU.feu", "--frames", "2",
                             "--event", "displayCreditsEvent", "1", "4", "CREDITS", "0", "7500", *steps],
                            text=True, capture_output=True,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")})
    assert result.returncode == 0, result.stderr
    first = {}
    frame = 0
    for line in result.stdout.splitlines():
        found = re.match(r"frame (\d+) \(", line)
        if found:
            frame = int(found[1])
        found = re.match(r"  d\d+ clip #\d+ '(\w+)' name=(\S+) at \(([-\d.]+), ([-\d.]+)\)", line)
        if found and found[2] not in first:
            first[found[2]] = (frame, found[1], float(found[4]))
    return first


def main():
    with tempfile.TemporaryDirectory(prefix="zd-credits-") as tmp:
        folder = Path(tmp)
        # 0xB10610 / 0xAC5310: the actual HUD_MENU script must move the text
        # and ultimately send its own completion, without a host-side timer.
        early = movie(folder, 0, 12)
        later = movie(folder, 0, 16)
        def title_y(text):
            found = re.search(r"name=Title1 at \([^,]+, ([^)]+)\)", text)
            assert found, text[-1500:]
            return float(found[1])
        assert title_y(later) < title_y(early), "credits text did not scroll upwards"
        for language in (0, 1):
            finished = movie(folder, language, 1100)
            assert finished.count('"CreditsFinished" "0"') == 1, finished[-1500:]
        print("ok  shipped English/Japanese credits scroll and send CreditsFinished once, no script errors")

        # 0xAC0F80: the player's step (the setInterval timer that attaches a label or logo and makes its
        # FireTween) runs before the native tweens (0xAC5310), so the tween's first value is applied in
        # the same update. A clip drawn on its first frame at `_y` 0 (the container's centre) was the
        # tweens running a step late.
        first = first_visible(folder, 40)
        assert len(first) >= 20, f"only {len(first)} credits clips listed in 40 s"
        for name, (frame, kind, y) in first.items():
            assert kind in ("mcText", "mcLogo"), (name, kind)
            assert CONTAINER_Y + ORIGIN - 5 < y <= CONTAINER_Y + ORIGIN, \
                f"{name} ({kind}) first listed at frame {frame} at y {y}, not at the tween's origin"
        logos = [name for name, (_, kind, _) in first.items() if kind == "mcLogo"]
        assert logos, "no team logo came up"
        print(f"ok  {len(first)} credits labels and {len(logos)} logos are first drawn at the tween's origin, never at y 0")

        # 0x1019E6B0 / 0x1019E7F0 / 0x1019E560: a Survival death enters
        # campaign credits; confirming closes both movie players and returns.
        flow = run(folder / "survival", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                   "--start", "-11,-14.278,60.92,180", "--survival",
                   "--paf", "0x1008001,1000,2", "--paf-count", "1",
                   "--input", "500 .;2 Enter;90 .;2 Enter;60 .", "--flow", "--hud")
        assert "flow enter 0x1c" in flow and "flow exit 0x1c (event 0x14)" in flow
        assert re.search(r'hud 7 displayCreditsEvent\("1",', flow)
        assert re.search(r'hud 8 displayCreditsEvent\("1",', flow)
        assert 'hud 8 displayCreditsEvent("0")' in flow
        assert 'hud 7 displayCreditsEvent("0")' in flow
        print("ok  Survival credits show both players, confirm closes them and returns to menu")

        # 0x1019E560: only the menu's confirm (a pad's A, 0x101A13A0(1)) or keyboard slots 0x65 / 0x63 (Return,
        # the keypad's Enter) end the credits; Esc, Space and a pad's B or Start do nothing
        for name, keys in (("keyboard", "2 Esc;60 .;2 Space;60 .;2 Enter"),
                           ("pad", "2 pad:B;60 .;2 pad:Start;60 .;2 pad:A")):
            skip = run(folder / f"skip-{name}", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                       "--start", "-11,-14.278,60.92,180", "--survival",
                       "--paf", "0x1008001,1000,2", "--paf-count", "1",
                       "--input", f"500 .;2 Enter;90 .;{keys};60 .", "--flow")
            entered = int(re.search(r"^\s*(\d+) flow enter 0x1c", skip, re.M)[1])
            left = int(re.search(r"^\s*(\d+) flow exit 0x1c \(event 0x14\)", skip, re.M)[1])
            # 90 frames, two presses of the other keys 60 frames apart, then the confirm
            ignored = 90 + 2 + 60 + 2 + 60
            assert ignored <= left - entered <= ignored + 4, f"{name}: the credits ended at {left} (entered {entered})"
        print("ok  campaign credits end on Return / keypad Enter / pad A only; Esc, Space, pad B and Start are ignored")

        # The shipped Prepper film is 3,018 frames at 30 fps. Run its actual
        # ActivatorEvent, including the stop trigger's Exec_LaunchCredits.
        ending = run(folder / "ending", "--wog", "M16_SafeHouseSAS1toSafeHouseSUB",
                     "--obj-apply", "CineEVT_BK_PrepperEnd,1,1",
                     "--mdf-active", "CineEVT_BK_PrepperEnd,69,0,1,1",
                     "--input", "6300 .;2 Enter;180 .", "--flow", "--hud", "--every", "1000")
        assert "flow enter 0x1c (event 0x1b)" in ending, ending[-2500:]
        assert "flow level change: ADD19E04, map 10, mode 7" in ending
        assert "flow exit 0x1c (event 0x9)" in ending
        assert 'hud 7 displayCreditsEvent("0")' in ending
        print("ok  Prepper ending stop trigger enters credits; confirm snapshots and loads M17 in mode 7")


if __name__ == "__main__":
    main()
