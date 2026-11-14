#!/usr/bin/env python3
"""The lockpick application's picked-tier dots and its stick (docs/gpe/doors.md 11.6, deviations.md 13).

Two parts, both on the shipped data with scratch save and configuration folders; no pin or goal is written into game state
(the runs read the generated goals only to choose their input, as `door_minigames` does).

**The dots.** A three-pin lock's rings (`mc_lock_ring_1..3` of HUD_DRC_APPLICATION) each have a 180-frame timeline that
moves `mc_complete`, the green dot, along the ring's arc, one frame a degree; `LockRing.update` goes to the goal's frame and
sets the dot's `_alpha` to 100 once its pin is done. FIRe's rule for a script-set property (the exe: `0xAFDAE0` case 6
sets the node's `+0xDC` bit 0, `0xADE520` then drops every later PlaceObject move of it) left the dot wherever the first
lock of the session had put it, so the second opening's dots sat at the first one's goals. The run opens the Front Gates'
three-pin fence three times (cancelling between), completes tiers one and two each time with the mouse, and then replays the
game's own `updateLockPickEvent` stream through `zd_fire`: after each opening the dots must be where a fresh movie given
that opening's event alone puts them, and in the direction the pick had when its tier was picked.

**The stick.** `0x10207F80`'s stick branch: the pad's left stick, as the exe's io interface hands it over (`0xBB4260`: the axes
are sThumb / 32768 with no per-axis dead zone, the pad wrapper having zeroed XInput's when the device registers, `0xB82590`;
then the interface's radial threshold `0xBB3830`, 0.015 once the universe has reset, rescaling from it), becomes the vector
(x * l, 1 + (-y - 1) * l), l = its length, and the pick's angle is that vector's angle from (0, 1) about -z: a lever whose
deflection decides the angle, and 0 (the default) when the stick is at rest or inside the threshold. Constant deflections
are held and compared with that formula, including a slow sweep from the threshold outward (3, 5, 10, 15, 20, 25, 30, 40 %
of full among them: the pick follows the stick, it does not snap to the centre) and the release; nothing here is a deviation.
"""
import math
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

GATES = "M04M05_FrontGatestoFrontGatesSASshelter"
FENCE = ["--wog", GATES, "--teleport", "0.5,-99.25,-63,-6,0", "--give-item", "504,1"]
PICK = ["--wog", GATES, "--teleport", "0.5,-31.3,7.5,-0.13,103", "--give-item", "504,1"]
PIVOT = (430.0, 137.0)      # AppDoorPicking::displayUpdate's element position (0x10209350)
OPENINGS = 3
HOLD = 90                   # frames at a goal (a pin needs one second inside its tolerance)


def run(args, inputs):
    with tempfile.TemporaryDirectory(prefix="zd-lockpick-") as tmp:
        env = {**os.environ, "ZD_SAVE_DIR": f"{tmp}/save", "ZD_CONFIG_DIR": f"{tmp}/config"}
        result = subprocess.run([*HEADLESS, str(DATA), *args, "--input", inputs, "--drc", "--interact", "--hud",
                                 "--every", "6000"], cwd=ROOT, env=env, text=True, errors="replace",
                                capture_output=True)
    assert result.returncode == 0, result.stderr[-1500:]
    return result.stdout


def events(out):
    """Every updateLockPickEvent the game sent, as its nine arguments."""
    return [re.findall(r'"([^"]*)"', e) for e in re.findall(r"updateLockPickEvent\(([^\n]+)\)", out)]


def hold(angle_text):
    """The mouse held where the pick must point for a goal: the ring argument is 90 - the goal in degrees."""
    goal = (90 - float(angle_text)) * math.pi / 180
    return f"{HOLD} LMB pointer={.5 - .2 * math.sin(goal):.6f},{.355 + .2 * math.cos(goal):.6f};"


def opening(goals):
    """One opening: E at the lock, tiers one and two picked with the mouse (None: the opening only waits), then Q."""
    held = "".join(hold(goals[i]) for i in range(2)) if goals else f"{2 * HOLD} .;"
    return f"6 E;40 .;{held}6 Q;200 ."


