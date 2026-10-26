#!/usr/bin/env python3
"""Focused Nursery sector and Jammer-light checks using the shipped world state."""

import os
import re
import subprocess


def player(*args: str) -> str:
    proc = subprocess.run(
        [os.environ["ZD_ZOMBI"], "--headless", os.environ["ZD_DATA"],
         "--wog", "M12_NurserySAS1toNursery", *args],
        text=True, errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True,
    )
    return proc.stdout


ground = player(
    "--start", "40.767,198.213,-12.098,7.2", "--input", "60 .;2 E;180 .",
    "--every", "10", "--interact", "--zombie", "Nursery_F1_0",
)
assert 'interact prompt "CROSS OVER"' in ground
assert re.search(r"\s+100\s+1\.667\s+8\s", ground), "vault did not reach its middle"
assert "spawner SPW_Zombie_Nursery_F1_0.obj status" not in ground, "upstairs sleeper applied downstairs"
print("Nursery start-room vault: upstairs sleeper remains outside active apply sectors")

upstairs = player(
    "--start", "38.841,201.897,-8.065,0", "--input", "120 .",
    "--every", "60", "--zombie", "Nursery_F1_0",
)
assert "spawner SPW_Zombie_Nursery_F1_0.obj status 0" in upstairs
print("Nursery upstairs: sleeper applies when its sector is raised")

already_spawned = player(
    "--start", "28.5,195,-7.9,0",
    "--teleport", "0.5,40.767,198.213,-12.098,7.2",
    "--input", "60 .;2 E;180 .", "--every", "30", "--interact",
    "--zombie", "Nursery_F1_0",
)
assert "spawner SPW_Zombie_Nursery_F1_0.obj status 0" in already_spawned
assert 'interact prompt "CROSS OVER"' in already_spawned
states = re.findall(r"brain SPW_Zombie_Nursery_F1_0\.obj st (0x[0-9A-F]+)", already_spawned)
assert states and set(states) == {"0xA"}, f"upstairs zombie woke after the downstairs vault: {states}"
print("Nursery start-room vault: an already spawned upstairs sleeper stays asleep")

key = "light 0804AA58 LGT_Omni_B2_Flick.obj multiplier 1.000 at 34.044,178.514,-18.768"
unlit = player(
    "--start", "38.714,178.232,-20.097,176", "--input", "120 .",
    "--every", "60", "--lights",
)
assert key not in unlit, "Jammer door light was live before the script revealed it"
print("Nursery before Jammer death: hidden door omni is not registered")

light = player(
    "--start", "38.714,178.232,-20.097,176",
    "--zplace", "Nurse,38.714,177.2,-20.097,0", "--zapply", "Nurse",
    "--zpaf", "0x100032,10000,6,6,3,0.1,1", "--input", "1200 .",
    "--every", "60", "--lights", "--zombie", "Nurse",
)
assert "zombie SPW_Zombie_Nurse.obj hits 1 last dmg 10000.0000" in light
assert key in light, "script-revealed light absent or at the wrong transform"
print("Nursery Jammer death: door omni registers at its shipped position and full multiplier")
