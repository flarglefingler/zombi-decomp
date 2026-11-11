#!/usr/bin/env python3
"""The zones' overlap pairs are the physics library's, made by the step after the object pass (docs/formats/
census.md 4, deviations.md T26 (5)): a zone is a keyframed phantom body of "Physics Zde World" with the zone's sphere or box
(0x75CC90, 0x75EC10), carried to its object's transform by the world's pre-frame (0x75E4E0), paired by the library's
broadphase and narrow phase (the shapes' overlap), and ZDE_OverlapSnPBvBvGetAll* walks the pairs the last step left (0x7752E0).
The engine had paired the bodies' world bounding boxes at the query.

Real shipped zones, M01's Safe House (M01M02_SafeHouseRoomSASS): the door GPE_Door_WoodSafehouse($DAD)'s zone (layer 2, a box
of 1.26 x 2.5 x 2.5 m turned a quarter) against the player's layer-2 sphere (Puppet_HM_First_0, radius 2.5 at z + 0.5):

  shapes     the player is teleported over a grid round the door and the pair is read after each step: it exists exactly
             when the sphere and the oriented box overlap (computed here from the zone's data and the object's axes). The
             grid has points where the two bounding boxes overlap and the shapes do not (the sphere's corner against the
             box's), which the bounding-box pairing reported;
  carried    the pairs are read after the step that carried the player's bodies: the pair is there in the frame after the
             teleport, not before (ZD_ZONE_TRACE: the query of the frame the player jumps in still sees the old pose);
  none       a zone not yet carried sits at the origin with no pairs (the zone-query of the first frame).

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
import math
from pathlib import Path
import re
import tempfile

from check_saves import run
import os
import subprocess
from check_saves import DATA, ROOT
from zombi_app import HEADLESS


def run_with_stderr(folder, *args, **env):
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="backslashreplace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), **env},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr

WORLD = "M01M02_SafeHouseRoomSASS"
DOOR = "GPE_Door_WoodSafehouse($DAD)"
CREATURE = "38D02091"  # a body standing beside the door, always paired with it
RADIUS, LIFT = 2.5, 0.5  # Puppet_HM_First_0: radius 2.5 at z 0.5
HOLD = 4  # frames per grid point


def vec(text):
    return tuple(map(float, text.split(",")))


def read_zone(line):
    m = re.search(r"center (\S+) radius \S+ min (\S+) max (\S+) axes (\S+) (\S+) (\S+) at (\S+) body (\S+) pairs (\d+):(.*)$", line)
    center, lo, hi, ax, ay, az, at, body, n, keys = m.groups()
    return {"center": vec(center), "min": vec(lo), "max": vec(hi), "axes": (vec(ax), vec(ay), vec(az)), "at": vec(at),
            "body": vec(body), "keys": keys.split()}


def box(zone):
    """(centre in the world, half extents, axes) of the zone's box (0x75E6E0: centre + half + min)"""
    half = tuple((b - a) * 0.5 for a, b in zip(zone["min"], zone["max"]))
    local = tuple((c + h) + a for c, h, a in zip(zone["center"], half, zone["min"]))
    ax, ay, az = zone["axes"]
    world = tuple(zone["at"][i] + local[0] * ax[i] + local[1] * ay[i] + local[2] * az[i] for i in range(3))
    return world, half, zone["axes"]


def sphere_box_distance(point, zone):
    centre, half, axes = box(zone)
    d = [point[i] - centre[i] for i in range(3)]
    out = 0.0
    for k in range(3):
        local = sum(d[i] * axes[k][i] for i in range(3))
        out += max(abs(local) - half[k], 0.0) ** 2
    return math.sqrt(out)


def aabb_overlap(point, zone):
    """the sphere's bounding box against the oriented box's"""
    centre, half, axes = box(zone)
    extent = [sum(abs(axes[k][i]) * half[k] for k in range(3)) for i in range(3)]
    return all(abs(point[i] - centre[i]) <= extent[i] + RADIUS for i in range(3))


