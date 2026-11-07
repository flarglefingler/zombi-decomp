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
