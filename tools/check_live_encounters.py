#!/usr/bin/env python3
"""Replay the reported Palace, Front Gates, Ravens Flat and mouse sequences."""

import math
from pathlib import Path
import re
import tempfile

from check_grab_counter import expect_actions
from check_saves import run


def palace(folder):
    log = run(folder, "--wog", "M06_PalaceSAS1toPalace", "--start", "-321.543,-12.556,6,89.6",
              "--input", "30 .;2 E;180 W;640 .", "--zpaf", "0x100,1000,1,6,7.9,0,1",
              "--every", "15", "--zombie", "Chambre01", "--interact", "--anim", "--melee", "--music")
    assert 'prompt "CROUCH IN"' in log and "beh 0x52" in log
    after = expect_actions(log, 405, 406, 407)
    assert "anim act 408 " not in log and not re.search(r"melee hp .* dead 1 ", log)
    assert re.search(r"melee hp 100\.000/100.0 dead 0 .*beh \[3C 12\]", after)
    assert "zombie SPW_Zombie_Chambre01.obj st 1" in after
    assert "next 26 (Mus_Fear_Palace.set)" in log and "next 27 (Mus_Fear_Palace_Outro.set)" in after
    print("ok  Palace vent: grab, struggle and push-off; player survives; kill releases fear music")


def container(folder):
    log = run(folder, "--wog", "M04M05_FrontSwamptoFrontGates", "--start", "-27.807,-19.443,-0.119,6.4",
              "--input", "45 .;90 W;180 .", "--every", "15", "--placement", "Container_Door",
              "--sound-sources", "--zombies")
    rows = re.findall(r"placement Ld_Seq03_Container_DoorA_1\.obj .* sight ([-\d.]+),([-\d.]+)", log)
    assert rows, "missing placed door"
    initial, final = (math.atan2(float(y), float(x)) for x, y in (rows[0], rows[-1]))
    turn = math.degrees(math.remainder(final - initial, math.tau))
    assert 129.0 <= abs(turn) <= 134.0, turn
    assert "kit SND_Seq03_ZombieOpenDoor.obj MUS_Sfx_Stinger_Impact_Med_06.set" in log
    for spawner in ("Grab", "Grab_0", "Surprisex2"):
        assert f"spawner AI_SpawnT_Seq03_{spawner}.obj applies 1" in log
    print("ok  Front Gates container: stinger, authored door rotation and three spawner activations")


def ravens(folder):
    log = run(folder, "--wog", "M08_RavensFlatSASStoRavensFlat", "--start", "128.152,52.45,-9,90",
              "--teleport", "6,128.5,54.3,-9,210", "--teleport", "8.5,129.19,55.69,-9,270",
              "--input", "100 .;2 E;360 .;2 E;2060 .",
              "--every", "60", "--placement", "Asc", "--interact", "--seq", "--sound-sources")
    assert 'prompt "ACTIVATE" sel AI_Interaction_0.obj' in log
    assert 'prompt "ACTIVATE" sel AI_Interaction_ASCMotion.obj' in log
    for leaf in ("Left", "Right"):
        rows = re.findall(rf"placement CG_Door_Interieur_{leaf}_AscRight\.obj .* at ([-\d.]+),[-\d.]+,([-\d.]+)", log)
        assert any(abs(float(x) - 129.2698) > 0.5 and float(z) < 0 for x, z in rows)
        assert any(abs(float(x) - 129.2698) < 0.001 and float(z) == -9 for x, z in rows)
        assert any(abs(float(x) - 129.2698) < 0.001 and float(z) == 15 for x, z in rows)
        assert abs(float(rows[-1][0]) - 129.2698) > 0.5 and float(rows[-1][1]) == 15
    arrival = re.search(r"^\s*2220\s+37\.000\s+\d+\s+\d+\s+[\d.]+\s+[-\d.]+\s+[-\d.]+\s+([-\d.]+)\s", log, re.M)
    # Shaft zombies now navigate onto the car; their soft collision changes the
    # player's last millimetre of floor contact. Still require the upper floor.
    assert arrival and abs(float(arrival[1]) - 15) < 0.01
    assert "kit SND_GPE_Elevator_Lift.obj GPE_ElevatorB_Lp.set" in log
    assert "SEQ_Default_OpenDoors_ArriveeAsc.obj 0 complete" in log
    print("ok  Ravens Flat: both doors reclose, player rides up 24 m, arrival doors open")


def mouse(folder):
    log = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give-item", "520,1,30",
              "--give-item", "532,1,40", "--give-item", "101,20,50", "--every", "50",
              "--mouse", "--drc", "--inventory", "--flow", "--input",
              "200 .;1 Tab;100 pointer=0.431,0.522;10 LMB pointer=0.431,0.522;10 LMB pointer=0.530,0.608;"
              "1 unfocused LMB pointer=0.530,0.608;20 .;1 Esc;80 pointer=0.530,0.608 3,2;"
              "1 Tab;100 pointer=0.431,0.522;10 LMB pointer=0.431,0.522;10 LMB pointer=0.530,0.608;"
              "20 pointer=0.530,0.608")
    assert re.search(r"^\s*345\s+5\.750 mouse .* down 0 .* drag -1 ", log, re.M), "stale touch after pause"
    assert re.search(r"^\s*546\s+9\.100 inventory .* 5:503 ", log, re.M), "second drag did not move the flashlight"
    print("ok  Mouse: release during pause clears the touch and the next inventory drag succeeds")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-live-encounters-") as scratch:
        folder = Path(scratch)
        palace(folder / "palace")
        container(folder / "container")
        ravens(folder / "ravens")
        mouse(folder / "mouse")


if __name__ == "__main__":
    main()
