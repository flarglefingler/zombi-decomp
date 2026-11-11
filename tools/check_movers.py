#!/usr/bin/env python3
"""rabbids::AI_Mover on its real objects, one run for each combination of the data (docs/gpe/mover.md).

The 104 instances of the shipped data fall into seven (reach type, cycles, continuous rotation, automatic start)
combinations (docs/formats/census.md 5). Each run below drives one instance in its own level, by the script
calls the data makes (`Exec_Move`, `Test_IsOver`... through `--call`) and by the object switches the sequencers
make, and compares what the engine does with a model of the DLL's per-frame arithmetic, written here again from
the decompiled functions in single precision (0x10148E80 the update, 0x10149370 the translation, 0x101491B0
the rotation, 0x10148FE0 the reach, 0x101482F0 a reach leg's end, 0x10148B90 the start, 0x10148E00 /
0x10148D70 / 0x10148D50 the tests), and with the events the mover traces (ZD_MOVER_TRACE).

  continuous   (1, -1, 1, 1)  Elice02 (M00_Nightmare): turns about Z at 900 degrees a second for ever; stopped, started
  lift         (1, 0, 0, 0)   the Ravens Flat lift (AI_Mover_ASCMotion): 2 m/s up, a stop and a restart
  door         (1, 0, 0, 1)   AI_Mover_Door_Left_AscLeft: starts by itself once applied, one leg of 1 m at 0.25 m/s
  reach        (0, 0, 0, 0)   the hidden door (AI_Mover_01_HiddenDoor): to its waypoint in 0.5 s, stopped halfway, again
  reach_auto   (0, 0, 0, 1)   AI_Mover_Door_ExtRight_AscRight_Reclose: starts at load, one leg of 3 s
  reach_cycle  (0, 1, 0, 1)   Container_DoorB_1: a cycle is two legs (there and back); the owner reaches itself
  wobble       (1, -1, 0, 1)  WP_Finish_1's two movers: translation and rotation together, a wait at point A

An object updates only while its sector is active, so each run starts the player beside the mover.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import math
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

RADIANS = 0.017453292  # the constant of 0x101491B0 and 0x10148560


def f32(x):
    """x rounded to single precision, as the DLL's float arithmetic is."""
    return struct.unpack("<f", struct.pack("<f", x))[0]


DT = f32(1.0 / 60)  # the headless frame (--fps 60)


def run(folder, *args):
    """(stdout, stderr) of a headless run with the movers' trace."""
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config"),
           "ZD_MOVER_TRACE": "all"}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="backslashreplace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout, result.stderr


STATE = re.compile(r"^\s*(\d+)\s+[\d.]+ object-state (\S+?)\.obj copy 0 applied (\d) rendered (\d) at (\S+),(\S+),(\S+)$", re.M)
MATRIX = re.compile(r"^\s*(\d+)\s+[\d.]+ object-matrix (\S+?)\.obj x (\S+),(\S+),(\S+) sight (\S+),(\S+),(\S+) "
                    r"up (\S+),(\S+),(\S+)$", re.M)
CALL = re.compile(r"^\s*(\d+)\s+[\d.]+ call \S+ \S+\[\d+\]\.(\w+)\((\d+)\) -> (-?\d+)", re.M)
EVENT = re.compile(r"^mover ([0-9A-F]{8}) t=([\d.]+) (.+)$", re.M)


def seconds(frame):
    return f"{frame / 60:.6f}"


def call(object_name, method, argument, frame, period=None):
    """The --call argument that makes a script call at `frame` (every `period` frames after)."""
    text = f"{object_name},rabbids::AI_Mover,0,{method},{argument},{seconds(frame)}"
    return ["--call", text + (f",{seconds(period)}" if period else "")]


def positions(out, name):
    """{frame: (x, y, z)} of the object `name` (--object-state)."""
    return {int(f): (float(x), float(y), float(z)) for f, n, _a, _r, x, y, z in STATE.findall(out) if n == name}


def axes(out, name):
    """{frame: (x axis, sight, up)} of the object `name` (--object-matrix)."""
    return {int(m[0]): (tuple(map(float, m[2:5])), tuple(map(float, m[5:8])), tuple(map(float, m[8:11])))
            for m in MATRIX.findall(out) if m[1] == name}


def results(out, method):
    """{frame: result} of the calls of one method."""
    return {int(f): int(r) for f, m, _a, r in CALL.findall(out) if m == method}


