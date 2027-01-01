#!/usr/bin/env python3
"""A sequencer saved by its sequences keeps its details, so its sequences' own m_Skip run when it is restored.

A `rabbids::Sequencer_LD` whose own `m_Save` is off and whose sequences have it (173 of the data's 789: the usual
`SEQSAV_*` pattern) is saved by the sequences: running a saved sequence writes the record with `complete` clear and one
`details` byte per sequence, bit 1 for each saved sequence that is complete (`0x10248B10` -> `0x101C0190` ->
`0x10248D30`). The step that ends the sequencer (`0x10248A70`, "all complete") writes a record only when the sequencer
is saved as a whole (`+0x43`: `m_Save` without `m_Reinit`). The restore (`0x10248CA0`) of a record with `complete` clear
marks each saved sequence complete and runs its `m_Skip`; a `complete` record runs only the sequencer's own bypass lists.
The port wrote `complete` for them all, so after the Circus `SEQSAV_Kill_M14_Activator` (its sequence's `m_Skip` applies
`SEQSAV_Kill_M14`, which switches the arena's scripts off) restored without it: back in a Church state of mission 14
(`M14_ChurchSewerSASS`, the states between the Circus and the start of mission 15) the arena's scripts ran again, the
Prepper talked as if the bag had just been taken ("I don't know how the hell you got out of there alive...") and the
waves' zombies came (the maintainer's report of 2026-11-14).

Part 1 plays the arena's end in `M14_ChurchSewerSASStoChurchSewer` (the player in the arena, mission 14 objective 1
validated: `SEQSAV_Kill_M14_Activator`'s sequence completes), sleeps in the Safe House, and reads the file: the record is
`complete` 0 with one details byte 1. Part 2 continues that file, takes the airlock into the Church and walks into the
arena: `SEQSAV_Kill_M14` is applied (the restored sequence's m_Skip), the Prepper's talk, the crowd's reactions and the
public's objects stay off, no dialogue plays and no zombie makes a sound. Part 3 is `tools/save_repair.py`: the file's
sequencer records put back in the old form (`complete` 1, no details) are repaired to the bytes of part 1's file, and
the repaired copy behaves as part 2. Uses the installed Data and temporary save and config folders.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT, child, value
import save_repair
from zombi_app import HEADLESS

KILL = 0x53D061B4  # SEQSAV_Kill_M14_Activator, MBrkLnCh_M14_SaveYourArse_LD, map 6
CHURCH_MAP = 6
IN_THE_ARENA = "99.0,21.0,-0.4,0"  # on the arena's floor, 2 m from the Activator (99.05, 23.42)


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"), "ZD_CHEATS": "god"}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="backslashreplace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, f"ZOMBI --headless exit {result.returncode}: {result.stderr[-1500:]}"
    return result.stdout


def record(folder, key):
    data, root = save_repair.read_save(folder / "ZombiU_data_0")
    for map_id, _, owner, complete, details in save_repair.sequencer_records(root):
        if map_id == CHURCH_MAP and owner == key:
            return complete.value[0], list(data[details.elements_at + 4:details.end])
    raise AssertionError(f"no sequencer record {key:08X} in map {CHURCH_MAP}")


def make_save(folder):
    # the arena's end: objective 1 (the bag taken) validated with the player in the arena's sector, then a bed's save
    run(folder, "--wog", "M14_ChurchSewerSASStoChurchSewer", "--mission", "activate,14,1,0.2",
        "--teleport", "0.3," + IN_THE_ARENA, "--mission", "validate,14,1,3",
        "--area-change", "REVISIT_SafeHouseRoomSASS,1,6", "--bed-use", "WP_LD_Trigg_REST,9",
        "--input", "800 .", "--every", "6000", "--seq")
    return record(folder, KILL)


def revisit(folder):
    """Continues the save into the Church's mission 14 state and walks into the arena."""
    return run(folder, "--continue", "0", "--sound", "--area-change", "M14_ChurchSewerSASS,6,2",
               "--teleport", "6," + IN_THE_ARENA, "--input", "1800 .", "--every", "600", "--dialogs",
               "--object-state", "SEQSAV_Kill_M14,SEQSAV_M14Dials_PrepperBack,SEQSAV_SoundCrowd,ACT_PublicThrows")


