#!/usr/bin/env python3
"""Performance benchmark harness (docs/performance_report.md, docs/after-finishing/performance.md).

Runs a fixed set of scenes through ZOMBI's own offscreen frame loop (`--front-end-play` with
`--bench`: the window's update, then the window's render encoded and committed offscreen with three
frames in flight, no present) and reports, per scene:

  * the CPU time per frame split by phase (ZD_CPU_PROFILE), the process's CPU time, retired
    instructions and cycles per frame (these hold up on a loaded or throttled machine; wall-clock
    frame times do not), the sound mixer's time, the CPU's wait for the GPU;
  * the GPU time per pass (ZD_PROFILE, a second run: it perturbs the CPU numbers);
  * draws, triangles, state changes and binds per frame;
  * the memory: footprint, peak, the GPU's allocated size, the caches' counts, the render targets;
  * heap allocations per frame (and with --alloc-sites, by call stack);
  * with --sample, the CPU hot spots (macOS `sample`), inclusive and exclusive, per thread.

Every number comes with the machine's conditions (load average, thermal state, the other busy
processes). Nothing here touches the user's saves or settings: every run gets its own scratch
save and config folders. Scenes are fixed (the same level state, start, input and frame counts), so
two runs of one build, or of two builds, compare.

    tools/perf_bench.py                         # every scene, CPU and GPU runs, table to stdout
    tools/perf_bench.py --scene safehouse --scene circus
    tools/perf_bench.py --sample --scene horde  # also the hot spots
    tools/perf_bench.py --alloc-sites --scene safehouse
    tools/perf_bench.py --label o3 --bin engine/build-o3/ZOMBI.app/Contents/MacOS/ZOMBI
    tools/perf_bench.py --compare out/perf/base.json out/perf/new.json

Results go to out/perf/<label>.json (git-ignored). Set ZD_SAVE_DIR and ZD_CONFIG_DIR on the command
line as the project's rules say; the harness gives the game its own scratch ones either way.
"""

import argparse
import datetime
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
from zombi_app import ZOMBI  # noqa: E402

DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
if not DATA.is_dir():
    common = Path(subprocess.run(["git", "rev-parse", "--git-common-dir"], cwd=ROOT, text=True,
                                 capture_output=True).stdout.strip())
    candidate = (ROOT / common).resolve().parent / "references/app_339230/depot_339231/Data"
    if candidate.is_dir():
        DATA = candidate

# name: (what, ZOMBI arguments, input script, warm-up frames, measured frames, extra ZOMBI flags)
# The arguments are the project's own scene recipes (tools/regress.sh, the check_*.py scripts). The input
# script is --front-end-play's text (docs/engine.md): `frames keys mouseX,mouseY`, steps joined by `;`.
# 60 frames are a second of game time.
LOOK = "60 . 24,0;60 . -24,0;"
LOOK_LOOP = "150 W;" + LOOK + "100 S;" + LOOK
# twelve cycles A -> B -> A, a load every 8 s (480 frames)
LOAD_LOOP = []
for _cycle in range(12):
    LOAD_LOOP += ["--play-load", f"{8 * (2 * _cycle + 1)},M02_SupermarketEXTtoSupermarketSAS1",
                  "--play-load", f"{8 * (2 * _cycle + 2)},M01M02_SafeHouseRoomSASS"]
