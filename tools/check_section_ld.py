#!/usr/bin/env python3
"""rabbids::Section_LD: a level-design section picks a path and switches its objects (open-traces OT-1207).

`Section_LD` (hash 0xC363BD6E, registration 0x10247710, vtable 0x10344618) is the Revisit worlds' sections, and
three story worlds' (M08, M10, M13). Its start (vt+0x18, 0x10247250 -> 0x10246DE0) picks a path of its
`m_ListOfLD_Path` and applies it (0x10246F10): `Choice` 1 draws from the seeded generator among the paths whose
`m_Mission_Autorised` holds the AI director's dataset id (the MapOverwriter's `m_Mission_Forced2`, -1 by default:
every Revisit section has one path with `[-1]`, the story worlds' sections have `[]`), and the path's objects and a
random share of its random lists' are switched on (OBJ_ControlApplySet / OBJ_ControlRenderSet). How many of a list and
which are draws of the gamecode's 17-bit generator (DAT_1035C010): `m_NbMin` + a draw modulo the span, then a draw per
object modulo the list's size, the next place when it is taken, wrapping at that count, not at the list's size (the
original's bug, docs/known-bugs.md 251).

ZD_SECTION_TRACE=1 prints each start, the path, every object switched (with its apply and render bits before and
after) and each random list's draw with the generator's state before and after. The check
  - reads the sections out of the data (tools/level_scripts.py) and compares each start with it: the path count, the
    dataset id against the ids, the candidates, the lists' sizes and limits;
  - replays the draws in Python from the printed state (s = (s * 0xF25 + 0x7385) & 0x1FFFF, then (s >> 8) ^ s) and
    compares the count, the picks and the state after, and that the next list starts where the last ended;
  - checks that each object a pick names was switched on, with apply and render at 1 afterwards;
  - checks that the Circus section's one trigger (Exec_GaoControlFlagSet, the only m_TrigExec of the 62) runs, and answers 1;
  - and runs a Revisit world (the supermarket's), the second map type (the Gas Station's Revisit: its MapOverwriter has
    m_MapType 1, the other pair of every section's m_MinMax) and the three story worlds: M08's and M13's sections, whose
    id list is empty, and M10's, whose Choice is 2, choose no path and switch nothing.
  14 of the 62 sections are off at the load (control flags 0xC51 or 0x20C51 where the sections that start at the load have
  0xC55: the story worlds' 7, the Circus's 4, the Labyrinth's 2 and the Front's Speciaux) and a level script applies each
  (Exec_GaoControlFlagSet, mode 1, from a Sequencer_LD or a section's list; the data's references to the 62 objects were
  scanned: docs/gameplay/flow/scripts.md, Section_LD). The check lets the scripts do it where a headless run reaches their
  tests, and checks that none starts without:
    the Circus's four: SEQ_ActivLDsectionAImovers, Test_PivotInBV on its own box, the player teleported into it;
    the Labyrinth's Nurse: SEQ_Active_Section_Nurse, Test_PivotInBV on LD_ZDE_Active_Nurse (or mission 12 validated);
    the Front's Speciaux: LD_SectionTRIGGER_Speciaux, Test_MissionObjectiveIsValidated(6, 1), --mission validate,6,1.
  The story worlds' five wait for spawners to be dead (SEQSAV_RevisitM08_Part01..03 and SEQSAV_RevisitM13_Part02 with the
  player in their boxes, SEQ_BeachZone_Clear and SEQ_LabyrinthZone_Clear of M10: Test_ZombiSpawnedDead over their
  spawners), which a headless run can't bring about without combat: those are applied by --obj-apply, as the exec would,
  and checked to start only then. M13's SewersCaves has no script that applies it and the Labyrinth's main section is
  in a random list of LD_Section_Revisit_Labyrinth_Main (which starts at the load).
  Test_Section_LD_PathChosen is registered with the class (--script-methods).
Isolated save folders; nothing is written into the repository."""
import os
from pathlib import Path
import re
import sys
import tempfile

from check_saves import DATA, run
import level_scripts as L

REVISIT = "REVISIT_DAY_SupermarketEXTtoSupermarketIN"  # MBrkLnSM_Revisit: 7 sections, 5 of them applied at the load
REVISIT_MAP_TYPE_1 = "MBrkLnGS_Revisit"  # BrkLnGS_A_Revisit_NIGHT_LD: 3 sections, its MapOverwriter's m_MapType is 1
# The Circus's sections are off at the load; the first has the one m_TrigExec trigger of the 62 (Exec_GaoControlFlagSet).
# SEQ_ActivLDsectionAImovers applies the four when the player's pivot is in its box (at 98.02, 23.94, -4.22: --object-state)
REVISIT_CIRCUS = "MBrkLnCh_Revisit"
CIRCUS_BOX = ("--teleport", "1,98.0212,23.9434,-4.2,0")
CIRCUS = {"LD_Section_Revisit_Circus.obj", "LD_Section_Revisit_Circus_Armored.obj",
          "LD_Section_Revisit_Circus_Spitters.obj", "LD_Section_Revisit_Circus_Explosifs.obj"}
