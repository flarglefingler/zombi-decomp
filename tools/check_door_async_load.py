#!/usr/bin/env python3
"""A level state loaded in the window's slices keeps the save's door records (docs/gpe/doors.md 11.8).

The window commits a level state in 5 ms slices with the frames between them (as the exe's commit does,
`0x60D9F0`): the objects are reset in one walk, their init comes at its end. A door whose model was reset and not yet
initialised (its init, `0x101BDFA0`, reads the save's record and restores the locks) was applied by those frames'
object passes: its first update found its locks' mask changed from the empty one and wrote the record
(`0x10152090` -> `0x101BFB20`) with the locks as they stood before the restore, so the door's init then read its own
default record: the unlocked padlock, hack and card doors came back locked, the digicode doors drew their code again
and the next save wrote it all down (the maintainer's 2026-11-14 save). The headless mode commits in one step and never
showed it. `ZOMBI --front-end-play-async` loads as the window does.

Part 1 makes a save with the game's own tools (the Nursery's hack door scanned and hacked in M12, a bed's save in the
Safe House, as `door_revisit` does). Part 2 continues it from the front end with the asynchronous loads, takes the
airlock's area change into the Revisit Nursery and its streaming into the interior, goes back to the Safe House and
sleeps (the save): no door record is written before its door's init read it, none of the read ones is missing, and
the file written holds the records the file read held. Temporary save and config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_door_revisit import AT_DOOR, KEY, NURSERY_MAP, run
from check_saves import DATA, ROOT, child, read_save, value
from zombi_app import ZOMBI

DIGICODE = 0xAFD0A953  # GPE_Door_Digicode..., BrkLnNur_Topo_LD: the Nursery's keypad door

# the front end's Continue (the start screen, CAMPAIGN, CONTINUE, the slot), the loading video skipped
CONTINUE = "29 .;1 Enter;40 .;1 Enter;60 .;1 Enter;40 .;1 Enter;150 .;1 Enter;110 .;1 Enter"
# the frames of the scripted area changes; the loads take wall time, so these are far apart
TO_NURSERY = 1100
TO_SAFE_HOUSE = 2700
SLEEP = 3500
END = 4000


def doors(profile):
    """{(map, key): (state, released, code)} of every door record of a save."""
    out = {}
    for world in child(profile, "worlds").children:
        map_id = value(child(world, "mapId"), "m_value")
        for door in child(world, "doors").children:
            out[(map_id, value(child(door, "aiRef"), "ownerKey"))] = (
                value(door, "state"), value(door, "unlockedBlockers"), value(door, "code"))
    return out


def make_save(folder):
    # as door_revisit's part 2: the Nursery's hack door scanned and hacked, then a bed's save in the Safe House
    run(folder, "--wog", "M12_NurserySAS1toNursery", "--drc-level", "2,10",
        "--mission", "activate,12,4,0.1", "--give-item", "505,1,5", "--teleport", "0.3," + AT_DOOR,
        "--mission", "validate,12,4,100", "--mission", "activate,13,1,101",
        "--area-change", "REVISIT_SafeHouseRoomSASS,1,105", "--bed-use", "WP_LD_Trigg_REST,112",
        "--teleport", "96,-159.97,226.8,-4.25,248",
        "--input", "60 .;40 c;3 c 0,-4;600 c;5197 .;3 E;2200 .", "--every", "6000", "--doors", "--flow", trace=False)
    return read_save(folder, "ZombiU_data_0", 2)


def window(folder):
    script = ";".join([CONTINUE, f"{END} ."])
    command = [str(ZOMBI), "--data", str(DATA), "--front-end-play", script, "--front-end-play-async",
               "--front-end-play-wall-dt", "--front-end-play-flow", "--size", "320x180",
               "--screenshot", str(folder / "end.png"),
               "--front-end-play-area-change", f"{TO_NURSERY},REVISIT_NIGHT_NurserySAS1,{NURSERY_MAP}",
               "--front-end-play-area-change", f"{TO_SAFE_HOUSE},REVISIT_SafeHouseRoomSASS,1",
               "--front-end-play-bed", f"{SLEEP},WP_LD_Trigg_REST"]
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_DOOR_SAVE_TRACE": "1"}
    result = subprocess.run(command, cwd=ROOT, env=env, text=True, errors="backslashreplace",
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    assert result.returncode == 0, f"ZOMBI --front-end-play exit {result.returncode}: {result.stdout[-2000:]}"
    return result.stdout


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-door-async-") as scratch:
        base = Path(scratch)
        made = base / "made"
        (made / "config").mkdir(parents=True)
        before = doors(make_save(made))
        assert before.get((NURSERY_MAP, KEY)) == (0, 1, -1), f"the made save lacks the hacked door: {before.get((NURSERY_MAP, KEY))}"
        # and the Nursery's digicode door (AFD0A953), whose code the init drew and saved: a door that reads no
        # record draws another
        assert before.get((NURSERY_MAP, DIGICODE), (0, 0, -1))[2] >= 0, "the made save lacks the digicode door's code"

        live = base / "live"
        (live / "config").mkdir(parents=True)
        for name in ("ZombiU_data_0", "ZombiU_info_0", "ZombiU_global"):
            (live / name).write_bytes((made / name).read_bytes())
        log = window(live)
        for what in ("area change REVISIT_NIGHT_NurserySAS1 map 3: done",
                     "area change REVISIT_SafeHouseRoomSASS map 1: done", "bed use WP_LD_Trigg_REST: done",
                     "level REVISIT_NIGHT_NurserySAS1toNursery.wog"):
            assert what in log, f"the run never got to '{what}':\n{log[-3000:]}"

        # the Nursery's load: from its area change to the one back
        start = log.index("area change REVISIT_NIGHT_NurserySAS1 map 3: done")
        walk = log[start:log.index("area change REVISIT_SafeHouseRoomSASS map 1: done")]
        events = re.findall(r"^door save (read|write) ([0-9A-F]{8}) map (\d+)(?::| state)", walk, re.M)
        first = {}
        for kind, key, map_id in events:
            first.setdefault((int(map_id), int(key, 16)), kind)
        assert any(map_id == NURSERY_MAP for map_id, _ in first), "no Nursery door was loaded"
        early = sorted(f"{key:08X}" for (map_id, key), kind in first.items() if kind == "write")
        assert not early, f"doors saved their record before their init read it (the objects pass ran between the " \
                          f"load's reset and init): {early}"
        missed = sorted(f"{key:08X}" for key, map_id in
                        ((int(k, 16), int(m)) for k, m in re.findall(r"^door save read ([0-9A-F]{8}) map (\d+): no record",
                                                                      walk, re.M))
                        if (map_id, key) in before)
        assert not missed, f"doors read no record in a map whose save has one: {missed}"

        # the save the bed wrote keeps what the made one held
        after = doors(read_save(live, "ZombiU_data_0", 2))
        changed = {f"{key:08X}@{map_id}": (before[(map_id, key)], after.get((map_id, key)))
                   for (map_id, key) in before if after.get((map_id, key)) != before[(map_id, key)]}
        assert not changed, f"the bed's save changed door records ({{key@map: (made, written)}}): {changed}"
        print("ok  window-style loads of the Revisit Nursery (sliced commit, frames between): every door read its "
              "record before anything saved one, none came up in its default state, and the bed's save holds the "
              f"{len(before)} records it was made with")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
