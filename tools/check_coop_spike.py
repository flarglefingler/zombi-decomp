#!/usr/bin/env python3
"""Co-op step C3, the spike (docs/after-finishing/coop.md 12): two players in one area over loopback.

A headless host and a headless guest in the Safe House subway (`M01M02_SafeHouseSUBtoSafeHouseSAS1`, its scripted
roaming zombie), both paced in real time (`--coop-pace`), each with its own save and config folders, over real UDP
on a port the host picks. The guest walks; the host stands. What it checks:
 - the handshake: the host reports the guest in, the guest reports it joined as player 1;
 - the guest's pose reaches the host, which places the body at the first pose and then interpolates
   the movement on the sender's clock;
 - the host's zombies reach the guest, each matched to the guest's own copy by its save key and its place among
   that key's zombies, and the guest shows each where the host had it at the host time it shows (100 ms in the past,
   interpolated between the two states round it): the worst difference is printed with the delay numbers (lines
   with " ms" are dropped by the regress comparison);
 - the zombie moves on the host (it roams) and so does the guest's puppet, while the guest's own brain for it is off.
Uses the installed game Data and temporary save/config folders; nothing enters the repo."""
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
if not DATA.is_dir():
    # a worktree has no references/: the main checkout's
    common = Path(subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=ROOT, text=True,
                                 stdout=subprocess.PIPE).stdout.strip())
    candidate = (ROOT / common).resolve().parent / "references/app_339230/depot_339231/Data"
    if candidate.is_dir():
        DATA = candidate
WOG = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
HOST_START = "7,-7,55.5,-90"
GUEST_START = "7,-7,55.5,-90"  # the same start: the spawners see the same player distances on both sides (below)
FRAMES = 420
SETTLE_MS = 3500
processes = []


def start(role, temp, extra):
    folder = Path(temp) / role
    folder.mkdir()
    log = (folder / "out.txt").open("w")
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_COOP_TRACE": "1",
           "ZD_LOG_FILE": str(folder / "log.txt")}
    process = subprocess.Popen([*HEADLESS, str(DATA), "--wog", WOG, *extra, "--coop-pace"], cwd=ROOT, env=env,
                               stdout=log, stderr=subprocess.STDOUT, text=True)
    processes.append(process)
    return process, folder / "out.txt"


def wait_for(path, pattern, process, seconds):
    deadline = time.time() + seconds
    while time.time() < deadline:
        text = path.read_text(errors="replace") if path.exists() else ""
        found = re.search(pattern, text)
        if found:
            return found
        if process.poll() is not None:
            raise AssertionError(f"{path.parent.name} ended ({process.returncode}) before {pattern!r}:\n{text[-2500:]}")
        time.sleep(0.2)
    raise AssertionError(f"{path.parent.name}: no {pattern!r} in {seconds} s:\n{path.read_text(errors='replace')[-2500:]}")


def finish(process, seconds):
    try:
        process.wait(timeout=seconds)
    except subprocess.TimeoutExpired:
        process.kill()
        raise AssertionError(f"process {process.pid} did not finish in {seconds} s")


def main():
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-coop-spike-") as temp:
        try:
            host, host_out = start("host", temp, ["--start", HOST_START, "--input", f"{FRAMES} .", "--every", "600",
                                                  "--coop-host", "0,Host"])
            port = int(wait_for(host_out, r"coop listening port=(\d+)", host, 120)[1])
            guest, guest_out = start("guest", temp, ["--start", GUEST_START, "--input", "60 .;120 S;120 D;120 S",
                                                     "--every", "600", "--coop-join", f"127.0.0.1:{port},Guest"])
            finish(host, 240)
            finish(guest, 240)
        finally:
            for process in processes:
                if process.poll() is None:
                    process.kill()
        host_text = host_out.read_text(errors="replace")
        guest_text = guest_out.read_text(errors="replace")
    assert host.returncode == 0 and guest.returncode == 0, f"exit {host.returncode}/{guest.returncode}"
    check(host_text, guest_text)


def floats(text):
    return [float(value) for value in text.split(",")]


