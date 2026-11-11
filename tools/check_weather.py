#!/usr/bin/env python3
"""Check the traced weather state and SLib global parameter transitions."""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI
ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ weather present (\d) target (\d) value ([\d.]+) covered (\d) rain-param ([-\d.]+) outside-param ([-\d.]+) lists (\d+)/(\d+) cone ([\d.]+) inside ([\d.]+) cam (\d+)/(\d+)/(\d+)/(\d+) alpha ([\d.]+)/([\d.]+) lens ([0-9A-F]+)$")
ZOMBIE_RAIN = re.compile(r"^\s*(\d+)\s+[\d.]+ zombie AI_SpawnT_Seq04_BuckDoor_A_0.obj rain channel (\d+) exposed (\d+) fx (\d+)$")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-weather-save-") as saves:
        run = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--input", "780 .", "--every", "60", "--weather", "--sound",
            "--weather-set", "1,1", "--weather-set", "2,5", "--weather-set", "0,10",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        open_run = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--start", "10,20,0,0", "--input", "360 .", "--every", "60", "--weather", "--sound",
            "--weather-set", "2,1",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        zombie_runs = []
        for place, start in [("10,20,0,0", ["--start", "10,20,0,0"]),
                             ("14.645,24.218,0.122,0", [])]:
            zombie_runs.append(subprocess.run([
                *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
                *start, "--input", "180 .", "--every", "60", "--weather", "--weather-set", "2,1",
                "--zombies", "--zombie", "AI_SpawnT_Seq04_BuckDoor_A_0",
                "--zplace", "AI_SpawnT_Seq04_BuckDoor_A_0," + place,
            ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True))
        late_zombie = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--start", "10,20,0,0", "--input", "120 .", "--every", "60", "--weather", "--weather-set", "2,0",
            "--zombies", "--zombie", "LD_SPT_Seq_Gatling_B5",
            "--zplace", "LD_SPT_Seq_Gatling_B5,10,20,0,0", "--zapply", "LD_SPT_Seq_Gatling_B5",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        # The Remington's scope in heavy rain outside: its activation turns the DRC rain gate on
        # (0x101DB490 -> 0x102B8A60), the cone placed at the scope's camera scaled 7 (0x102B96F0)
        scoped = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--start", "10,20,0,0", "--give", "WPN_Remington770_Entity,5,10",
            "--input", "400 .;120 RMB+Space;60 RMB;60 .", "--every", "20", "--weather",
            "--weather-set", "2,1", "--drc",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        # The water curtains: a zombie placed in one of MBukPaBRQ's LD_ZDE_FlashUnderwater zones (the
        # enemy manager's list 7, 0x10292A50 / 0x10291840) gets its three curtain copies
        # (0x1026A360); where the spawner puts it, outside them, none. In the bunker's own level state
        # (M05_BunkerHUBtoBunkerRQ): the zombie's Trader family needs the state's zombie kit
        # (0x102BCAB0), which the bare Topo group (MBukPaBRQ_TopoDAYNIGHT) doesn't have, so no
        # spawner there makes a zombie (docs/gameplay/zombies.md 7.7, per level)
        curtains = []
        for place in (["--zplace", "SPW_ZombieEating($E6D)_2,-3.44,44.65,-8.36,0"], []):
            curtains.append(subprocess.run([
                *HEADLESS, str(DATA), "--wog", "M05_BunkerHUBtoBunkerRQ", "--start", "-3.44,38,-8.36,0",
                "--input", "60 .", "--every", "30",
                "--weather", "--zombies", "--zombie", "SPW_ZombieEating($E6D)_2", *place,
            ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, errors="replace", capture_output=True))
        # The scope in one of BRQ's water curtains: the third-person puppet's curtain item (FX item 2)
        curtain_scope = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "MBukPaBRQ_TopoDAYNIGHT", "--start", "-3.44,44.65,-7.5,0",
            "--give", "WPN_Remington770_Entity,5,10", "--input", "60 .;120 RMB+Space;60 RMB;60 .",
            "--every", "20", "--weather", "--drc",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        # The player's footsteps in the rain and dry: while the weather's state is above 0 each
        # surface sound adds PC_Fs_Male_Walk_WetAdd (0x10274760, item 14)
        walks = []
        for weather in (["--weather-set", "2,1"], []):
            walks.append(subprocess.run([
                *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
                "--start", "10,20,0,180", "--input", "300 .;240 W", "--every", "60", "--sound", *weather,
            ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True))
        # The surface splashes (formats/gpu_sprite.md): the six Front Gates shape sprite generators
        # of list 5, outdoors through light rain at 1 s and heavy at 5 s; 0x102BAF10 turns their
        # subsystems on by ID with the kit's splash curves' factors of their rates
        splash_run = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontGatestoFrontGatesSASshelter",
            "--start", "10,20,0,180", "--input", "480 .", "--every", "60", "--splashes",
            "--weather-set", "1,1", "--weather-set", "2,5",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
        # The shipped SND_RainUnderContainer kit has activation/stop mode 6.
        # Exec_MdfActive reaches MDF_ControlApplySet -> kit vt+0x9C: its
        # positioned rain loop must stop and restart with the component.
        rain_kit = subprocess.run([
            *HEADLESS, str(DATA), "--wog", "M04M05_FrontSwamptoFrontGates",
            "--start", "4,22,1,0", "--input", "180 .", "--every", "60",
            "--sound", "--fields", "--sound-sources",
            "--mdf-active", "SND_RainUnderContainer,22,0,1,0",
            "--mdf-active", "SND_RainUnderContainer,22,0,0,1",
            "--mdf-active", "SND_RainUnderContainer,22,0,1,2",
        ], cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": saves}, text=True, capture_output=True)
    assert run.returncode == 0, f"ZOMBI --headless exited {run.returncode}: {run.stderr[-1200:]}"
    assert open_run.returncode == 0, f"exposed ZOMBI --headless exited {open_run.returncode}: {open_run.stderr[-1200:]}"
    for run_z in zombie_runs:
        assert run_z.returncode == 0, f"zombie ZOMBI --headless exited {run_z.returncode}: {run_z.stderr[-1200:]}"
    assert late_zombie.returncode == 0, f"late zombie exited {late_zombie.returncode}: {late_zombie.stderr[-1200:]}"
    assert rain_kit.returncode == 0, f"rain kit exited {rain_kit.returncode}: {rain_kit.stderr[-1200:]}"
    assert splash_run.returncode == 0, f"splash ZOMBI --headless exited {splash_run.returncode}: {splash_run.stderr[-1200:]}"
    assert scoped.returncode == 0, f"scoped ZOMBI --headless exited {scoped.returncode}: {scoped.stderr[-1200:]}"
    drc = {int(m[1]): m[2] for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ weather drc (.*)$", scoped.stdout, re.M)}
    for frame in range(440, 600, 20):
        assert drc.get(frame) == "gate 1 rendered 1 layers 4 scale 7.000", f"scoped frame {frame}: DRC rain {drc.get(frame)}"
    assert not any(frame < 420 or frame >= 600 for frame in drc), f"DRC rain outside the scope: {sorted(drc)}"
    # (the scope's third-person puppet runs its rain item, FX item 1, with its three effects)
    third = {int(m[1]): m[2] for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ weather third-person fx (.*)$", scoped.stdout, re.M)}
    for frame in range(440, 600, 20):
        assert third.get(frame) == "running 2 kept 0/3/0", f"scoped frame {frame}: third-person rain {third.get(frame)}"
    assert curtain_scope.returncode == 0, f"curtain scope exited {curtain_scope.returncode}: {curtain_scope.stderr[-1200:]}"
    curtain_third = {int(m[1]): m[2] for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ weather third-person fx (.*)$",
                                                         curtain_scope.stdout, re.M)}
    for frame in range(100, 180, 20):
        assert curtain_third.get(frame) == "running 4 kept 0/0/3", f"curtain scope frame {frame}: {curtain_third.get(frame)}"
    for run_c in curtains:
        assert run_c.returncode == 0, f"curtain ZOMBI --headless exited {run_c.returncode}: {run_c.stderr[-1200:]}"
    curtain_rows = re.findall(r"^\s*(\d+)\s+[\d.]+ zombie SPW_ZombieEating\(\$E6D\)_2\.obj water curtain (\d) copies (\d)$",
                              curtains[0].stdout, re.M)
    assert curtain_rows == [("30", "1", "3"), ("60", "1", "3")], f"zombie under a water curtain: {curtain_rows}"
    assert "water curtain" not in curtains[1].stdout, "a zombie outside the curtain zones has their copies"
    for run_w in walks:
        assert run_w.returncode == 0, f"walk ZOMBI --headless exited {run_w.returncode}: {run_w.stderr[-1200:]}"
    # (the walk foley also goes through 0x10274760, with its wet add; some foley plays come from
    # the animations' events, without one)
    plays = [re.findall(r"^\s*(\d+)\s+[\d.]+ sound (PC_Fs_Male_Walk_\S+) ", w.stdout, re.M) for w in walks]
    steps = [f for f, s in plays[0] if not s.startswith("PC_Fs_Male_Walk_WetAdd")]
    adds = [f for f, s in plays[0] if s.startswith("PC_Fs_Male_Walk_WetAdd")]
    # (not every step plays: a footstep set's category holds one sound, 0x5C9030 admitSet, and a leaf
    # step's file is 0.76 to 0.91 s long against the 0.93 s between a foot's steps, so which random
    # file the draw picked decides whether the next one of that foot is refused; the walk also meets
    # the open container at x 3.3 after 7 s)
    assert len(steps) >= 4 and all(f in adds for f in steps), f"rain's wet adds {adds} for the steps {steps}"
    assert plays[1] and not any(s.startswith("PC_Fs_Male_Walk_WetAdd") for _, s in plays[1]), "a wet add while dry"
    rows = {}
    for line in run.stdout.splitlines():
        if match := ROW.match(line):
            frame = int(match[1])
            rows[frame] = (int(match[2]), int(match[3]), float(match[4]), int(match[5]),
                           float(match[6]), float(match[7]), int(match[8]), int(match[9]),
                           float(match[10]), float(match[11]), int(match[12]),
                           int(match[13]), int(match[14]), int(match[15]), int(match[18], 16))
    for frame, target, value in [(60, 0, 0), (120, 1, .25), (180, 1, .5),
                                 (240, 1, .75), (300, 1, 1), (360, 2, 1 + 1 / 12),
                                 (600, 2, 1 + 5 / 12), (660, 0, 1 + 4 / 12)]:
        assert frame in rows, f"missing weather row {frame}"
        present, actual_target, actual, covered, rain, roof, exterior, interior, cone, inside, cam, rendered, layers, groups, lens = rows[frame]
        assert present == 1 and actual_target == target and covered == 1, f"frame {frame}: {rows[frame]}"
        assert (exterior, interior) == (35, 19), f"frame {frame}: list-5/list-6 {exterior}/{interior}"
        assert abs(actual - value) < .004, f"frame {frame}: blend {actual}, expected {value}"
        assert abs(rain - (actual - 1)) < .0002 and roof == 0, f"frame {frame}: SLib params {rain}, {roof}"
        assert lens == 0, f"frame {frame}: sheltered lens {rows[frame]}"
        if target or frame == 60:
            assert cam and groups == 3 and rendered == 0 and cone == 0, f"frame {frame}: sheltered camera {rows[frame]}"
        else:
            # 0x102B9220: dry, the cone's goal is the fading value wherever the player stands, so
            # after a stop under cover the camera cone fades in (known-bugs.md #166)
            assert cam and groups == 3 and rendered == 1 and 0 < cone < actual, f"frame {frame}: dry cone {rows[frame]}"
        if target:
            # the inside objects blend towards the goal the previous update set (one frame behind)
            assert abs(inside - actual) < .0045, f"frame {frame}: sheltered inside blend {rows[frame]}"
    for target in (1, 2, 0):
        assert f"weather set {target}: done" in run.stdout, f"weather state {target} did not run"
    exposed = {}
    for line in open_run.stdout.splitlines():
        if match := ROW.match(line):
            exposed[int(match[1])] = match
    for frame in (120, 180, 240, 300, 360):
        assert frame in exposed, f"missing exposed weather row {frame}"
        row = exposed[frame]
        assert int(row[5]) == 0 and float(row[7]) == 1, f"frame {frame}: exposed state {row.group(0)}"
        assert int(row[13]) == 1 and float(row[10]) > 0 and float(row[11]) == 0, f"frame {frame}: exposed cone {row.group(0)}"
        assert int(row[18], 16) != 0, f"frame {frame}: no on-lens emitter {row.group(0)}"
    assert int(exposed[360][14]) > 0, f"heavy camera layers inactive: {exposed[360].group(0)}"
    for run_z, expected_visible in zip(zombie_runs, (1, 0)):
        zombie = {int(m[1]): (int(m[2]), int(m[3]), int(m[4]))
                  for line in run_z.stdout.splitlines() if (m := ZOMBIE_RAIN.match(line))}
        assert zombie[60] == (0, 0, 0), f"dry zombie {zombie}"
        assert zombie[120] == (2, expected_visible, 3), f"wet zombie {zombie}"
        assert zombie[180] == (2, expected_visible, 3), f"wet zombie {zombie}"
    # The spawner starts its delay once its placed sector becomes active. Its original
    # frame-66 expectation counted its first frames before the object-pass sector gate.
    assert re.search(r"\b\d+\s+[\d.]+ spawner LD_SPT_Seq_Gatling_B5\.obj status 0", late_zombie.stdout), "late zombie did not spawn after rain started"
    assert re.search(r"\b120\s+2\.000 zombie LD_SPT_Seq_Gatling_B5\.obj rain channel 2 exposed 1 fx 3", late_zombie.stdout), "late zombie did not inherit rain"
    # The sources a frame ends with (frame 0 prints several lists: the first update's, then what the
    # world's reinit leaves, then what plays again). The two Front Gates field layers always play,
    # and so do the kits whose play test is Test_SNF_ActivatorInArea (SND_HelicoFire's two sets and
    # SND_PlasticBag, the player being in their field's area: 0x10033C10, run since the sound kits'
    # serialized triggers). SND_Rain_Fx, a once-at-start kit of a sector the player's doesn't raise,
    # is not applied after the world's reinit (0x601880 -> 0x75F340) and stays silent. The shelter's
    # SND_RainUnderContainer plays while the script has it applied (frames 2 and 121).
    # (docs/gameplay/weather.md section 7)
    last, kits = {}, {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ ambient sources (\d+)$", rain_kit.stdout, re.M):
        last[int(m[1])] = int(m[2])
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ ambient source kit (\S+) ", rain_kit.stdout, re.M):
        kits.setdefault(int(m[1]), []).append(m[2])
    for frame, count in ((0, 5), (2, 6), (61, 5), (121, 6)):
        assert last.get(frame) == count, f"rain kit at frame {frame}: expected {count} active sources, got {last.get(frame)}"
    assert sorted(kits[2]) == ["SND_HelicoFire.obj", "SND_HelicoFire.obj", "SND_PlasticBag.obj",
                               "SND_RainUnderContainer.obj"], f"rain kit sources at frame 2: {kits[2]}"
    assert len(re.findall(r"ambient source kit SND_RainUnderContainer\.obj", rain_kit.stdout)) == 2, (
        "the selected rain kit did not stop and restart")
    gens, packs = {}, {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ splashes gen (\S+) registered (\d)((?: \d+:\d/[\d.]+/-?\d+)*)$", splash_run.stdout, re.M):
        subs = [tuple(t.split(":")[0:1] + t.split(":")[1].split("/")) for t in m[4].split()]
        gens.setdefault(int(m[1]), {})[m[2]] = (int(m[3]), [(int(i), int(on), float(r), int(n)) for i, on, r, n in subs])
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ splashes packs (\d+) live (\d+) groups (\d+) clock [\d.]+ views (\d+)$", splash_run.stdout, re.M):
        packs[int(m[1])] = (int(m[2]), int(m[3]), int(m[4]))
        # the render's views the generators take (0x477FC0): the player's camera's viewport alone
        assert int(m[5]) == 1, f"frame {m[1]}: {m[5]} generator views"
    for frame in (60, 180, 420):
        assert len(gens.get(frame, {})) == 6, f"frame {frame}: splash generators {sorted(gens.get(frame, {}))}"
        for name, (registered, subs) in gens[frame].items():
            assert registered == 1 and [i for i, *_ in subs] == [1, 2, 2, 2], f"frame {frame}: {name} {subs}"
            on = [o for _, o, _, _ in subs]
            if frame == 60:  # dry: off, their rates at the curves' 0
                assert on == [0, 0, 0, 0] and all(r == 0 for _, _, r, _ in subs), f"dry splashes {name} {subs}"
            elif frame == 180:  # light, 0.5: ID 1 on at half its 25
                assert on == [1, 0, 0, 0] and abs(subs[0][2] - 12.5) < .0001, f"light splashes {name} {subs}"
            else:  # heavy: ID 2 too, the three at one factor of their 9, 150, 350
                k = subs[1][2] / 9
                assert on == [1, 1, 1, 1] and k > 0, f"heavy splashes {name} {subs}"
                assert abs(subs[2][2] - 150 * k) < .002 and abs(subs[3][2] - 350 * k) < .004, f"heavy rates {name} {subs}"
    main_spawner = "VFX_Rain_Buck_SurfaceSpawner.obj"
    assert packs[60] == (0, 0, 0), f"dry sprite packs {packs[60]}"
    assert gens[180][main_spawner][1][0][3] > 0 and packs[180][1] > 0 and packs[180][2] == 1, f"light spawns {packs[180]}"
    assert all(n > 0 for *_, n in gens[420][main_spawner][1]) and packs[420][2] == 4, f"heavy spawns {gens[420][main_spawner]} {packs[420]}"
    print("Weather sheltered/exposed: 35/19 rain objects, 4 s / 12 s blends, camera cone/lens, scope's DRC rain and third-person rain and curtain, wet footsteps, zombie rain and water curtains, the surface splashes by ID, and SLib 0x9B/0x9C match")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
