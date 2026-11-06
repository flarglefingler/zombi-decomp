#!/usr/bin/env python3
"""Front Gates lockpick horde's authored perception handoff, with scratch state."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-horde-trigger-") as scratch:
        log = run(Path(scratch), "--wog", "M04M05_FrontSwamptoFrontGates",
                  "--start", "6.034,21.67,-0.1,180", "--mission", "activate,4,4,0.1",
                  "--give-item", "504,1,20", "--teleport", "2,8,18,-0.1,180",
                  "--teleport", "4,3.68,22.44,0.16,180", "--teleport", "8,-10.55,26.63,-0.1,180",
                  "--input", "660 .", "--seq", "--zombie", "Seq_Gatling", "--every", "60")
        assert "SEQ_Gatling1stSpawn.obj 0 complete" in log
        assert "SEQSAV_LD_Seq_Gatling.obj 0 complete" in log
        assert "SEQSAV_LD_Seq_Gatling.obj 1 complete" in log
        for name in ("A1", "A2", "A3"):
            rows = [line for line in log.splitlines() if "brain " in line and f"Seq_Gatling_{name}" in line]
            assert any("det 0x0" in line and "tgt -" in line for line in rows), (name, rows)
            assert any("tgt PC_Actor.obj" in line and "det 0x100" in line for line in rows), (name, rows)
            assert any(re.search(r"brain .* st 0x5 beh 0x1D", line) for line in rows), (name, rows)
        print("ok  Front Gates lockpick: first spawn and A1/A2/A3 trigger waves run")
        print("ok  Front Gates lockpick: initial blind placement switches to player detection and walking after the next zone")


if __name__ == "__main__":
    main()
