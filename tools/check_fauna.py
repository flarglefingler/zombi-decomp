#!/usr/bin/env python3
"""The ambient animals (docs/gameplay/ambient_animals.md): the crows' and rats' idle at load, their
scripted takeoffs and runs, their sounds, the shot crow's corpse and the animals managers' sound signal.

Each case runs the headless player on a level state with `--fauna NAME`, whose rows give each animal's
current action (-1 none), its body bone's world position and its action signals every `--every` frames.
"""
from pathlib import Path
import math
import re
import tempfile

from check_saves import run

FAUNA_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ fauna (\S+) ([0-9A-F]{8}) copy (\d) applied (\d) rendered (\d) "
                       r"action (-?\d+) signals \d+ at \S+ body (\S+)", re.M)
SOUND_ROW = re.compile(r"^\s*(\d+)\s+[\d.]+ sound (.+?) Material", re.M)
SUPERMARKET = "M02_SupermarketEXTtoSupermarketSASS"
SAFE_HOUSE = "M09_SafeHouseRoomToSUB"
FRONT_SWAMP = "M04M05_FrontSwamptoFrontGates"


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
    for case in (check_crows_idle, check_crow_takeoff, check_crow_shot, check_rats, check_sound_signal):
        with tempfile.TemporaryDirectory(prefix="zd-fauna-") as scratch:
            case(Path(scratch))


if __name__ == "__main__":
    main()