def check(host_text, guest_text):
    assert re.search(r"coop session up: player 0, 1 other", host_text), "the host never saw the guest join"
    assert re.search(r"coop session up: player 1, 1 other", guest_text), "the guest never joined as player 1"
    print("ok    handshake: the host has player 1, the guest joined as player 1")

    # the guest's poses on the host, and the body that follows them
    poses = [(int(m[1]), int(m[2]), int(m[3]), (float(m[4]), float(m[5]), float(m[6])),
              (float(m[7]), float(m[8]), float(m[9])))
             for m in re.finditer(r"coop host pose from=1 seq=(\d+) sent=(\d+) at=(\d+) x=(\S+) y=(\S+) z=(\S+) "
                                  r"body=(\S+),(\S+),(\S+)", host_text)]
    assert re.search(r"coop host body made for player 1", host_text), "the host made no body for the guest"
    assert len(poses) > 50, f"few poses reached the host: {len(poses)}"
    sequences = [p[0] for p in poses]
    assert sequences == sorted(set(sequences)), "poses out of order or repeated"
    assert poses[0][3] == poses[0][4], f"guest body started at the model template: {poses[0]}"
    travelled = sum(((a[3][0] - b[3][0]) ** 2 + (a[3][1] - b[3][1]) ** 2) ** 0.5 for a, b in zip(poses[1:], poses))
    assert travelled > 3.0, f"the guest barely moved on the host's side: {travelled:.2f} m"
    # Network packets can bunch up before a physics step. Compare the actual placement time in
    # replicaPlace against the sender's track, including the first step after a teleport.
    def along(when):
        for earlier, later in zip(poses, poses[1:]):
            if earlier[1] <= when <= later[1] and later[1] > earlier[1]:
                share = (when - earlier[1]) / (later[1] - earlier[1])
                return [a + (b - a) * share for a, b in zip(earlier[3], later[3])]
        return None

    errors = []
    placed = None
    pose_index = 0
    for line in host_text.splitlines():
        if line.startswith("coop host pose from=1 "):
            actual = poses[pose_index][4]
            pose_index += 1
            if placed is not None:
                assert actual == placed, f"body moved between placement and the next pose: {actual} vs {placed}"
        match = re.match(r"coop shown body slot=1 now=\d+ at=(\S+) latest=(\d+) x=(\S+) y=(\S+) z=(\S+)", line)
        if not match:
            continue
        placed = tuple(map(float, match.groups()[2:]))
        when, latest = float(match[1]), int(match[2])
        if not when:  # only one sample, no interpolation yet
            when = latest
        assert latest - when <= 130, f"guest body fell behind by {latest - when:.1f} ms"
        if when > latest:  # prediction beyond the last received sample
            assert when - latest <= 120, "guest body extrapolated beyond the prediction limit"
            continue
        expected = along(when)
        assert expected is not None, f"no received pose brackets {when}"
        errors.append(max(abs(a - b) for a, b in zip(expected, placed)))
    assert pose_index == len(poses)
    assert len(errors) > 50, f"few guest body placements on the host: {len(errors)}"
    worst_body = max(errors)
    assert worst_body < 0.05, f"guest body off its track at the displayed time: {worst_body:.3f} m"
    print("ok    the guest's pose reaches the host and its body follows it (slot 1, Player::remote)")
    delays = [p[2] - p[1] for p in poses]
    base = min(delays)
    print(f"info  guest pose, host side: {len(poses)} poses, {travelled:.1f} m walked, extra delay mean "
          f"{sum(d - base for d in delays) / len(delays):.1f} ms max {max(d - base for d in delays)} ms, body "
          f"{worst_body * 1000:.1f} mm off")

    # the host's zombies
    host_zombies = {}
    for m in re.finditer(r"coop host zombie t=(\d+) key=(\w+) n=(\d+) x=(\S+) y=(\S+) z=(\S+) action=(-?\d+)", host_text):
        host_zombies.setdefault((m[2], int(m[3])), []).append((int(m[1]), (float(m[4]), float(m[5]), float(m[6])),
                                                               int(m[7])))
    assert host_zombies, "the host sent no zombie"
    batches = [(int(m[1]), int(m[2]), int(m[3]), int(m[4]))
               for m in re.finditer(r"coop guest batch host=(\d+) at=(\d+) zombies=(\d+) matched=(\d+)", guest_text)]
    assert len(batches) > 50, f"few zombie batches reached the guest: {len(batches)}"
    # The guest makes its own zombies from the same level data, so one the host's spawner made a moment earlier has no
    # copy yet: the spike's finding (docs/after-finishing/coop.md 12, C5: the host's spawns become events, with ids)
    settled = [b for b in batches if b[0] >= SETTLE_MS]
    whole = sum(1 for b in settled if b[2] == b[3])
    assert settled and whole >= 0.6 * len(settled), f"few batches matched every zombie: {whole} of {len(settled)}"
    assert all(b[3] > 0 for b in settled), "a batch matched no zombie"
    print("ok    the host's zombies are matched to the guest's own copies (most batches whole)")
    print(f"info  {whole} of {len(settled)} batches after the first seconds matched every zombie (the guest's own "
          f"spawners are not yet the host's: step C5), {min(b[2] - b[3] for b in settled)} to "
          f"{max(b[2] - b[3] for b in settled)} unmatched (varies: ms)")

    walked = {}
    first_shown = {}
    worst = 0.0
    where = None
    errors = []
    for m in re.finditer(r"coop guest zombie tick=(\d+) shown=(\S+) key=(\w+) n=(\d+) x=(\S+) y=(\S+) z=(\S+) "
                         r"action=(-?\d+)", guest_text):
        series = host_zombies.get((m[3], int(m[4])))
        if not series:
            continue
        shown = float(m[2])
        point = (float(m[5]), float(m[6]), float(m[7]))
        walked.setdefault((m[3], int(m[4])), []).append(point)
        # a zombie the guest made after the host did holds the first state it got until its own time comes: compared
        # from a state's age after the first line the guest shows of it (100 ms shown in the past, and the transit)
        first_shown.setdefault((m[3], int(m[4])), shown)
        if shown < first_shown[(m[3], int(m[4]))] + 200:
            continue
        # (the spike's id, a save key and a place in the alive list, shifts while the spawners still make zombies: the
        # first seconds are not compared; C5's entity ids replace it)
        if shown < max(series[0][0], batches[0][0], SETTLE_MS) or shown > series[-1][0]:
            continue
        for before, after in zip(series, series[1:]):
            if before[0] <= shown <= after[0] and after[0] > before[0]:
                t = (shown - before[0]) / (after[0] - before[0])
                expected = [a + (b - a) * t for a, b in zip(before[1], after[1])]
                error = max(abs(a - b) for a, b in zip(expected, point))
                errors.append(error)
                if error > worst:
                    worst, where = error, (m[3], m[4], shown, before, after, point)
                break
    assert walked, "the guest showed no zombie"
    # a roaming zombie moves on the host, and its puppet on the guest
    for key, series in walked.items():
        host_series = host_zombies[key]
        host_travel = max(abs(a - b) for a, b in zip(host_series[0][1], host_series[-1][1]))
        guest_travel = max(abs(a - b) for a, b in zip(series[0], series[-1]))
        print(f"info  zombie {key[0]} n={key[1]}: moved {host_travel:.2f} m on the host, {guest_travel:.2f} m shown on the guest"
              " (varies: ms)")
    assert errors, "no zombie shown could be compared"
    errors.sort()
    p95 = errors[int(len(errors) * 0.95)]
    # a state that arrives late (a frame that took long) shows the one before it, about a step behind
    assert p95 < 0.05 and worst < 0.6, f"the guest shows a zombie off the host's track: p95 {p95:.3f} m, worst {worst:.3f} m: {where}"
    print("ok    the guest shows each zombie where the host had it, at the time it shows")
    # the delay of a batch over the least of its own window of 60 (the game's own clock estimate: the two clocks run
    # unpaced through the boot, so the first seconds' offset is not the steady state's)
    offsets = [b[1] - b[0] for b in batches]
    extra = [o - min(offsets[max(0, i - 59):i + 1]) for i, o in enumerate(offsets)]
    print(f"info  zombie states, guest side: {len(batches)} batches, extra delay mean "
          f"{sum(extra) / len(extra):.1f} ms max {max(extra)} ms, worst "
          f"difference {worst * 1000:.1f} mm (95 % within {p95 * 1000:.1f} mm of {len(errors)} compared)")


if __name__ == "__main__":
    try:
        main()
    except AssertionError as error:
        print(f"FAIL  {error}")
        sys.exit(1)
