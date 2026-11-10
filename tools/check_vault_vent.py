#!/usr/bin/env python3
"""The lockpick tests: Test_EnterDoorPicking and Test_LockPickUnlockLevel (docs/gpe/doors.md 11.6,
docs/gameplay/flow/scripts.md 2).

M15's bunker vault door (PFB_GPE_Door_MetalBunkerVault001, camera LD_CAM_Lockpick_Vent) is a lockpick lock. While
objective 15.6 is active, SEQSAV_M15's sequence 5 ('ZombieINcanalWhenPicking') applies SPW_ZombieBooCanalisation, a
crawler in the vent behind the player, the frame after the lockpick opens (the DRC manager's 0x80000 event: the
test reads nothing else; the vault door m_door the data names isn't read). Run headless:
  - the pick starts: the event lasts one frame, the sequence completes, the crawler spawns in the vent and hunts;
  - cancelling the pick at once still spawns it (the test is on entering);
  - without the objective nothing spawns;
  - M11's gas station door (SEQ_SPW_Zombie_Porte's Test_LockPickUnlockLevel, level 0 with a door) stays false: the
    lockpick application's level (+0x234) and door (+0x298) are never set, so its sequence never completes.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import math
import re
import tempfile

from check_saves import run

VAULT = ["--wog", "M15_BunkerHUBtoBunkerRQ", "--start", "-2.9,70.3,-5.95,90", "--give-item", "504,1", "--doors",
         "--drc", "--interact", "--seq", "--zombies", "--every", "30"]
OBJECTIVE_6 = ["--mission", "activate,15,6,0"]
CRAWLER = "SPW_ZombieBooCanalisation.obj"
PICK_EVENT = re.compile(r"^\s*(\d+) +[\d.]+ drc ready 1 current 17 .* events (\w+) ", re.M)
CRAWLER_ROW = re.compile(r"^\s*(\d+) +[\d.]+ zombie " + CRAWLER + r" st (\d) at ([-\d.]+),([-\d.]+),([-\d.]+) ", re.M)
BRAIN_ROW = re.compile(r"^\s*(\d+) +[\d.]+ brain " + CRAWLER + r" .* tgt (\S+) ", re.M)
PLAYER_ROW = re.compile(r"^\s*(\d+) +[\d.]+ +\d+ +\d+ +[-\d.]+ +([-\d.]+) +([-\d.]+) +([-\d.]+) ", re.M)
CRAWLER_FAMILY = 19


def pick_frames(out):
    """The first frame the lockpick shows the manager's entered event, and every frame it does."""
    frames = [int(f) for f, events in PICK_EVENT.findall(out) if events == "80000"]
    return frames


def sequence_frame(out):
    found = re.search(r"^\s*(\d+) seq SEQSAV_M15\.obj 5 complete", out, re.M)
    return int(found[1]) if found else None


def pick(folder):
    out = run(folder, *VAULT, *OBJECTIVE_6, "--input", "120 .;6 E;240 .")
    entered = pick_frames(out)
    assert len(entered) == 1, f"the entered event should last one frame: {entered}"
    start = entered[0]
    done = sequence_frame(out)
    assert done is not None and start <= done <= start + 2, (start, done)
    applied = re.search(r"^\s*(\d+) +[\d.]+ spawner " + CRAWLER + " applies 1", out, re.M)
    assert applied and done <= int(applied[1]) <= done + 1, "the spawner is applied by the sequence, not before"
    rows = [(int(f), int(s), float(x), float(y), float(z)) for f, s, x, y, z in CRAWLER_ROW.findall(out)]
    assert rows and rows[0][0] <= start + 4 and rows[0][1] == 0, rows[:2]
    assert f"family {CRAWLER_FAMILY} " in out.split(CRAWLER + " status")[1].split("\n")[0]
    player = [(float(x), float(y), float(z)) for f, x, y, z in PLAYER_ROW.findall(out) if int(f) == 240][0]
    spawn = rows[0][2:]
    distance = math.hypot(spawn[0] - player[0], spawn[1] - player[1])
    assert distance < 8.0 and spawn[1] < player[1] - 3.0, (spawn, player)  # behind him: he faces +y at the door
    hunting = [t for f, t in BRAIN_ROW.findall(out) if int(f) >= start + 60]
    assert hunting and set(hunting) == {"PC_Actor.obj"}, hunting
    print(f"ok  vault vent: the lockpick opens at frame {start}, SEQSAV_M15 sequence 5 completes at {done}, "
          f"the crawler spawns {distance:.1f} m behind the player (z {spawn[2]:.1f}, the vent) and hunts him")


def cancelled(folder):
    out = run(folder, *VAULT, *OBJECTIVE_6, "--input", "120 .;6 E;3 .;6 Q;120 .")
    assert re.search(CRAWLER + r" applies 1", out) and sequence_frame(out) is not None
    print("ok  vault vent: cancelling the pick at once still spawns the crawler (the test is the pick's start)")


def without_the_objective(folder):
    out = run(folder, *VAULT, "--input", "120 .;6 E;240 .")
    assert len(pick_frames(out)) == 1
    assert sequence_frame(out) is None and not re.search(CRAWLER + r" applies 1", out)
    assert not CRAWLER_ROW.findall(out)
    print("ok  vault vent: without objective 15.6 the pick starts and nothing spawns")


def gas_station(folder):
    out = run(folder, "--wog", "M11_GasStationtoGasStationSAS1", "--start", "-158.3,78.4,-1.85,90", "--give-item",
              "504,1", "--input", "120 .;6 E;200 .", "--drc", "--interact", "--seq", "--every", "60")
    assert len(pick_frames(out)) == 1, "the door's pick didn't start"
    assert not re.search(r"seq SEQ_SPW_Zombie_Porte\.obj", out), "Test_LockPickUnlockLevel passed"
    print("ok  gas station: the lockpick starts but Test_LockPickUnlockLevel (level 0, door named) stays false")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-vault-vent-") as scratch:
        root = Path(scratch)
        pick(root / "pick")
        cancelled(root / "cancel")
        without_the_objective(root / "none")
        gas_station(root / "gas")


if __name__ == "__main__":
    main()
