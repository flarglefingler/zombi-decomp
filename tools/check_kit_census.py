#!/usr/bin/env python3
"""The kit worlds' objects and what the data names (open-traces OT-0046, OT-0048, OT-0170; marker-sweep M030).

The exe loads every object of MAP_kit's worlds at the boot (0x45B830 -> 0x610FA0) and keeps them: the kit's managers, its
applications, the templates the gamecode copies. This host takes in what the data uses by name or key (PlayerSessionKits.cpp),
places two kit worlds' objects as the scene's (`_kit_VFX_camera_rain`, `_kit_VFX_objects`) and finds the others by key when the
gamecode asks. `tools/data_census.py kit` counts the kit worlds' objects and the ones that the ai::Trigger structs of every AI
instance (m_obj and the parameters' keys) and the SCR files' references name: those are the lookups that need a LIVE kit
object (a trigger's object and parameters, OBJ_IsLoaded, an SCR word: wor::Objects::levelObject, which leaves the models out).
The numbers are fixed by the shipped data; this runs the census and checks them, so a change in what the host takes in
by name can be compared with the 27 objects of the list printed below."""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
DATA = os.environ.get("ZD_DATA", "references/app_339230/depot_339231/Data")

EXPECTED = (
    "MAP_kit: 16 groups, 23 worlds (18 with objects), 563 objects",
    "triggers read: 7324, in 8034 AI instances",
    "kit objects named by a trigger or an SCR file: 27",
)


def main():
    result = subprocess.run([sys.executable, str(ROOT / "tools/data_census.py"), DATA, "kit"], text=True,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    for line in EXPECTED:
        assert line in result.stdout, f"missing: {line}\n{result.stdout[:2000]}"
    print(result.stdout, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
