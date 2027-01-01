#!/usr/bin/env python3
"""MPR on a non-finite pair: the exe's hang, and our guard (docs/deviations.md 15, docs/formats/motion_library.md 8.5).

The maintainer's live play froze with the main thread in `mot::mprOverlap`: a zombie burning to death started its ragdoll
(`PhysicsBody::setMoveMode` -> `ignoreOverlappedBodies`), which queries the world with its body's box, and that box was
centred at (-311.32, 113.96, NaN). The exe's MPR (0x91ACF0, the box-capsule pair and every pair with a hull) ends only
on tests that are CMPLEPS / CMPLTPS (false on a NaN) and has no counter, so a NaN pair never ends it: the exe hangs on
the same input. `zd_physics --motion-non-finite-check` makes that query against capsules, one at the freeze's place:

 - ZD_MPR_UNGUARDED=1 (the exe's behaviour): the run never gets past the freeze's query, and the check kills it;
 - with the guard (a non-finite lane, or 1,024 steps of a loop, leaves the pair as no overlap): every query ends, the
   non-finite ones with no hit, the finite ones at the same places with theirs.

`--motion-mpr-sweep` is 30,000 random finite pairs (box-capsule and every pair with a hull): guarded and unguarded give
the same counts, and the most steps either loop took is far under the cap.
"""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
PHYSICS = ZOMBI.parents[3] / "zd_physics"  # ZOMBI.app/Contents/MacOS/ZOMBI: the build directory is four up

HANG_SECONDS = 10  # the unguarded run is given this long; the guarded ones end in well under a second
STEP_CAP = 1024


def run(*args, unguarded=False, stats=False, timeout=120):
    env = {**os.environ}
    env.pop("ZD_MPR_UNGUARDED", None)
    env.pop("ZD_MPR_STATS", None)
    if unguarded:
        env["ZD_MPR_UNGUARDED"] = "1"
    if stats:
        env["ZD_MPR_STATS"] = "1"
    return subprocess.run([str(PHYSICS), str(DATA), *args], env=env, text=True, errors="backslashreplace",
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)


def main():
    assert PHYSICS.is_file(), f"build zd_physics first: {PHYSICS}"
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"

    # Without the guard: the freeze's own query (centre z NaN, at a capsule) never ends. The run is killed at the timeout
    # (subprocess.run kills its child); the queries before it have answered
    try:
        run("--motion-non-finite-check", unguarded=True, timeout=HANG_SECONDS)
    except subprocess.TimeoutExpired as hang:
        printed = (hang.stdout or b"").decode(errors="replace") if isinstance(hang.stdout, bytes) else (hang.stdout or "")
        assert "finite box on the far capsule: hit 1 ok" in printed, printed
        assert "centre z NaN (the freeze's): hit" not in printed, "the exe's MPR ended on a NaN box: " + printed
        assert "centre z NaN (the freeze's): " in printed, printed
        print(f"ok  the exe's MPR on the freeze's NaN box: no end after {HANG_SECONDS} s (its loops have no counter, "
              "every test is false on a NaN)")
    else:
        raise AssertionError("the unguarded MPR ended on a NaN box: the hang isn't reproduced")

    # With the guard: every query ends, the non-finite ones with no overlap
    done = run("--motion-non-finite-check", timeout=30)
    assert done.returncode == 0, done.stdout + done.stderr
    lines = [l for l in done.stdout.splitlines() if l.startswith("non-finite query")]
    assert len(lines) == 8 and all(l.endswith(" ok") for l in lines), done.stdout
    assert any("(the freeze's): hit 0 ok" in l for l in lines)
    hits = [l for l in lines if "hit 1 ok" in l]
    assert len(hits) == 3, f"the finite queries are the three that hit: {hits}"
    print(f"ok  guarded: {len(lines)} queries end, the NaN and infinite ones with no overlap, the finite ones still hit")

    # The guard changes no finite answer, and is far from its cap
    guarded = run("--motion-mpr-sweep", stats=True)
    unguarded = run("--motion-mpr-sweep", unguarded=True)
    assert guarded.returncode == 0 and unguarded.returncode == 0, guarded.stderr + unguarded.stderr
    assert guarded.stdout == unguarded.stdout, guarded.stdout + unguarded.stdout
    rows = [l for l in guarded.stdout.splitlines() if l.startswith("mpr sweep")]
    assert len(rows) == 5, guarded.stdout
    most = re.search(r"most portal steps (\d+), most refinement steps (\d+)", guarded.stderr)
    assert most, guarded.stderr
    portal, refine = int(most.group(1)), int(most.group(2))
    assert max(portal, refine) < STEP_CAP // 16, f"{portal} / {refine} steps: the cap {STEP_CAP} isn't far enough"
    print(f"ok  30,000 random finite pairs: the same overlaps with and without the guard ({rows[0].split(': ')[1]} ...), "
          f"at most {portal} portal and {refine} refinement steps against the cap of {STEP_CAP}")


if __name__ == "__main__":
    main()
    sys.exit(0)
