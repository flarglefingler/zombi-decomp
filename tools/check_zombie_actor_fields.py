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
  phases     m_ScriptPhases (+0x5C4): the data's own list (Zombie_Actor.reflx: one phase, stance 0) is the actor's from
             its creation and only the spawner's take replaces it. The previous survivor's infected zombie takes
             no tuning, so it keeps it: its brain's phase counter is 1 once it has run (the scripted move,
             behaviour 0x23, at its first update), where the earlier port, which started the list empty, kept 0.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import shutil
import sys
import tempfile

from check_saves import run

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


def check_phases(folder):
    seed = folder / "infected"
    death = run(seed, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                "--paf", "0x1008001,1000,2", "--input", "500 .;2 Enter;75 .", "--every", "1000", "--flow")
    assert "recorded (infected)" in death, "the death did not leave an infected former survivor"
    back = folder / "back"
    shutil.copytree(seed, back)
    log = run(back, "--continue", "0", "--teleport", "21,-11,-12.9,60.92,270",
              "--input", "1260 .;1 . 0,270;90 .;3 E;160 .;300 .",
              "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,36",
              "--area-change", "M01M02_SafeHouseRoomSASS,1,41",
              "--bed-use", "WP_LD_Trigg_REST,46", "--flow", "--player-zombie", "--every", "3")
    rows = [(int(f), s, b, int(p)) for f, s, b, p in
            re.findall(r"^\s*(\d+)\s+[\d.]+ brain PlayerZombieSpawner\.obj st (0x\w+) beh (\S+) .* phase (\d+) ", log, re.M)]
    assert rows, "no brain rows of the former survivor's zombie"
    first = rows[0]
    assert first[1] == "0x12" and first[3] == 0, f"it did not start asleep in its sector: {first}"
    ran = next((r for r in rows if r[1] != "0x12"), None)
    assert ran, "the former survivor's zombie never became active"
    # Its first update: the data's own phase as the scripted move (0x23) with the counter on 1, not no phase at all
    assert ran[3] == 1 and ran[2].startswith("0x23"), f"first active row {ran}: the data's phase did not run"
    assert all(r[3] == 1 for r in rows if r[0] >= ran[0]), "the phase counter went back"
    print(f"ok  the infected former survivor runs the data's own phase (scripted move 0x23, phase 1) at frame "
          f"{ran[0]} before it engages")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-actor-fields-") as temporary:
        folder = Path(temporary)
        check_reset(folder)
        check_corpse(folder)
        check_phases(folder)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