WALKING = ("soak_safehouse", "safehouse", "nursery", "palace", "tower", "rain", "street")
SCENES = {
    "safehouse": (
        "Safe House room, generator on, torch lit, walking and looking around",
        ["--wog", "M01M02_SafeHouseRoomSASS", "--play", "--play-generator", "--play-torch-full"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "horde": (
        "Front Gates, the lockpick horde's waves running (check_horde_trigger.py), the zombies after the player",
        ["--wog", "M04M05_FrontSwamptoFrontGates", "--play", "--play-start", "6.034,21.67,-0.1,180",
         "--play-mission", "activate,4,4,0.1", "--play-give-item", "504,1",
         "--play-teleport", "2,8,18,-0.1,180", "--play-teleport", "4,3.68,22.44,0.16,180",
         "--play-teleport", "8,-10.55,26.63,-0.1,180"],
        "1100 .", 500, 600, []),
    "circus": (
        "Church Circus arena, the first wave in the ring (circus_arena_flares up to the waves)",
        ["--wog", "M14_ChurchCircustoChurchCatacombs", "--play", "--play-start", "99.5,12,-0.6,270",
         "--play-profile", "rebirth", "--play-give-item", "532,1", "--play-give-item", "520,1",
         "--play-give-item", "3,5", "--play-give-item", "103,12", "--play-mission", "activate,14,1,0.1",
         "--play-teleport", "2,113.178,12.096,-0.6,270", "--play-teleport", "8,99.5,12,-0.6,270"],
        "540 .;1 . 0,65;20 .;3 E;1100 .", 700, 600, []),
    "nursery": (
        "Nursery, night, the lights and the swamp water",
        ["--wog", "M12_NurserySAS1toNursery", "--play", "--play-start", "38.714,178.232,-20.097,176",
         "--play-torch-full"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "palace": (
        "Buckingham Palace interior, the ladder room and the corridors, torch lit",
        ["--wog", "M06_PalacetoPalaceSAS1", "--play", "--play-torch-full", "--play-start", "-288.54,30.2,3.5,270"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "tower": (
        "Tower of London, the Traitors' Gate side outdoors, the helicopter's level",
        ["--wog", "M10_TowerCastleInteriortoTowerEXT", "--play", "--play-start", "-188.7,-66.45,-10.65,0"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "rain": (
        "Front Gates in heavy rain: splashes, rain sheets, thunder, wet surfaces (the heavy-effects scene)",
        ["--wog", "M04M05_FrontGatestoFrontGatesSASshelter", "--play", "--play-start", "10,20,0,180",
         "--play-weather", "2", "--play-torch-full"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "street": (
        "Spitalfields gas station outdoors, the street at night",
        ["--wog", "M11_GasStationSAS2toGasStation", "--play", "--play-start", "-100.909,102.564,0.240,1.5"],
        "60 .;150 W;" + LOOK + "150 W;" + LOOK + "100 S;" + LOOK + "200 .",
        120, 600, []),
    "menu": (
        "The front end: the main menu (FIRe movies, STR text), no level",
        [],
        "400 .;1 Enter;60 .;1 Enter;300 .;120 Down;300 .",
        150, 600, []),
    "door_load": (
        "Level change: the Safe House subway door loads the airlock state (the synchronous offscreen load)",
        ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play", "--play-start", "-34.17,-50.4,60.9,270"],
        "30 .;2 E;500 .", 0, 530, ["--front-end-play-stalls"]),
    "soak_safehouse": (
        "Soak: 12000 frames (3 min of game time) walking the Safe House room again and again; the ticks show a leak "
        "(footprint up) or work building up (instructions per frame up)",
        ["--wog", "M01M02_SafeHouseRoomSASS", "--play", "--play-generator", "--play-torch-full"],
        "60 .;" + (LOOK_LOOP) * 36, 120, 11800, []),
    "soak_circus": (
        "Soak: the Circus arena, the waves running for 12000 frames (corpses, decals and effects pile up)",
        ["--wog", "M14_ChurchCircustoChurchCatacombs", "--play", "--play-start", "99.5,12,-0.6,270",
         "--play-profile", "rebirth", "--play-give-item", "532,1", "--play-give-item", "520,1",
         "--play-give-item", "3,5", "--play-give-item", "103,12", "--play-mission", "activate,14,1,0.1",
         "--play-teleport", "2,113.178,12.096,-0.6,270", "--play-teleport", "8,99.5,12,-0.6,270"],
        "540 .;1 . 0,65;20 .;3 E;12000 .", 700, 11800, []),
    "load_loop": (
        "The level loop: the Safe House room and the Supermarket's airlock, twelve cycles of two loads, 8 s each (the "
        "synchronous --play-load commit); the ticks at the same point of each state show what a load keeps",
        ["--wog", "M01M02_SafeHouseRoomSASS", "--play"],
        "11700 .", 0, 11700, LOAD_LOOP),
    "subway_stay": (
        "The Safe House subway state without the door: door_load's starting point alone, to see what the level "
        "change adds (memory and resources) and what it leaves behind",
        ["--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--play", "--play-start", "-34.17,-50.4,60.9,270"],
        "532 .", 0, 530, []),
}

SIZES = {"user": "2000x1300", "hd": "1920x1080", "small": "960x540"}


# ---- the conditions -----------------------------------------------------------------------------

def sh(*cmd):
    try:
        return subprocess.run(cmd, text=True, capture_output=True, timeout=20).stdout.strip()
    except Exception as exc:  # noqa: BLE001 - a missing tool must not stop a run
        return f"({exc})"


def conditions():
    """The machine's state at this moment: what makes a run reproducible or not."""
    load = os.getloadavg()
    busy = sh("ps", "-Ao", "pcpu,comm", "-r").splitlines()[1:5]
    return {
        "time": datetime.datetime.now().isoformat(timespec="seconds"),
        "load_avg": [round(x, 2) for x in load],
        "thermal": " | ".join(line.strip() for line in sh("pmset", "-g", "therm").splitlines() if line.strip()),
        "power": sh("pmset", "-g", "batt").splitlines()[0] if sh("pmset", "-g", "batt") else "",
        "busiest": [line.strip()[:80] for line in busy],
        "cpu": sh("sysctl", "-n", "machdep.cpu.brand_string"),
        "cores": sh("sysctl", "-n", "hw.ncpu"),
        "mem_gib": round(int(sh("sysctl", "-n", "hw.memsize") or 0) / 2**30, 1),
        "os": sh("sw_vers", "-productVersion"),
    }


def build_info(binary):
    commit = sh("git", "-C", str(ROOT), "rev-parse", "--short", "HEAD")
    dirty = bool(sh("git", "-C", str(ROOT), "status", "--porcelain", "--untracked-files=no"))
    cache = Path(binary).parents[3] / "CMakeCache.txt"
    flags = {}
    if cache.is_file():
        for line in cache.read_text(errors="replace").splitlines():
            for key in ("CMAKE_BUILD_TYPE", "CMAKE_CXX_FLAGS", "CMAKE_CXX_FLAGS_RELWITHDEBINFO", "CMAKE_OBJCXX_FLAGS",
                        "CMAKE_INTERPROCEDURAL_OPTIMIZATION"):
                if line.startswith(key + ":"):
                    flags[key] = line.split("=", 1)[1]
    return {"binary": str(binary), "size_bytes": Path(binary).stat().st_size, "commit": commit + ("+dirty" if dirty else ""),
            "flags": flags}


# ---- one run ------------------------------------------------------------------------------------

def parse_bench(text):
    """The ZD_BENCH lines as {tag: {key: number}}, plus targets, threads, CPU phases and sites."""
    out = {"targets": {}, "threads": {}, "phases": {}, "sites": [], "gpu_passes": []}
    for line in text.splitlines():
        if line.startswith("ZD_BENCH_TICK "):
            out.setdefault("ticks", []).append({k: float(v) for k, v in (kv.split("=") for kv in line.split()[1:])})
        elif line.startswith("ZD_BENCH_CPU "):
            name, numbers = line[len("ZD_BENCH_CPU "):].split(" | ")
            mean, median, p95, mx = (float(x) for x in numbers.split())
            out["phases"][name] = {"mean": mean, "median": median, "p95": p95, "max": mx}
        elif line.startswith("ZD_BENCH "):
            rest = line[len("ZD_BENCH "):]
            if rest.startswith("target "):
                _, name, kv = rest.split(" ", 2)
                out["targets"][name] = float(kv.split("=")[1])
            elif rest.startswith("thread "):
                name, kv = rest[len("thread "):].rsplit(" ", 1)
                out["threads"][name] = float(kv.split("=")[1])
            elif rest.startswith("site "):
                out["sites"].append(rest[len("site "):])
            elif rest.startswith("large "):
                out.setdefault("large", []).append(rest[len("large "):])
            else:
                tag, *pairs = rest.split()
                if "=" in tag:  # the run's own line: "frames=330 size=... wall_s=..."
                    pairs.insert(0, tag)
                    tag = "run"
                values = {}
                for pair in pairs:
                    if "=" in pair:
                        k, v = pair.split("=", 1)
                        try:
                            values[k] = float(v)
                        except ValueError:
                            values[k] = v
                    elif tag == "error":
                        values["message"] = rest
                out.setdefault(tag, {}).update(values)
    return out


def parse_gpu(text):
    """The last 'profile over N frames' table of ZD_PROFILE: the passes' GPU ms per frame."""
    blocks = [m.start() for m in re.finditer(r"profile over \d+ frames", text)]
    if not blocks:
        return None
    block = text[blocks[-1]:]
    head = re.match(r"profile over (\d+) frames: GPU busy ([\d.]+) ms per frame \(command buffer ([\d.]+) ms\), "
                    r"CPU encode ([\d.]+) ms", block)
    passes = []
    for line in block.splitlines()[1:]:
        m = re.match(r"\s*([\d.]+) ms  (.+)$", line)
        if not m:
            break
        passes.append((m.group(2).strip(), float(m.group(1))))
    return {"frames": int(head.group(1)), "busy_ms": float(head.group(2)), "command_buffer_ms": float(head.group(3)),
            "encode_ms": float(head.group(4)), "passes": passes} if head else None


def run_once(scene, binary, size, mode, label, sample_seconds=0, keep=False, repeat_tag=""):
    what, args, script, warmup, measured, extra = SCENES[scene]
    scratch = Path(tempfile.mkdtemp(prefix=f"perf_{scene}_"))
    env = dict(os.environ)
    env.update({"ZD_SAVE_DIR": str(scratch), "ZD_CONFIG_DIR": str(scratch), "ZD_CPU_PROFILE": "1"})
    if mode == "gpu":
        env["ZD_PROFILE"] = "1"
    if mode in ("sample", "large"):
        # a sampler needs the steady state for longer than the measured frames last: the script goes on
        script += ";" + (LOOK_LOOP * 8 if scene in WALKING else "4000 .")
    cmd = [str(binary), "--data", str(DATA), *args, "--front-end-play", script, "--bench", str(warmup),
           "--size", size, "--screenshot", str(scratch / "end.png"), *extra]
    if scene.startswith("soak"):
        env["ZD_BENCH_TICK"] = "1000"
    elif scene in ("door_load", "subway_stay"):
        env["ZD_BENCH_TICK"] = "50"
    elif scene == "load_loop":
        env["ZD_BENCH_TICK"] = "240"
    if mode == "alloc":
        cmd.append("--bench-alloc-sites")
    if mode == "large":
        env["ZD_BENCH_LARGE"] = "1"
    if mode == "counts":
        env["ZD_BENCH_COUNTERS"] = "1"
    started = time.time()
    # (files, not pipes: a sampler waits while the game runs, and a game that has filled a pipe nobody reads
    # stops in write(); the samples would show only that)
    out_file, err_file = scratch / "out.txt", scratch / "err.txt"
    proc = subprocess.Popen(cmd, cwd=ROOT, env=env, stdout=out_file.open("wb"), stderr=err_file.open("wb"))
    sample_file = None
    sampler = None
    if mode == "sample":
        # The warm-up first (the first frames load and compile), then the sampler over the measured frames
        time.sleep(float(os.environ.get("ZD_PERF_SAMPLE_DELAY", 14 + warmup * 0.04)))
        sample_file = scratch / "sample.txt"
        sampler = subprocess.Popen(["sample", str(proc.pid), str(sample_seconds), "1", "-file", str(sample_file)],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if sampler:
        sampler.wait()
        proc.terminate()  # (the samples are taken: the rest of the script isn't needed)
    proc.wait()
    stdout = out_file.read_text(encoding="utf-8", errors="replace")
    stderr = err_file.read_text(encoding="utf-8", errors="replace")
    elapsed = time.time() - started
    raw = ROOT / "out/perf/raw" / f"{label}_{scene}_{mode}{repeat_tag}"
    raw.parent.mkdir(parents=True, exist_ok=True)
    raw.with_suffix(".out").write_text(stdout)
    raw.with_suffix(".err").write_text(stderr[-20000:])
    result = {"scene": scene, "mode": mode, "returncode": proc.returncode, "elapsed_s": round(elapsed, 1),
              "size": size, "conditions_end": {"load_avg": [round(x, 2) for x in os.getloadavg()]}}
    result["bench"] = parse_bench(stdout)
    if mode == "gpu":
        result["gpu"] = parse_gpu(stderr + "\n" + stdout)
    if mode == "sample" and sample_file and sample_file.is_file():
        result["sample"] = parse_sample(sample_file.read_text(errors="replace"))
        shutil.copy(sample_file, raw.with_suffix(".sample.txt"))
    if proc.returncode != 0 or "run" not in result["bench"]:
        result["stderr_tail"] = stderr[-1500:]
        result["stdout_tail"] = stdout[-800:]
    stalls = [line for line in stdout.splitlines() if "held" in line and "front-end-play frame" in line]
    if stalls:
        result["held_frames"] = stalls
    if not keep:
        shutil.rmtree(scratch, ignore_errors=True)
    else:
        result["scratch"] = str(scratch)
    return result


# ---- the sampler's output -----------------------------------------------------------------------

NODE = re.compile(r"^(?P<prefix>[\s+!:|]*?)(?P<count>\d+)\s+(?P<rest>.+)$")


def parse_sample(text):
    """Inclusive and exclusive sample counts per function, for the main thread and for all threads."""
    section = text.split("Call graph:", 1)
    if len(section) < 2:
        return None
    body = section[1].split("Total number in stack", 1)[0]
    threads = []  # (name, nodes)
    stack = []
    nodes = None
    for line in body.splitlines():
        m = NODE.match(line)
        if not m:
            continue
        depth = len(m["prefix"])
        count = int(m["count"])
        rest = m["rest"]
        if depth <= 4 and rest.startswith("Thread_"):
            nodes = []
            threads.append((rest.split("  ")[0] + " " + " ".join(rest.split("  ")[1:2]), count, nodes))
            stack = []
            continue
        if nodes is None:
            continue
        name = re.sub(r"\s+\(in [^)]*\).*$", "", rest).strip()
        name = re.sub(r"\s+\+\s+\d+.*$", "", name)
        while stack and stack[-1]["depth"] >= depth:
            stack.pop()
        node = {"name": name, "count": count, "depth": depth, "children": 0, "parent": stack[-1] if stack else None}
        if stack:
            stack[-1]["children"] += count
        stack.append(node)
        nodes.append(node)
    result = {}
    for label, total, nodes in threads:
        inclusive, exclusive = {}, {}
        for node in nodes:
            exclusive[node["name"]] = exclusive.get(node["name"], 0) + node["count"] - node["children"]
            p, seen = node["parent"], False
            while p:
                if p["name"] == node["name"]:
                    seen = True
                    break
                p = p["parent"]
            if not seen:
                inclusive[node["name"]] = inclusive.get(node["name"], 0) + node["count"]
        result[label] = {"samples": total, "inclusive": inclusive, "exclusive": exclusive}
    return result


# ---- the report ---------------------------------------------------------------------------------

def stat(result, tag, key, default=None):
    return result.get("bench", {}).get(tag, {}).get(key, default)


def counts_of(results, scene):
    """The scene's counts run (draw, bind and buffer-creation counters wrap Metal's calls, so they get a run of their own)."""
    for r in results:
        if r["scene"] == scene and r["mode"] == "counts":
            return r
    return None


def table(results, size):
    lines = []
    head = (f"{'scene':10} {'cpu ms/f':>8} {'main ms':>8} {'upd':>6} {'enc':>6} {'wait':>6} {'gpu ms':>6} {'Minstr/f':>9} {'Mcyc/f':>7} "
            f"{'draws':>6} {'ktri':>6} {'pso':>5} {'tex':>6} {'allocs/f':>8} {'foot MiB':>8} {'peak':>7} {'gpu MiB':>8}")
    lines.append(head)
    lines.append("-" * len(head))
    for r in results:
        if r["mode"] != "cpu":
            continue
        b = r["bench"]
        if "run" not in b:
            lines.append(f"{r['scene']:10} FAILED: {b.get('error', {}).get('message', r.get('stderr_tail', '')[-200:])}")
            continue
        ph = b["phases"]
        c = counts_of(results, r["scene"]) or r  # (zeros without a counts run)
        lines.append(
            f"{r['scene']:10} {stat(r,'cpu','total_ms_per_frame'):8.2f} {ph['frame']['mean']:8.2f} {ph['update']['mean']:6.2f} "
            f"{ph['render encode']['mean']:6.2f} {stat(r,'run','gpu_wait_ms_per_frame',0):6.2f} {stat(r,'run','gpu_ms_per_frame',0):6.2f} "
            f"{stat(r,'cpu','instructions_per_frame')/1e6:9.2f} {stat(r,'cpu','cycles_per_frame')/1e6:7.2f} "
            f"{stat(c,'draws_per_frame','draws',0):6.0f} {stat(c,'draws_per_frame','triangles',0)/1e3:6.0f} "
            f"{stat(c,'draws_per_frame','pipeline_sets',0):5.0f} {stat(c,'draws_per_frame','texture_binds',0):6.0f} "
            f"{stat(r,'alloc_per_frame','main_allocs'):8.0f} {stat(r,'memory_mib','footprint_end'):8.0f} "
            f"{stat(r,'memory_mib','peak_footprint'):7.0f} {stat(r,'gpu_mib','device_allocated'):8.0f}")
    return "\n".join(lines)


def detail(result):
    b = result["bench"]
    if "run" not in b:
        return f"{result['scene']}: no measurement\n{result.get('stderr_tail', '')}"
    lines = [f"== {result['scene']} ({SCENES[result['scene']][0]}) at {result['size']}, {int(b['run']['frames'])} frames"]
    wall = b["frame_wall_ms"]
    lines.append(f"  wall frame ms: mean {wall['mean']:.2f} median {wall['median']:.2f} p95 {wall['p95']:.2f} "
                 f"p99 {wall['p99']:.2f} max {wall['max']:.1f} (machine load {result['conditions_end']['load_avg']})")
    st = b["stalls"]
    lines.append(f"  stalls: {int(st['over50ms'])} frames over 50 ms ({st['stall_total_ms']:.0f} ms), {int(st['over250ms'])} over 250 ms")
    lines.append("  CPU phases, ms per frame (mean / median / p95 / max):")
    for name, v in sorted(b["phases"].items(), key=lambda kv: -kv[1]["mean"]):
        if v["mean"] >= 0.005 and name != "frame":
            lines.append(f"    {name:16} {v['mean']:7.3f} {v['median']:7.3f} {v['p95']:7.3f} {v['max']:8.2f}")
    for t in b.get("ticks", []):
        lines.append(f"  tick frame {int(t['frame']):6}: footprint {t['footprint_mib']:7.1f} MiB, resident {t['resident_mib']:7.1f} MiB, "
                     f"{t['instr_m_per_frame']:6.2f} Minstr/frame, {t['cpu_ms_per_frame']:6.2f} CPU ms/frame"
                     + (f", {t['ghz']:.2f} GHz, GPU {t['gpu_device_mib']:.0f} MiB, {int(t['textures_n'])} textures, {int(t['meshes_n'])} meshes"
                        if "ghz" in t else "")
                     + (f", malloc {t['malloc_in_use_mib']:.1f} MiB in {int(t['malloc_blocks'])} blocks ({t['malloc_allocated_mib']:.0f} MiB taken)"
                        if "malloc_in_use_mib" in t else ""))
    if result["scene"] == "load_loop":
        # The same point of the same state, cycle after cycle: a load every 480 frames, the state A from frame 960 on
        # (two loads a cycle), the tick 240 frames into it; what a cycle keeps is the slope over the cycles after the
        # first few (the allocator settles over the first cycles)
        for label, offset in (("A (Safe House room)", 240), ("B (Supermarket airlock)", 720)):
            pts = [t for t in b.get("ticks", []) if int(t["frame"]) >= 960 and (int(t["frame"]) - offset) % 960 == 0]
            if len(pts) >= 6:
                first, last = pts[3], pts[-1]
                cycles = (int(last["frame"]) - int(first["frame"])) / 960
                parts = [f"footprint {(last['footprint_mib'] - first['footprint_mib']) / cycles:+.2f} MiB"]
                if "gpu_device_mib" in first:
                    parts.append(f"GPU {(last['gpu_device_mib'] - first['gpu_device_mib']) / cycles:+.2f} MiB")
                if "malloc_in_use_mib" in first:
                    parts.append(f"malloc in use {(last['malloc_in_use_mib'] - first['malloc_in_use_mib']) / cycles:+.2f} MiB, "
                                 f"{(last['malloc_blocks'] - first['malloc_blocks']) / cycles:+.0f} blocks")
                lines.append(f"  per cycle in {label}, cycles {pts.index(first) + 1} to {len(pts)}: " + ", ".join(parts))
    if b["threads"]:
        lines.append("  CPU ms per frame by thread: " + ", ".join(f"{k} {v:.2f}" for k, v in
                                                                 sorted(b["threads"].items(), key=lambda kv: -kv[1])))
    return "\n".join(lines)


def counts_table(results):
    """What the encoders were given per frame (the counts runs): draws, state sets with the share a state cache would skip."""
    lines = []
    for r in results:
        if r["mode"] != "counts" or "draws_per_frame" not in r["bench"]:
            continue
        d, red, cr = r["bench"]["draws_per_frame"], r["bench"].get("redundant_per_frame", {}), r["bench"].get("creates_per_frame", {})
        lines.append(f"{r['scene']:14} draws {d['draws']:6.0f}  tri {d['triangles'] / 1e3:6.0f}k  passes {d['render_passes']:4.0f}+{d['compute_passes']:.0f}c+{d['blit_passes']:.0f}b  "
                     f"pso {d['pipeline_sets']:5.0f} ({red.get('pipeline_sets', 0):4.0f} same)  depth {d['depth_stencil_sets']:5.0f} ({red.get('depth_stencil_sets', 0):4.0f})  "
                     f"tex {d['texture_binds']:5.0f} ({red.get('texture_binds', 0):4.0f})  buf {d['buffer_binds']:5.0f} ({red.get('buffer_binds', 0):4.0f})  "
                     f"bytes {d['bytes_binds']:5.0f}  smp {d['sampler_binds']:4.0f}  new buffers {cr.get('buffers', 0):5.1f} ({cr.get('buffer_kib', 0):5.0f} KiB)")
    return "\n".join(lines)


def gpu_table(results):
    lines = []
    for r in results:
        if r["mode"] != "gpu" or not r.get("gpu"):
            continue
        g = r["gpu"]
        lines.append(f"== {r['scene']} GPU: busy {g['busy_ms']:.2f} ms/frame, command buffer {g['command_buffer_ms']:.2f} ms "
                     f"over {g['frames']} frames at {r['size']}")
        for name, ms in g["passes"][:14]:
            lines.append(f"    {ms:7.3f} ms  {name}")
    return "\n".join(lines)


def sample_table(results, top=25):
    lines = []
    for r in results:
        if r["mode"] != "sample" or not r.get("sample"):
            continue
        for label, t in r["sample"].items():
            if t["samples"] < 50:
                continue
            total = t["samples"]
            lines.append(f"== {r['scene']} {label}: {total} samples")
            lines.append("  by self time:")
            for name, n in sorted(t["exclusive"].items(), key=lambda kv: -kv[1])[:top]:
                lines.append(f"    {100 * n / total:5.1f}%  {name[:110]}")
            lines.append("  by inclusive time:")
            for name, n in sorted(t["inclusive"].items(), key=lambda kv: -kv[1])[:top]:
                lines.append(f"    {100 * n / total:5.1f}%  {name[:110]}")
    return "\n".join(lines)


def site_tables(results):
    out = []
    for r in results:
        if r["mode"] == "large" and r["bench"].get("large"):
            out.append("")
            out.append(f"== {r['scene']} memory held by large blocks (bytes, blocks, call stack)")
            out += ["    " + site[:300] for site in r["bench"]["large"][:25]]
        if r["mode"] == "alloc" and r["bench"].get("sites"):
            out.append("")
            out.append(f"== {r['scene']} allocation sites (main thread: count bytes stack)")
            out += ["    " + site[:300] for site in r["bench"]["sites"][:25]]
    return "\n".join(out)


def profile_markdown(results, top=25):
    """The main thread's hot spots of every sampled scene as Markdown (docs/performance_profiles.md)."""
    out = []
    for r in results:
        if r["mode"] != "sample" or not r.get("sample"):
            continue
        main = None
        for label, t in r["sample"].items():
            if "main-thread" in label:
                main = t
        if not main:
            continue
        total = main["samples"]
        out.append(f"## {r['scene']}\n")
        out.append(f"{SCENES[r['scene']][0]}. {total} samples of the main thread (1 ms apart), {r['size']}.\n")
        out.append("| self | function | | inclusive | function |")
        out.append("|---:|---|---|---:|---|")
        own = sorted(main["exclusive"].items(), key=lambda kv: -kv[1])[:top]
        inc = sorted(((k, v) for k, v in main["inclusive"].items() if k not in ("start", "viewerMain(int, char**, char const*)")),
                     key=lambda kv: -kv[1])[:top]
        for i in range(top):
            a = f"{100 * own[i][1] / total:.1f}% | `{own[i][0][:70].replace('|', '/')}`" if i < len(own) else " | "
            b = f"{100 * inc[i][1] / total:.1f}% | `{inc[i][0][:70].replace('|', '/')}`" if i < len(inc) else " | "
            out.append(f"| {a} | | {b} |")
        out.append("")
    return "\n".join(out)


def compare(a_path, b_path):
    a, b = json.loads(Path(a_path).read_text()), json.loads(Path(b_path).read_text())
    print(f"A {a['meta']['label']} ({a['meta']['build']['commit']}), B {b['meta']['label']} ({b['meta']['build']['commit']})")
    print(f"{'scene':10} {'instr/f A':>10} {'instr/f B':>10} {'delta':>7} {'cpu ms A':>9} {'cpu ms B':>9} {'delta':>7}")
    index = lambda d: {(r["scene"], r["mode"]): r for r in d["results"]}  # noqa: E731
    ia, ib = index(a), index(b)
    for key in sorted(ia):
        if key[1] != "cpu" or key not in ib:
            continue
        ra, rb = ia[key], ib[key]
        if "cpu" not in ra["bench"] or "cpu" not in rb["bench"]:
            continue
        xa, xb = stat(ra, "cpu", "instructions_per_frame"), stat(rb, "cpu", "instructions_per_frame")
        ca, cb = stat(ra, "cpu", "total_ms_per_frame"), stat(rb, "cpu", "total_ms_per_frame")
        print(f"{key[0]:10} {xa/1e6:10.2f} {xb/1e6:10.2f} {100*(xb/xa-1):6.1f}% {ca:9.2f} {cb:9.2f} {100*(cb/ca-1):6.1f}%")


def save_partial(label, meta, results):
    out = ROOT / "out/perf"
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{label}.json").write_text(json.dumps({"meta": meta, "results": results}, indent=1))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--scene", action="append", choices=list(SCENES), help="a scene (any number; default all)")
    parser.add_argument("--bin", default=str(ZOMBI), help="the ZOMBI executable (default engine/build, or ZD_ZOMBI)")
    parser.add_argument("--size", default=SIZES["user"], help=f"the frames' size (default {SIZES['user']}: the user's window)")
    parser.add_argument("--label", default="run", help="the result's name: out/perf/<label>.json")
    parser.add_argument("--no-gpu", action="store_true", help="skip the ZD_PROFILE run")
    parser.add_argument("--no-cpu", action="store_true", help="skip the CPU run")
    parser.add_argument("--no-counts", action="store_true", help="skip the draw-counters run")
    parser.add_argument("--sample", action="store_true", help="also a `sample` run per scene (hot spots)")
    parser.add_argument("--sample-seconds", type=int, default=15)
    parser.add_argument("--alloc-sites", action="store_true", help="also an allocation-sites run per scene")
    parser.add_argument("--large", action="store_true",
                        help="also a run that tracks every allocation of 64 KiB or more (who holds the memory)")
    parser.add_argument("--repeat", type=int, default=1, help="CPU runs per scene (the median of instructions is kept)")
    parser.add_argument("--keep", action="store_true", help="keep the scratch folders")
    parser.add_argument("--compare", nargs=2, metavar=("A.json", "B.json"))
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--report", metavar="RESULT.json", help="print the tables of a saved result and stop")
    parser.add_argument("--profile-md", metavar="RESULT.json", nargs="+",
                        help="print the hot spots of saved sample results as Markdown")
    parser.add_argument("--reparse", metavar="LABEL", help="parse out/perf/raw/<LABEL>_*.out again into out/perf/<LABEL>.json")
    opts = parser.parse_args()
    if opts.compare:
        compare(*opts.compare)
        return 0
    if opts.profile_md:
        merged = []
        for path in opts.profile_md:
            merged += json.loads(Path(path).read_text())["results"]
        print(profile_markdown(merged))
        return 0
    if opts.reparse:
        path = ROOT / f"out/perf/{opts.reparse}.json"
        saved = json.loads(path.read_text())
        for r in saved["results"]:
            raw = ROOT / "out/perf/raw" / f"{opts.reparse}_{r['scene']}_{r['mode']}.out"
            if raw.is_file():
                r["bench"] = parse_bench(raw.read_text(errors="replace"))
        path.write_text(json.dumps(saved, indent=1))
        return 0
    if opts.report:
        saved = json.loads(Path(opts.report).read_text())
        results = saved["results"]
        print(f"{saved['meta']['label']}: build {saved['meta']['build']['commit']}, size {saved['meta']['size']}, "
              f"started {saved['meta']['start']['time']} (load {saved['meta']['start']['load_avg']})")
        print(table(results, saved["meta"]["size"]))
        for r in results:
            if r["mode"] == "cpu":
                print()
                print(detail(r))
        for text in (counts_table(results), gpu_table(results), sample_table(results), site_tables(results)):
            if text:
                print()
                print(text)
        return 0
    if opts.list:
        for name, (what, _, _, warm, meas, _) in SCENES.items():
            print(f"{name:10} {warm:4}+{meas:<4} {what}")
        return 0
    binary = Path(opts.bin)
    if not binary.is_file() or not DATA.is_dir():
        print("build ZOMBI.app and have the game's Data folder (ZD_DATA)", file=sys.stderr)
        return 2
    scenes = opts.scene or [n for n in SCENES if not n.startswith("soak")]
    meta = {"label": opts.label, "size": opts.size, "build": build_info(binary), "start": conditions(),
            "data": str(DATA)}
    results = []
    modes = ([] if opts.no_cpu else ["cpu"] + ([] if opts.no_counts else ["counts"])) + ([] if opts.no_gpu else ["gpu"]) + (["sample"] if opts.sample else []) \
        + (["alloc"] if opts.alloc_sites else []) + (["large"] if opts.large else [])
    for scene in scenes:
        for mode in modes:
            runs = opts.repeat if mode == "cpu" else 1
            done = []
            for _ in range(runs):
                print(f"-- {scene} [{mode}] load {os.getloadavg()[0]:.1f} ...", file=sys.stderr, flush=True)
                done.append(run_once(scene, binary, opts.size, mode, opts.label, opts.sample_seconds, opts.keep,
                                     f"_{len(done)}" if runs > 1 else ""))
            ok = [r for r in done if "cpu" in r["bench"]]
            if mode == "cpu" and ok:
                ok.sort(key=lambda r: r["bench"]["cpu"]["instructions_per_frame"])
                results.append(ok[len(ok) // 2])
            else:
                results.append(done[0])
            save_partial(opts.label, meta, results)
    meta["end"] = conditions()
    out = ROOT / "out/perf"
    out.mkdir(parents=True, exist_ok=True)
    (out / f"{opts.label}.json").write_text(json.dumps({"meta": meta, "results": results}, indent=1))
    print(json.dumps({k: meta["start"][k] for k in ("time", "load_avg", "thermal", "power", "cpu")}, indent=None))
    print(f"build {meta['build']['commit']} {meta['build']['flags'].get('CMAKE_BUILD_TYPE', '?')}, "
          f"size {opts.size}, end load {meta['end']['load_avg']}, thermal: {meta['end']['thermal']}")
    print()
    print(table(results, opts.size))
    for r in results:
        if r["mode"] == "cpu":
            print()
            print(detail(r))
    for text in (counts_table(results), gpu_table(results), sample_table(results)):
        if text:
            print()
            print(text)
    print(site_tables(results))
    return 0


if __name__ == "__main__":
    sys.exit(main())
