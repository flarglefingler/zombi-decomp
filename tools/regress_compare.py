"""Compares tools/regress.sh's outputs with the baselines: images by pixel difference, text exactly."""
import difflib
import pathlib
import sys

import numpy as np
from PIL import Image


def main():
    base, new, limit = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), int(sys.argv[3])
    failed = 0
    for b in sorted(base.glob("*.png")):
        n = new / b.name
        if not n.exists():
            continue
        a = np.asarray(Image.open(b).convert("RGB")).astype(int)
        c = np.asarray(Image.open(n).convert("RGB")).astype(int)
        if a.shape != c.shape:
            print(f"DIFF  {b.stem}: size {a.shape} -> {c.shape}")
            failed += 1
            continue
        d = np.abs(a - c).max(axis=2)
        count, peak = int((d > 2).sum()), int(d.max())
        ok = count <= limit
        failed += not ok
        print(f"{'ok  ' if ok else 'DIFF'}  {b.stem}: {count} pixels differ by more than 2 (max {peak})")
    for b in sorted(base.glob("*.txt")):
        n = new / b.name
        if not n.exists():
            continue
        # (the data's names are Latin-1 here and there: a Palace shelf is "Etag\xe8res")
        x, y = b.read_text(errors="replace").splitlines(), n.read_text(errors="replace").splitlines()
        if x == y:
            print(f"ok    {b.stem}: identical ({len(x)} lines)")
            continue
        failed += 1
        print(f"DIFF  {b.stem}:")
        for line in list(difflib.unified_diff(x, y, "base", "new", lineterm="", n=0))[:12]:
            print("      " + line)
    # Cases run now without a stored baseline (a new case before its first --update)
    known = {b.name for b in base.glob("*.png")} | {b.name for b in base.glob("*.txt")}
    unbased = sorted(n.stem for n in list(new.glob("*.png")) + list(new.glob("*.txt")) if n.name not in known)
    for name in unbased:
        print(f"NEW   {name}: no baseline (tools/regress.sh --update --only {name})")
        failed += 1
    print("PASS" if not failed else f"{failed} case(s) differ or have no baseline")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
