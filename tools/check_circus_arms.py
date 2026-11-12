#!/usr/bin/env python3
"""M14's confiscation leaves the first-person arms unarmed, and the arena pistol is held as a pistol.

The first-person puppet's kit merge (0x10074960) replaces actions 20..100 of the arms' kit: with a
weapon held, by the weapon's ID-5 kit; with none, by the first-person fixed part's kit (the playable
actor's vt+0x208(1), 0x100DF670), which puts the unarmed actions back. `--arms` prints, per change,
how many of those 81 slots are the arms' own kit's and how many the held weapon's, and how many
visuals of the arms and of the weapon's puppet draw with the first-person depth range.

Four routes: the direct arena start with the bat and with the shotgun in hand, and the real one, up
M13's trap ladder into the capture cinematic with the shotgun, twice. The ladder's lowering clears
the arms' depth range and the capture ends in an order that only puts it back while a weapon is
still in use when the camera returns (docs/known-bugs.md, the capture's depth range): the
confiscation's loop (0x101F6480) takes the weapon in hand away at once only when its bag slot's
index equals its item instance's (0x100E66C0), and then the arena pistol draws over the hands.
Both branches are the DLL's and both are asserted.
Uses the installed Data and temporary save and config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import tempfile

from check_circus import ENTRY
from check_saves import run

ARMS = re.compile(r"^\s*(\d+)\s+\S+ arms weapon (\S+) kit own (\d+)/(\d+) held (\d+)/(\d+) "
                  r"range arms (\d+)/(\d+) weapon (\d+)/(\d+)(?: hand-ik .*)?$", re.M)
BAT, SHOTGUN, PISTOL = "WPN_BaseballBat_Entity.obj", "WPN_ShotGun01_Entity.obj", "WPN_HandGunBrowningMP_Entity.obj"
# The fountain's pistol, as circus_campaign takes it: look down 65 degrees, then E
PICKUP = ("--teleport", "8,99.5,12,-0.6,270", "--input", "540 .;1 . 0,65;20 .;3 E;400 .")
# The catacombs' trap ladder (GPE_Ladder_6m_Trap, whose shaft holds SEQSAV_ActivateCinematic's
# volume): E at its foot, W up it. The capture lasts about 40 s; the fountain 50 s in.
LADDER = ("--wog", "M13_ChurchCatacombstoChurchCircus", "--profile", "rebirth",
          "--give-item", "532,1,0", "--give-item", "520,1,0", "--start", "97.3,24.01,-6.6,0",
          "--teleport", "50,99.5,12,-0.6,270", "--input", "90 .;3 E;400 W;2567 .;1 . 0,65;20 .;3 E;400 .")
# The same with the Prepper pad's instance made before the shotgun's (instances 503, 6, 1, 520, 2: the
# shotgun's index 4, its slot 3), the shotgun taken out by the wheel before the ladder
LADDER_APART = ("--wog", "M13_ChurchCatacombstoChurchCircus", "--profile", "rebirth",
                "--give-item", "532,1,0", "--give-item", "520,1,0", "--give-item", "2,4,0",
                "--start", "96.3,24.01,-6.6,0", "--teleport", "5,97.3,24.01,-6.6,0",
                "--teleport", "56,99.5,12,-0.6,270",
                "--input", "60 .;1 WheelDown;300 .;3 E;400 W;2700 .;1 . 0,65;20 .;3 E;300 .")


def rows(out):
    return [(int(m[1]), m[2], *(int(m[i]) for i in range(3, 11))) for m in ARMS.finditer(out)]


def naked_frame(out):
    """The frame of the first inventory line that reports the confiscation."""
    line = next(line for line in out.splitlines() if " inventory nb " in line and "naked 1" in line)
    return int(line.split()[0])


def check(name, out, held_before, arms_ranged=True):
    states = rows(out)
    assert states, f"{name}: no arms line"
    stripped = naked_frame(out)

    # In hand before the cage (the first-person rows: the capture's third-person puppet has no own kit match)
    before = [s for s in states if s[0] < stripped and s[1] == held_before and s[4] == s[5]]
    assert before, f"{name}: {held_before} was never held with its kit merged before the cage"
    assert before[-1][2] < before[-1][3], f"{name}: the weapon's kit equals the unarmed one, the check proves nothing"

    # Confiscated: once the weapon is put away, every weapon slot is the unarmed kit's
    unarmed = [s for s in states if s[0] >= stripped and s[1] == "-"]
    assert unarmed, f"{name}: the weapon was never put away"
    frame, _, own, slots, *_ = unarmed[-1]
    assert own == slots == 81, f"{name}: the arms keep {slots - own} of the confiscated weapon's actions (frame {frame})"
    print(f"ok  {name}: confiscated at frame {stripped}, the arms' 81 weapon actions are the unarmed kit's again")

    # The arena pistol: its kit in every slot
    armed = [s for s in states if s[0] > unarmed[-1][0] and s[1] == PISTOL]
    assert armed, f"{name}: the arena pistol wasn't taken out"
    frame, _, own, slots, held, _, arms_on, arms_all, weapon_on, weapon_all = armed[-1]
    assert held == slots, f"{name}: only {held} of {slots} actions are the pistol's (frame {frame})"
    assert weapon_all and weapon_on == weapon_all, f"{name}: pistol depth range {weapon_on}/{weapon_all}"
    if arms_ranged:
        # The arms' own visual (the lower body has no depth range of its own) and the pistol's share the range
        assert 0 < arms_on, f"{name}: the arms draw without the depth range ({arms_on}/{arms_all})"
        print(f"ok  {name}: the arena pistol's kit fills the 81 slots; arms and pistol share the depth range")
    else:
        assert arms_all and arms_on == 0, f"{name}: arms depth range {arms_on}/{arms_all}, expected none"
        print(f"ok  {name}: the arena pistol's kit fills the 81 slots; the arms are left without the depth "
              f"range, the pistol with it (the original's order)")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-circus-arms-") as scratch:
        root = Path(scratch)
        common = ("--every", "600", "--inventory", "--arms")

        bat = run(root / "bat", *ENTRY, *PICKUP, *common)
        check("bat", bat, BAT)

        shotgun = run(root / "shotgun", *ENTRY, "--give", "WPN_ShotGun01_Entity", *PICKUP, *common)
        check("shotgun", shotgun, SHOTGUN)

        ladder = run(root / "ladder", *LADDER, "--give", "WPN_ShotGun01_Entity", *common)
        check("ladder capture, slot = instance", ladder, SHOTGUN, arms_ranged=False)

        apart = run(root / "apart", *LADDER_APART, *common)
        check("ladder capture, slot != instance", apart, SHOTGUN)


if __name__ == "__main__":
    main()
