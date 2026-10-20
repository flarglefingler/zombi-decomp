#!/usr/bin/env python3
"""Aim during take-out: the shipped action 51 must blend out of its equip branch."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    cases = [
        ("pistol", [], "60 .;1 WheelDown;240 RMB", "WPN_HandGunBrowningMP_Entity.obj"),
        ("bat", [], "60 .;1 WheelDown;120 .;1 WheelUp;240 RMB", "WPN_BaseballBat_Entity.obj"),
        ("rifle", ["--give", "WPN_AK47_Entity"], "1 .;240 RMB", "WPN_AK47_Entity.obj"),
    ]
    for name, item, weapon in (
        ("grenade", 81, "WPN_GrenadeHand_Entity.obj"),
        ("molotov", 82, "WPN_MolotovHand_Entity.obj"),
        ("flare", 85, "WPN_FlareHand_Entity.obj"),
        ("mine", 303, "WPN_MineTrap_Entity.obj"),
    ):
        cases.append((name, ["--give-item", f"{item},1"], "60 .;1 WheelDown;240 RMB", weapon))

    with tempfile.TemporaryDirectory(prefix="zd-equip-aim-") as scratch:
        for name, extra, inputs, weapon in cases:
            out = run(Path(scratch) / name, "--wog", "M01M02_SafeHouseRoomSASS",
                      "--profile", "rebirth", *extra, "--input", inputs,
                      "--anim", "--melee", "--every", "10")
            weights = re.findall(r"tree A51\[[^,]+,[^,]+,([^/]+)/([^\]]+)\]", out)
            assert weights, f"{name}: take-out-to-aim action was not exercised"
            assert any(0 < float(a) < 1 and 0 < float(b) < 1
                       and abs(float(a) + float(b) - 1) < 0.00001 for a, b in weights), \
                f"{name}: missing equip/aim blend"
            rows = re.findall(r"melee .* aim (\d+) act (\d+) .*weapon (\S+)", out)
            assert rows[-1] == ("1", "42", weapon), f"{name}: failed to settle in held aim: {rows[-1]}"
            assert all(action != "51" for _, action, _ in rows[-5:]), f"{name}: equip animation restarted"
            print(f"ok  {name}: immediate aim blends action 51 and settles in held aim")


if __name__ == "__main__":
    main()
