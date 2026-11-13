#!/usr/bin/env python3
"""T in the held scope leaves the aim running (docs/gameplay/firearms.md 8.8, OT-0265 and OT-0296).

The sniper's key T (0x10D, a menu action of the controller's set 1) makes no application current when the
sniper is (0x102ACBE0(7, 1), 0x100F31A0): the DRC manager takes its default application (11, the minimap), whose
change closes the sniper and puts the controller's set back to 0. Nothing in the DLL suspends the aim: the
weapon control keeps it by `drcAim || 0x100DC4B0` (0x100F3241), and with the set back to 0 the aim test reads
RMB (action 7) as held. So with the Crossbow scoped and Space let go, a T press with RMB held:

 - closes the scope (the manager's current application 7 -> -1 -> 11, the set 1 -> 0);
 - leaves behaviour 0x32 running, aiming (the ordinary aim, action 42), for as long as RMB is held;
 - ends the aim (48) only when RMB is let go, and the next RMB press starts it again (47).

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import tempfile

from check_data_census import zombi

ARGS = ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,7.3,55.5,270", "--give", "WPN_Crossbow_Entity,1,9",
        "--input", "60 .;80 RMB+Space;30 RMB;2 RMB+T;120 RMB;30 .;30 RMB;60 .", "--every", "1", "--melee", "--drc"]


def main():
    with tempfile.TemporaryDirectory(prefix="zd-scope-switch-") as scratch:
        out, _ = zombi(Path(scratch), *ARGS)
    frame = -1
    opened = False
    closed = None  # the frame the manager's current application leaves 7 (and the set)
    rows = []      # (frame, behaviours, act)
    for line in out.splitlines():
        m = re.match(r"^\s*(\d+)\s+[\d.]+\s+drc ready \d current (-?\d+) level \d set (\d)", line)
        if m:
            frame = int(m[1])
            if m[2] == "7":
                opened = True
            elif m[2] == "-1" and opened and closed is None:
                closed = (frame, m[3])
            continue
        m = re.match(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s", line)
        if m:
            frame = int(m[1])
            continue
        m = re.match(r"^\s+melee hp .* beh \[([0-9A-F ]*?)s?\] aim (\d) act (\d+) ", line)
        if m:
            rows.append((frame, set(re.findall(r"[0-9A-F]+", m[1])), int(m[3])))
    assert closed, "the scope never closed"
    after = [r for r in rows if r[0] > closed[0]]
    assert after, "no player rows after the close"
    # the aim goes on in the ordinary aim (42) for the 120 held frames after T
    held = [r for r in after if r[0] <= closed[0] + 100]
    assert held and all("32" in b and act in (42, 47) for _, b, act in held), "the aim didn't go on after T"
    # then RMB let go: AimToNeutre (48), and the aim behaviour is gone
    assert any(act == 48 for _, _, act in after), "the aim never ended on RMB's release"
    ended = next(i for i, r in enumerate(after) if r[2] == 48)
    assert any(act == 47 for _, _, act in after[ended:]), "the next RMB press didn't start the aim again"
    print(f"ok  T at frame {closed[0]}: the scope closes, the aim runs on while RMB is held, ends on its release, starts again")


if __name__ == "__main__":
    main()
