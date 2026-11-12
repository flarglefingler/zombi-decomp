#!/usr/bin/env python3
"""OBJ_PosSetCut gives the object's DYN flag 8 (0x6D0730; open-traces OT-0065).

`OBJ_PosSetCut` (0x6D0730) sets the position, the old transform to the new one and, on the first component of
class 0x15 (DYN, 0x633D90), `DYN +0x308 |= 8`: BasicApply (0x7BEC80) then skips its resting and tiny-move shortcuts.
Nothing in BasicApply clears the flag and the DLL's two DYN_FlagsSet calls set 0x40 and 0x200, so an object that was
placed once keeps it. A zombie's puppet is placed every frame (`rabbids::Puppet::placeObject`, 0x10275080), so its
DYN has 0x8 beside the steering's 0x40 (always collide, `rabbids::Steering`, DYN_FlagsSet 406) from its first frame
on: 0x48 (0x68 on the ground), where without the call it held 0x40 (0x60).
"""
from pathlib import Path
import os
import re
import tempfile
from check_saves import run


def flags(output, name):
    rows = re.findall(rf"object-dyn {re.escape(name)}\S* flags (0x[0-9a-f]+)", output)
    assert rows, output[-1500:]
    return [int(v, 16) for v in rows]


def main():
    # the flag is opt-in until retail confirms the walking speed (OT-1195)
    os.environ["ZD_CUT_SKIP_REST"] = "1"
    with tempfile.TemporaryDirectory(prefix="zd-dyn-cut-") as tmp:
        out = run(Path(tmp), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                  "--input", "90 .", "--object-dyn", "_Third_Z", "--every", "30")
        rows = flags(out, "")
        assert len(rows) >= 20, rows
        assert all(f & 0x40 for f in rows) and all(f & 8 for f in rows), sorted(set(map(hex, rows)))
        assert set(rows) <= {0x48, 0x68}, sorted(set(map(hex, rows)))
        print(f"ok  {len(rows)} zombie DYNs read in the Safe House all carry SkipRest (0x8) with always-collide (0x40): "
              f"{sorted(set(map(hex, rows)))}")


if __name__ == "__main__":
    main()
