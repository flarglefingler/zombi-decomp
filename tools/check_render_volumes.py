#!/usr/bin/env python3
"""An object's render-parameter volume leaves the list when its object stops applying (M020, OT-0099, OT-0103).

The Circus arena's three volumes `RDP_church_ARENE_01` to `_03` (`0x87`, `0x83`, `0x82`, layers 5, 3 and 4) are objects'
render-parameter blocks (component class 40, the modifier's flag `0x40` clear): the render parameters' manager keeps
them in the list `+0x4A84` that the composite weighs (`0x6ACED0`). The arena's sequencers switch them off,
`Exec_GaoControlFlagSet` with mode 0 (`SEQ_LightsArena01` step 2, `SEQ_LightsArena02` step 1, `SEQ_LightsArena03` step 2,
`SEQ_LightsLastCage` steps 0 and 2): `OBJ_ControlApplySet(0)` runs the object's apply callbacks (`0x630A10`), and the
volume's (`0x747420`, vt+`0x9C` with the apply off) takes it out of the list (`0x6ABBB0`). `SEQ_LightsLastCage` applies
`RDP_church_ARENE_02` again at its step 0: the object's next preparation (`0x63B9C0` -> `0x747380`) puts it back.
Until 2026-11-30 the engine kept every volume of the level in the composite whatever its object did.

This reads `--render-params`' count of the volumes in the list, which it prints each time it changes after the first
frame: the run of the arena's first waves (`check_circus.py`'s entry) switches the first light group's volume off 2 s in,
the second's at 22 s, applies the last cage's again at 45 s and takes it out again 5 s later.

The data's side first (`tools/data_census.py volumes minimap`): 338 objects carry a render-parameter block, all of them
volumes; 327 register at the first preparation (their object applies, `0x602FE0`, and their block is applied, `0x63EBC0`),
11 never do and nothing names them, and the 5 that anything names are the generator room's (events) and the arena's
(sequencers). And the minimap's 154 objects hold 60 visuals with no `.lod`: the picture in picture's draws have no LOD set.

Isolated state: the saves and config go to a temporary folder.
"""

from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT, run

WOG = "M14_ChurchCircustoChurchCatacombs"
ENTRY = ("--wog", WOG, "--start", "99.5,12,-0.6,270", "--profile", "rebirth",
         "--give-item", "532,1,0", "--give-item", "520,1,0", "--give-item", "3,5,0", "--give-item", "103,12,0",
         "--mission", "activate,14,1,0.1", "--teleport", "2,113.178,12.096,-0.6,270",
         "--teleport", "8,99.5,12,-0.6,270", "--teleport", "50,131.22,6.45,-0.6,90",
         "--teleport", "50.2,99.5,12,-0.6,270", "--zpaf", "0x100032,10000,6,6,12,0.3,130")
INPUT = "540 .;1 . 0,65;20 .;3 E;2438 .;3 E;600 ."
VOLUMES = re.compile(r"^\s*(\d+)\s+([\d.]+) render params volumes (\d+) of (\d+) in the list", re.M)
COMPOSITE = re.compile(r"^\s*0\s+[\d.]+ render params group (0x[0-9a-f]+) defaults -> volumes' composite over", re.M)


def census():
    out = subprocess.run([sys.executable, str(ROOT / "tools/data_census.py"), str(DATA), "volumes", "minimap", "lights"],
                         check=True, capture_output=True, text=True).stdout
    assert "objects with a render-parameter block: 338, their blocks by kind: {'volume': 338}" in out, out
    assert "volumes registered in the manager's list at the first preparation: 327 of 338; never registered: 11" in out, out
    assert "named by something that can act on them: 5" in out, out
    for name in ("LGTcine_plan06_rdplocal", "RDP_church_ARENE_01", "RDP_church_ARENE_02", "RDP_church_ARENE_03",
                 "rdp_MSafeHouseRo"):
        assert name in out, name
    assert "objects named for the minimap: 154" in out and "visuals with a .lod: 0" in out, out
    assert "light components of the objects a world does not list: 153, by type {'omni': 134, 'spot': 19}" in out, out
    print("ok  data: 338 volumes, 327 registered at the first preparation and 11 never; 5 named by a script or an event; "
          "the minimap's 154 objects have no .lod; the 153 lights of the objects no world lists are omni (134) or spot (19)")


def main():
    census()
    with tempfile.TemporaryDirectory(prefix="zd-render-volumes-") as scratch:
        log = run(Path(scratch), *ENTRY, "--input", INPUT, "--render-params", "--every", "6000")

    assert {"0x2", "0x80", "0x400"} <= set(COMPOSITE.findall(log)), "the arena's volumes are not the composite's sources"
    print("ok  the volumes' composite takes colours, bloom and the grade at the start (the arena's volumes, priority 135)")

    changes = [(int(frame), int(count), int(total)) for frame, _, count, total in VOLUMES.findall(log)]
    assert len({total for _, _, total in changes}) == 1, changes
    total = changes[0][2]
    assert [count for _, count, _ in changes] == [total - 1, total - 2, total - 1, total - 2], \
        f"the volumes in the list ran {changes}, not out, out, back, out"
    print(f"ok  the list holds {total - 1}, {total - 2}, {total - 1} and {total - 2} of the level's {total} volumes "
          f"at frames {', '.join(str(frame) for frame, _, _ in changes)}")

    # The first two go with the stage lights' sequences and the last two are the last cage's apply and its 5 s later
    frames = [frame for frame, _, _ in changes]
    assert 100 <= frames[0] <= 150 and 1300 <= frames[1] <= 1400, frames
    assert 290 <= frames[3] - frames[2] <= 310, frames
    print("ok  the last cage's volume is back for 5 s: the sequencer's own delay")


if __name__ == "__main__":
    main()
