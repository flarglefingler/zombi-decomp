#!/usr/bin/env python3
"""The ambient animals (docs/gameplay/ambient_animals.md): the crows' and rats' idle at load, their
scripted takeoffs and runs, their sounds, the shot crow's corpse and the animals managers' sound signal.

Each case runs the headless player on a level state with `--fauna NAME`, whose rows give each animal's
current action (-1 none), its body bone's world position and its action signals every `--every` frames.
"""
from pathlib import Path
import math
import os
import re
import subprocess
import tempfile

from check_saves import DATA, HEADLESS, ROOT, run

FAUNA_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ fauna (\S+) ([0-9A-F]{8}) copy (\d) applied (\d) rendered (\d) "
                       r"action (-?\d+) signals \d+ at \S+ body (\S+)", re.M)
SOUND_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (.+?) Material", re.M)
SUPERMARKET = "M02_SupermarketEXTtoSupermarketSASS"
SAFE_HOUSE = "M09_SafeHouseRoomToSUB"
FRONT_SWAMP = "M04M05_FrontSwamptoFrontGates"
SAFE_HOUSE_SAS1 = "M01M02_SafeHouseSUBtoSafeHouseSAS1"
GAS_STATION = "M11_GasStationSAS1toGasStation"
# The Safe House's eight rat events (the activator's key) and the rats each one's bypass (m_Skip) switches off
SAFE_HOUSE_EVENTS = {
    "9D9037C0": ("Rat01", "Rat02"),
    "9D9037CD": ("Rat03",),
    "9D9037DA": ("Rat04",),
    "9D9037EE": ("Rat05", "Rat06"),
    "9D903820": ("Rat07", "Rat08"),
    "9D90383B": ("Rat09", "Rat10"),
    "9D90385C": ("Rat11", "Rat12", "Rat13"),
    "9D90389E": ("Rat15", "Rat16", "Rat17", "Rat18", "Rat20", "Rat21"),
}


def rows(log):
    """{(key, copy): [(frame, action, rendered, (x, y, z))]} of the --fauna rows."""
    result = {}
    for frame, _name, key, copy, _applied, rendered, action, body in FAUNA_ROW.findall(log):
        point = tuple(float(v) for v in body.split(","))
        result.setdefault((key, int(copy)), []).append((int(frame), int(action), int(rendered), point))
    return result


def sounds(log, text):
    return [(int(frame), what) for frame, what in SOUND_ROW.findall(log) if re.search(text, what)]


def distance(a, b):
    return math.dist(a, b)


def run_traced(scratch, *args):
    """(stdout, stderr) of a headless run with the events' trace (ZD_EVE_TRACE: a line for each bypass at an init)."""
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="backslashreplace",
                            env={**os.environ, "ZD_SAVE_DIR": str(scratch), "ZD_CONFIG_DIR": str(scratch / "config"),
                                 "ZD_EVE_TRACE": "1"},
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def switched(log, frame):
    """{animal name: (applied, rendered)} of the original animals (not the corpses) at one frame."""
    return {name: (int(applied), int(rendered)) for f, name, _key, copy, applied, rendered, _action, _body
            in FAUNA_ROW.findall(log) if copy == "0" and int(f) == frame}


def check_crows_idle(scratch):
    # A crow stands in its idle action from the load (0x75B7C0 plays action 0 of an applied kit with the
    # root action node), silent: without it the bird stood in its bind pose, the T-pose
    log = run(scratch, "--wog", SUPERMARKET, "--start", "-127,58.7,-2.7,0", "--input", "120 .", "--every", "60",
              "--sound", "--fauna", "Cine_ChSpe_")
    crows = rows(log)
    assert len(crows) == 17, f"the supermarket's {len(crows)} crows, not 17"
    for (key, _copy), seq in crows.items():
        assert all(action == 0 for _f, action, _r, _p in seq), (key, "not idle", seq[:2])
    assert not sounds(log, "Crow"), sounds(log, "Crow")
    print("ok  the supermarket's 17 crows idle (action 0) from the load and are silent")


