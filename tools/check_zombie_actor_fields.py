#!/usr/bin/env python3
"""rabbids::BunnyActor's field map (docs/gameplay/zombie_actor_fields.md): what the sweep of its unnamed offsets added.

  reset      the actor's reset (0x1009B940, vt+0x10) clears the special types' flags the take set
             (0xD24..0xD27, 0xCD8, 0xCEC / 0xCED, 0x4F8, 0xD2E, 0xE40, 0xEA8, 0xD7C): `--zreset S` resets the nearest
             zombie at second S and prints its flags before and after. The DLL runs the reset when an object is made
             (before the spawner's take) and when a world is reinitialised, so no ordinary run shows it: this is the
             direct check.
  corpse     vt+0xBC (0x10097D80): a zombie with no health whose death clock counts is taken out of the enemy
             manager and destroyed when its object stops applying. The stuck zombie under the supermarket's
             shutter (Spawn_Mission_02UnderRideau) is killed at 10 s and its object stops applying a frame later:
             its spawner (CB_SpawnedObjDestroyed) goes to status 2 within a few frames; it never did before.
  loot       the take's hanged-body and offset blocks (0x100994A0): the supermarket's hanged corpse has its loot
             callbacks' saved actions at the water search's 0x1000027 / 0x1000028 until the head is cut (then
             0x1000008 / 0x1000009), and the Bunker's SPW_ZombieDeadScreen zombies carry m_Offset (1.25 up) as the
             callbacks' m_PositionGlobal (`--loot-callbacks`).
  (the infected former survivor's data phase and its name tag: tools/check_infected_survivor.py)
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import sys
import tempfile

from check_saves import run

# The hanged corpse's look and the arms' idle fidgets draw from the gamecode's random table (check_hanged_loot.py)
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

# (name, ZOMBI arguments, the flag that is set before the reset and clear after)
RESETS = [
    ("explosive", ["--wog", "M10_TowerBeachtoTowerSAS1", "--start", "-206,-108,-20.3,90", "--zapply", "LD_SPW_Beach_00",
                   "--zreset", "1", "--input", "90 ."], "explosive"),
    ("super", ["--wog", "M01M02_SafeHouseRoomSASS", "--start", "-9,46.3,50.4,180", "--zapply", "SUPER_ZOMBIE",
               "--zreset", "1", "--input", "90 ."], "super"),
    ("screamer", ["--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--start", "-19.5,90.0,0.05,90",
                  "--zapply", "Spawn_Mission2_SuperScream", "--zreset", "1", "--input", "90 ."], "screamer"),
    ("armoured", ["--wog", "M06_PalacetoPalaceSAS1", "--start", "-307.85,78.5,6.0,270", "--zreset", "1",
                  "--input", "90 ."], "armour"),
    ("spitter", ["--wog", "M06_PalacetoPalaceSAS1", "--start", "-307.6,49.5,6.0,270", "--zreset", "1",
                 "--input", "90 ."], "spitter"),
]


def check_reset(folder):
    for name, args, flag in RESETS:
        log = run(folder / ("reset-" + name), *args)
        row = re.search(r"^\s*\d+\s+[\d.]+ zreset before: (.*) \| after: (.*)$", log, re.M)
        assert row, f"{name}: no zreset row"
        before = dict(re.findall(r"(\w+) (\S+)", row[1]))
        after = dict(re.findall(r"(\w+) (\S+)", row[2]))
        assert before[flag] not in ("0", "0.00"), f"{name}: {flag} not set before the reset: {row[1]}"
        assert after[flag] in ("0", "0.00"), f"{name}: the reset left {flag} set: {row[2]}"
        # Whatever else the take set is cleared too: the special flags the take gives are all off after
        for key in ("explosive", "spitter", "super", "evolved", "screamer", "armour", "doctor", "hit", "loop"):
            assert after[key] == "0", f"{name}: the reset left {key} set: {row[2]}"
        assert float(after["rage"]) == 0.0, f"{name}: rage stayed {after['rage']}"
        print(f"ok  reset of the {name} zombie: {flag} {before[flag]} -> {after[flag]}, every special flag and the rage cleared")


def check_corpse(folder):
    args = ["--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "202.0,183.0,2.2,194",
            "--input", "120 .;150 W;90 .;200 S;160 .", "--every", "60", "--zapply", "Spawn_Mission_02UnderRideau",
            "--zombie", "UnderRideau", "--zpaf", "0x100,77,1,0,5.0,1,1", "--zpaf", "0x100,400,1,0,10.0,1,1",
            "--melee", "--sound"]
    log = run(folder / "corpse", *args)
    dead = re.search(r"^\s*(\d+)\s+[\d.]+ zombie Spawn_Mission_02UnderRideau\.obj hits \d+ last dmg 400\.0000 .* hp 0\.000/", log, re.M)
    assert dead, "the stuck zombie was never killed"
    killed = int(dead[1])
    status = [(int(f), int(s)) for f, s in
              re.findall(r"^\s*(\d+)\s+[\d.]+ spawner Spawn_Mission_02UnderRideau\.obj status (\d+) ", log, re.M)]
    assert status and all(s != 2 for f, s in status if f <= killed), f"the spawned zombie was destroyed before the kill: {status}"
    gone = [f for f, s in status if s == 2]
    assert gone, f"the dead zombie was never destroyed: {status[-3:]}"
    assert killed < gone[0] <= killed + 10, f"destroyed at frame {gone[0]}, killed at {killed}"
    print(f"ok  a zombie killed when its object stops applying is destroyed: killed at frame {killed}, "
          f"its spawner's status 2 at {gone[0]}")


def lootcb(log):
    """[(frame, name, enter saved, enter point, exit saved, exit point)] of the `lootcb` rows."""
    return [(int(f), n, int(es, 16), tuple(map(float, ep.split(","))), int(xs, 16), tuple(map(float, xp.split(","))))
            for f, n, es, ep, xs, xp in
            re.findall(r"^\s*(\d+)\s+[\d.]+ lootcb (\S+) enter saved (0x\w+) point (\S+) exit saved (0x\w+) point (\S+)$",
                       log, re.M)]


def check_loot(folder):
    # The supermarket's hanged corpse (check_hanged_loot.py's setup), head cut at 6 s
    log = run(folder / "hanged", "--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "186.5,193.6,2.2,0",
              "--local-second", "0", "--zapply", "Spawn_Mission_Hanged", "--opaf", "Chav_Third_Z_F_Reg.obj,0x100032,1000,2,6.0,6",
              "--loot-callbacks", "Zombie_Actor", "--input", "500 .")
    rows = lootcb(log)
    hung = [r for r in rows if r[2] == 0x1000027 and r[4] == 0x1000028]
    assert hung, f"the hanged corpse's loot callbacks never took the water search's actions: {rows[:3]}"
    cut = [r for r in rows if r[2] == 0x1000008 and r[4] == 0x1000009 and r[0] > hung[0][0]]
    assert cut, "the head's cut did not give the ordinary actions (0x1000008 / 0x1000009) back"
    print(f"ok  the hanged corpse's loot callbacks hold 0x1000027 / 0x1000028 from the take (frame {hung[0][0]}) and "
          f"0x1000008 / 0x1000009 after the head's cut (frame {cut[0][0]})")
    # The Bunker's dead-screen zombies: m_Offset (0, 0, 1.25) in both callbacks' m_PositionGlobal
    log = run(folder / "deadscreen", "--wog", "M05_BunkerHUBtoBunkerRQ", "--zapply", "SPW_ZombieDeadScreen", "--zombies",
              "--loot-callbacks", "Zombie_Actor", "--input", "5 .")
    offset = [r for r in lootcb(log) if r[3] == (0.0, 0.0, 1.25) and r[5] == (0.0, 0.0, 1.25)]
    assert offset, "no loot callback took the dead-screen spawner's m_Offset"
    print(f"ok  SPW_ZombieDeadScreen's m_Offset (0, 0, 1.25) is in both loot callbacks' m_PositionGlobal "
          f"({len({r[1:2] + (r[0],) for r in offset})} row(s), first at frame {offset[0][0]}), where an ordinary zombie's is not")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-actor-fields-") as temporary:
        folder = Path(temporary)
        check_reset(folder)
        check_corpse(folder)
        check_loot(folder)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