def main():
    with tempfile.TemporaryDirectory(prefix="zd-zone-pairs-") as scratch:
        folder = Path(scratch)
        # The zone's data first (a run with the player far away)
        log = run(folder / "zone", "--wog", WORLD, "--start", "-77.5,11.156,57.922,0", "--input", "10 .", "--every", "30",
                  "--zone-pairs", DOOR)
        rows = [l for l in log.splitlines() if "zone-pairs" in l and DOOR in l]
        zone = read_zone(rows[-1])
        centre, half, _ = box(zone)
        z = zone["at"][2]
        # The grid: the points round the box where the two models disagree and where they agree
        both, neither, corner = [], [], []
        step = 0.5
        for ix in range(-14, 15):
            for iy in range(-14, 15):
                p = (centre[0] + ix * step, centre[1] + iy * step, z + LIFT)
                d = sphere_box_distance(p, zone)
                if abs(d - RADIUS) < 0.05:
                    continue
                inside = d < RADIUS
                bb = aabb_overlap(p, zone)
                (both if inside else (corner if bb else neither)).append(p)
        assert len(corner) >= 6, f"the grid has {len(corner)} corner points"
        pick = both[::max(1, len(both) // 10)][:10] + neither[::max(1, len(neither) // 10)][:10] + corner[::max(1, len(corner) // 16)][:16]
        args = ["--wog", WORLD, "--start", "-77.5,11.156,57.922,0", "--input", f"{HOLD * len(pick) + 30} .", "--every", "1",
                "--zone-pairs", DOOR]
        for k, p in enumerate(pick):
            args += ["--teleport", f"{(20 + k * HOLD) / 60:.6f},{p[0]:.4f},{p[1]:.4f},{p[2] - LIFT:.4f},0"]
        log = run(folder / "sweep", *args)
        lines = {}
        for l in log.splitlines():
            m = re.match(r"\s*(\d+)\s+[\d.]+ zone-pairs " + re.escape(DOOR) + r"\[0\]", l)
            if m:
                lines[int(m[1])] = read_zone(l)
        wrong, wrong_box = [], []
        for k, p in enumerate(pick):
            frame = 20 + k * HOLD + HOLD - 1
            keys = [x for x in lines[frame]["keys"] if x != CREATURE]
            paired = bool(keys)
            shape = sphere_box_distance(p, zone) < RADIUS
            if paired != shape:
                wrong.append((p, paired, shape))
            if paired and aabb_overlap(p, zone) and not shape:
                wrong_box.append(p)  # the bounding boxes' pairing
        assert not wrong, f"the pair is not the shapes' overlap at {wrong[:4]}"
        assert not wrong_box, f"the pair follows the bounding boxes at {wrong_box[:4]}"
        assert sum(aabb_overlap(p, zone) and sphere_box_distance(p, zone) >= RADIUS for p in pick) >= 6
        print(f"ok  shapes: {len(pick)} grid points round the door's zone ({len(corner)} where the bounding boxes overlap "
              f"and the shapes do not): the pair is the sphere-box overlap at every one")

        # Carried by the step: the player's object jumps in update 40 (the teleport asked at 40 is made before it), its
        # zone is carried by that frame's pre-frame and paired by that step; the pairs a frame's object pass queries
        # (the print at the start of the frame) are the last step's: absent at 40, there at 41
        jump = [p for p in pick if sphere_box_distance(p, zone) < RADIUS][0]
        args = ["--wog", WORLD, "--start", "-77.5,11.156,57.922,0", "--teleport",
                f"{40 / 60:.6f},{jump[0]:.4f},{jump[1]:.4f},{jump[2] - LIFT:.4f},0", "--input", "60 .", "--every", "1",
                "--zone-pairs", DOOR, "--object-state", "PC_Actor"]
        log, err = run_with_stderr(folder / "carried", *args, ZD_ZONE_TRACE="1")
        moved = [int(f) for f, x in re.findall(r"^\s*(\d+)\s+[\d.]+ object-state PC_Actor\.obj .* at (\S+?),", log, re.M)
                 if float(x) > -70]
        end = {}
        for l in log.splitlines():
            m = re.match(r"\s*(\d+)\s+[\d.]+ zone-pairs " + re.escape(DOOR) + r"\[0\]", l)
            if m:
                end[int(m[1])] = [x for x in read_zone(l)["keys"] if x != CREATURE]
        assert not end[40] and end[41], f"the pairs at 40 and 41: {end[40]}, {end[41]}"
        assert moved and moved[0] == 41, f"the object-state shows the jump at {moved[:1]}"
        print("ok  carried: the player's zone, jumped in update 40, is paired by that frame's step: absent from the pairs the "
              "object pass of frame 40 reads, there in frame 41's")

        # A zone not yet carried: an object that enters the world is queried before the step that carries it
        fresh = []
        for l in err.splitlines():
            m = re.match(r"zone-query (\w+) frame (\d+) body (\S+) object (\S+) reports(.*)$", l)
            if m and m[3] == "0.0000,0.0000,0.0000" and m[4] != m[3]:
                fresh.append((m[1], int(m[2]), m[5].strip()))
        assert fresh and all(not r for _k, _f, r in fresh), f"zones queried before their first step: {fresh[:3]}"
        print(f"ok  none: {len(fresh)} queries met a zone whose object had entered the world but whose body was not carried "
              f"yet (at the origin): no pairs")


if __name__ == "__main__":
    main()
