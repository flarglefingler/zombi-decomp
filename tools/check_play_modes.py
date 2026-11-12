#!/usr/bin/env python3
"""SLib's play modes 2, 3 and 6 (docs/formats/sound.md, Play modes) and the world's pause and reinit.

Each check plays one shipped set (or an item) offline with zd_sound and reads the files it plays, in
order. Nothing here depends on the random draws: the recovery breath is two files, a shuffle plays each
file once, a chain's files follow its loop region and stop on its flags, and the world's pause fades
the voices over its curve and holds them.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT


SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(SOUND), str(DATA), *args, "--render", str(folder / "out.wav")], env=env, cwd=ROOT,
                            capture_output=True, text=True, errors="backslashreplace")
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def files(log):
    """The waves a run plays, in order, each with the time it first shows."""
    order = []
    t = 0.0
    for line in log.splitlines():
        m = re.match(r"t +([\d.]+) s", line)
        if m:
            t = float(m.group(1))
        m = re.match(r"\s+\S+ / (\S+\.son): bus", line)
        if m and (not order or order[-1][1] != m.group(1)):
            order.append((t, m.group(1)))
    return order


def frames(log):
    return {name: int(n) for name, n in re.findall(r"file \d+: (\S+), (\d+) frames", log)}


def levels(log, name):
    """(time, level) of the first voice that names `name`, each time the log prints it."""
    out = []
    t = 0.0
    for line in log.splitlines():
        m = re.match(r"t +([\d.]+) s", line)
        if m:
            t = float(m.group(1))
        m = re.match(rf"\s+{name}\S* / \S+: bus \d+, level (-?\d+) mB", line)
        if m:
            out.append((t, int(m.group(1))))
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-play-modes-") as scratch:
        folder = Path(scratch)

        # Mode 6, the recovery breath (4 files, loop region 0..0 once): the loop take once, then one take
        # of the outro; the exe's random sequence (0x5E41F0) counts the region's files, not each file
        # of the set (the old approximation played 8 files, 20.7 s)
        log = run(folder, "--kit", "ONO_RUN_BREATREC_NORM_SRVM1", "--seconds", "26")
        order = files(log)
        assert [n for _, n in order] and len(order) == 2, order
        assert "LOOP" in order[0][1] and "STOP" in order[1][1], order
        assert "0 instances" in log.splitlines()[-2] or log.count("play ->") == 1, log
        print("ok  mode 6 recovery breath: its loop take, then one stop take, then it ends (2 files, not 8)")

        # Mode 6 with no loop count and no repeats (flags 4): each of the set's files at most once
        # (0x5E41F0, state 0: fileCount draws, each file's weight zeroed once drawn)
        log = run(folder, "--kit", "Amb_Sfx_SafeHouse_ZmbDistant_Rd1_Hits", "--seconds", "12")
        order = files(log)
        names = [n for _, n in order]
        assert len(names) == len(set(names)) and len(names) >= 1, order
        print(f"ok  mode 6 shuffle (no loop count, no repeats): {len(names)} files, each once")

        # Mode 3, the crows' wing flaps (5 files, loop region 0..4 x7, no repeats): the first file and
        # seven more drawn from the region, never the same twice in a row (0x5E2BC0)
        log = run(folder, "--kit", "Amb_Sfx_Crow_WingFlap_Medium_lp01", "--seconds", "15")
        order = files(log)
        names = [n for _, n in order]
        assert len(names) == 8, order
        assert all(a != b for a, b in zip(names, names[1:])), names
        print("ok  mode 3 random chain: 1 + 7 files, none repeated in a row, on one voice")

        # Mode 2, a cage's loop (start, loop file for ever, stop): intro, then the loop file; stopped
        # (flags 0x48: cut now, then the outro, 0x5E2790) the stop file follows within a frame
        log = run(folder, "--kit", "GPE_Cage01_lp", "--seconds", "8", "--stop-at", "3.1")
        order = files(log)
        names = [n for _, n in order]
        assert names[:3] == ["GPE_Cage01_start.PC.son", "GPE_Cage01_lp.PC.son", "GPE_Cage01_stop.PC.son"], order
        assert abs(order[2][0] - 3.1) < 0.1, order
        lengths = frames(log)
        # the intro's length at the set's pitch (its pitch insert's draw from the engine's shared random table,
        # which the log prints): the loop starts as it ends
        pitch = float(re.search(r"GPE_Cage01_start\.PC\.son: bus .*pitch x([\d.]+)", log).group(1))
        intro = lengths["GPE_Cage01_start.PC.son"] / 32000.0 / pitch
        assert abs(order[1][0] - intro) < 0.05, (order, lengths)
        print("ok  mode 2 chain: the loop file follows the intro at its end, a stop cuts to the outro")

        # Mode 2 with a loop count (3): the loop file's pass is repeated 3 more times; the chain ends at
        # the sum of its waves
        log = run(folder, "--kit", "GPE_Portcullis_lp", "--seconds", "20")
        lengths = frames(log)
        intro, loop, outro = (lengths[f"GPE_Portcullis_{k}.PC.son"] for k in ("start", "lp", "stop"))
        expected = (intro + 4 * loop + outro) / 32000.0
        last = max(t for t, _ in files(log))
        end = [float(m) for m in re.findall(r"t +([\d.]+) s +0 instances", log)]
        assert end and abs(end[0] - expected) < 0.1, (end, expected)
        assert last < expected, (last, expected)
        print(f"ok  mode 2 chain, loop region x3: it plays {expected:.2f} s of files and ends")

        # The world's pause and resume (SLib's levels, 0x5C4070 / 0x5C4440 / 0x5D59A0): the voices fade
        # over the curve in integer millibels, are held at its end and come back over the fade-in
        log = run(folder, "--kit", "HUD_DRC_Scanner.snk", "--item", "1", "--seconds", "5", "--pause-at", "1.0",
                  "--resume-at", "3.0")
        series = levels(log, "HUD_DRC_Scanner_Lp.set")
        before = [lv for t, lv in series if t < 1.0][-1]
        fade = [lv for t, lv in series if 1.0 < t < 1.7]
        assert fade[0] <= before and fade[-1] == -10000 and fade == sorted(fade, reverse=True), (before, fade)
        held = [lv for t, lv in series if 1.8 < t < 3.0]
        assert held and set(held) == {-10000}, held
        back = [lv for t, lv in series if t > 3.8][-1]
        assert back == before, (before, back)
        print(f"ok  world pause: {before} mB fades to -10000 mB over about 0.65 s and is held; "
              "the resume brings it back")

        # The world's reinit (0x5C0D60): every instance destroyed, and the switch manager's values freed
        # (0x5CACD0): a Material set before it reads the first value (0 Generique) after it
        log = run(folder, "--kit", "8B00FDA5", "--item", "0", "--switch", "Material=Concrete", "--seconds", "2",
                  "--reinit-at", "1.0")
        assert "switch 4 = 4 (reads 4)" in log, log
        assert re.search(r"world reinit: 0 instances, switch 4 reads 0", log), log
        print("ok  world reinit: the instances are destroyed and the switches are back at their first value")


if __name__ == "__main__":
    main()
