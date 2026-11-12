#!/usr/bin/env python3
"""A zone-mode sound kit tests its activator's position, as the exe's 0x771630 gives it.

73 of the 74 shipped zone kits name the camera's micro (ID 100) as the activator. The Front Gates' SND_MC_Out_0
(the distant zombie screams, `Amb_Sfx_Zombie_Outdoor_DistantScream_Rd.set`, an endless random sequence) names an
object with the key 0 (0x846F50: the byte 2 is read as the object type, the key 0 resolves to no object): the
activator has no position, the zone test never holds (0x6E1770 case 1) and the kit never plays. The engine used to
take the camera for every activator, so the screams started in the zone and played on through the Front
Underground (ambient sounds heard in the sewers).
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI
SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))
STATE = "M04M05_FrontGatestoFrontUnderground"
SCREAM = "Amb_Sfx_Zombie_Outdoor_DistantScream_Rd.set"


def run(program, *args):
    with tempfile.TemporaryDirectory(prefix="zd-zone-activator-save-") as save_dir:
        env = {**os.environ, "ZD_SAVE_DIR": save_dir, "ZD_SND_LOG": "1"}
        p = subprocess.run([*program, str(DATA), *args], cwd=ROOT, env=env, text=True, capture_output=True)
    if p.returncode:
        raise AssertionError(f"{Path(program[0]).name} exited {p.returncode}: {p.stderr[-1200:]}")
    return p.stdout + p.stderr


def main():
    assert DATA.is_dir() and ZOMBI.is_file() and SOUND.is_file(), "provide ZD_DATA, ZD_ZOMBI and ZD_SOUND"

    # The data: every zone kit's activator
    listing = run([str(SOUND)], "--wog", STATE, "--list")
    activators = {}
    for line in listing.splitlines():
        m = re.match(r"emitter (\S+)\s.* zone (\d+) activator (micro|object) (\S+) ", line)
        if m:
            activators.setdefault(m[1], set()).add((m[3], m[4]))
    assert activators, "no zone-mode kit listed"
    odd = {name: a for name, a in activators.items() if a != {("micro", "100")}}
    assert odd == {"SND_MC_Out.obj": {("object", "00000000")}}, f"the zone kits' activators: {odd}"
    print(f"data: {len(activators)} zone kits in {STATE}, all micro 100 but SND_MC_Out.obj (an object, key 0)")

    # In the kit's own zone the screams never start, and nothing of the set is alive 20 s on
    scream = run(HEADLESS, "--wog", STATE, "--start", "-42.9,-26.9,0.1,0", "--input", "1200 .", "--every", "300",
                 "--sound-voices")
    assert "SND_MC_Out.obj applies" in scream, "the kit's object was never applied"
    assert "SND_MC_Out.obj plays" not in scream, "SND_MC_Out_0 played: its activator has no position"
    assert SCREAM not in scream, "the distant screams are alive"
    print("SND_MC_Out_0: applied at load, the zone entered, no scream")

    # The control: another zone kit (micro 100) plays in its zone
    control = run(HEADLESS, "--wog", STATE, "--start", "-72.1,-56.9,0.1,0", "--input", "300 .", "--every", "300",
                  "--sound-voices")
    assert "SND_ZDE_Amb_Sfx_Zmb_PresenceContainer.obj plays" in control, "the container presence kit did not play"
    print("control: SND_ZDE_Amb_Sfx_Zmb_PresenceContainer plays in its zone")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