def events(err, key):
    """[(clock, text)] of the mover trace of the instances on the object KEY."""
    return [(float(t), text) for k, t, text in EVENT.findall(err) if k == key]


def update_of(clock, first):
    """The update (1 is the first) a traced event happened in, from its clock and the first update's."""
    return round((clock - first) / DT) + 1


def earliest(rows):
    """The earliest row of a {frame: value} table (the first frame the tool lists)."""
    return rows[min(rows)]


def close(a, b, tolerance, what):
    assert all(abs(x - y) <= tolerance for x, y in zip(a, b)), f"{what}: {a} against {b}"


def angle_between(a, b):
    dot = sum(x * y for x, y in zip(a, b))
    return math.acos(max(-1.0, min(1.0, dot)))


def sight_turn(out, name, first, last):
    """The signed turn about Z (radians) from the sight at frame `first` to the one at `last`."""
    s = axes(out, name)
    a, b = s[first][1], s[last][1]
    return (math.atan2(b[1], b[0]) - math.atan2(a[1], a[0]) + math.pi) % (2 * math.pi) - math.pi


class Item:
    """One object of a mover, updated as 0x10148E80 updates it (single precision). `mode` is "translation"
    (with the rotation the mover has, 0x10149370 and 0x101491B0) or "reach" (0x10148FE0). `step()` is one
    update; the attributes are the state after it, `events` what it traced."""

    def __init__(self, mode, cycles, wait_a=0.0, wait_b=0.0, at_a=True):
        self.mode, self.cycles, self.wait_a, self.wait_b = mode, cycles, f32(wait_a), f32(wait_b)
        self.at_a = at_a
        self.wait = f32(0.0)
        self.reached = False
        self.events = []

    def legs_for(self):
        return 0 if self.cycles == 0 else self.cycles * 2 - 1

    # 0x10148470 / 0x101487F0, 0x10148560: the start
    def start_reach(self, origin, destination, time):
        self.origin, self.destination, self.time = list(map(f32, origin)), list(map(f32, destination)), f32(time)
        self.position, self.elapsed, self.stopped = list(self.origin), f32(0.0), False
        self.legs, self.wait, self.reached = self.legs_for(), f32(0.0), False

    def start_translation(self, origin, direction, distance, speed, speed_back, rotation=0.0, rotation_speed=0.0,
                          continuous=False):
        self.position = list(map(f32, origin))
        self.start = list(self.position)
        self.direction = list(map(f32, direction))
        self.distance, self.speed = f32(distance), f32(speed)
        self.speed_back = f32(speed_back) if speed_back > 0 else self.speed
        self.end = [f32(s + f32(self.distance * d)) for s, d in zip(self.start, self.direction)]
        self.limit = f32(self.distance * self.distance)
        self.returning = False
        self.legs, self.wait, self.reached = self.legs_for(), f32(0.0), False
        self.rotation_target = f32(rotation * RADIANS) if rotation else 0.0
        self.rotation_degrees, self.rotation_speed, self.continuous = rotation, rotation_speed, continuous
        self.rotation_legs, self.rotation_returning, self.angle = self.legs_for(), False, f32(0.0)
        self.heading = 0.0  # the sum of the turns made (radians)

    def step(self):
        self.events = []
        if self.wait > 0:
            self.wait = f32(self.wait - DT)
            return
        if self.reached:
            self.at_a = not self.at_a
            self.wait = self.wait_a if self.at_a else self.wait_b
            self.reached = False
            self.events.append("point")
        if self.mode == "reach":
            self.step_reach()
        else:
            self.step_translation()
            self.step_rotation()

    def step_reach(self):
        if self.stopped:
            return
        fraction = f32(self.elapsed / self.time)
        if self.legs < 0 and self.cycles >= 0:
            self.reached = self.stopped = True
            self.events.append("stopped")
            return
        self.elapsed = f32(self.elapsed + DT)
        if self.elapsed <= self.time:
            t = 0.0 if fraction < 0 else (1.0 if f32(1.0 - fraction) < 0 else fraction)
            self.position = [f32(f32(f32(b - a) * f32(t)) + a) for a, b in zip(self.origin, self.destination)]
            return
        self.position = [f32(f32(b - a) + a) for a, b in zip(self.origin, self.destination)]
        self.reached = True
        if self.cycles >= 0:
            self.legs -= 1
        self.elapsed = f32(0.0)
        self.origin, self.destination = self.destination, self.origin
        self.events.append("leg")

    def step_translation(self):
        if not ((self.legs >= 0 or self.cycles < 0) and self.distance > 0):
            return
        speed = self.speed_back if self.returning else self.speed
        step = [f32(f32(speed * d) * DT) for d in self.direction]
        nxt = [f32(p + s) for p, s in zip(self.position, step)]
        length = f32(sum(f32((a - b) * (a - b)) for a, b in zip(nxt, self.start)))
        if self.limit <= length and length != self.limit:
            self.reached = True
            self.returning = not self.returning
            nxt = list(self.end)
            self.start, self.end = self.end, self.start
            self.direction = [f32(d * -1.0) for d in self.direction]
            if self.legs >= 0:
                self.legs -= 1
            self.events.append("leg")
        self.position = nxt

    def step_rotation(self):
        if not self.rotation_target:
            return
        if self.distance > 0 and any(self.direction):
            time = f32(self.distance / (self.speed_back if self.returning else self.speed))
            speed = f32(abs(f32(self.rotation_degrees)) / time)
        else:
            speed = f32(self.rotation_speed)
        sign = -1.0 if self.rotation_returning and not self.continuous else 1.0
        turn = f32(f32(f32(sign * speed) * f32(RADIANS)) * DT)
        if not (self.rotation_legs >= 0 or self.cycles < 0):
            return
        if self.rotation_target < 0:
            turn = f32(turn * -1.0)
        self.angle = f32(self.angle - turn) if (not self.continuous and self.rotation_returning) else f32(turn + self.angle)
        self.heading += turn
        target = self.rotation_target
        if (0 < target < self.angle) or (target < 0 and self.angle <= target and self.angle != target):
            self.reached = True
            self.rotation_legs -= 1
            self.angle = f32(0.0)
            self.rotation_returning = not self.rotation_returning
            self.events.append("rotation")


