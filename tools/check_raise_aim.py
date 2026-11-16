#!/usr/bin/env python3
"""The aim held through a weapon raise starts at the raise (open-traces OT-1224).

RaiseWeapon(true) (`0x100E5870`) plays 30 Weapon_TakeOut and starts behaviour 0x48 (`0x100F6D20` / `0x100FB390`, stop
`0x100F8F40`). Its update ends when the take-out is over (`0x100E6AC0`); while it isn't, with the aim wanted
(`0x100DC4B0`) and the puppet's action still 30, it sets +8 and ends at once, and its stop starts the aim (behaviour
0x32, made by `0x100EB600`, started by `0x10253F60`: the same start the weapon switch's stop, the same function,
makes). So the aim begins while the take-out plays (the equip-to-aim blend, action 51), not when it is over.

The Safe House's low wall (`PFB_GPE_JumpOver`) vaulted with the bat in hand (E at frame 80; the vault's obstacle behaviour
0x4B ends in `RaiseWeapon(true)`):
  - with the right button held from the E on, `--melee` shows no row of behaviour 0x48 after the vault and the aim in the
    first row after it (aim 1, action 51 and the aim behaviour 0x32), not after the 0.8 s the take-out takes;
  - without it, behaviour 0x48 holds the arms with action 30 for the whole take-out and the aim stays off (the plain
    raise is as before).
Isolated save folders; nothing is written into the repository."""
from pathlib import Path
import re
import tempfile

from check_saves import run

ROW = re.compile(r"melee hp \S+ dead \d+ heart \S+ beh \[([^\]]*)\] aim (\d+) act (-?\d+) ")
SETUP = ("--wog", "M01M02_SafeHouseRoomSASS", "--start", "-58.6,-2.37,57.913,0", "--profile", "rebirth")


def rows(log):
    """(behaviours, aim, action) of each `--melee` row."""
    return [(m[1].split(), int(m[2]), int(m[3])) for m in ROW.finditer(log)]


def after_vault(seen):
    """The rows after behaviour 0x4B (the vault) is over."""
    last = max(i for i, (beh, _, _) in enumerate(seen) if "4B" in beh)
    return seen[last + 1:]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-raise-aim-") as scratch:
        held = rows(run(Path(scratch) / "held", *SETUP, "--input", "80 .;2 E+RMB;200 RMB", "--melee", "--every", "2"))
        plain = rows(run(Path(scratch) / "plain", *SETUP, "--input", "80 .;2 E;200 .", "--melee", "--every", "2"))

    # The aim held: the raise ends at its first update and the aim starts, on the take-out's own blend
    rest = after_vault(held)
    assert rest, "the vault never ended"
    assert all("48" not in beh for beh, _, _ in rest), "behaviour 0x48 held the arms with the aim wanted"
    first = rest[0]
    assert first[1] == 1 and "32" in first[0] and first[2] == 51, f"the aim didn't start with the raise: {first}"
    print("ok  raise with the aim held: behaviour 0x48 ends at once, the aim starts on action 51 "
          f"(first row after the vault: {' '.join(first[0])} aim {first[1]} act {first[2]})")

    # No aim: the raise holds the arms with 30 Weapon_TakeOut until it is over, as before
    rest = after_vault(plain)
    waiting = [row for row in rest if "48" in row[0]]
    assert waiting and all(row[1] == 0 and row[2] == 30 for row in waiting), f"plain raise changed: {waiting[:3]}"
    assert all(row[1] == 0 for row in rest), "the aim started without the button"
    print(f"ok  plain raise: behaviour 0x48 holds action 30 for {len(waiting)} rows, no aim")


if __name__ == "__main__":
    main()
