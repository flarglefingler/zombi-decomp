#!/usr/bin/env python3
"""Do two builds give byte-identical output? (docs/performance_report.md, the compiler experiments.)

An optimisation, a compiler flag or a new compiler must leave the regression output identical
(docs/conventions.md, 5). tools/regress.sh compares a build with stored baselines; this compares two
builds with each other, on a chosen handful of regress.sh's cases, and needs no baselines: the
renders pixel for pixel, the texts byte for byte. The cases are regress.sh's own lines (RENDERS and
TEXTS), picked by name. The default set leans on floating point: the bit-exact goldens (MOTION's
collision, the sound RNG, FIRe's tessellation...), some headless gameplay and a few renders.

    tools/perf_identical.py --a engine/build --b engine/build-o3
    tools/perf_identical.py --a engine/build --b engine/build-lto --case motion_ccd --case safehouse_play

Each run gets its own scratch save and config folders (ZD_SAVE_DIR, ZD_CONFIG_DIR). Outputs go to
out/perf/identical/<a|b>/ (git-ignored). Exit status 1 when anything differs.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))

DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
if not DATA.is_dir():
    common = subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=ROOT, text=True, capture_output=True).stdout.strip()
    candidate = (ROOT / common).resolve().parent / "references/app_339230/depot_339231/Data"
    if candidate.is_dir():
        DATA = candidate

DEFAULT_CASES = [
    # bit-exact goldens against the exe's own arithmetic
    "motion_tribox", "motion_pairs", "reaper_golden", "geo_ray", "motion_ccd", "render_sort", "occluders",
    "fire_tess", "fire_ramp", "fire_number", "fire_matrix", "sound_rng", "sound_kit", "nav_edge_geometry",
    # headless gameplay: the player, physics, the gamecode, the sound world
    "player_walk", "player_sprint", "player_torch", "player_vault", "pad_aim_fire", "safehouse_wire_sparks",
    # renders
    "safehouse_play", "nursery_decals", "weather_rain_heavy", "tower_helicopter_flare", "thunder_strike",
]
FILTER = re.compile(r" ms\b|[0-9]+ archives|^[0-9-]+ [0-9:.]+ ")


def cases():
    """regress.sh's RENDERS and TEXTS: {name: (kind, env, args-or-command)}."""
    found = {}
    block = None
    for line in (ROOT / "tools/regress.sh").read_text().splitlines():
        if line.startswith("RENDERS=("):
            block = "render"
        elif line.startswith("TEXTS=("):
            block = "text"
        elif line.startswith(")"):
            block = None
        elif block and re.match(r'^\s+"[^"]+"\s*$', line):
            fields = line.strip().strip('"').split("|")
            if block == "render" and len(fields) >= 3:
                found[fields[0]] = ("render", fields[1], "|".join(fields[2:]))
            elif block == "text":
                found[fields[0]] = ("text", "", "|".join(fields[1:]))
    return found


def run_case(name, spec, build, outdir):
    kind, env_text, args_text = spec
    app = build / "ZOMBI.app/Contents/MacOS/ZOMBI"
    scratch = Path(tempfile.mkdtemp(prefix=f"perf_identical_{name}_"))
    env = dict(os.environ)
    env.update({"ZD_SAVE_DIR": str(scratch), "ZD_CONFIG_DIR": str(scratch / "config")})
    env["ZD_ZOMBI"] = str(app)
    env["ZD_SOUND"] = str(build / "zd_sound")
    env["ZD_DUMP"] = str(build / "zd_dump")
    env["ZD_DATA"] = str(DATA)
    try:
        if kind == "render":
            # (regress.sh splits the words first: a ~ inside a word stands for a space the input script needs)
            for assignment in env_text.split():
                key, _, value = assignment.replace("~", " ").partition("=")
                env[key] = value
            cmd = [str(app), "--data", str(DATA), "--size", "1280x720", *[w.replace("~", " ") for w in args_text.split()],
                   "--screenshot", str(outdir / f"{name}.png")]
            subprocess.run(cmd, cwd=ROOT, env=env, stdout=(outdir / f"{name}.log").open("w"), stderr=subprocess.STDOUT)
            return
        words = [w.replace("~", " ") for w in args_text.split()]
        tool, rest = words[0], words[1:]
        if tool.startswith("check_"):
            cmd = [sys.executable, str(ROOT / "tools" / tool), *rest]
        elif tool == "ZOMBI":
            cmd = [str(app), rest[0], str(DATA), *rest[1:]]
        else:
            cmd = [str(build / tool), str(DATA), *rest]
        done = subprocess.run(cmd, cwd=ROOT, env=env, text=True, capture_output=True)
        lines = [ln for ln in done.stdout.splitlines() if not FILTER.search(ln)]
        lines += [ln for ln in done.stderr.splitlines() if not FILTER.search(ln)]
        (outdir / f"{name}.txt").write_text("\n".join(lines) + "\n")
    finally:
        shutil.rmtree(scratch, ignore_errors=True)


def same_image(a, b):
    if a.read_bytes() == b.read_bytes():
        return True
    try:
        import numpy as np
        from PIL import Image
        return bool((np.asarray(Image.open(a).convert("RGBA")) == np.asarray(Image.open(b).convert("RGBA"))).all())
    except ImportError:
        return False


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--a", required=True, help="build directory A (e.g. engine/build)")
    parser.add_argument("--b", required=True, help="build directory B")
    parser.add_argument("--case", action="append", help="a regress.sh case name (any number; default: the FP-heavy set)")
    parser.add_argument("-j", type=int, default=3)
    opts = parser.parse_args()
    available = cases()
    names = opts.case or DEFAULT_CASES
    missing = [n for n in names if n not in available]
    if missing:
        print("unknown cases:", ", ".join(missing), file=sys.stderr)
        return 2
    out = ROOT / "out/perf/identical"
    dirs = {}
    for label, path in (("a", opts.a), ("b", opts.b)):
        dirs[label] = out / label
        shutil.rmtree(dirs[label], ignore_errors=True)
        dirs[label].mkdir(parents=True)
    builds = {"a": (ROOT / opts.a).resolve(), "b": (ROOT / opts.b).resolve()}
    jobs = [(n, label) for n in names for label in "ab"]
    with ThreadPoolExecutor(opts.j) as pool:
        list(pool.map(lambda j: run_case(j[0], available[j[0]], builds[j[1]], dirs[j[1]]), jobs))
    failed = 0
    for n in names:
        ext = "png" if available[n][0] == "render" else "txt"
        a, b = dirs["a"] / f"{n}.{ext}", dirs["b"] / f"{n}.{ext}"
        if not a.is_file() or not b.is_file():
            print(f"FAIL  {n}: no output ({'A' if not a.is_file() else 'B'})")
            failed += 1
        elif (same_image(a, b) if ext == "png" else a.read_bytes() == b.read_bytes()):
            print(f"same  {n}" + ("" if ext == "png" else f" ({len(a.read_text().splitlines())} lines)"))
        else:
            print(f"DIFF  {n}: {a} {b}")
            failed += 1
    print(f"{len(names) - failed} of {len(names)} identical")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