def continuous(folder):
    # Elice02: Z, 900 degrees a second, continuous, endless, an automatic start. 15 degrees a frame; the running
    # angle passes the target 360 degrees in 25 updates (24 reach it only within rounding) and starts again
    # (the leg ends: 0x10149800); Test_IsAtHalfCycle is true for one frame after each; Exec_Move(0) at frame 100
    # holds the object where it is, Exec_Move(1) at frame 130 turns it again; the test of the end never holds
    out, err = run(folder, "--wog", "M00_Nightmare", "--input", "200 .", "--every", "1", "--object-matrix", "Elice02",
                   *call("Elice02", "Exec_Move", 0, 100), *call("Elice02", "Exec_Move", 1, 130),
                   *call("Elice02", "Test_IsAtHalfCycle", 0, 0, 1), *call("Elice02", "Test_IsOver", 0, 0, 1),
                   *call("Elice02", "Test_IsMoving", 0, 0, 1))
    s = axes(out, "Elice02")
    turn = {f: sight_turn(out, "Elice02", f - 1, f) for f in s if f - 1 in s}
    step = f32(f32(f32(1.0 * 900.0) * f32(RADIANS)) * DT)
    turning = [f for f, d in turn.items() if abs(d) > 1e-6]
    assert turning and min(turning) < 5, f"Elice02 does not turn from the start: {sorted(turning)[:5]}"
    held = [f for f in range(102, 131) if f in turn]
    assert held and all(abs(turn[f]) < 1e-6 for f in held), "Exec_Move(0) did not stop the turn"
    moving = [f for f in turn if f > 133 or 2 <= f < 100]
    assert all(abs(abs(turn[f]) - step) < 2e-5 for f in moving), \
        f"a frame turned other than {step:.6f} rad: {[(f, turn[f]) for f in moving if abs(abs(turn[f]) - step) >= 2e-5][:3]}"
    over, going, half = results(out, "Test_IsOver"), results(out, "Test_IsMoving"), results(out, "Test_IsAtHalfCycle")
    assert not any(over.values()), "an endless mover reads as over"
    assert all(v == 1 for f, v in going.items() if f > 5), "an endless mover that has updated reads as not moving"
    pulses = [f for f, v in sorted(half.items()) if v]
    gaps = [b - a for a, b in zip(pulses, pulses[1:]) if b < 100 or a > 135]
    item = Item("translation", -1)
    item.start_translation((0, 0, 0), (0, 0, 0), 0.0, 0.0, 0.0, 360.0, 900.0, True)
    model = []
    for n in range(1, 400):
        item.step()
        if "rotation" in item.events:
            model.append(n)
    expected = [b - a for a, b in zip(model, model[1:])]
    assert gaps and set(gaps) == {expected[0]}, f"the legs end every {sorted(set(gaps))} frames, the model {expected[:3]}"
    assert len(events(err, "12002275")) > 10
    print(f"ok  continuous: Elice02 turns {math.degrees(step):.4f} degrees a frame, holds from Exec_Move(0) at frame "
          f"100, turns again from 130, a leg ends every {expected[0]} frames (Test_IsAtHalfCycle), never over, always moving")


