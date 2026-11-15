#!/usr/bin/env python3
"""The first-person arms' idle variation: Weapon_Wait (39) plays Weapon_Variation_Wait_VR01 (65).

m_GenericActionVariations (Puppet_HM_First($38D)_1.reflx): action 39 may be replaced by 65, drawn
4 times, after 10 to 20 s (DelayToReplace_Min / _Max); 0x100762D0 arms it, 0x100765B0 counts it
down and the puppet's vt+0x148 (0x10076290) turns the replay of 39 into 65. Headless, a pistol in
hand standing in the Safe House with isolated saves.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zd-idle-variation-") as scratch:
        log = run(Path(scratch), "--wog", "M01M02_SafeHouseRoomSASS", "--start", "-49,1.5,57.913,0",
                  "--give", "WPN_HandGunBrowningMP_Entity", "--input", "3000 .", "--every", "1", "--anim")
        # One row per frame (--every 1). A row's tree is a bare node (`A39[...]`) or a cross-fade of two (`B0.2(A65[...],
        # A39[...])`: the new one first while it fades in, the old one first while it fades out): every row counts, the
        # blends included, or a delay is measured short by the 12 to 16 frames of the two fades
        trees = re.findall(r"^ *anim act (-?\d+) .* tree (B[\d.]+\(.*?\)|A\d+\[.*?\]) cam ", log, re.M)
        frames = [(i, int(a), t) for i, (a, t) in enumerate(trees)]
        assert frames, "no animation rows"
        # The request stays 39 (+0xE8); the tree's node is the one that plays the variation
        assert all(a == 39 for _, a, _ in frames[2:]), "the requested action changed"
        pure = [i for i, _, t in frames if t.startswith("A65[")]  # the bare variation node
        shown = [i for i, _, t in frames if "A65[" in t]  # the variation in the tree at all (fades included)
        # A run starts at the first row that holds the variation. The replay of 39 (the PlayAction that arms the next
        # delay) is the row where 39 comes first in the blend and the variation fades out
        runs, ended = [], []
        for frame in shown:
            if not runs or frame - runs[-1][1] > 1:
                runs.append([frame, frame])
                ended.append(None)
            else:
                runs[-1][1] = frame
            tree = frames[frame][2]
            if ended[-1] is None and tree.startswith("B") and tree.index("A39[") < tree.index("A65["):
                ended[-1] = frame
        assert len(runs) >= 2, f"the variation played {len(runs)} times in 50 s"
        assert all(e is not None for e in ended), f"a variation that never faded back to 39: {runs}"
        starts = [frames[0][0]] + ended
        gaps = [(runs[i][0] - starts[i]) / 60.0 for i in range(len(runs))]
        assert all(10.0 <= g <= 21.0 for g in gaps), f"delays outside 10..20 s: {gaps}"
        lengths = [(sum(1 for f in pure if r[0] <= f <= r[1])) for r in runs]
        assert all(100 < n < 220 for n in lengths), f"variation lengths: {runs}"
        print("ok  idle variation: A65 after", ", ".join(f"{g:.1f} s" for g in gaps), "of Weapon_Wait, then back to 39")


if __name__ == "__main__":
    main()
