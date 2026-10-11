#!/usr/bin/env python3
"""Check that representative shipped SCR worlds keep dispatching for 30 seconds.

These are startup checks; mission transitions still need scripted, end-to-end
cases. Save files and captured logs stay outside the repository.
"""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
CASES = (
    ("M04M05_FrontGatestoFrontGatesSASshelter", "Start_Thunder", "Exec_PlaySnd"),
    ("M06_BunkerHUBtoBunkerLabo", "BackWithoutBook", "Test_MissionObjectiveIsActive"),
    ("M08_RavensFlatSASStoRavensFlat", "activate_elevator", None),
    ("M10_TowerBeachtoTowerSAS1", "Sondra_Dial_BlackLightRoom", "Test_ObjectInBlueLightRange"),
    ("M12_NurserySASStoNursery", "Active_Jamming_B2", "Test_JammerDeathIsFinsihed"),
    ("M15_PalacetoPalaceSAS1", "Activation_Jammer", "Test_SpawnerTemplateStatusGet"),
    ("M17_TowerBeachtoTowerSAS1", "CINE_EvacFinal", "Exec_GetPlayerObject"),
)


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="zd-scr-worlds-") as saves:
        for world, rule, native in CASES:
            result = subprocess.run(
                [str(PLAYER), str(DATA), "--wog", world, "--input", "1800 .", "--every", "1800"],
                cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace",
                env={**os.environ, "ZD_SAVE_DIR": str(Path(saves) / world), "ZD_SCR_TRACE": "1"},
                check=False,
            )
            if result.returncode or "stopped at word" in result.stderr:
                raise AssertionError(f"{world}: exit {result.returncode}; {result.stderr[-800:]}")
            if f"rule {rule} flags" not in result.stderr:
                raise AssertionError(f"{world}: {rule} did not enter the SCR scheduler")
            if native and f" {native}" not in result.stderr:
                raise AssertionError(f"{world}: {native} did not dispatch")
            missing = next((line for line in result.stderr.splitlines()
                            if "SCR AI " in line and line.endswith(" -> -1")), None)
            if missing:
                raise AssertionError(f"{world}: unresolved native: {missing}")
            print(f"{world}: {rule}" + (f", {native}" if native else ""))


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