def check_revisit(log, what):
    states = {}
    for name, applied in re.findall(r"object-state (\S+)\.obj copy \d+ applied (\d)", log):
        states[name] = applied  # the last line of each
    assert states.get("SEQSAV_Kill_M14") == "1", f"{what}: the arena's Kill sequencer isn't applied: {states}"
    for name in ("SEQSAV_M14Dials_PrepperBack", "SEQSAV_SoundCrowd", "ACT_PublicThrowsObjects"):
        assert states.get(name) == "0", f"{what}: {name} still runs: {states}"
    talk = re.findall(r"^\s*\d+ dialog (\S+) plays", log, re.M)
    assert not talk, f"{what}: the Prepper talks in the revisited arena: {talk}"
    zombies = re.findall(r"^\s*\d+ sound (Zmb_\S+)", log, re.M)
    assert not zombies, f"{what}: zombies in the revisited arena: {len(zombies)} sounds, {zombies[:3]}"


def old_form(path, table):
    """The file with its not-whole sequencers' records as the builds before 2026-11-14 wrote them."""
    data, root = save_repair.read_save(path)
    n = 0
    for _, _, key, complete, details in reversed(list(save_repair.sequencer_records(root))):
        whole, saves = table.get(key, (True, []))
        # a sequencer all of whose saved sequences have run (the builds then wrote `complete` for it)
        if not whole and details.elements and list(data[details.elements_at + 4:details.end]) == \
                [1 if saved else 0 for saved in saves]:
            data[complete.body] = 1
            save_repair.details_set(data, details, [])
            n += 1
    save_repair.write_save(data)
    return data, n


def main():
    assert HEADLESS and DATA.is_dir(), "build ZOMBI.app; set ZD_ZOMBI and ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-seq-save-") as scratch:
        base = Path(scratch)
        made = base / "made"
        (made / "config").mkdir(parents=True)
        complete, details = make_save(made)
        assert (complete, details) == (0, [1]), \
            f"SEQSAV_Kill_M14_Activator's record isn't the DLL's (complete 0, details [1]): {complete} {details}"

        live = base / "live"
        (live / "config").mkdir(parents=True)
        for path in made.iterdir():
            if path.is_file():
                (live / path.name).write_bytes(path.read_bytes())
        check_revisit(revisit(live), "the saved file")

        # the old form and its repair
        table = save_repair.sequencer_table(DATA)
        old, count = old_form(made / "ZombiU_data_0", table)
        assert count, "the made save holds no sequencer saved by its sequences"
        broken = base / "broken"
        (broken / "config").mkdir(parents=True)
        for path in made.iterdir():
            if path.is_file():
                (broken / path.name).write_bytes(path.read_bytes())
        (broken / "ZombiU_data_0").write_bytes(old)
        assert record(broken, KILL) == (1, []), "the old form isn't complete without details"
        repaired, changed = save_repair.repair(broken / "ZombiU_data_0", DATA)
        assert len(changed) == count, f"the repair rewrote {len(changed)} records, the old form had {count}"
        assert bytes(repaired) == (made / "ZombiU_data_0").read_bytes(), "the repaired file isn't the DLL's record form"
        fixed = base / "fixed"
        (fixed / "config").mkdir(parents=True)
        for path in made.iterdir():
            if path.is_file():
                (fixed / path.name).write_bytes(path.read_bytes())
        (fixed / "ZombiU_data_0").write_bytes(bytes(repaired))
        check_revisit(revisit(fixed), "the repaired file")
        print(f"ok  the Circus's Kill activator is saved by its sequence (complete 0, details [1]) and its m_Skip runs "
              f"at the revisit: no talk, no zombies, the arena's scripts off; tools/save_repair.py turns {count} "
              f"old-form records back into the same bytes")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