def fence_run(played):
    """The game's run with `played` openings (their first two goals each) played and one more left idle."""
    script = ";".join([opening(goals) for goals in played] + [opening(None)])
    return run(FENCE, "60 .;" + script)


def dot_goals():
    """Each opening's ring arguments, learnt by running the openings before it with their picks."""
    played = []
    for k in range(OPENINGS):
        out = fence_run(played)
        sent = events(out)
        # the opening's first event (every opening starts with two undone tiers) is the one with no tier done
        starts = [e for e in sent if e[2] == "0.0" and e[5] == "0.0" and e[8] == "0.0"]
        assert len(starts) >= k + 1, f"opening {k + 1} never started: {len(starts)} start events"
        played.append(starts[k][0::3])
    return played


def play_all(goals):
    """The full run: the angle (radians) each tier was picked at, in order, and the events with both tiers done."""
    out = fence_run(goals)
    done = [e for e in events(out) if e[2] == "1.0" and e[5] == "1.0" and e[8] == "0.0"]
    # the angle a tier was picked at: the first row of the next pin
    changes = []
    last = None
    for pin, angle in re.findall(r"lockpick pin (\d) goal -?[\d.]+ angle (-?[\d.]+)", out):
        if last is not None and int(pin) == last + 1:
            changes.append((last, float(angle)))
        last = int(pin)
    return changes, done


def fire(sequence):
    """zd_fire's replay of HUD_DRC_APPLICATION: the dots of rings 1 and 2 after each update event of `sequence`."""
    tool = Path(os.environ.get("ZD_FIRE", ZOMBI.parents[3] / "zd_fire"))
    steps = []
    for update in sequence:
        steps += ["--event", "displayLockPickEvent", "1", "10", "", "10", "", "10", "", "10", "",
                  "--event", "updateLockPickEvent", *update, "--frames", "1",
                  "--tree", "_root.mc_lockpick.mc_lock_ring_1", "--tree", "_root.mc_lockpick.mc_lock_ring_2",
                  "--event", "displayLockPickEvent", "0"]
    with tempfile.TemporaryDirectory(prefix="zd-lockpick-fire-") as tmp:
        env = {**os.environ, "ZD_SAVE_DIR": f"{tmp}/save", "ZD_CONFIG_DIR": f"{tmp}/config"}
        result = subprocess.run([str(tool), str(DATA), "--run", "HUD_DRC_APPLICATION", "--frames", "2", *steps],
                                text=True, capture_output=True, env=env)
    assert result.returncode == 0, result.stderr[-1500:]
    assert "script errors: 0" in result.stdout, result.stdout[-1500:]
    dots = [(float(x), float(y)) for x, y in
            re.findall(r"clip #713 name=mc_complete at \(([-\d.]+), ([-\d.]+)\)", result.stdout)]
    assert len(dots) == 2 * len(sequence), (len(dots), len(sequence))
    return [dots[i:i + 2] for i in range(0, len(dots), 2)]


def direction(dot):
    """The dot's angle from the pick's pivot in the pick's own convention (positive to the left, 0 straight down)."""
    return math.degrees(math.atan2(-(dot[0] - PIVOT[0]), dot[1] - PIVOT[1]))


def dots():
    goals = dot_goals()
    changes, done = play_all(goals)
    assert len(done) >= OPENINGS, done
    assert [c[0] for c in changes[:2 * OPENINGS]] == [0, 1] * OPENINGS, changes
    done = done[:OPENINGS]
    together = fire(done)                     # the openings one after the other, in one movie
    for k, event in enumerate(done):
        alone = fire([event])[0]              # that opening in a fresh movie
        for ring in range(2):
            gap = math.hypot(together[k][ring][0] - alone[ring][0], together[k][ring][1] - alone[ring][1])
            assert gap < 0.01, (f"opening {k + 1}: the dot of tier {ring + 1} is at {together[k][ring]}, "
                                f"a fresh movie puts it at {alone[ring]}")
            picked = math.degrees(changes[2 * k + ring][1])
            seen = direction(together[k][ring])
            assert abs(picked - seen) < 14, (f"opening {k + 1} tier {ring + 1}: picked at {picked:.1f} degrees, "
                                              f"the dot is at {seen:.1f}")
    print("ok  lockpick dots: three openings, each tier's dot follows its goal and the pick's position when it was picked")


