#!/usr/bin/env python3
"""The aimed walk's footsteps: what two sources do (docs/player.md, Aimed footsteps; known-bugs.md 290).

While the iron sights are up and the player walks, two things start the player's footstep sets:

- the speed-timed steps of `HumanPuppetFPS` `0x10075D60`: a step every FPS_FootstepsDelays(speed) seconds
  (0.659 s at the aimed 2 m/s), the foot alternating from the puppet's creation on;
- the animation's own footsteps, list 1002 of `FPS_Aim_MOV_W01` (`0x10271420`): the left foot at 0.467 s and the
  right at 1.133 s of its 1.333 s cycle, which restarts whenever the kit's action does.

Nothing in the DLL ties the two together (the step side `+0x7BD` is written by `0x10075D60` only; the other writers of
`+0x7B8` / `+0x7BC` are the constructor `0x10073C30`, the init `0x1007B560`, the reset `0x1007A770` with no caller and
the walk's first move `0x10100CC0`, none of which touches the side). What keeps them from sounding twice is the
sound categories: `PC_Fs_Male_Walk_L_*` are limitation 5 on `FS_Left` (maximum 1), `_R_*` on `FS_Right`, so a second
step of the same foot while the first still plays is refused (`0x5C90D0`: equal priority and `+0x14` clear).
Checks (this tool prints them as `ok` lines):

- in every run no foot starts twice within 20 frames (before the categories, sound commit 51d78d0bb, the aimed walk
  from standing played the same foot's step twice, 0 and 9 frames apart: the report "two sets of footsteps while
  aiming");
- aimed walking from standing keeps the two sources on the same foot, so each step sounds once, and no step of the
  other foot follows within 12 frames;
- aiming while already walking starts the animation's cycle at its left foot whatever foot the speed-timed steps are
  on, and the other foot's step then follows within 12 frames (the report "two steps of footsteps close together"):
  the original's code and data do this too, as traced, so the check pins it. A retail run that does not show it
  (retail-checklist.md 2.11) means an input differs, and this check is the one to change with it.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

SAFE_HOUSE = ["--wog", "M01M02_SafeHouseRoomSASS", "--start", "-49,1.5,57.913,0", "--give", "WPN_HandGunBrowningMP_Entity"]
STEP = re.compile(r"^\s*(\d+)\s+[\d.]+ sound PC_Fs_Male_Walk_([LR])_\w+\.set")
CLOSE = 12  # frames: two steps this close are heard as one doubled step
CULL = 20  # frames: the same foot closer than this is the categories' cull failing
AIM_FROM_WALK = (100, 124, 148)  # frames of walking before the sights go up (the foot the speed timer is on differs)


def steps(log):
    """The player's footstep starts of a run: (frame, foot)."""
    return [(int(m.group(1)), m.group(2)) for m in map(STEP.match, log.splitlines()) if m]


def doublets(found, after=0):
    return [(a, b) for a, b in zip(found, found[1:]) if b[0] - a[0] < CLOSE and a[0] > after]


def same_foot_gap(found):
    gaps = []
    for foot in "LR":
        frames = [frame for frame, f in found if f == foot]
        gaps += [later - earlier for earlier, later in zip(frames, frames[1:])]
    return min(gaps)


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-aim-footsteps-") as temporary:
        folder = Path(temporary)
        standing = steps(run(folder / "standing", *SAFE_HOUSE, "--input", "80 .;240 W+RMB", "--every", "20", "--sound"))
        moving = {}
        for walked in AIM_FROM_WALK:
            moving[walked] = steps(run(folder / f"walk{walked}", *SAFE_HOUSE, "--input",
                                       f"10 .;{walked} W;260 W+RMB", "--every", "20", "--sound"))

    assert len(standing) >= 5, standing
    assert not doublets(standing), ("from standing", doublets(standing))
    for walked, found in moving.items():
        assert len(found) >= 8, (walked, found)
    for label, found in [("from standing", standing)] + [(f"after {walked} walking frames", found)
                                                         for walked, found in moving.items()]:
        gap = same_foot_gap(found)
        assert gap >= CULL, (label, "the same foot started twice", gap, found)
    print(f"ok  aimed footsteps from standing: {len(standing)} steps, none doubled, the same foot at least "
          f"{same_foot_gap(standing)} frames apart (the categories refuse the second start)")

    total = 0
    for walked, found in moving.items():
        pairs = doublets(found, after=10 + walked)
        assert pairs, ("aiming after walking", walked, "no step of the other foot close behind one: the sources have "
                       "been tied together (docs/player.md, Aimed footsteps)", found)
        assert all(a[1] != b[1] for a, b in pairs), pairs
        total += len(pairs)
        print(f"ok  aimed footsteps after {walked} walking frames: {len(pairs)} close pairs of different feet "
              f"{[(a[0], a[1] + b[1], b[0] - a[0]) for a, b in pairs]}")
    print(f"ok  aimed footsteps: {total} close pairs in {len(moving)} runs, all of different feet; none of the same foot")


if __name__ == "__main__":
    main()