def check_crow_takeoff(scratch):
    # The player enters CineEVT_RTC_raven01's zone: idle at frame 0 of its track, takeoff (10) at frame 18;
    # the baked flight carries the body away; the takeoff's signals play on the crow's own sound kit
    log = run(scratch, "--wog", SUPERMARKET, "--start", "-116.67,65.97,-2.0,0", "--input", "480 .", "--every", "10",
              "--sound", "--fauna", "Cine_ChSpe_Raven01")
    seq = rows(log)[("9D9007F3", 0)]
    assert [a for _f, a, _r, _p in seq][:2] == [0, 10], seq[:3]
    assert distance(seq[0][3], seq[-1][3]) > 40.0, "the crow stayed at its roost"
    heard = {what for _f, what in sounds(log, "Crow")}
    for needed in ("WingFlap_TakeOff", "CawCloseWithoutSil", "WingFlap_Medium_Rd", "WingFlap_Medium_lp"):
        assert any(needed in what for what in heard), (needed, heard)
    print("ok  a crow takes off when the player enters its zone (action 10, 40 m away in 8 s) with its flap and caw sounds")


def check_crow_shot(scratch):
    # A shot (paf) kills a crow: its corpse is a copy that plays the death actions merged from
    # AnimalResource_Raven (0x32 or 0x33, then 0x34 the fall and 0x35 the crash)
    log = run(scratch, "--wog", SUPERMARKET, "--start", "-127,58.7,-2.7,0", "--input", "300 .", "--every", "15",
              "--sound", "--opaf", "Cine_ChSpe_Raven01.obj,0x101,77,1,1", "--fauna", "copies")
    corpse = [a for _f, a, _r, _p in next(iter(rows(log).values()))]
    assert 0x35 in corpse, ("the corpse never landed", corpse)
    shot = sounds(log, "Crow")
    assert shot and min(f for f, _ in shot) >= 60, ("a crow sound before the shot", shot[:2])
    assert any("WingFlap_Hard" in what for _f, what in shot), shot
    print("ok  a shot crow's corpse plays its death actions to the crash (0x35) with the impact, cry and flap sounds")


def check_rats(scratch):
    # The Safe House's rats idle from the load; entering CineEVT_RTC_Rats01's zone makes some run (action 10)
    # along their path, with the crawl and squeak sounds of their animations
    log = run(scratch, "--wog", SAFE_HOUSE, "--start", "-64.493,-3.892,57.914,37.5", "--input", "40 .", "--every", "20",
              "--fauna", "PFB_Cn_Rat")
    idle = rows(log)
    assert len(idle) == 19, f"the Safe House's {len(idle)} rats, not 19"
    assert all(seq[0][1] == 0 for seq in idle.values()), [seq[0] for seq in idle.values() if seq[0][1] != 0][:2]
    log = run(scratch, "--wog", SAFE_HOUSE, "--start", "-25.3,-6.6,61.05,0", "--input", "600 .", "--every", "60",
              "--sound", "--fauna", "PFB_Cn_Rat")
    runners = [seq for seq in rows(log).values() if any(a == 10 for _f, a, _r, _p in seq)]
    assert runners and any(distance(s[0][3], s[-1][3]) > 3.0 for s in runners), "no rat ran"
    heard = {what for _f, what in sounds(log, "Rat")}
    assert any("RatCrawl" in w for w in heard) and any("RatSqueak" in w for w in heard), heard
    print("ok  the Safe House's 19 rats idle from the load; the zone sends some running, crawling and squeaking")