def lift(folder):
    # AI_Mover_ASCMotion: not started at load (automatic start 0); Exec_Move(1) at frame 60 starts the lift up at
    # 2 m/s; a stop at frame 180 leaves it (Test_IsMoving stays true: it has updated); a start at frame 240 begins
    # again from where it stands. The call of Test_IsOver every frame
    out, err = run(folder, "--wog", "M08_RavensFlatSASStoRavensFlat", "--start", "128.152,52.45,-9,90", "--input",
                   "330 .", "--every", "6", "--object-state", "GHE_Asc_Base_Motion_0", "--object-matrix",
                   "GHE_Asc_Base_Motion_0", *call("AI_Mover_ASCMotion", "Exec_Move", 1, 60),
                   *call("AI_Mover_ASCMotion", "Exec_Move", 0, 180), *call("AI_Mover_ASCMotion", "Exec_Move", 1, 240),
                   *call("AI_Mover_ASCMotion", "Test_IsOver", 0, 0, 6),
                   *call("AI_Mover_ASCMotion", "Test_IsMoving", 0, 0, 6))
    pos = positions(out, "GHE_Asc_Base_Motion_0")
    up = earliest(axes(out, "GHE_Asc_Base_Motion_0"))[2]
    assert up == (0.0, 0.0, 1.0) or max(abs(a - b) for a, b in zip(up, (0, 0, 1))) < 1e-4, up
    home = earliest(pos)
    assert all(pos[f] == home for f in pos if f <= 60), "the lift moved before it was started"
    first = list(f32(v) for v in home)
    model = Item("translation", 0)
    model.start_translation(first, up, 24.0, 2.0, 0.0)
    for frame in range(61, 181):
        model.step()
        if frame in pos:
            close(pos[frame], model.position, 3e-4, f"frame {frame}")
    frozen = pos[180]
    assert all(pos[f] == frozen for f in pos if 180 <= f <= 240), "Exec_Move(0) did not stop the lift"
    assert abs(frozen[2] - (home[2] + 120 * float(DT) * 2.0)) < 1e-3, (frozen, home)
    again = Item("translation", 0)
    again.start_translation(frozen, up, 24.0, 2.0, 0.0)
    for frame in range(241, 331):
        again.step()
        if frame in pos:
            close(pos[frame], again.position, 3e-4, f"frame {frame}")
    over, going = results(out, "Test_IsOver"), results(out, "Test_IsMoving")
    assert not any(over.values()), "the lift reads as over on its way"
    assert going[min(going)] == 0 and going[54] == 0, "the lift reads as moving before any move"
    assert going[66] == 1 and going[186] == 1 and going[246] == 1, "Test_IsMoving after a start or a stop"
    started = [t for t, text in events(err, "ADD13290") if text.startswith("Exec_Move")]
    assert len(started) == 3, started
    print("ok  lift: nothing moves until the start at frame 60; 2 m/s along its up axis (the model's single-precision "
          "steps to 0.3 mm); a stop at 180 freezes it, Test_IsMoving stays true; a start at 240 goes on from there")


