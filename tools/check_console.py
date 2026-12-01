#!/usr/bin/env python3
"""The developer console (ZD_CONSOLE; docs/after-finishing/dev-console.md, docs/deviations.md T381 to T383).

The console is ours: the retail game has none. It is off unless ZD_CONSOLE is set; on, it runs the DLL's own Cheat and
Debug pages by name and the headless tools' options. Checked here, headless and offscreen:
 * off: --console is refused (exit 2); the ` key and typed words do nothing (a lethal paf still kills, a held W walks);
 * the cheats through the console (`--console FRAME,TEXT`, and the keys of the input script): god keeps the player alive
   under a lethal paf, god off lets it kill, buddha leaves 1 hp, ammo gives the unlimited reserve, the same outputs as
   ZD_CHEATS=god / buddha / ammo;
 * the pages' values: `cheat xp 2`, `display enemycount on` (the enemy counts print), `debug gameover` (the game flow's
   event 0x15), refused rows;
 * the keys: ` opens the console, G O D Enter type god, ` closes it; while open a held W does not move the player;
 * the play commands: teleport and pos, give;
 * the help and refusals.
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run

ENV = ("ZD_CONSOLE", "ZD_DEBUG", "ZD_DEBUG_MENU", "ZD_CHEATS", "ZD_DEBUG_DISPLAYS")
WOG = "M01M02_SafeHouseRoomSASS"
LETHAL = ["--paf", "0x1008001,1000,2", "--paf-count", "1", "--flow", "--every", "100"]
BASE = ["--wog", WOG, "--profile", "rebirth"]


def play(folder, env, *args, succeeds=True):
    """A headless run with only the given variables of ours set."""
    saved = {k: os.environ.pop(k, None) for k in ENV}
    os.environ.update(env)
    try:
        return run(folder, *args, succeeds=succeeds)
    finally:
        for k in env:
            os.environ.pop(k, None)
        os.environ.update({k: v for k, v in saved.items() if v is not None})


def console_lines(out):
    """(frame, text) of the console's rows."""
    return [(int(m[1]), m[2]) for m in re.finditer(r"^\s*(\d+) console (.*)$", out, re.M)]


def feet(out):
    """The last feet a `pos` printed."""
    found = re.findall(r"console feet: (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)", out)
    assert found, "pos printed no feet"
    return tuple(float(v) for v in found[-1])


def check_off(folder):
    refused = play(folder, {}, *BASE, "--input", "10 .", "--console", "5,god", succeeds=False)
    assert refused == "" or "console" not in refused, "--console ran without ZD_CONSOLE"
    # the ` key and the typed word do nothing: the lethal paf still kills; a held W walks
    keys = "60 .;1 grave;2 .;1 G;1 .;1 O;1 .;1 D;1 .;1 Enter;2 .;1 grave;300 ."
    out = play(folder, {}, *BASE, "--input", keys, *LETHAL)
    assert "flow enter 0x1b" in out and "console" not in out, "the console acts without ZD_CONSOLE"
    print("ok  off: --console is refused, the ` key and the typed word change nothing (the lethal paf still kills)")


