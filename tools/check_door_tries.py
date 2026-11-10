#!/usr/bin/env python3
"""A door that cannot be opened is still tried: its prompt, and the message of a failed try.

Every DoorBlocker (a door's lock) is updated and enabled by the door whatever its type (0x1016C0C0, 0x1016E060),
so a lock the player cannot satisfy still offers its prompt, and the use (0x1016D960) ends with the lock's
m_Text_FailUnlock for 1.5 s and the door's sound 10 (Handle_Shake) (0x1016CC78). Card locks (type 8) and DRC hacks
(type 10) were left out of those updates: their doors could not be selected at all.

Walks one door of each kind that cannot be opened without the right tool, with isolated saves and configuration.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS

# name, world, where the player stands (facing the door from 1.95 m, 'x,y,z,yaw'), lock type, prompt, message
DOORS = [
    # the Prepper's door in M02's supermarket: a DRC hack (type 10), "Scan for remote hack."
    ("hack door", "M02_SupermarketEXTtoSupermarketSAS1", "-131.0,62.3,-4.2,90", "GPE_Door_PrepperDoor($EFD).obj", 10,
     "OPEN", "Scan for remote hack."),
    # the Safe House's card locks (type 8): two grid doors and two wooden ones
    ("grid card lock", "M01M02_SafeHouseRoomSASS", "-79.6,6.97,57.98,90", "GPE_Door_MetalGridCardLock($DAD).obj", 8,
     "USE KEYCARD", "Keycard Required"),
    ("wooden card lock", "M01M02_SafeHouseRoomSASS", "11.5,-9.43,55.48,90", "GPE_Door_WoodCardLocker.obj", 8,
     "USE KEYCARD", "Keycard Required"),
    # the nursery's hack door answers with the generic "Locked Door" (47, a message), the bunker's like M02's
    ("nursery hack door", "M12_NurserytoNurserySAS1", "-160.37,227.77,-4.35,270", "GPE_Door_PrepperDoor.obj", 10,
     "OPEN", "Locked Door"),
    ("bunker hack door", "M05_BunkerHUBtoBunkerLabo", "-25.58,-40.1,6.22,0", "GPE_Door_PrepperDoor.obj", 10,
     "OPEN", "Scan for remote hack."),
    ("palace card lock", "M06_PalacetoPalaceSAS1", "-289.73,106.78,9.5,90", "GPE_Door_MetalPalaceCardLock.obj", 8,
     "USE KEYCARD", "Keycard Required"),
    # the Safe House's key card reader (type 7)
    ("key card reader", "M01M02_SafeHouseRoomSASS", "-36.95,-15.2,60.94,0", "GPE_Door_WoodCardLocker($DAD).obj", 7,
     "USE KEYCARD", "Keycard Required"),
]


def run(world, teleport, name, folder):
    args = ["--wog", world, "--teleport", "0.5," + teleport, "--input", "60 .;6 E;180 .", "--interact", "--hud",
            "--doors", "--sound", "--every", "6000"]
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="replace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-1500:]
    return result.stdout


def main():
    with tempfile.TemporaryDirectory(prefix="zd-door-tries-") as scratch:
        for label, world, teleport, door, lock, prompt, message in DOORS:
            log = run(world, teleport, door, Path(scratch) / label.replace(" ", "_"))
            lock_line = re.search(r"door lock " + re.escape(door) + r" 0 type (\d+) active 1 on 1 offered 1 enabled (\d)", log)
            assert lock_line, f"{label}: the door's lock isn't listed active and on"
            assert int(lock_line[1]) == lock, f"{label}: lock type {lock_line[1]}, expected {lock}"
            assert lock_line[2] == "1", f"{label}: its callback is not enabled (the door cannot be tried)"
            shown = re.search(r'^\s*(\d+)\s+[\d.]+ hud \d displayActiveTextEvent\("1", "0", "' + re.escape(prompt) + '"', log, re.M)
            assert shown, f"{label}: no '{prompt}' prompt"
            fail = re.search(r'^\s*(\d+)\s+[\d.]+ hud \d displayActiveText2Event\("1", "' + re.escape(message) + '"', log, re.M)
            assert fail, f"{label}: no '{message}' after E"
            assert int(fail[1]) > int(shown[1])
            gone = re.search(r'^\s*(\d+)\s+[\d.]+ hud \d displayActiveText2Event\("0", ""', log[fail.end():], re.M)
            assert gone and 80 <= int(gone[1]) - int(fail[1]) <= 100, f"{label}: the message did not last 1.5 s"
            shake = re.search(r"^\s*(\d+)\s+[\d.]+ sound \S*Handle_Shake\.set", log, re.M)
            assert shake and abs(int(shake[1]) - int(fail[1])) <= 1, f"{label}: no rattle with the message"
            # the door stays shut
            assert not re.search(r"door (state|moves) " + re.escape(door) + r" ", log), f"{label}: the door moved"
            print(f"ok  {label}: '{prompt}', E shows '{message}' for 1.5 s with Handle_Shake, the door stays closed")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
