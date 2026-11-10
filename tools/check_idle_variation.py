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
        nodes = re.findall(r"^ *anim act (-?\d+) .* tree A(\d+)\[", log, re.M)
        frames = [(i, int(a), int(t)) for i, (a, t) in enumerate(nodes)]  # one row per frame (--every 1)
        assert frames, "no animation rows"
        # The request stays 39 (+0xE8); the tree's node is the one that plays the variation
        assert all(a == 39 for _, a, _ in frames[2:]), "the requested action changed"
        runs = []
        for frame, _, tree in frames:
            if tree == 65 and (not runs or runs[-1][1] != frame - 1):
                runs.append([frame, frame])
            elif tree == 65:
                runs[-1][1] = frame
        assert len(runs) >= 2, f"the variation played {len(runs)} times in 50 s"
        starts = [frames[0][0]] + [r[1] for r in runs]
        gaps = [(runs[i][0] - starts[i]) / 60.0 for i in range(len(runs))]
        assert all(10.0 <= g <= 21.0 for g in gaps), f"delays outside 10..20 s: {gaps}"
        assert all(100 < r[1] - r[0] < 220 for r in runs), f"variation lengths: {runs}"
        print("ok  idle variation: A65 after", ", ".join(f"{g:.1f} s" for g in gaps), "of Weapon_Wait, then back to 39")


if __name__ == "__main__":
    main()