def check_skipped_events(scratch):
    # An event whose draw (m_SkipProba) or save says skip runs its bypass at its init (0x1014E500 -> 0x1024E330):
    # each animal of its m_ToDeactivate stops applying and rendering. Ours switched off the model of the animal's
    # file (zd_ObjectGet) and left the placed rat seated where it was, never to move
    out, err = run_traced(scratch, "--wog", SAFE_HOUSE_SAS1, "--start", "-50.6,-37.1,62.9,0", "--input", "30 .",
                          "--every", "29", "--fauna", "PFB_Cn_Rat")
    bypassed = set(re.findall(r"EVE activator ([0-9A-F]{8}) bypassed", err))
    state = switched(out, 29)
    switched_off = 0
    for event, rats in SAFE_HOUSE_EVENTS.items():
        for rat in rats:
            want = (0, 0) if event in bypassed else (1, 1)
            assert state[f"PFB_Cn_{rat}.obj"] == want, (event, rat, event in bypassed, state)
            switched_off += event in bypassed
    assert switched_off, "no event was bypassed: the draws changed, so this check has nothing to compare"
    print(f"ok  the Safe House's bypassed events switch their rats off ({switched_off} of 19) and the others' stay")


def check_rat_zone(scratch):
    # The rat on the can (PFB_Cn_Rat09 at -49.7,-38.3,63.8): its event's zones (CineEVT_RTC_Rats09's box, x -50.04..-41.85
    # and y -37.88..-32.47; ZDE_supp_Rats09's, x -53.55..-50.25 and y -36.82..-34.18) don't hold a player at
    # -50.6,-37.1: it stays seated; walking east into the box makes it stand up (21) and run (10)
    out, err = run_traced(scratch, "--wog", SAFE_HOUSE_SAS1, "--start", "-50.6,-37.1,62.9,0",
                          "--input", "30 .;60 W;200 .", "--every", "15", "--fauna", "PFB_Cn_Rat09")
    assert "EVE activator 9D90383B bypassed" not in err, "Rats09's draw bypassed it: its rats are gone, pick another"
    seq = rows(out)[("9D90382F", 0)]
    acted = [(f, a) for f, a, _r, _p in seq if a != 0]
    assert [a for _f, a in acted][:2] == [21, 10], seq
    assert [f for f, a, _r, _p in seq if a == 0][:3] == [15, 30, 45], "the rat moved before the player had walked"
    walked = re.findall(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+\S+\s+(-?[\d.]+)\s", out, re.M)
    x_at = {int(f): float(x) for f, x in walked}
    assert x_at[30] == -50.6 and x_at[acted[0][0] - 15] < -50.04, "the player was in the zone before the rat moved"
    assert x_at[acted[0][0] + 15] > -50.04, x_at
    print("ok  the can rat stays seated while the player is outside its zone (-50.6, -37.1) and runs once he is in it")


def check_empty_track_event(scratch):
    # CineEVT_RTC_raven02's track 0 (the one ActivatorEvent's end guard, 0x1014E0B0, watches) is an empty position
    # track: the exe's event apply (0x770770) never advances a track without cues, so it keeps running and the event
    # plays its other tracks. Ours stopped it, the event ended on its first tick and the two crows never took off
    log = run(scratch, "--wog", "M02_SupermarketEXTtoSupermarketIN", "--start", "-96.76,68.12,0.34,0",
              "--input", "300 .", "--every", "20", "--fauna", "Cine_ChSpe_Raven02")
    seq = rows(log)[("9D9006B1", 0)]
    assert seq[0][2] == 1, "the draw skipped raven02's event: its crows are gone, pick another event"
    assert 10 in [a for _f, a, _r, _p in seq], seq
    print("ok  an event whose track 0 is empty plays its other tracks (the supermarket's raven02 takes off)")


def melee_animal(scratch, wog, start, name, key):
    """One bat swing at an animal (the view down by 0.8 rad): the log and the corpse's actions."""
    log = run(scratch, "--wog", wog, "--start", start, "--give", "WPN_BaseballBat_Entity",
              "--input", "60 .;40 RMB 0,6;2 RMB+LMB;100 RMB;30 .", "--every", "5", "--melee", "--sound", "--fauna", name)
    seq = rows(log)
    assert seq[(key, 0)][0][2] == 1, f"{name} isn't there: its event's draw bypassed it, pick another animal"
    # 0x100673F2: the capsule's hit on an object whose AI is a GPE_Raven sends its rank-0 modifier a paf of
    # type 0, 100 damage, the weapon's primary impulse (20) and weapon type 6, the bat itself the sender
    pafs = re.findall(rf"^\s*(\d+)\s+[\d.]+ paf to {name}\.obj type (0x[0-9a-f]+) dmg ([\d.]+) imp ([\d.]+) "
                      rf".* wt (\d+) .* from (\S+)$", log, re.M)
    assert pafs, "the bat's swing never reached the animal"
    assert pafs[0][1:] == ("0x0", "100.0000", "20.000", "6", "WPN_BaseballBat_Entity.obj"), pafs[0]
    # the animal stops applying and rendering, its corpse (the copy) plays the death action
    last = max(f for (k, c), s in seq.items() for f, *_ in s)
    assert switched(log, last)[f"{name}.obj"] == (0, 0)
    return log, [action for _f, action, _r, _p in seq[(key, 1)]]


def check_melee_rat(scratch):
    # The bat kills a rat as a shot does: its corpse plays the rat's death (action 50) with the death squeak
    log, corpse = melee_animal(scratch, SAFE_HOUSE_SAS1, "-50.41,-38.94,62.93,51", "PFB_Cn_Rat09", "9D90382F")
    assert corpse[0] == 50, corpse[:3]
    assert sounds(log, "RatSqueakDeath"), "no death squeak"
    print("ok  a bat swing kills a rat (paf type 0, 100 damage): its corpse plays the death (50) and squeaks")


def check_melee_crow(scratch):
    # A perched crow (action 0) dies in its Hit Idle (0x32 = 50), then the crash (0x35 = 53), with its cry and flap
    log, corpse = melee_animal(scratch, GAS_STATION, "-94.45,118.07,6.2,0", "Cine_ChSpe_Raven14", "B7D13A35")
    assert corpse[0] == 50 and 53 in corpse, corpse[:12]
    heard = {what for _f, what in sounds(log, "Crow")}
    assert any("Crow_Die" in w for w in heard) and any("WingFlap_Hard" in w for w in heard), heard
    print("ok  a bat swing kills a perched crow (paf type 0, 100 damage): Hit Idle, the crash, the cry and the flap")


def check_sound_signal(scratch):
    # SND_AnimalsManager's "Stop Animals" tests a sound signal (Test_SoundSignal, track 0 id 1): the
    # pistol's shots raise it and the sequence runs; "Play Animal" follows 10 s after it ends
    log = run(scratch, "--wog", FRONT_SWAMP, "--start", "-16,28.26,0,180", "--give", "WPN_HandGunBrowningMP_Entity,3,0",
              "--input", "60 .;1 . 0,75;60 RMB;2 RMB+LMB;20 RMB;2 RMB+LMB;1500 .", "--every", "60", "--seq", "--sound")
    done = re.findall(r"^\s*(\d+) seq SND_AnimalsManager\(\$91D\)\.obj (\d) complete", log, re.M)
    assert [seq for _f, seq in done] == ["0", "1"], done
    assert int(done[1][0]) - int(done[0][0]) >= 600, done
    print("ok  the shots silence the animals managers' sounds (sequence 0) and bring them back 10 s later (1)")


def main():
    for case in (check_crows_idle, check_crow_takeoff, check_crow_shot, check_rats, check_skipped_events, check_rat_zone,
                 check_empty_track_event, check_melee_rat, check_melee_crow, check_sound_signal):
        with tempfile.TemporaryDirectory(prefix="zd-fauna-") as scratch:
            case(Path(scratch))


if __name__ == "__main__":
    main()
