#!/usr/bin/env python3
"""The U-turn (V, action 32, behaviour 0x2F): a half turn at Uturn.crv's speed, once per press.

ZOMBI.exe's DLL starts the behaviour from the explore state (0x100ED280); its update (0x10104300)
turns the sight by the curve's angular speed until the angle reaches pi exactly. Headless runs in
the Safe House with isolated saves; run after building ZOMBI.app.
"""

import os
from pathlib import Path
import re
import tempfile

from check_saves import run

WOG = "M01M02_SafeHouseRoomSASS"


def rows(log):
    """The headless sample rows by their header's names: {name: value} per frame."""
    header = None
    out = []
    for line in log.splitlines():
        words = line.split()
        if words[:2] == ["frame", "t"]:
            header = words
        elif header and re.match(r"^\s*\d+\s", line) and len(words) == len(header):
            out.append(dict(zip(header, (float(w) for w in words))))
    assert out, "no sample rows"
    return out


def fold(angle):
    """An angle in degrees folded to -180..180."""
    return (angle + 180.0) % 360.0 - 180.0


def main():
    with tempfile.TemporaryDirectory(prefix="zd-uturn-") as scratch:
        folder = Path(scratch)

        # 1. A press while standing: exactly half a circle clockwise (to the right: no pad has turned
        # left), in under a second, without moving.
        log = run(folder / "stand", "--wog", WOG, "--input", "60 .;1 V;120 .", "--every", "2")
        samples = rows(log)
        before = samples[25]["yaw"]
        after = samples[-1]["yaw"]
        turned = fold(after - before)
        assert abs(abs(turned) - 180.0) < 0.05, f"U-turn turned {turned} degrees"
        # The yaw decreases (a turn to the right) all the way, and the turn ends before the end
        part = [s["yaw"] for s in samples[25:]]
        unwrapped = [before]
        for yaw in part[1:]:
            unwrapped.append(unwrapped[-1] + fold(yaw - unwrapped[-1]))
        assert all(b <= a + 1e-3 for a, b in zip(unwrapped, unwrapped[1:])), "the U-turn did not keep to the right"
        done = next(i for i, yaw in enumerate(unwrapped) if abs(yaw - unwrapped[-1]) < 1e-3)
        assert done * 2 / 60.0 < 1.0, "the U-turn took longer than a second"
        assert abs(samples[-1]["feet.x"] - samples[25]["feet.x"]) < 0.01, "standing U-turn moved the body"
        print(f"ok  stand: V turns the player {abs(turned):.2f} degrees to the right in {done * 2 / 60.0:.2f} s")

        # 2. The key held for 2 s still turns once: the request is the press, not the hold.
        log = run(folder / "hold", "--wog", WOG, "--input", "60 .;120 V;60 .", "--every", "2")
        samples = rows(log)
        turned = fold(samples[-1]["yaw"] - samples[25]["yaw"])
        assert abs(abs(turned) - 180.0) < 0.05, f"held V turned {turned} degrees"
        print("ok  hold: a held V is one U-turn")

        # 3. Two presses, two half turns back to the first facing.
        log = run(folder / "twice", "--wog", WOG, "--input", "60 .;1 V;60 .;1 V;60 .", "--every", "2")
        samples = rows(log)
        turned = fold(samples[-1]["yaw"] - samples[25]["yaw"])
        assert abs(turned) < 0.05, f"two U-turns turned {turned} degrees"
        print("ok  twice: two U-turns face the first way again")

        # 4. An interaction in progress (the counter's vault, priority 5, blocking channel 2) refuses it.
        base = run(folder / "vault", "--wog", WOG, "--start", "-58.6,-2.37,57.913,0",
                   "--input", "30 .;2 E;60 .", "--every", "2", "--interact")
        pressed = run(folder / "vault_v", "--wog", WOG, "--start", "-58.6,-2.37,57.913,0",
                      "--input", "30 .;2 E;5 .;1 V;55 .", "--every", "2", "--interact")
        a, b = rows(base), rows(pressed)
        assert [s["yaw"] for s in a] == [s["yaw"] for s in b], "V during the vault changed the yaw"
        print("ok  vault: V is refused while the interaction runs")

        # 5. The move input moves the body once the turn is within about 75 degrees of its end.
        log = run(folder / "move", "--wog", WOG, "--start", "-58.6,-2.37,57.913,0", "--input", "60 .;60 W+V;60 .",
                  "--every", "2")
        samples = rows(log)
        moved = [s for s in samples if s["speed"] > 0.05]
        assert moved, "W held through the U-turn never moved"
        first = moved[0]["frame"]
        assert first >= 60 + 10, f"the body moved at frame {first}, before the turn was nearly done"
        print(f"ok  move: W with V starts moving at frame {int(first)}, late in the turn")


if __name__ == "__main__":
    main()
