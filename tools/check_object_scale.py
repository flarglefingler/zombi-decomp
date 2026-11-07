#!/usr/bin/env python3
"""An authored scaled object must retain its scale through MOTION write-back."""
from pathlib import Path
import re
import tempfile
from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-object-scale-") as tmp:
        # E6D0598C carries a 0.01 transform and an object-linked MOTION body.
        # 0x740540 writes rotation through 0x62FA40, which keeps that scale.
        result = run(Path(tmp), "--wog", "M15_BunkerHUBtoBunkerRQ", "--input", "120 .",
                     "--object-transform", "PFB_Pick_USB", "--every", "30")
        scales = re.findall(r"object-transform PFB_Pick_USB.obj lengths ([\d.,-]+)", result)
        assert len(scales) == 4, result[-2000:]
        assert all(abs(float(v) - .01) < .00001 for row in scales for v in row.split(",")), scales
        print("ok  USB retains authored 0.01 scale on all three axes after MOTION write-back")


if __name__ == "__main__":
    main()
