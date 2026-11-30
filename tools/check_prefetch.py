#!/usr/bin/env python3
"""The loader's prefetch of the later slots (docs/gameplay/flow/streaming.md 3.1, OT-0061, marker sweep M033).

While the loader is idle the exe reads the groups the loaded state names at slots 1 and above, in slot order, and
loads their worlds on its loader thread (0x613C00, 0x63B230), so that the load that asks for them finds them loaded;
a request ends the walk. The window's loader (asynchronous loads) does the same; the headless mode's synchronous
loads do not (nothing there to wait for, and every baseline stays as it was).

  plan        `zd_dump --check-prefetch`: the groups of a state's tree sorted by slot, the walk with every unit done at
              once, the walk cut by a request and taken up again (the expectations are the tool's own; its printed walk
              is the regression case `prefetch_plan`)
  first visit the Palace kitchen's back door (M06_PalacetoPalaceSAS1: the storage room, one group at slot 1, five
              worlds) opened after the loader sat idle (the whole walk done) and after 15 frames (the walk cut by the
              request: each unit takes two frames at least, the walk eleven units): the room loads either way, the walk holds what it had loaded and carries the group in
              flight; with ZD_PREFETCH=0 nothing is prefetched. The three worker times are printed (the time of the
              room's first visit is the stopwatch; it is not asserted)

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

DUMP = Path(os.environ.get("ZD_DUMP", ROOT / "engine/build/zd_dump"))
STATES = ["M01M02_SafeHouseRoomSASS", "M02_SupermarketSAS1", "M06_PalacetoPalaceSAS1"]
ROOM = "MBukPaPa_TopoSASS"
SUBWAY_WORLDS = 5


def plan():
    result = subprocess.run([str(DUMP), str(DATA), "--check-prefetch", *STATES], cwd=ROOT, text=True,
                            errors="backslashreplace", capture_output=True)
    assert result.returncode == 0 and "FAIL" not in result.stdout, result.stdout[-2000:] + result.stderr[-1000:]
    groups = re.findall(r"^(\w+): (\d+) groups in the set, (\d+) at slot 0", result.stdout, re.M)
    assert [g[0] for g in groups] == STATES, groups
    print("ok  plan: " + ", ".join(f"{name} has {int(n) - int(zero)} later groups" for name, n, zero in groups) +
          "; each world of them is loaded once and initialised, in the set's order, also across a request")


def room(folder, prefetch, idle_frames):
    """The Palace kitchen's back door, E after `idle_frames` of nothing, with the loader's prefetch on or off."""
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config"),
           "ZD_ASYNC_LOADING": "1", "ZD_LOAD_PROFILE": "1", "ZD_PREFETCH": "1" if prefetch else "0"}
    result = subprocess.run([*HEADLESS, str(DATA), "--wog", "M06_PalacetoPalaceSAS1", "--start", "-238.97,105.5,3.0,90",
                             "--input", f"{idle_frames} .;2 E;6000 .", "--flow"],
                            cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def first_visit(folder):
    quiet = {}
    rooms = set()
    for name, prefetch, frames in (("off", False, 3000), ("idle", True, 3000), ("cut", True, 15)):
        out, err = room(folder / name, prefetch, frames)
        # the state the back door streamed in is the last one the loading manager took as loaded
        loaded = re.findall(r"loading (\S+) loaded", out)
        assert loaded, f"{name}: the room did not load"
        room_state = loaded[-1]
        workers = re.findall(r"(\S+): worker scene\+collision ([\d.]+) ms", err)
        worker = next((w for w in workers if w[0] == room_state), None)
        assert worker, f"{name}: no worker line"
        units = re.findall(r"prefetch (group|load|init) (\S+)", err)
        requests = re.findall(r"prefetch request for (\S+): (\d+) worlds held, (\d+) groups cached, (\d+) carried", err)
        request = next((r for r in requests if r[0] == room_state), None)
        quiet[name] = (float(worker[1]), units, request)
        rooms.add(room_state)

    assert len(rooms) == 1, f"the three runs streamed in different states: {rooms}"
    off_ms, off_units, off_request = quiet["off"]
    assert not off_units and off_request is None, "ZD_PREFETCH=0 must not prefetch"

    idle_ms, idle_units, idle_request = quiet["idle"]
    room_units = [u for u in idle_units if u[1].startswith(ROOM)]
    assert len([u for u in room_units if u[0] == "init"]) == SUBWAY_WORLDS, idle_units
    assert idle_request and int(idle_request[1]) == SUBWAY_WORLDS and int(idle_request[3]) == 0, \
        "the whole walk should be held when the request comes"

    cut_ms, cut_units, cut_request = quiet["cut"]
    assert cut_request, "the cut run's request line is missing"
    held, carried = int(cut_request[1]), int(cut_request[3])
    assert held < SUBWAY_WORLDS and carried == 1, (held, carried)

    print(f"ok  first visit: the Palace's storage room loads with the prefetch off, after the whole walk "
          f"({SUBWAY_WORLDS} worlds held) and with the walk cut by the request (fewer held, the group in flight carried)")
    print(f"    stopwatch (worker scene+collision, not asserted): prefetch off {off_ms:.0f} ms, "
          f"walk done {idle_ms:.0f} ms, walk cut {cut_ms:.0f} ms")


def main():
    plan()
    with tempfile.TemporaryDirectory(prefix="zd-prefetch-") as tmp:
        first_visit(Path(tmp))


if __name__ == "__main__":
    try:
        main()
    except AssertionError as e:
        print("FAIL", e)
        sys.exit(1)
