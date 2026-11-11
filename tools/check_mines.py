#!/usr/bin/env python3
"""Mine inventory and placed-copy lifetime across a bed save and fresh-process continue.

DLL 0x10167BF0 duplicates the mine, 0x1016A0B0 clears the copy's m_Save, and
EXE 0x601BC0 deletes unowned copies on world reinit. The inventory still saves
through 0x101BFD50. Uses installed data and isolated save/config directories.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import child, read_save, value

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI


def run(folder, *args):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder / "save"),
                                 "ZD_CONFIG_DIR": str(folder / "config")},
                            text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2000:]}"
    return result.stdout


def main():
    with tempfile.TemporaryDirectory(prefix="zd-mines-save-") as temp:
        folder = Path(temp)
        # The mine is planted beside the room's door, 15 m from the bed. Planted at the bed's side (the start), the
        # player's zone (a sphere of 2.5 m) stays paired with the mine's, and the bed's swap of the player's body
        # (its old zone deactivated at one step, the new one paired at the next: since 2026-11-11 the zones are
        # bodies of the library's Zde world) leaves the mine one frame with no player in its zone (the mine's
        # `playerSafe_` goes false), then the new body is an unsafe player in it: the mine detonates (fuse 0.417 s)
        # before the sleep's save. Before then the object pass's own box test never lost the player. Retail check:
        # docs/gameplay/inventory.md (mines).
        first = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--start", "-77.5,11.156,57.922,0",
                    "--give-item", "303,1", "--give-item", "303,1,2", "--input", "60 .;1 WheelDown;90 .;45 RMB;2 RMB+LMB;1002 .",
                    "--teleport", "5,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,5.5",
                    "--every", "30", "--mines", "--inventory", "--flow")
        assert "save: slept at a bed" in first, "bed did not save"
        assert re.search(r"mine .*copy 1 apply 1 state 8 safe 1", first), "planted mine did not arm safely"
        profile = read_save(folder / "save", "ZombiU_data_0", 2)
        state = child(child(profile, "player"), "state")
        items = child(child(state, "inventoryLayout"), "items").children
        count = sum(value(i, "count") for i in items if value(i, "type") == 303)
        assert count == 1, f"one unspent mine should be saved, got {count}"
        for world in child(profile, "worlds").children:
            for record in child(world, "pickableObjects").children:
                assert value(child(record, "aiRef"), "ownerKey") != 0x5AD04B6A, "runtime mine wrongly saved as a map pickup"
        resumed = run(folder, "--continue", "0", "--input", "180 .", "--every", "30",
                      "--mines", "--inventory", "--flow")
        assert "save: continued slot 0" in resumed, "continue failed"
        assert re.search(r"inventory .*303 1/1", resumed), "unspent mine not restored"
        assert not re.search(r"mine .*copy 1 apply 1", resumed), "runtime planted mine persisted through reinit"
        print("ok  planted mine arms safely; bed stores the one unspent mine")
        print("ok  STMF round-trip and fresh-process continue restore mine inventory")
        print("ok  unowned planted copy is absent after continue, matching 0x601BC0 / 0x1016A0B0")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