# The Labyrinth's Nurse section: SEQ_Active_Section_Nurse, its box LD_ZDE_Active_Nurse at -250.07, -41.60, -26.07
REVISIT_NURSE = "REVISIT_DAY_TowerBeachtoTowerCastleInterior"
NURSE_BOX = ("--teleport", "1,-250.0720,-41.5977,-26.0,0")
NURSE = {"LD_Section_Revisit_Labyrinth_Nurse.obj"}
# The Front's Speciaux section: LD_SectionTRIGGER_Speciaux, mission 6's first objective validated
REVISIT_SPECIAUX = "REVISIT_DAY_FrontGatestoFrontSwamp"
SPECIAUX_MISSION = ("--mission", "validate,6,1,0.2")
SPECIAUX = {"LD_Section_Speciaux.obj"}
STORY = {
    "M08": ("M08_RavensFlatSASStoRavensFlat",  # MBrkLnRF_M08_RavensFlat_LD: 3 sections, Choice 1, no ids
            ["LD_Section_RevisitM08_Part01", "LD_Section_RevisitM08_Part02", "LD_Section_RevisitM08_Part03"]),
    "M10": ("M10_TowerBeachtoTowerSAS1",  # MThaTo_M10_CallForEvac_LD: 2 sections, Choice 2
            ["LD_Section_Rebirth_Ponton", "LD_Section_Rebirth_Z2"]),
    "M13": ("M13_ChurchSewertoChurchCatacombs",  # MBrkLnCh_M13_SaveTheGirl_LD: 2 sections, Choice 1, no ids
            ["LD_Section_M13Revisit_Catacombs", "LD_Section_M13Revisit_SewersCaves"]),
}


def step(state):
    """The gamecode's generator (DAT_1035C010): the state, then the value a caller takes."""
    state = (state * 0xF25 + 0x7385) & 0x1FFFF
    return state, (state >> 8) ^ state


def draw(state, count, lo, hi):
    """0x10246F10's random list: how many (n), which (the indices flagged), the state after."""
    state, value = step(state)
    n = lo + value % (hi - lo + 1)
    picked = set()
    for _ in range(n):
        state, value = step(state)
        start = value % count
        at = start
        while at in picked:
            at += 1
            if at == n:  # the pick count, not the list's size
                at = 0
            if at == start:
                break
        picked.add(at)
    return n, picked, state


def sections_of(data):
    """object key -> (name, paths, choice), a path being (ids, objects, [(pairs, list)], triggers)."""
    out = {}
    for key, name, cls, reflx_key in data.instances("rabbids::Section_LD"):
        roots, refs = data.reflx(reflx_key)
        paths = []
        for path in roots[0].get("m_ListOfLD_Path").children:
            ids = [v for v, _ in path.get("m_Mission_Autorised").elements()]
            objects = [refs.get(off, v) for v, off in path.get("m_Objects").elements()]
            lists = []
            for random in path.get("m_RandomObjects").children:
                pairs = [(p.get("m_NbMin").value, p.get("m_NbMax").value) for p in random.get("m_MinMax").children]
                keys = [refs.get(off, v) for v, off in random.get("m_ObjectsList").elements()]
                lists.append((pairs, keys))
            paths.append((ids, objects, lists, len(path.get("m_TrigExec").children)))
        choice = roots[0].get("Choice")
        out[key] = (name, paths, choice.value if choice is not None else 1)  # the class default is 1
    return out


