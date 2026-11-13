#!/usr/bin/env python3
"""The retail game's own developer features, behind environment variables (docs/debug_features.md).

Each feature is checked off (retail's behaviour: nothing changes) and on (ZD_DEBUG / its own variable):
 * the developer menus: F10 posts the game flow's event 0xE (state 0x16), the pause list, the Cheat page and its
   God Mode toggle are printed (--debug-text), F10 again leaves;
 * the cheats: ZD_CHEATS=god keeps a lethal paf from killing the player, =buddha leaves 1 hp, =ammo stops a
   fire-arm's reload and gives an unlimited reserve;
 * the map launcher: the top menu's MAP LAUNCHER row and its first levels, the chosen level state loaded;
 * the displays: ZD_DEBUG_DISPLAYS=enemycount prints the enemy manager's counts;
 * the exe's switches: ZD_EXE_FLAGS=/RagdollMaxCount:2.
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run

ENV = ("ZD_DEBUG", "ZD_DEBUG_MENU", "ZD_MAP_LAUNCHER", "ZD_CHEATS", "ZD_DEBUG_DISPLAYS", "ZD_REGION", "ZD_EXE_FLAGS")
WOG = "M01M02_SafeHouseRoomSASS"


def play(folder, env, *args):
    """A headless run with only the given developer variables set."""
    saved = {k: os.environ.pop(k, None) for k in ENV}
    os.environ.update(env)
    try:
        return run(folder, *args)
    finally:
        for k in env:
            os.environ.pop(k, None)
        os.environ.update({k: v for k, v in saved.items() if v is not None})


def texts(log):
    """(frame, text) of the printed debug lines."""
    return [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+) debug text [\d.]+,[\d.]+ [0-9A-F]{8} (.*)$", log, re.M)]


def check_menus(folder):
    script = ("120 .;1 F10;10 .;1 Down;5 .;1 Down;5 .;1 Down;5 .;1 Enter;10 .;1 Enter;10 .;1 F10;40 .")
    off = play(folder, {}, "--wog", WOG, "--profile", "rebirth", "--input", script, "--flow", "--debug-text")
    assert "event 0xe" not in off and not texts(off), "the developer menus act without ZD_DEBUG"
    on = play(folder, {"ZD_DEBUG": "menu"}, "--wog", WOG, "--profile", "rebirth", "--input", script, "--flow",
              "--debug-text")
    assert re.search(r"flow enter 0x16 \(event 0xe\)", on), "F10 doesn't enter the developer pause"
    lines = [t for _, t in texts(on)]
    for want in ("PAUSE", "Resume", "Options", "Debug", "Cheat", "Restart", "CHEAT", "God Mode", "Unlimited Ammo",
                 "Weapon XP Level", "inactive"):
        assert want in lines, f"the page doesn't print {want!r}"
    # the toggle: God Mode "Off" then "On" in the Cheat page's rows
    god = [i for i, t in enumerate(lines) if t == "God Mode"]
    values = [lines[i + 1] for i in god]
    assert values[0] == "Off" and "On" in values, f"God Mode's value never goes Off to On: {values[:6]}"
    assert re.search(r"flow exit 0x16 \(event 0x13\)", on), "F10 doesn't leave the developer pause"
    print("ok  the developer menus: F10 enters state 0x16, the pause list and the Cheat page print, God Mode toggles, F10 leaves")


def check_cheats(folder):
    base = ["--wog", WOG, "--profile", "rebirth", "--input", "300 .", "--paf", "0x1008001,1000,2", "--paf-count", "1",
            "--flow", "--every", "100"]
    off = play(folder, {}, *base)
    assert "flow enter 0x1b" in off, "the lethal paf doesn't kill the player"
    god = play(folder, {"ZD_CHEATS": "god"}, *base)
    assert "flow enter 0x1b" not in god and "melee hp 100.000/100.0 dead 0" in god, "God Mode doesn't protect"
    buddha = play(folder, {"ZD_CHEATS": "buddha"}, *base)
    assert "flow enter 0x1b" not in buddha and "hp 1.000/100.0 dead 0" in buddha, "Buddha Mode doesn't leave 1 hp"
    gun = ["--wog", WOG, "--give", "WPN_HandGunBrowningMP_Entity,3,9", "--input", "60 .;10 R;100 .", "--every", "40",
           "--melee", "--firearms"]
    plain = play(folder, {}, *gun)
    ammo = play(folder, {"ZD_CHEATS": "ammo"}, *gun)
    assert "gun clip 12/13 reserve 0" in plain, "the reload doesn't move the reserve into the clip without the cheat"
    assert "reserve -1" in ammo and "clip 12/13" not in ammo, "unlimited ammo still reloads / has a finite reserve"
    print("ok  cheats: God and Buddha keep the player alive (100 hp, 1 hp), unlimited ammo gives reserve -1 and no reload")


def check_launcher(folder):
    script = "29 .;1 Enter;60 .;1 Down;10 .;1 Down;10 .;1 Enter;80 .;1 Down;10 .;1 Down;10 .;1 Enter;300 ."
    args = ["--front-end-input", script, "--front-end-frames", "700", "--front-end-play-fire"]
    off = play(folder, {}, *args)
    assert "MAP LAUNCHER" not in off, "the MAP LAUNCHER row shows without ZD_MAP_LAUNCHER"
    on = play(folder, {"ZD_MAP_LAUNCHER": "1"}, *args)
    assert "|CAMPAIGN |OPTIONS |MAP LAUNCHER |QUIT" in on, "the top menu lacks the MAP LAUNCHER row"
    assert "|M00 Nightmare |M01 Get prepared - Safehouse |M02 CCTV Shortcut - Supermarket" in on, "the level list isn't shown"
    # the third entry (M02 CCTV Shortcut - Supermarket) loads its wog state, ADD19188
    assert re.search(r"state 0x10 level ADD19188", on), "the chosen level state isn't loaded"
    print("ok  map launcher: the top menu's row and the 26 levels, M02's state ADD19188 loaded from the list")


def check_displays_and_flags(folder):
    args = ["--wog", WOG, "--profile", "rebirth", "--input", "60 .", "--debug-text"]
    assert "Enemies alive=" not in play(folder, {}, *args)
    on = play(folder, {"ZD_DEBUG_DISPLAYS": "enemycount"}, *args)
    assert "Enemies alive=" in on and "Ragdolls=0//5" in on, "the enemy count display isn't printed"
    slots = ["--wog", WOG, "--profile", "rebirth", "--input", "30 .", "--ragdoll-slots", "--every", "100"]
    assert " awake 0/5:" in play(folder, {}, *slots)
    assert " awake 0/2:" in play(folder, {"ZD_EXE_FLAGS": "/RagdollMaxCount:2"}, *slots), "/RagdollMaxCount isn't applied"
    print("ok  displays and exe switches: the enemy counts print with ZD_DEBUG_DISPLAYS=enemycount; "
          "/RagdollMaxCount:2 caps the ragdolls at 2")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-debug-features-") as tmp:
        folder = Path(tmp)
        check_menus(folder)
        check_cheats(folder)
        check_launcher(folder)
        check_displays_and_flags(folder)


if __name__ == "__main__":
    main()
