#!/usr/bin/env python3
"""The M11 entrance's disabled shelf must not remain in the firearm query world."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-door-bullets-") as temporary:
        log = run(Path(temporary), "--wog", "M11_GasStationSAS2toGasStation",
                  "--start", "-160.690,75.015,-1.849,179.4", "--give", "WPN_HandGunBrowningMP_Entity",
                  "--zpaf", "0x100032,1000,1,6,0.1,0.05,100",
                  "--input", "60 .;6 E;180 .;120 RMB;1 RMB+LMB;60 .", "--doors", "--melee",
                  "--every", "120", "--ray", "30,-160.69,75.015,-0.249,-10,0,0",
                  "--ray", "300,-160.69,75.015,-0.249,-10,0,0")
    closed = re.search(r"30\s+0.500 ray hit 0 .*obj (.*?) kind", log)[1]
    assert closed == "PFB_GPE_Door_Wood01($AFD)_0.obj", closed
    opened = re.search(r"300\s+5.000 ray hit 0 dist ([\d.]+).*obj (.*?) kind", log)
    assert opened and float(opened[1]) > 6, opened
    assert "Shelves" not in "\n".join(line for line in log.splitlines() if "ray hit" in line)
    impacts = re.findall(r"paf to (.*?) type 0x101 .*pos ([-\d.]+),", log)
    assert impacts and all(float(x) < -166 for _, x in impacts), impacts
    print("ok  closed entrance blocks bullets on its door; opened entrance reaches the room beyond")
    print("ok  disabled shelf has no query hit; real pistol impact is beyond x=-166")


if __name__ == "__main__":
    main()