def door(folder):
    # AI_Mover_Door_Left_AscLeft: an automatic start, so applying its object starts it (no Exec_Move); 1 m (the
    # default distance) along the door's sight at 0.25 m/s; the leg ends in the update after 240, the next update
    # takes the point (A to B, no wait) and Test_IsOver holds from the leg's end
    out, err = run(folder, "--wog", "M08_RavensFlatSASStoRavensFlat", "--start", "128.152,52.45,-9,90", "--input",
                   "330 .", "--every", "10", "--object-state", "CG_Door_Left_AscLeft", "--object-matrix",
                   "CG_Door_Left_AscLeft", "--obj-apply", f"AI_Mover_Door_Left_AscLeft,1,{seconds(60)}",
                   *call("AI_Mover_Door_Left_AscLeft", "Test_IsOver", 0, 0, 10))
    pos = positions(out, "CG_Door_Left_AscLeft")
    sight = earliest(axes(out, "CG_Door_Left_AscLeft"))[1]
    home = earliest(pos)
    assert all(pos[f] == home for f in pos if f <= 60), "the door moved before its mover was applied"
    ev = events(err, "ADD13287")
    first = next(t for t, text in ev if text == "first update")
    leg = [t for t, text in ev if text.startswith("translation leg end")]
    point = [(t, text) for t, text in ev if text.startswith("point")]
    model = Item("translation", 0)
    model.start_translation(home, sight, 1.0, 0.25, 0.0)
    end = None
    for update in range(1, 400):
        model.step()
        if "leg" in model.events:
            end = update
            break
    assert leg and update_of(leg[0], first) == end, f"the leg ends in update {update_of(leg[0], first)}, the model {end}"
    assert point and update_of(point[0][0], first) == end + 1 and " atA 0 " in point[0][1] + " ", point
    assert " wait 0.0000 " in point[0][1]
    model = Item("translation", 0)
    model.start_translation(home, sight, 1.0, 0.25, 0.0)
    for frame in range(61, 331):
        model.step()
        if frame in pos:
            close(pos[frame], model.position, 3e-4, f"frame {frame}")
    over = results(out, "Test_IsOver")
    over_from = min(f for f, v in over.items() if v)
    assert not any(v for f, v in over.items() if f < over_from) and 60 + end - 10 < over_from <= 60 + end + 10, over_from
    assert abs(math.dist(pos[320], home) - 1.0) < 1e-3, "the door's leg isn't the metre"
    print(f"ok  door: applied at 60 it starts by itself; 1 m along its sight at 0.25 m/s, the leg ends in update {end}, "
          f"the point in {end + 1}; Test_IsOver holds from the end")


def reach(folder):
    # AI_Mover_01_HiddenDoor: the door GPE_Door_MetalCodeLockerRaven to POSE_HiddenDoor_P1 (0.07 m on) in 0.5 s,
    # linearly (the fraction before this update's step); stopped at frame 75 (0.25 s in: halfway), the door stays;
    # started at 90 it makes the leg again from where it is; the leg's end sets Test_IsOver (the counter below 0)
    # and Test_IsAtHalfCycle for two updates (the end, then the stop the next update makes)
    out, err = run(folder, "--wog", "M08_RavensFlatSASStoRavensFlat", "--start", "99.7,40.3,4.8,0", "--input", "180 .",
                   "--every", "3", "--object-state", "GPE_Door_MetalCodeLockerRaven,POSE_HiddenDoor_P1",
                   *call("0x53D03034", "Exec_Move", 1, 60), *call("0x53D03034", "Exec_Move", 0, 75),
                   *call("0x53D03034", "Exec_Move", 1, 90), *call("0x53D03034", "Test_IsOver", 0, 0, 3),
                   *call("0x53D03034", "Test_IsAtHalfCycle", 0, 0, 1))
    door_at = positions(out, "GPE_Door_MetalCodeLockerRaven")
    pose = earliest(positions(out, "POSE_HiddenDoor_P1"))
    home = earliest(door_at)
    assert all(door_at[f] == home for f in door_at if f <= 60) and abs(pose[1] - home[1] - 0.07) < 2e-4
    first = Item("reach", 0)
    first.start_reach(home, pose, 0.5)
    for frame in range(61, 76):
        first.step()
        if frame in door_at:
            close(door_at[frame], first.position, 3e-4, f"frame {frame}")
    halfway = door_at[75]
    assert 0 < halfway[1] - home[1] < 0.07 and all(door_at[f] == halfway for f in door_at if 75 <= f <= 90)
    second = Item("reach", 0)
    second.start_reach(halfway, pose, 0.5)
    ended = None
    for update in range(1, 120):
        second.step()
        frame = 90 + update
        if frame in door_at:
            close(door_at[frame], second.position, 3e-4, f"frame {frame}")
        if ended is None and "leg" in second.events:
            ended, schedule = update, []
        if ended is not None and update <= ended + 2:
            schedule.append((update, tuple(second.events), second.legs, second.reached))
    over, half = results(out, "Test_IsOver"), results(out, "Test_IsAtHalfCycle")
    over_from = min(f for f, v in over.items() if v)
    assert over_from == 90 + ended, f"Test_IsOver from frame {over_from}, the leg ends in update {ended} from 90"
    assert [f for f, v in half.items() if v] == [90 + ended, 90 + ended + 1], [f for f, v in half.items() if v]
    assert door_at[max(door_at)] == tuple(round(v, 4) for v in pose), (door_at[max(door_at)], pose)
    ev = events(err, "53D03034")
    first_update = next(t for t, text in ev if text == "first update")
    legs = [update_of(t, first_update) for t, text in ev if text.startswith("reach leg end")]
    stops = [text for _t, text in ev if text.startswith("reach stopped")]
    assert len(legs) == 1 and len(stops) == 1, (legs, stops)
    print(f"ok  reach: the door goes to POSE_HiddenDoor_P1 linearly, stops where Exec_Move(0) leaves it, starts again "
          f"from there; the leg ends in update {ended} of the second start, Test_IsOver from then, Test_IsAtHalfCycle for two frames")