def check_cheats(folder):
    env = {"ZD_CONSOLE": "1"}
    alone = play(folder, env, *BASE, "--input", "300 .", *LETHAL)
    assert "flow enter 0x1b" in alone, "the console alone protects the player"

    god = play(folder, env, *BASE, "--input", "300 .", "--console", "10,god", *LETHAL)
    assert "flow enter 0x1b" not in god and "melee hp 100.000/100.0 dead 0" in god, "god through the console doesn't protect"
    text = [t for _, t in console_lines(god)]
    assert "> god" in text and "God Mode: On" in text, f"god's answer: {text}"
    flag = play(folder, {"ZD_CHEATS": "god"}, *BASE, "--input", "300 .", *LETHAL)
    assert re.findall(r"melee hp .*", god) == re.findall(r"melee hp .*", flag), "god through the console differs from ZD_CHEATS=god"

    off = play(folder, env, *BASE, "--input", "300 .", "--console", "10,god on", "--console", "50,god off", *LETHAL)
    assert "flow enter 0x1b" in off, "god off doesn't let the paf kill"
    assert "God Mode: Off" in [t for _, t in console_lines(off)], "god off isn't answered"

    buddha = play(folder, env, *BASE, "--input", "300 .", "--console", "10,buddha", *LETHAL)
    assert "flow enter 0x1b" not in buddha and "hp 1.000/100.0 dead 0" in buddha, "buddha doesn't leave 1 hp"

    gun = ["--wog", WOG, "--give", "WPN_HandGunBrowningMP_Entity,3,9", "--input", "60 .;10 R;100 .", "--every", "40",
           "--melee", "--firearms"]
    plain = play(folder, env, *gun)
    ammo = play(folder, env, *gun, "--console", "5,cheat ammo on")
    assert "gun clip 12/13 reserve 0" in plain, "the reload doesn't move the reserve into the clip"
    assert "reserve -1" in ammo and "clip 12/13" not in ammo, "ammo through the console isn't unlimited"
    print("ok  cheats: god / buddha / ammo through the console give the same output as ZD_CHEATS (a lethal paf kills "
          "without, 100 hp with god, 1 hp with buddha, god off kills again, unlimited reserve)")


def check_pages(folder):
    env = {"ZD_CONSOLE": "1"}
    out = play(folder, env, *BASE, "--input", "30 .", "--console", "5,cheat xp 2", "--console", "6,cheat drc 3",
               "--console", "7,cheat", "--console", "8,debug", "--console", "9,notarget on",
               "--console", "10,display score on")
    rows = [t for _, t in console_lines(out)]
    assert any(re.match(r"xp\s+Weapon XP Level: level 2", t) for t in rows), "cheat xp 2 isn't level 2"
    assert any(re.match(r"drc\s+DRC Upgrade Level: 3 :", t) for t in rows), "cheat drc 3 isn't level 3"
    assert any(re.match(r"god\s+God Mode: Off", t) for t in rows) and any("Fly Mode" in t for t in rows), "cheat lists no rows"
    assert any(re.match(r"reinit\s+Re-init Map", t) for t in rows), "debug lists no rows"
    assert any("Invisible: On" in t for t in rows) and any("no code of the game reads that flag" in t for t in rows)
    # Display Score updates falls into Enemy Count in the DLL (known-bugs.md #247): score on turns both on
    assert any("Display Score updates: On" in t for t in rows), "display score on isn't answered"

    counts = play(folder, {"ZD_CONSOLE": "1", "ZD_DEBUG": "displays"}, *BASE, "--input", "60 .", "--debug-text",
                  "--console", "5,display enemycount on")
    assert "Enemies alive=" in counts, "display enemycount on doesn't print the counts"
    none = play(folder, {"ZD_DEBUG": "displays"}, *BASE, "--input", "60 .", "--debug-text")
    assert "Enemies alive=" not in none, "the counts print without the console's row"

    # a Debug page's action: General > Force Game Over posts the game flow's event 0x15 (0x1019F8B0)
    over = play(folder, env, *BASE, "--input", "60 .", "--flow", "--console", "20,debug gameover")
    assert "flow event 0x15 posted" in over and "flow enter 0x1b (event 0x15)" in over, "debug gameover posts no event"
    quiet = play(folder, env, *BASE, "--input", "60 .", "--flow")
    assert "flow event 0x15 posted" not in quiet, "the game over comes without the console's row"

    refused = play(folder, env, *BASE, "--input", "30 .", "--console", "5,nosuchthing", "--console", "6,cheat nosuch",
                   "--console", "7,cheat fever", "--console", "8,cheat xp 9", "--console", "9,cheat god maybe",
                   "--console", "10,help teleport")
    rows = [t for _, t in console_lines(refused)]
    assert any("unknown command 'nosuchthing'" in t for t in rows), "an unknown command isn't refused"
    assert any("no row 'nosuch' in cheat" in t for t in rows), "an unknown row isn't refused"
    assert any("has no action for this row" in t for t in rows), "a row with no action isn't said"
    assert any("the levels are -1" in t for t in rows), "a level out of range isn't refused"
    assert any("isn't on or off" in t for t in rows), "a wrong value isn't refused"
    assert any(t.startswith("teleport <x> <y> <z> [yaw]") for t in rows), "help teleport doesn't answer"
    print("ok  pages: cheat and debug list the DLL's rows, xp and drc set their levels, display enemycount on prints the "
          "counts, refusals are said")