def run_trace(folder, wog, apply=(), script=(), frames=60):
    os.environ["ZD_SECTION_TRACE"] = "1"
    extra = [arg for name in apply for arg in ("--obj-apply", f"{name},1,0.1")]
    log = run(folder, "--wog", wog, *extra, *script, "--input", f"{frames} .")
    starts = []  # one dict per start
    for line in log.splitlines():
        m = re.match(r"section-ld ([0-9A-F]{8}) (.*)$", line)
        if not m:
            continue
        key, text = int(m[1], 16), m[2]
        if text.startswith("start:"):
            fields = {k: int(v) for k, v in re.findall(r"(\w+) (-?\d+)", text)}
            starts.append({"key": key, "fields": fields, "objects": [], "random": [], "draw": None, "path": None,
                           "triggers": []})
            continue
        assert starts and starts[-1]["key"] == key, f"a line of a section that did not start: {line}"
        current = starts[-1]
        if text.startswith("seeded draw"):
            current["draw"] = int(text.split()[-1])
        elif text.startswith("path"):
            current["path"] = text
        elif text.startswith("trigger"):
            t = re.match(r"trigger ([0-9A-F]{8}) result (-?\d+)$", text)
            assert t, line
            current["triggers"].append((int(t[1], 16), int(t[2])))
        elif text.startswith("object"):
            o = re.match(r"object ([0-9A-F]{8}) switched (\d): apply (\d) -> (\d) render (\d) -> (\d)$", text)
            assert o, line
            current["objects"].append((int(o[1], 16), *map(int, o.groups()[1:])))
        elif text.startswith("random"):
            r = re.match(r"random state (\d+) count (\d+) min (-?\d+) max (-?\d+) map-type (\d+) n (\d+) picks([\d ]*)"
                         r" state-after (\d+)$", text)
            assert r, line
            current["random"].append({"state": int(r[1]), "count": int(r[2]), "lo": int(r[3]), "hi": int(r[4]),
                                      "map_type": int(r[5]), "n": int(r[6]), "picks": [int(x) for x in r[7].split()],
                                      "after": int(r[8])})
    return starts


def check_world(sections, wog, starts, expect_chosen):
    """Every start of a section against the data. Returns (starts, paths chosen, objects switched on, random lists
    replayed, picks past a list's size, map types seen, objects that were off, triggers run)."""
    chosen = switched = drawn = lost = newly_on = ran_triggers = 0
    map_types = set()
    assert starts, f"{wog}: no section started"
    for start in starts:
        name, paths, choice = sections[start["key"]]
        f = start["fields"]
        assert f["choice"] == choice and f["paths"] == len(paths), (name, f, choice, len(paths))
        if choice == 1:
            candidates = [p for p in paths if f["dataset"] in p[0]]
            assert f["candidates"] == len(candidates), (name, f, [p[0] for p in paths])
        else:
            candidates = []
        if not candidates:
            # No path holds the dataset's id (the story worlds' lists are empty), or the Choice is neither 1 nor 3
            assert not expect_chosen, f"{wog}: {name} chose nothing: {f}"
            assert not start["objects"] and not start["random"] and start["path"] is None and start["draw"] is None, (
                name, start)
            continue
        # One candidate: the seeded draw is 0 (MTH_IntRandSeed(0, 1))
        assert start["draw"] == 0 and len(candidates) == 1, (name, start["draw"], len(candidates))
        _, objects, lists, triggers = candidates[0]
        # Each trigger of the path with a method is run: Exec_GaoControlFlagSet (0x8893AB13), which answers 1
        assert len(start["triggers"]) == triggers and all(t == (0x8893AB13, 1) for t in start["triggers"]), (
            name, triggers, start["triggers"])
        ran_triggers += len(start["triggers"])
        chosen += 1
        # The lists that draw: 0 <= min <= max <= the list's size, 0 < max, by the map type's pair
        map_type = start["random"][0]["map_type"] if start["random"] else 0
        map_types.add(map_type)
        wanted = []
        for pairs, keys in lists:
            lo, hi = pairs[map_type]
            if 0 <= lo <= hi and 0 < hi <= len(keys):
                wanted.append((lo, hi, keys))
        assert len(wanted) == len(start["random"]), (name, len(wanted), len(start["random"]))
        expected_on = {k for k in objects if k}
        previous = None
        for (lo, hi, keys), r in zip(wanted, start["random"]):
            assert (r["count"], r["lo"], r["hi"], r["map_type"]) == (len(keys), lo, hi, map_type), (name, r, lo, hi)
            if previous is not None:
                assert r["state"] == previous, f"{name}: a list started at {r['state']}, the last one ended at {previous}"
            n, picked, after = draw(r["state"], len(keys), lo, hi)
            assert (r["n"], set(r["picks"]), r["after"]) == (n, picked, after), (name, r, n, sorted(picked), after)
            assert lo <= n <= hi
            lost += len([i for i in picked if i >= len(keys)])
            expected_on |= {keys[i] for i in picked if i < len(keys) and keys[i]}
            previous = after
            drawn += 1
        # Each object switched is one a pick (or m_Objects) names, switched on, apply and render 1 afterwards
        got = {o[0] for o in start["objects"]}
        assert got <= expected_on, (name, sorted(got - expected_on))
        for key, on, apply_before, apply_after, render_before, render_after in start["objects"]:
            assert on == 1 and apply_after == 1 and render_after == 1, (name, key, on, apply_after, render_after)
            if not apply_before:
                newly_on += 1
        switched += len(got)
    return len(starts), chosen, switched, drawn, lost, sorted(map_types), newly_on, ran_triggers