def reach_auto(folder):
    # AI_Mover_Door_ExtRight_AscRight_Reclose: starts when its object first updates (no Exec_Move); one leg of 3 s;
    # the leg's end, the point taken in the next update (A to B, then the stop, which flags the end again), and
    # the point again in the one after (B to A): the sound state and the waits go round twice
    out, err = run(folder, "--wog", "M08_RavensFlatSASStoRavensFlat", "--start", "128.152,52.45,-9,90", "--input",
                   "260 .", "--every", "100", *call("0x53D01D02", "Test_IsOver", 0, 0, 1))
    ev = events(err, "53D01D02")
    first = next(t for t, text in ev if text == "first update")
    item = Item("reach", 0)
    item.start_reach((0, 0, 0), (0, 0, 1), 3.0)
    timeline = []
    for update in range(1, 260):
        item.step()
        if item.events:
            timeline.append((update, tuple(item.events)))
    leg_update = timeline[0][0]
    observed = [(update_of(t, first), text.split(" object")[0]) for t, text in ev
                if text.startswith(("reach leg end", "point", "reach stopped"))]
    expected = [(leg_update, "reach leg end"), (leg_update + 1, "point"), (leg_update + 1, "reach stopped"),
                (leg_update + 2, "point")]
    assert observed == expected, f"{observed} against {expected}"
    atas = [text.split(" atA ")[1] for _t, text in ev if text.startswith("point")]
    assert atas == ["0", "1"], f"the point goes B then A again: {atas}"
    over = results(out, "Test_IsOver")
    assert not any(v for f, v in over.items() if f < 20) and over[259] == 1
    print(f"ok  reach_auto: starts with no call; the leg ends in update {leg_update} (3 s), the point toggles twice "
          f"({leg_update + 1}, {leg_update + 2}), Test_IsOver holds")


def reach_cycle(folder):
    # Container_DoorB_1: reach to itself, one cycle (m_CountCycle isn't used: the cycle type is 1): two legs of
    # 1 s, the matrices swapped between them; the counter goes 1, 0, -1, and Test_IsOver holds only after the
    # second leg (a mover that stopped after one leg read as over a second too soon)
    out, err = run(folder, "--wog", "M04M05_FrontGatestoFrontSwamp", "--start", "-27.8,-19.4,-0.12,0", "--input",
                   "240 .", "--every", "100", *call("Container_DoorB_1", "Test_IsOver", 0, 0, 1),
                   *call("Container_DoorB_1", "Test_IsMoving", 0, 0, 1),
                   *call("Container_DoorB_1", "Test_IsAtHalfCycle", 0, 0, 1))
    ev = events(err, "81D0AF29")
    first = next(t for t, text in ev if text == "first update")
    item = Item("reach", 1)
    item.start_reach((0, 0, 0), (0, 0, 0), 1.0)
    timeline = []
    for update in range(1, 260):
        item.step()
        for name in item.events:
            timeline.append((update, name))
    observed = [(update_of(t, first), text.split(" object")[0]) for t, text in ev
                if text.startswith(("reach leg end", "point", "reach stopped"))]
    names = {"leg": "reach leg end", "point": "point", "stopped": "reach stopped"}
    expected = [(u, names[n]) for u, n in timeline]
    assert observed == expected, f"{observed} against {expected}"
    legs = [u for u, n in timeline if n == "leg"]
    assert len(legs) == 2 and legs[0] == legs[1] - legs[0], f"two legs of the same length: {legs}"
    # Test_IsAtHalfCycle is true after the first leg's update, then after the second leg's and the stop's
    over, half = results(out, "Test_IsOver"), results(out, "Test_IsAtHalfCycle")
    pulses = [f for f, v in sorted(half.items()) if v]
    gap = legs[1] - legs[0]
    assert len(pulses) == 3 and pulses[1] - pulses[0] == gap and pulses[2] - pulses[1] == 1, pulses
    over_from = min(f for f, v in over.items() if v)
    assert over_from == pulses[1], f"Test_IsOver from frame {over_from}, the second leg ends at {pulses[1]}"
    assert not over.get(pulses[0], 1) and not any(v for f, v in over.items() if f < over_from)
    print(f"ok  reach_cycle: legs end in updates {legs}, then the stop and the second toggle; Test_IsOver only after the second")