def check_keys(folder):
    env = {"ZD_CONSOLE": "1"}
    # the keys: ` opens, G O D Enter types god, ` closes; the lethal paf then finds the player protected
    typed = "60 .;1 grave;2 .;1 G;1 .;1 O;1 .;1 D;1 .;1 Enter;2 .;1 grave;300 ."
    out = play(folder, env, *BASE, "--input", typed, *LETHAL)
    assert "flow enter 0x1b" not in out and "melee hp 100.000/100.0 dead 0" in out, "the typed god doesn't protect"
    assert "> god" in [t for _, t in console_lines(out)] and "God Mode: On" in [t for _, t in console_lines(out)]

    # a held W while the console is open doesn't walk the player; with the console shut it does
    walk = "30 .;1 grave;60 W;1 grave;1 .;60 W;1 .;1 .;20 ."
    out = play(folder, env, *BASE, "--input", walk, "--console", "29,pos", "--console", "92,pos", "--console", "158,pos")
    positions = re.findall(r"console feet: (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)", out)
    assert len(positions) == 3, f"pos rows: {positions}"
    start, shut, moved = [tuple(float(v) for v in p) for p in positions]
    assert max(abs(a - b) for a, b in zip(start, shut)) < 0.05, f"W walked the player while the console was open: {start} {shut}"
    assert max(abs(a - b) for a, b in zip(shut, moved)) > 0.5, "W doesn't walk the player once the console is shut"

    # Esc closes it: typed words after Esc are not the console's (a held W walks again)
    esc = "30 .;1 grave;3 .;1 esc;3 .;60 W;1 .;1 ."
    out = play(folder, env, *BASE, "--input", esc, "--console", "29,pos", "--console", "98,pos")
    positions = [tuple(float(v) for v in p) for p in re.findall(r"console feet: (-?[\d.]+) (-?[\d.]+) (-?[\d.]+)", out)]
    assert max(abs(a - b) for a, b in zip(*positions)) > 0.5, "Esc doesn't close the console"
    print("ok  keys: ` opens the console, typed G O D Enter runs god, ` closes it; a held W doesn't walk the player "
          "while it is open, and does after ` or Esc")


def check_play(folder):
    env = {"ZD_CONSOLE": "1"}
    out = play(folder, env, *BASE, "--input", "60 .", "--console", "5,teleport 12.23 -12.30 55.5 0", "--console", "40,pos",
               "--console", "41,give 101 5", "--console", "42,area nosuchstate")
    rows = [t for _, t in console_lines(out)]
    assert any(t.startswith("teleport 12.230,-12.300,55.500 yaw 0.0") for t in rows), "teleport isn't answered"
    x, y, _ = feet(out)
    assert abs(x - 12.23) < 0.3 and abs(y + 12.30) < 0.3, f"the player isn't at the teleport: {x} {y}"
    assert "give item 101 count 5" in rows and "give item 101 count 5 refused" not in rows, "give isn't accepted"
    assert any("no level state 'nosuchstate'" in t for t in rows), "an unknown level state isn't refused"
    print("ok  play: teleport places the player (pos reads it back), give hands an item, an unknown area is refused")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-console-") as tmp:
        folder = Path(tmp)
        check_off(folder)
        check_cheats(folder)
        check_pages(folder)
        check_keys(folder)
        check_play(folder)


if __name__ == "__main__":
    main()
