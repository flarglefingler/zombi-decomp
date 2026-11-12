#!/usr/bin/env python3
"""What still plays in the Brick Lane underground a while after the player leaves the street (headless).

`M08_SupermarketEXTtoSupermarketSAS3` keeps the street's sound world loaded (the state names every world of the
area in some slot, so a DynLoading commit drops none: 0x613670 collects the tree without looking at the slots,
0x610FD0 keeps what it names) while the player climbs down the ladder into the SAS3 airlock's sewer and metro. What
silences the street there is the kits' own conditions (Test_SNF_ActivatorInArea on SND_SNF_MBrkLnSM_TopoDAY) and the
global sound-field manager (the SAS field's areas, higher than the street's mesh, win and stand the street field
down), not an unload. The check puts the listener in the street and then, by a teleport, in the metro, and lists
every live SLib instance (`--sound-voices`): in the street the bed and the ambient kits play, fifteen seconds
into the metro none of the street's sets is alive any more, only the airlock's own.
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
STATE = "M08_SupermarketEXTtoSupermarketSAS3"
STREET = ("Amb_Bricklane_OpenStreet_Day_Lp.set", "Amb_Sfx_Animals_", "AMB_Sfx_Zmb_FarCity.set",
          "Amb_Sfx_WindTroughBush.set")
INSTANCE = re.compile(r"^\s*\d+\s+([\d.]+)\s+instance \d+ (.*) @ \S+ owner \S+$")


def run(*args):
    with tempfile.TemporaryDirectory(prefix="zd-underground-save-") as save_dir:
        env = {**os.environ, "ZD_SAVE_DIR": save_dir}
        p = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, capture_output=True)
    if p.returncode:
        raise AssertionError(f"ZOMBI exited {p.returncode}: {p.stderr[-1200:]}")
    return p.stdout


def alive(log, time):
    """The street's sets alive at the sample of that time (seconds), and the sample's instance count."""
    street, total = [], 0
    for line in log.splitlines():
        m = INSTANCE.match(line)
        if m and abs(float(m[1]) - time) < 0.01:
            total += 1
            street += [s for s in STREET if s in m[2]]
    return street, total


def main():
    assert DATA.is_dir() and ZOMBI.is_file(), "provide ZD_DATA and ZD_ZOMBI"
    log = run("--wog", STATE, "--start", "-32.8,124.8,-1.3,0", "--input", "1800 .", "--every", "60", "--sound-voices",
              "--teleport", "10,-31.0,136.0,-7.4,0")
    street, total = alive(log, 9.0)
    assert any("Bricklane_OpenStreet" in s for s in street) and len(street) >= 2, f"the street is silent at 9 s: {street}"
    print(f"street at 9 s: {len(street)} street sets alive among {total} instances")
    gone, total = alive(log, 25.0)
    assert not gone, f"street sets still alive in the metro 15 s after the teleport: {gone}"
    assert total > 0, "nothing plays in the metro: the airlock's own sounds are missing"
    print(f"metro at 25 s: no street set alive, {total} instances (the airlock's own)")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