def wobble(folder):
    # WP_Finish_1's two movers (Container_DoorA_13 and Container_DoorB_13: 0.025 m along -X and +X with 5 degrees
    # about Z, endless, 1.1 s at point A): a leg takes 2 updates, the rotation (200 degrees a second, 3.33 a
    # frame) overshoots 5 degrees in the same 2; after the way there and back the object waits 1.1 s at A
    out, err = run(folder, "--wog", "M04M05_FrontGatestoFrontSwamp", "--start", "-27.8,-19.4,-0.12,0", "--input",
                   "330 .", "--every", "1", "--object-state", "Container_DoorB_13,Container_DoorA_13",
                   "--object-matrix", "Container_DoorB_13,Container_DoorA_13", "--obj-apply", f"0x5F10BC70,1,{seconds(60)}",
                   "--mdf-active", f"0x5F10BC70,0x45,0,1,{seconds(60)}", "--mdf-active", f"0x5F10BC70,0x45,1,1,{seconds(60)}")
    ev = events(err, "5F10BC70")
    firsts = [t for t, text in ev if text == "first update"]
    assert len(firsts) == 2 and firsts[0] == firsts[1], firsts
    first = firsts[0]
    item = Item("translation", -1, wait_a=1.1)
    item.start_translation((0, 0, 0), (1, 0, 0), 0.025, 1.0, 0.0, 5.0, 100.0, False)
    legs = []
    for update in range(1, 330):
        item.step()
        if "leg" in item.events:
            legs.append(update)
    observed = sorted({update_of(t, first) for t, text in ev if text.startswith("translation leg end")})
    assert observed[:len(legs)] == legs[:len(observed)] and len(observed) >= 4, f"{observed} against {legs}"
    rotation = sorted({update_of(t, first) for t, text in ev if text.startswith("rotation leg end")})
    assert rotation == observed, "the rotation's legs end with the translation's"
    atas = [text.split(" atA ")[1] for t, text in ev if text.startswith("point")][::2]
    assert atas[:4] == ["0", "1", "0", "1"], atas
    waits = [text.split(" wait ")[1].split(" ")[0] for t, text in ev if text.startswith("point")][::2]
    assert waits[:4] == ["0.0000", "1.1000", "0.0000", "1.1000"], waits
    for name, sign in (("Container_DoorB_13", 1), ("Container_DoorA_13", 1)):
        pos = positions(out, name)
        moved = sorted({round(math.dist(earliest(pos), pos[f]), 3) for f in pos if f > 70})
        assert moved[0] == 0.0 and abs(moved[-1] - 0.025) < 2e-3, (name, moved)
    heading = axes(out, "Container_DoorB_13")
    base = min(heading)
    degrees = sorted({round(math.degrees(abs(sight_turn(out, "Container_DoorB_13", base, f))), 1) for f in heading if f > 70})
    assert degrees[0] == 0.0 and abs(degrees[-1] - 6.7) <= 0.1, degrees
    print(f"ok  wobble: legs end in updates {legs[:4]}; point A to B with no wait, B to A with 1.1 s; the door shifts "
          f"0.025 m and turns 6.7 degrees at B, back to its start at A")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    names = sys.argv[1:] or ["continuous", "lift", "door", "reach", "reach_auto", "reach_cycle", "wobble"]
    with tempfile.TemporaryDirectory(prefix="zd-movers-") as temp:
        for name in names:
            folder = Path(temp) / name
            (folder / "save").mkdir(parents=True)
            (folder / "config").mkdir()
            globals()[name](folder)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
