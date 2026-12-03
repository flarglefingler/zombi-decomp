#!/usr/bin/env python3
"""The retail game's own developer features, behind environment variables (docs/debug_features.md).

Each feature is checked off (retail's behaviour: nothing changes) and on (ZD_DEBUG / its own variable):
 * the developer menus: F10 posts the game flow's event 0xE (state 0x16), the pause list, the Cheat page and its
   God Mode toggle are printed (--debug-text), F10 again leaves;
 * the cheats: ZD_CHEATS=god keeps a lethal paf from killing the player, =buddha leaves 1 hp, =ammo stops a
   fire-arm's reload and gives an unlimited reserve;
 * the map launcher: the top menu's MAP LAUNCHER row and its first levels, the chosen level state loaded;
 * the displays: ZD_DEBUG_DISPLAYS=enemycount prints the enemy manager's counts;
 * the defaults: ZD_DEBUG=all makes the tools available and turns no flag on (the Display and Cheat pages read Off, a
   lethal paf still kills, a reload still moves the reserve, no enemy counts); ZD_DEBUG=all,cheatson and displayson
   turn them on from the start;
 * Fly: with the cheat on, the pad's LB + RB (or the host key standing for them) lets the player walk through a wall at
   its height; without the cheat, or without the combination, the wall stops it;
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
    # (the top menu's fourth row: CAMPAIGN, CO-OP CAMPAIGN (the co-op branch, coop.md 12.25), OPTIONS, MAP LAUNCHER)
    script = "29 .;1 Enter;60 .;1 Down;10 .;1 Down;10 .;1 Down;10 .;1 Enter;80 .;1 Down;10 .;1 Down;10 .;1 Enter;300 ."
    args = ["--front-end-input", script, "--front-end-frames", "700", "--front-end-play-fire"]
    off = play(folder, {}, *args)
    assert "MAP LAUNCHER" not in off, "the MAP LAUNCHER row shows without ZD_MAP_LAUNCHER"
    on = play(folder, {"ZD_MAP_LAUNCHER": "1"}, *args)
    assert "|CAMPAIGN |CO-OP CAMPAIGN |OPTIONS |MAP LAUNCHER |QUIT" in on, "the top menu lacks the MAP LAUNCHER row"
    assert "|M00 Nightmare |M01 Get prepared - Safehouse |M02 CCTV Shortcut - Supermarket" in on, "the level list isn't shown"
    # the third entry (M02 CCTV Shortcut - Supermarket) loads its wog state, ADD19188
    assert re.search(r"state 0x10 level ADD19188", on), "the chosen level state isn't loaded"
    print("ok  map launcher: the top menu's row and the 26 levels, M02's state ADD19188 loaded from the list")


DISPLAY_ROWS = ("Display Debug Help", "Display HUD", "Display DRC Viewport", "Display 3Cs Look-at HUD",
                "Display 3Cs Pad Motion info HUD", "Display Mapping", "Display Weapons XP", "Display DRC Touch",
                "Display Score updates", "Display Enemy Count")
CHEAT_ROWS = ("God Mode", "Buddha Mode", "Invisible", "Fly Mode (with LB + RB)", "Speed Mode", "Unlimited Ammo",
              "Unlimited Adrenalin", "Unlimited Stamina", "Force Perk Weapon")
# F10, the pause list's Debug (two Downs, Enter), its Display page (two Downs, Enter), back out (Esc twice: the page,
# then the Debug top), the Cheat item (three Downs from the top, Enter), then F10
PAGES = ("120 .;1 F10;10 .;1 Down;3 .;1 Down;3 .;1 Enter;10 .;1 Down;3 .;1 Down;3 .;1 Enter;10 .;1 Esc;3 .;1 Esc;10 .;"
         "1 Down;3 .;1 Down;3 .;1 Down;3 .;1 Enter;10 .;1 F10;10 .")


def value_after(lines, label, first):
    """The value printed right after a label: its first or last appearance."""
    positions = [i for i, t in enumerate(lines) if t == label]
    assert positions, f"{label!r} isn't printed"
    return lines[(positions[0] if first else positions[-1]) + 1]


def check_defaults(folder):
    args = ["--wog", WOG, "--profile", "rebirth", "--input", PAGES, "--flow", "--debug-text"]
    lines = [t for _, t in texts(play(folder, {"ZD_DEBUG": "all"}, *args))]
    for label in DISPLAY_ROWS:
        value = value_after(lines, label, first=False)
        assert value == "Off", f"ZD_DEBUG=all turns {label!r} on: {value!r}"
    for label in CHEAT_ROWS:
        value = value_after(lines, label, first=True)
        assert value == "Off", f"ZD_DEBUG=all turns {label!r} on: {value!r}"
    assert value_after(lines, "Weapon XP Level", first=True) == "inactive", "ZD_DEBUG=all sets the weapon XP level"
    on = [t for _, t in texts(play(folder, {"ZD_DEBUG": "all,cheatson"}, *args))]
    for label in CHEAT_ROWS:
        assert value_after(on, label, first=True) == "On", f"cheatson doesn't turn {label!r} on"
    some = [t for _, t in texts(play(folder, {"ZD_DEBUG": "all", "ZD_CHEATS": "god"}, *args))]
    assert value_after(some, "God Mode", first=True) == "On" and value_after(some, "Buddha Mode", first=True) == "Off"
    # the effects: nothing protects the player, nothing reloads for free, no counts
    lethal = ["--wog", WOG, "--profile", "rebirth", "--input", "300 .", "--paf", "0x1008001,1000,2", "--paf-count", "1",
              "--flow", "--every", "100"]
    assert "flow enter 0x1b" in play(folder, {"ZD_DEBUG": "all"}, *lethal), "ZD_DEBUG=all keeps the player alive"
    gun = ["--wog", WOG, "--give", "WPN_HandGunBrowningMP_Entity,3,9", "--input", "60 .;10 R;100 .", "--every", "40",
           "--melee", "--firearms"]
    assert "gun clip 12/13 reserve 0" in play(folder, {"ZD_DEBUG": "all"}, *gun), "ZD_DEBUG=all gives unlimited ammo"
    counts = ["--wog", WOG, "--profile", "rebirth", "--input", "60 .", "--debug-text"]
    assert "Enemies alive=" not in play(folder, {"ZD_DEBUG": "all"}, *counts), "ZD_DEBUG=all prints the enemy counts"
    assert "Enemies alive=" in play(folder, {"ZD_DEBUG": "all,displayson"}, *counts), "displayson prints no counts"
    # the Display page's own toggle turns the counts on (Display Enemy Count is the last row: nine Downs from the top)
    toggle = ("60 .;1 F10;10 .;1 Down;3 .;1 Down;3 .;1 Enter;10 .;1 Down;3 .;1 Down;3 .;1 Enter;10 .;"
              + "1 Down;3 .;" * 9 + "1 Enter;5 .;1 F10;40 .")
    live = play(folder, {"ZD_DEBUG": "all"}, "--wog", WOG, "--profile", "rebirth", "--input", toggle, "--debug-text")
    assert "Enemies alive=" in live, "the Display page's Enemy Count toggle doesn't print the counts"
    print("ok  defaults: ZD_DEBUG=all leaves every cheat and display flag off (the pages read Off, a lethal paf kills, "
          "the reload works, no counts); cheatson, displayson, ZD_CHEATS=god and the page's toggle turn them on")


def check_fly(folder):
    # Walk forward 300 frames into the Safe House room's wall (y 2.2), the Fly cheat on or off, LB + RB or not
    def walk(env, held):
        out = play(folder, env, "--wog", WOG, "--profile", "rebirth", "--input", "150 .;300 W " + held, "--every", "50")
        rows = [line.split() for line in out.splitlines() if re.match(r"^\s*\d+\s+\d+\.\d+\s+\d+", line)]
        return max(float(r[6]) for r in rows)

    env = {"ZD_DEBUG": "menu", "ZD_CHEATS": "fly"}
    wall = walk({"ZD_DEBUG": "menu"}, "pad:lb pad:rb")
    assert wall < 3.0, f"the wall doesn't stop the player without the cheat: {wall}"
    assert walk(env, "") < 3.0, "Fly lets the player through the wall without the combination"
    assert walk(env, "pad:lb pad:rb") > 7.0, "Fly with the pad's LB + RB doesn't take the player through the wall"
    assert walk(env, "F9") > 7.0, "Fly with the host key standing for LB + RB doesn't take the player through the wall"
    assert walk({"ZD_DEBUG": "menu"}, "F9") < 3.0, "the host's key flies without the cheat"
    print("ok  Fly: walking into the wall stops the player (without the cheat, or without LB + RB); with the cheat and "
          "LB + RB (the pad's, or the host key) the player walks through it")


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
        check_defaults(folder)
        check_fly(folder)


if __name__ == "__main__":
    main()
