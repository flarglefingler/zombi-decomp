#!/usr/bin/env python3
"""Exercise the shipped Front Gates SCR graph with and without its trigger zone.

The summary deliberately reads the script's rule transitions and the sound log,
not a hand-authored thunder clock.  No game audio is copied into the repository.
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
WOG = "M04M05_FrontGatestoFrontGatesSASshelter"
THUNDER = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (Amb_Sfx_Thunder_[^ ]+\.set)", re.M)


def run(start: str, zone: bool, saves: str, teleports: tuple[str, ...] = (),
        frames: int = 900, buses: bool = False, trace: bool = True,
        heavy_rain: bool = False) -> tuple[str, str]:
    args = [*HEADLESS, str(DATA), "--wog", WOG, "--start", start,
            "--input", f"{frames} .", "--every", "600" if buses else "900", "--sound"]
    if buses:
        args.append("--sound-buses")
    if heavy_rain:
        args += ["--weather-set", "2,1", "--sound-probe",
                 "PC_Fs_Male_Walk_L_Concrete.set,-26.36,-10.98,2.28",
                 "--sound-probe-every", "600"]
    if zone:
        args += ["--obj-apply", "LD_ZDE_BeginThunder_Random,1,0"]
    for teleport in teleports:
        args += ["--teleport", teleport]
    env = {**os.environ, "ZD_SAVE_DIR": saves}
    if trace:
        env["ZD_SCR_TRACE"] = "1"
    else:
        env.pop("ZD_SCR_TRACE", None)
    result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True, env=env)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exited {result.returncode}: {result.stderr[-1200:]}")
    if "SCR " in result.stderr and "stopped at word" in result.stderr:
        raise AssertionError("an SCR instance stopped: " +
                             next(line for line in result.stderr.splitlines() if "stopped at word" in line))
    return result.stdout, result.stderr


def main() -> None:
    with tempfile.TemporaryDirectory(prefix="zd-scr-save-") as saves:
        # Both positions are in the actual Front Gates WOG.  The zone's shipped
        # transform is (-26.3666,-10.9787,2.2789); the second position is outside.
        inside, inside_rules = run("-26.36,-10.98,2.28,0", True, saves)
        outside, outside_rules = run("10,20,0,0", False, saves)
        # The compiled Start_Thunder rule becomes a one-shot after its first
        # true zone test. A later move out and back must not reset that rule.
        reentry, reentry_rules = run("-26.36,-10.98,2.28,0", True, saves,
                                     ("0,-26.36,-10.98,2.28,0", "4,10,20,0,0",
                                      "8,-26.36,-10.98,2.28,0"))
        long_sound, _ = run("-26.36,-10.98,2.28,0", True, saves,
                            frames=7800, buses=True, trace=False, heavy_rain=True)
    for rule in ("Start_Thunder", "Sun_Thunder", "Sun_Update", "Display_Lighting"):
        assert re.search(rf"SCR 5F10C6AF rule {rule} flags", inside_rules), rule
    # the engine's SCR AI trace: Test_ActorPivotInBV's zone (stock +0x28) and result
    assert re.search(r"Test_ActorPivotInBV zone 5F10BCE3 -> 1", inside_rules), "trigger zone was never entered"
    assert not re.search(r"Test_ActorPivotInBV zone 5F10BCE3 -> 1", outside_rules), "outside position entered trigger"
    with_zone = [(int(frame), name) for frame, name in THUNDER.findall(inside)]
    without_zone = [(int(frame), name) for frame, name in THUNDER.findall(outside)]
    # (The zone's body is carried by the first step and the test reads it from the frame after: 154, where the stand-in
    # that tested the object's matrix at once gave 153; docs/formats/census.md 4)
    assert with_zone and with_zone[0][0] == 154, f"triggered thunder timing: {with_zone}"
    assert any("Distant" in name for _, name in with_zone), f"triggered thunder sounds: {with_zone}"
    assert not any("Distant" in name for _, name in without_zone), f"distant thunder outside zone: {without_zone}"
    assert reentry.count("teleport ") == 3, "zone exit/re-entry teleports"
    assert reentry_rules.count("rule Start_Thunder flags 9 -> A") == 1, "one-shot thunder rule restarted"
    assert THUNDER.search(reentry), "zone-entry thunder absent"
    main_strikes = len(re.findall(r"sound Amb_Sfx_Thunder_Distant_Rd.set", long_sound))
    assert main_strikes >= 8, f"long Front Gates run had only {main_strikes} main thunder strikes"
    bus_rows = [tuple(map(int, m.groups())) for m in re.finditer(
        r"^\s*\d+\s+[\d.]+ sound buses zombie (-?\d+) zombie-fx (-?\d+) player-fx (-?\d+) voice (-?\d+)",
        long_sound, re.M)]
    assert len(bus_rows) == 13, f"missing long-run bus samples: {bus_rows}"
    assert all(z == zfx and -793 <= z <= -416 and p == -234 and v == -1334
               for z, zfx, p, v in bus_rows), f"thunder snapshots accumulated or changed other buses: {bus_rows}"
    assert sum(z == -416 for z, _, _, _ in bus_rows) >= 4, f"zombie bus never returned after thunder: {bus_rows}"
    assert len(re.findall(r"sound probe PC_Fs_Male_Walk_L_Concrete\.set .* -> [1-9]", long_sound)) >= 12, \
        "player foley probe was not admitted throughout the heavy rain"
    assert re.search(r"sound probe filter \d+: low-pass 20000 Hz", long_sound), \
        "player foley probe was filtered under heavy rain"
    print("SCR Front Gates: trigger entered; Start_Thunder -> Sun_Thunder -> Sun_Update and lightning rules ran")
    print("SCR Front Gates: zone thunder starts at frame 154 with distant/crack kits; outside has no distant kit")
    print("SCR Front Gates: exit/re-entry retains the one-shot Start_Thunder rule state")
    print("SCR Front Gates: under heavy rain, thunder ducking releases and a player-foley probe stays admitted")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
