#!/usr/bin/env python3
"""The skeleton's two matrix buffers and the wounds' offsets (docs/gameplay/gore.md 7.2, T58 (5)).

The Safe House's subway roamer is hit by a bat-like paf (`--zpaf 0x100032`) and the wounds' projections are
read as the render's update left them: `--gore` prints each wound's origin (the hit's bone read, before the
frame's animation) and, with the projection, how far that origin lies from the bone's world position at the
render (`bone offset`). `--bone-reads` counts the gamecode's bone reads and those that returned the pose
before the last update (the buffer flipped with +0x64 kept, `skl::Modifier`).

The offsets are mostly the zombie's move after the read (the object's matrix), which the two buffers don't
change: the older pose only adds the bone's own animation step, a few millimetres here.
"""
import math
import re

from check_saves import run



def main():
    import tempfile
    from pathlib import Path
    with tempfile.TemporaryDirectory(prefix="zd-wound-offset-") as scratch:
        log = run(Path(scratch), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,9,55.5,270",
                  "--local-second", "4", "--zombie", "Roaming_00", "--zpaf", "0x100032,65,6,6,3,2.5,6",
                  "--input", "1000 .", "--every", "100", "--melee", "--gore", "--bone-reads")
    reads = [tuple(map(int, m.groups())) for m in re.finditer(r"bone reads (\d+) older (\d+)", log)]
    assert reads, "no bone-reads rows"
    total, older = reads[-1]
    assert older > 0, "no read found the older pose: the two buffers never flipped"
    assert older < total, "every read found the older pose"
    print(f"ok  bone reads {total}, {older} of them the pose before the last update")

    wounds = re.findall(r"gore wound channel 0x[0-9A-F]+ region \d+ by \S+ bone [0-9A-F]+ rank \d+ size [\d.]+ roll "
                        r"[-\d.]+ texture \S+ \S+ at ([-\d.]+),([-\d.]+),([-\d.]+) ", log)
    slots = re.findall(r"gore   slot (\d) \S+ \S+ rank \d+ origin ([-\d.]+),([-\d.]+),([-\d.]+) dir \S+ fade \S+ "
                       r"bone offset ([\d.]+)", log)
    assert wounds and slots, "no wounds or projections"
    # the first slot line after each wound at its own frame is the new projection: its origin is the descriptor's
    rows = []
    for line in log.splitlines():
        m = re.search(r"gore wound .* at ([-\d.]+),([-\d.]+),([-\d.]+) dir", line)
        if m:
            rows.append(["wound", tuple(map(float, m.groups())), []])
            continue
        m = re.search(r"gore   slot (\d) \S+ \S+ rank \d+ origin ([-\d.]+),([-\d.]+),([-\d.]+) dir \S+ fade \S+ "
                      r"bone offset ([\d.]+)", line)
        if m and rows:
            rows[-1][2].append((tuple(map(float, m.groups()[1:4])), float(m.group(5))))
    offsets = []
    for _, at, group in rows:
        match = [off for origin, off in group if math.dist(origin, at) < 2e-3]
        assert match, f"wound at {at}: no projection slot has its origin"
        offsets.append(match[0])
    for i, off in enumerate(offsets):
        print(f"    wound {i}: {off:.4f} m from its bone")
        assert 0.03 < off < 0.6, f"wound {i}: {off} m from its bone"
    print(f"ok  {len(offsets)} wounds, each projection's origin the descriptor's, 3-60 cm from its bone")


if __name__ == "__main__":
    main()
