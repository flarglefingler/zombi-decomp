#!/usr/bin/env python3
"""Exec_SendPaf at the Front Gates: the napalm sets the zombies there alight (docs/gameplay/flow/scripts.md 2,
docs/gameplay/zombie_types.md 12.1).

M15's SEQ_OnFire (the player in LD_ZDE_IgnitFire carrying the panacea, item 522) sends three type-0x200 pafs from
the fire zones LD_ZDE_FireZone, ...02 and ...04 (0x10022130, mode 2: every object a zone overlaps, at most 40 each).
Run headless:
  - the player walks into the zone: the six living zombies of the LD_Spawner_M15OutsideFire spawners take the burn
    and die from it, the seventh (spawned dead) is untouched;
  - the player is put in the zone while they have only just spawned (the spawners' 0.1 to 0.3 s delays): the
    same;
  - without the panacea nothing is sent (the sequence's second test);
  - M04-M05's WP_SendFire_Helico: a zombie in the applied LD_ZDE_ZombiFire burns, without the zone it doesn't.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

SPAWNER = r"LD_Spawner_M15OutsideFire0\d\.obj"
ZOMBIE_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ zombie (\S+) st (\d) at \S+ .* hp ([\d.]+) neck", re.M)
PAF_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ paf to (\S+) type (0x[0-9a-f]+) dmg ([\d.]+)", re.M)
FRONT_GATES = ["--wog", "M15_FrontGatestoFrontSwamp", "--profile", "rebirth", "--every", "30", "--zombies", "--melee",
               "--seq"]
IN_THE_ZONE = ["--start", "-32.19,4.0,0.4,90"]
ALIVE_AT_LOAD = 6  # of the seven, one spawns dead


def zombies(out, pattern=SPAWNER):
    """{frame: {spawner: (state, health)}} of the zombie rows."""
    rows = {}
    for frame, name, state, health in ZOMBIE_ROW.findall(out):
        if re.fullmatch(pattern, name):
            rows.setdefault(int(frame), {})[name] = (int(state), float(health))
    return rows


def health_over_time(out, pattern):
    """The health of the matching zombies at every frame the rows give."""
    rows = zombies(out, pattern)
    return [rows[frame][name][1] for frame in sorted(rows) for name in rows[frame]]


def burners(rows, frame):
    """The spawners alive with full health at `frame`, taken from the rows at that frame."""
    return {n: h for n, (s, h) in rows[frame].items() if s == 0 and h > 0}


def napalm_walk(folder):
    out = run(folder, *FRONT_GATES, *IN_THE_ZONE, "--give-item", "522,1,0", "--input", "60 .;150 W;1300 .")
    ignition = re.search(r"^\s*(\d+) seq SEQ_OnFire\.obj 0 complete", out, re.M)
    assert ignition, "SEQ_OnFire never completed with the panacea in the Front Gates"
    frame = int(ignition[1])
    rows = zombies(out)
    before = burners(rows, 180)
    assert len(before) == ALIVE_AT_LOAD, before
    assert all(rows[180][n][1] == h for n, h in before.items())
    pafs = [(int(f), n, t, float(d)) for f, n, t, d in PAF_ROW.findall(out) if int(f) == frame]
    assert {t for _, _, t, _ in pafs} == {"0x200"}, pafs
    assert {d for _, _, _, d in pafs} == {1000.0, 5.0, 50.0}, "the three zones' damages (1000, 5 and 50)"
    last = max(rows)
    burned = [n for n in before if rows[600][n][0] == 1 or rows[600][n][1] < before[n]]
    assert len(burned) == ALIVE_AT_LOAD, f"burning by frame 600: {burned}"
    dead = [n for n in before if rows[last][n][0] == 1]
    assert len(dead) == ALIVE_AT_LOAD, f"dead by frame {last}: {dead} (health {rows[last]})"
    untouched = [n for n, (s, h) in rows[180].items() if n not in before]
    assert len(untouched) == 1 and rows[600][untouched[0]] == rows[180][untouched[0]], untouched
    print(f"ok  Front Gates napalm: SEQ_OnFire at frame {frame} sends {len(pafs)} burn pafs (damages 1000, 5, 50); "
          f"the {ALIVE_AT_LOAD} live zombies burn and are all dead by frame {last}; the one spawned dead is left")


def just_spawned(folder):
    out = run(folder, *FRONT_GATES, "--give-item", "522,1,0", "--start", "-32.19,4.0,0.4,90",
              "--teleport", "0.1,-32.19,7.6,-0.02,90", "--input", "500 .")
    ignition = re.search(r"^\s*(\d+) seq SEQ_OnFire\.obj 0 complete", out, re.M)
    assert ignition and int(ignition[1]) < 90, ignition
    rows = zombies(out)
    assert min(rows) <= 8, min(rows)  # the spawners' zombies appear in the first frames
    start = burners(rows, 60)
    assert len(start) == ALIVE_AT_LOAD, start
    burned = [n for n in start if rows[450][n][0] == 1 or rows[450][n][1] < start[n]]
    assert len(burned) == ALIVE_AT_LOAD, burned
    print(f"ok  Front Gates napalm: ignition at frame {ignition[1]}, a second after the zombies spawned: "
          f"all {ALIVE_AT_LOAD} burn")


def without_the_panacea(folder):
    out = run(folder, *FRONT_GATES, *IN_THE_ZONE, "--input", "60 .;150 W;300 .")
    assert not re.search(r"seq SEQ_OnFire\.obj", out)
    assert not [p for p in PAF_ROW.findall(out) if p[2] == "0x200"], "a burn paf without the panacea"
    rows = zombies(out)
    assert all(h == burners(rows, 30)[n] for n, (s, h) in rows[max(rows)].items() if s == 0)
    print("ok  without the panacea (item 522) the zone test passes but the sequence waits: no paf, nobody burns")


def helicopter_fire(folder):
    """M04-M05's WP_SendFire_Helico: a zombie inside the applied LD_ZDE_ZombiFire is sent a 0-damage burn paf."""
    base = ["--wog", "M04M05_FrontUndergroundtoFrontGates", "--zplace", "AI_SpawnT_Seq04_BuckDoor_A_0,-14,16.6,0.2,0",
            "--input", "400 .", "--every", "60", "--zombies", "--melee", "--seq"]
    name = r"AI_SpawnT_Seq04_BuckDoor_A_0\.obj"
    lit = run(folder / "lit", *base, "--obj-apply", "LD_ZDE_ZombiFire,1,0.5")
    health = health_over_time(lit, name)
    assert health[1] == 350.0 and health[-1] < 150.0, health
    assert [p for p in PAF_ROW.findall(lit) if p[2] == "0x200" and float(p[3]) == 0.0], "no zero-damage burn paf"
    dark = run(folder / "dark", *base)
    assert set(health_over_time(dark, name)) == {350.0}
    assert not [p for p in PAF_ROW.findall(dark) if p[2] == "0x200"]
    print(f"ok  WP_SendFire_Helico: a zombie in the applied LD_ZDE_ZombiFire burns (350 to {health[-1]:.0f} in "
          "6 s); without the zone it is untouched")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-front-gates-fire-") as scratch:
        root = Path(scratch)
        napalm_walk(root / "walk")
        just_spawned(root / "spawned")
        without_the_panacea(root / "none")
        helicopter_fire(root / "helico")


if __name__ == "__main__":
    main()
