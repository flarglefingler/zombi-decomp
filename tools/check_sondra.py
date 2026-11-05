#!/usr/bin/env python3
"""Replay the M09/M10 Swamp encounter with no player attacks."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def check_encounter(fps):
    with tempfile.TemporaryDirectory(prefix="zd-sondra-") as scratch:
        # The preceding M09 camp objective applies this entry volume. The
        # encounter's sequencer, spawning, shots and EVE all run from here.
        log = run(Path(scratch), "--wog", "M09M10_FrontSwampSAS1toFrontSwamp",
                  "--profile", "rebirth", "--start", "-90,-44,-5.5,270",
                  "--obj-apply", "LD_ZDE_SeqSondra_Init,1,0.5", "--teleport",
                  "1,-100.68,-45.92,-4.997,270", "--teleport", "4,-105.79,-44.96,-5.72,270",
                  "--input", f"{20 * fps} .", "--fps", str(fps), "--every", str(max(1, fps // 10)),
                  "--placement", "Sondra",
                  "--zombie", "LD_ST_Seq_sondra_Explo_1", "--seq", "--melee", "--sound")
    shots = list(re.finditer(r"paf to ChGen_Exp_.* type 0x101 dmg 2000\.0000 imp 10\.000 .* wt 3 ", log))
    assert len(shots) == 2, "the encounter needs two rifle PAFs"
    assert not re.search(r"\bshots [1-9]", log), "the player fired"
    for suffix in ("1A", "1B"):
        assert f"zombie LD_ST_Seq_sondra_Explo_{suffix}.obj st 1 " in log
    gate = log.index("seq SEQSAVE_LD_Sondra_Explo.obj 2 complete")
    line = log.index("VO_ACT2_M09_FD_08_SONDR_CIN_0007069.set")
    assert shots[-1].end() < gate < line
    assert "Amn_Sfx_Tower_Sondra_Sniper_Shoot_Rd.set" in log
    rows = re.findall(r"placement Sondra_H_F\.obj \(95D00CCB\) at ([-\d.]+),([-\d.]+),([-\d.]+)", log)
    assert rows and float(rows[-1][0]) < float(rows[0][0]) - 10, "Sondra did not resume the live route"
    # The DYN origin begins on the 3.833 m walkway and should stay above
    # the ground on both sides of the cinematic handoff.
    assert min(float(row[2]) for row in rows) >= 3.8, f"Sondra fell off the wall at {fps} FPS"


def main():
    for fps in (15, 60):
        check_encounter(fps)
    print("ok  Sondra: both explosive kills, rifle cue, cinematic and wall route at 15 and 60 FPS")


if __name__ == "__main__":
    main()