def main():
    data = L.Data(DATA, DATA.parent)
    sections = sections_of(data)
    assert len(sections) == 62, len(sections)
    assert all(len(paths) == 1 for _, paths, _ in sections.values())
    assert sum(path[3] for _, paths, _ in sections.values() for path in paths) == 1  # the Circus's
    assert sorted(choice for _, _, choice in sections.values()).count(1) == 60  # the other two (M10's) are 2
    # A section never touches a door (docs/gpe/doors.md 11.8, the Revisit's locked doors): the one path of every section
    # applies spawners and nothing else, so no draw, seed or order can lock a door, a lock or a scanner pickable
    classes = {"rabbids::Door", "rabbids::ScannerPickable", "rabbids::DoorBlocker"}
    named = {key for _, paths, _ in sections.values() for ids, objects, lists, _ in paths
             for key in objects + [k for _, keys in lists for k in keys] if key}
    assert len(named) > 400, len(named)
    for key in named:
        name, ai_keys, _ = data.objs[key]
        kinds = {data.ai[a][0] for a in ai_keys if a in data.ai}
        assert not kinds & classes and "Door" not in name and "Lock" not in name, (name, kinds)
    results = {}
    with tempfile.TemporaryDirectory(prefix="zd-section-ld-") as scratch:
        scratch = Path(scratch)
        results["Revisit"] = check_world(sections, REVISIT, run_trace(scratch / "revisit", REVISIT), True)
        results["Revisit, map type 1"] = check_world(
            sections, REVISIT_MAP_TYPE_1, run_trace(scratch / "map_type_1", REVISIT_MAP_TYPE_1), True)
        def started(starts):
            return {sections[s["key"]][0] for s in starts}

        # The sections a level script applies, by the script: none starts at the load, each starts once its sequencer's
        # test holds (the player's pivot in a box, a mission objective validated)
        for label, wog, wanted, script in (("Revisit, Circus", REVISIT_CIRCUS, CIRCUS, CIRCUS_BOX),
                                           ("Revisit, Nurse", REVISIT_NURSE, NURSE, NURSE_BOX),
                                           ("Revisit, Speciaux", REVISIT_SPECIAUX, SPECIAUX, SPECIAUX_MISSION)):
            tag = label.split(", ")[1].lower()
            at_load = run_trace(scratch / f"{tag}_load", wog, frames=120)
            assert not wanted & started(at_load), f"{wog}: {sorted(wanted & started(at_load))} started with no script"
            scripted = run_trace(scratch / tag, wog, script=script, frames=120)
            assert wanted <= started(scripted), f"{wog}: its script did not apply {sorted(wanted - started(scripted))}"
            results[label] = check_world(sections, wog, scripted, True)
        for label, (wog, names) in STORY.items():
            # None of the story's sections starts at the load; applied as the exec of a sequencer whose spawners are dead
            # would (by hand: combat is out of a headless run's reach), each starts and chooses nothing
            assert not run_trace(scratch / f"{label}_load", wog), f"{wog}: a section started at the load"
            results[label] = check_world(sections, wog, run_trace(scratch / label, wog, names), False)
        # Test_Section_LD_PathChosen (0x10246BE0) is registered with the class
        methods = run(scratch / "methods", "--wog", REVISIT, "--script-methods")
        assert re.search(r"^script method C363BD6E [0-9A-F]{8} Test_Section_LD_PathChosen$", methods, re.M), methods[-400:]
    revisit, second = results["Revisit"], results["Revisit, map type 1"]
    assert revisit[1] == revisit[0] and revisit[5] == [0] and revisit[2] > 0 and revisit[3] > 0, revisit
    assert second[1] == second[0] and second[5] == [1] and second[3] > 0, second
    for label in STORY:
        starts, chosen, switched, drawn, *_ = results[label]
        assert starts == len(STORY[label][1]) and chosen == switched == drawn == 0, (label, results[label])
    assert results["Revisit, Circus"][7] == 1, results["Revisit, Circus"]
    for label in ("Revisit, Circus", "Revisit, Nurse", "Revisit, Speciaux"):
        assert results[label][1] == results[label][0] and results[label][2] > 0, (label, results[label])
    for label, (starts, chosen, switched, drawn, lost, maps, newly, ran) in results.items():
        print(f"ok  {label}: {starts} section starts, {chosen} chose their path, {switched} objects switched on "
              f"({newly} of them were off), {drawn} random lists replayed, {lost} picks past a list's size, "
              f"map types {maps}, {ran} triggers run")


if __name__ == "__main__":
    sys.exit(main())
