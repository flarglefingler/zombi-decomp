"""Compares tools/regress.sh's outputs with the baselines: images by pixel difference, text exactly."""
import difflib
import pathlib
import re
import sys

import numpy as np
from PIL import Image

# The load note that counts the zombie kit's managers (23 for every level state before 2026-11-10, now the
# state's own kit: docs/gameplay/zombies.md 7.7, Per level) isn't a behaviour; old baselines keep their form.
IGNORED = re.compile(r"player: \d+ of the zombies' kit managers")


def main():
    base, new, limit = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), int(sys.argv[3])
    # The cases that ran (regress.sh writes them): only those are compared, and a missing output
    # of one of them is a failure; without the list, every baseline with an output is compared
    ran = None
    if len(sys.argv) > 4 and pathlib.Path(sys.argv[4]).exists():
        ran = {s for s in pathlib.Path(sys.argv[4]).read_text().split() if s}
    failed = 0

    def wanted(b):
        nonlocal failed
        if ran is not None and b.stem not in ran:
            return False
        if not (new / b.name).exists():
            if ran is not None:
                print(f"FAIL  {b.stem}: no output (the case didn't finish: see out/regress/new/{b.stem}.log)")
                failed += 1
            return False
        return True

    for b in sorted(base.glob("*.png")):
        n = new / b.name
        if not wanted(b):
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
        if not wanted(b):
            continue
        # (the data's names are Latin-1 here and there: a Palace shelf is "Etag\xe8res")
        x, y = b.read_text(errors="replace").splitlines(), n.read_text(errors="replace").splitlines()
        x, y = [l for l in x if not IGNORED.match(l)], [l for l in y if not IGNORED.match(l)]
        if x == y:
            print(f"ok    {b.stem}: identical ({len(x)} lines)")
            continue
        failed += 1
        print(f"DIFF  {b.stem}:")
        for line in list(difflib.unified_diff(x, y, "base", "new", lineterm="", n=0))[:12]:
            print("      " + line)
    # Cases run now without a stored baseline (a new case before its first --update)
    known = {b.name for b in base.glob("*.png")} | {b.name for b in base.glob("*.txt")}
    unbased = sorted(n.stem for n in list(new.glob("*.png")) + list(new.glob("*.txt")) if n.name not in known and (ran is None or n.stem in ran))
    for name in unbased:
        print(f"NEW   {name}: no baseline (tools/regress.sh --update --only {name})")
        failed += 1
    print("PASS" if not failed else f"{failed} case(s) differ or have no baseline")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
