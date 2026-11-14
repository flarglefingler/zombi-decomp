#!/usr/bin/env python3
"""The infected former survivor's zombie, active (docs/gameplay/zombie_actor_fields.md 2 and 7).

The player dies infected in the Safe House's room, comes back (`--continue 0`), and the dead survivor's zombie
(`rabbids::PlayerZombieSpawner`, mode 3: no tuning is taken) is followed from its sector asleep (brain state 0x12)
to its first active frames. Two things the earlier port had wrong show here, and the regress case
`infected_survivor` keeps them under a baseline:

  phases     `m_ScriptPhases` (+0x5C4) is the data's own list (Zombie_Actor.reflx: one phase, stance 0), which only
             the spawner's take replaces; this zombie takes none, so at its first update the hub starts the scripted
             move (behaviour 0x23, the brain's counter 0 -> 1) before it reacts to anything.
  name tag   the spawner stores the survivor's index, score and name (+0xE7C, +0xE80, +0xE84); the zombie's
             vt+0x50 tail (0x10094640) makes the HUD's tag once (`gamerTagAdderEvent("gamertag_0", name,
             "<label> <score>", "0")` to FIRe's player 4) and puts it at its head while it is in front of the player
             and the camera; the teardown (0x10097E10) sends `gamerTagRemoverEvent`. No shipped HUD movie holds a
             listener or a "gamertag_<id>" display object, so the event reaches none and the element has no movie
             element: nothing is drawn (docs/gameplay/zombie_actor_fields.md 7).

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

from pathlib import Path
import re
import shutil
import sys
import tempfile

from check_saves import run


def infected_run(folder, *extra):
    """The death (infected former survivor recorded), then the return to it with the tools' views on."""
    seed = folder / "infected"
    death = run(seed, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                "--paf", "0x1008001,1000,2", "--input", "500 .;2 Enter;75 .", "--every", "1000", "--flow")
    assert "recorded (infected)" in death, "the death did not leave an infected former survivor"
    back = folder / "back"
    shutil.copytree(seed, back)
    return run(back, "--continue", "0", "--teleport", "21,-11,-12.9,60.92,270",
               "--input", "1260 .;1 . 0,270;90 .;3 E;160 .;300 .",
               "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,36",
               "--area-change", "M01M02_SafeHouseRoomSASS,1,41",
               "--bed-use", "WP_LD_Trigg_REST,46", "--flow", "--player-zombie", "--every", "3", *extra)


def check_phases(log):
    rows = [(int(f), s, b, int(p)) for f, s, b, p in
            re.findall(r"^\s*(\d+)\s+[\d.]+ brain PlayerZombieSpawner\.obj st (0x\w+) beh (\S+) .* phase (\d+) ", log, re.M)]
    assert rows, "no brain rows of the former survivor's zombie"
    first = rows[0]
    assert first[1] == "0x12" and first[3] == 0, f"it did not start asleep in its sector: {first}"
    ran = next((r for r in rows if r[1] != "0x12"), None)
    assert ran, "the former survivor's zombie never became active"
    # Its first update: the data's own phase as the scripted move (0x23) with the counter on 1, not no phase at all
    assert ran[3] == 1 and ran[2].startswith("0x23"), f"first active row {ran}: the data's phase did not run"
    assert all(r[3] == 1 for r in rows if r[0] >= ran[0]), "the phase counter went back"
    print(f"ok  the infected former survivor starts asleep (state 0x12, frame {first[0]}) and runs the data's own phase "
          f"(scripted move 0x23, phase 1) at frame {ran[0]} before it engages")
    return ran[0]


def check_tag(log):
    added = re.findall(r'^\s*(\d+)\s+[\d.]+ hud 4 gamerTagAdderEvent\("(gamertag_\d+)", "([^"]*)", "([^"]*)", "(\d)"\)( no movie)?$',
                       log, re.M)
    assert added, "the former survivor's zombie never sent gamerTagAdderEvent"
    frame, tag, name, label, valid, nomovie = added[0]
    assert tag == "gamertag_0", f"the tag's index is the spawner's request index (0 offline): {tag}"
    assert name, "the tag has no name (0x102DA810 of the record's DNA)"
    assert re.fullmatch(r".+ \d+", label), f"the tag's label is '<text 7/0x31> <score>': {label!r}"
    assert valid == "0", f"offline there is no network identity (T93): {valid}"
    rows = re.findall(r"^\s*(\d+)\s+[\d.]+ gamertag (.*)$", log, re.M)
    made = [r for r in rows if "made 1" in r[1]]
    assert made and int(made[0][0]) == int(frame), f"the HUD's element was not made with the event: {rows[:3]}"
    assert "listed 1" in made[0][1], f"the HUD's tag list does not hold it: {made[0][1]}"
    # No movie element, so nothing it sends and nothing shown: the event had no listener in the HUD movie
    assert not re.search(r"hud 4 gamertag_\d+\.", log), "an element property of the tag reached the movie"
    assert len(added) == 1, f"the tag is made once: {added}"
    # Leaving the area destroys the zombie: its teardown (0x10097E10) removes the tag (0x1012FBC0)
    removed = re.findall(r'^\s*(\d+)\s+[\d.]+ hud 4 gamerTagRemoverEvent\("(gamertag_\d+)"\)$', log, re.M)
    assert removed and removed[0][1] == tag and int(removed[0][0]) > int(frame), f"the tag was never removed: {removed}"
    assert not nomovie, "FIRe refused the event (no movie for the HUD's player)"
    print(f"ok  the zombie makes its tag once, at frame {frame}: gamerTagAdderEvent({tag}, {name!r}, {label!r}, {valid}); "
          f"no property of the element reaches the movie (it has none: HUD.feu has no 'gamertag_<id>' object); leaving "
          f"the area removes it (gamerTagRemoverEvent at frame {removed[0][0]})")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-infected-") as temporary:
        folder = Path(temporary)
        # (an area change at 24 s destroys the zombie: the tag's removal)
        log = infected_run(folder, "--hud", "--gamertag", "--area-change", "M02_SupermarketSAS1toSupermarketEXT,5,24")
        check_phases(log)
        check_tag(log)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