def lever(x, y):
    """0x10207F80's stick angle for the stick values the io interface hands over."""
    length = math.hypot(x, y)
    if length == 0:
        return 0.0
    vx, vy = x * length, (-y - 1) * length + 1
    angle = math.acos(max(-1.0, min(1.0, vy / math.hypot(vx, vy))))
    return max(-math.pi / 2, min(math.pi / 2, -angle if vx > 0 else angle))


THRESHOLD = 0.015  # io::Interface +4 once the universe's reset set it: m_ControlTweaks_DeadZonesPercentage of the data, 0.015 (0xBB4D00)


def pad(rawx, rawy):
    """io vt+0x30 (0xBB4260): sThumb / 32768 per axis (no per-axis dead zone), 0xBB7940's clamp to length 1, then 0xBB3830:
    under the threshold 0, otherwise rescaled to start from it."""
    x, y = (max(-1.0, min(1.0, r / 32768)) for r in (rawx, rawy))
    length = math.hypot(x, y)
    if length > 1:
        x, y, length = x / length, y / length, 1.0
    if length < THRESHOLD:
        return 0.0, 0.0
    scale = (length - THRESHOLD) / ((1 - THRESHOLD) * length)
    return x * scale, y * scale


def stick():
    cases = [(-16384, 0), (-9000, 0), (-5000, 0), (-7849, 0), (-7850, 0), (16384, 0), (-32768, 0), (0, -32768),
             (-16384, -16384), (12000, -20000), (-3000, -3000), (0, 0)]
    # a slow sweep from the centre outward to the left: 1 % (under the threshold), then 3, 5, 10, 15, 20, 25, 30, 40, 60, 100 %
    sweep = [(-round(32768 * f), 0) for f in (.01, .03, .05, .10, .15, .20, .25, .30, .40, .60, 1.0)] + [(0, 0)]
    cases += sweep
    steps = 20  # frames a deflection is held
    out = run(PICK, "60 .;6 E;40 .;" + "".join(f"{steps} pad:lx={lx} pad:ly={ly};" for lx, ly in cases) + "10 .")
    rows = {int(f): float(a) for f, a in
            re.findall(r"^\s*(\d+)\s+[\d.]+ drc .*lockpick pin 0 goal -?[\d.]+ angle (-?[\d.]+)", out, re.M)}
    assert rows, out[-1500:]
    # a row is printed when the line changes: carry each one forward
    held, last = {}, 0.0
    for frame in range(min(rows), 60 + 6 + 40 + steps * len(cases) + 20):
        last = rows.get(frame, last)
        held[frame] = last
    angles = []
    for i, (lx, ly) in enumerate(cases):
        # the step's first frame is 60 + 6 + 40 + steps * i; the application reads it in that frame's update
        # and the row shows it a frame later: the last row of the step is at its end
        row = 60 + 6 + 40 + steps * (i + 1)
        want = lever(*pad(lx, ly))
        got = held[row]
        if os.environ.get("ZD_CHECK_VERBOSE"):
            print(f"  stick {lx},{ly}: the pick {got:.5f}, formula {want:.5f}")
        assert abs(got - want) < 3e-4, f"stick {lx},{ly}: the pick is at {got:.5f}, 0x10207F80 gives {want:.5f}"
        angles.append(got)
    # the sweep: 0 under the threshold, then the pick follows every step outward (no jump, no plateau), and only the
    # release takes it back to 0
    swept = angles[len(cases) - len(sweep):]
    assert swept[0] == 0.0 and swept[-1] == 0.0, swept
    follow = swept[2:-1]  # from 5 % (the angle at 3 % is 0.0002 rad, under the printed digits)
    assert follow[0] > 0 and all(b > a for a, b in zip(follow, follow[1:])), f"the pick does not follow the stick: {follow}"
    assert follow[3] < 0.2, f"20 % of the stick: the pick should be at a few degrees, not {follow[3]:.3f} rad"
    print("ok  lockpick stick: the angle is the lever of the stick's deflection, 0 inside the threshold and at rest, and "
          "the pick follows a slow sweep from 5 % outward")


def main():
    stick()
    dots()


if __name__ == "__main__":
    main()
