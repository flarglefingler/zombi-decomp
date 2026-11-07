#!/usr/bin/env python3
"""Bunker RQ: delayed nurse burst and Panacea monitor transfer."""
from pathlib import Path
import re
import tempfile
from check_saves import run

WOG = "M15_BunkerHUBtoBunkerRQ"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-final-presentation-") as tmp:
        folder = Path(tmp)
        # The level's disappearance trigger applies this exact PAR. Delay the
        # same modifier command so a load-time burst cannot pass this check.
        burst = run(folder / "nurse", "--wog", WOG, "--start", "-3.410,68.038,-5.410,91.8",
                    "--input", "540 .", "--mdf-active", "0xE6D08670,10,0,1,6",
                    "--particles", "VFX_Zombies_Nurse_Exploding", "--every", "30")
        samples = [(int(m[1]), int(m[2]), int(m[3])) for m in re.finditer(
            r"^\s*(\d+)\s+\S+ particle .* slot 3 state \d+ live (\d+) spawned (\d+)", burst, re.M)]
        assert samples and all(spawned == 0 for frame, live, spawned in samples if frame < 360)
        assert any(live and spawned for frame, live, spawned in samples if 360 < frame < 450)
        print("ok  nurse PAR waits six seconds unapplied, then emits the authored disappearance burst")

        monitors = run(folder / "monitors", "--wog", WOG, "--start", "3.627,78.740,-5.948,249.5",
                       "--input", "900 .", "--mdf-active", "0xE6D0812C,10,0,1,3",
                       "--mdf-active", "0xAF002036,10,0,1,3", "--particles", "VFX_Loading", "--every", "30")
        for name in ("VFX_Loading.obj", "VFX_Loading($E6D).obj"):
            states = {(int(m[1]), int(m[2])): int(m[3]) for m in re.finditer(
                rf"^\s*(\d+)\s+\S+ particle {re.escape(name)} .* slot (\d+) state \d+ live (\d+)", monitors, re.M)}
            assert states[(240, 0)] == 1 and states[(240, 2)] == 1 and states[(240, 1)] == 0
            assert states[(840, 0)] == 0 and states[(840, 2)] == 0 and states[(840, 1)] == 1
        print("ok  both Panacea displays transfer loading/bar particles to COMPLETE after ten seconds")



if __name__ == "__main__":
    main()
