#!/usr/bin/env python3
"""M10's Tower catacombs: the crawler that pops out of the pipe, and the music that follows it.

M10_TowerBeachtoTowerCastleInterior, the crawlspace north of (-262.701, -48.475, -22.0) (a playtest: the port played a
stinger before the music, retail does not). `SEQ_Zombi_Canalisation` applies `LD_SPW_Canalisation` (a crawler, stance 4,
omniscient) when the player enters `LD_ZDE_Zombi_Canalisation` (-262.6, -45.85, -22). The music that answers it:

* `SND_Chill_Tunnel_Fear` (a `rabbids::MusicPlayer`, music 10 `Mus_Fear_Nursery.set`, priority 140, `music_Delai` 0.7 s):
  the spawner's status is 0 (alive), the music starts 0.7 s after the crawler;
* `SND_Chill_Tunnel_FearOutro` (music 11 `Mus_Fear_Nursery_Outro.set`, priority 141): status 1, its zombie dead;
* the kit `SND_Chill_Tunnel_BooStinger($91D)` (`Mus_Sfx_Stinger_Booh_01.set`, a mode 2 condition kit: the same spawner
  alive) would play a stinger at once, but its object stands in sector 21 (-231.8, -53.2, -17.4), 31 m from the crawler,
  while the player in the crawlspace raises sectors 18, 19 and 20. The object pass applies only the active objects
  (`0x601010`, `0x602FE0`: sector 0 or none, control `0x40000`, or one of its sectors raised by the player's landing,
  `ViD_SectoUpdateApply`), so the exe never steps that kit's player there: no stinger up front. The port stepped the
  scene's kit objects the engine's world does not run (no AI instance) whatever their sectors, and played it
  (snd::SoundWorld::sectorsPass, T333).

It reads one headless run per case: the music requests (`--music`), every SLib voice with its first frame
(`--sound-voices`) and the crawler's spawn (`--zombie`).

  crawlspace    no stinger; the music starts 42 frames (0.7 s at 60 fps) after the crawler; killed, the outro plays
                at the kill's frame, at priority 141
  sector 21     the player goes to the stinger's object while the crawler is alive: the stinger plays then, as the
                object pass would apply the kit as its sector turns active (0x630A10 with the sector flag)
  Boouh         the sewer's scare (`LD_SPW_Boouh`, `SND_Chill_SewerBoo_BooStinger` in sector 16, the player's own
                at the spawn): its stinger still plays, two frames before its music, as designed
"""

import os
import re
import subprocess
import tempfile
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
WOG = "M10_TowerBeachtoTowerCastleInterior"
START = "-262.701,-48.475,-22.0,0"  # the playtest's feet
ZONE = "0.5,-262.6,-45.85,-22,90"  # LD_ZDE_Zombi_Canalisation, entered at frame 30
STINGER = "Mus_Sfx_Stinger_Booh_01.set"
FEAR = "Mus_Fear_Nursery.set"
OUTRO = "Mus_Fear_Nursery_Outro.set"
FPS = 60


def run(folder, *args):
    result = subprocess.run(
        [*HEADLESS, str(DATA), *args], cwd=ROOT,
        env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def first_voices(log):
    """{set name: the first frame a voice of it is listed}"""
    first = {}
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+\s+voice (\S+\.set):", log, re.M):
        first.setdefault(m.group(2), int(m.group(1)))
    return first


def request(log, text):
    """the first frame of a music line (a player's test or its request) that contains the text"""
    m = re.search(rf"^\s*(\d+) music player {re.escape(text)}", log, re.M)
    assert m, f"no music line: {text}"
    return int(m.group(1))


def spawn_frame(log, zombie):
    m = re.search(rf"^\s*(\d+)\s+[\d.]+\s+zombie {re.escape(zombie)}\.obj st 0 ", log, re.M)
    assert m, f"{zombie} never spawned"
    return int(m.group(1))


def crawlspace(folder):
    # the crawler spawns, the player is not hurt (no input), the pistol-less kill at 6 s (a paf on the crawler)
    log = run(folder, "--wog", WOG, "--start", START, "--input", "900 .", "--every", "1", "--music", "--sound-voices",
              "--zombie", "LD_SPW_Canalisation", "--teleport", ZONE, "--zpaf", "0x100032,10000,6,6,6,0.3,6")
    voices = first_voices(log)
    spawn = spawn_frame(log, "LD_SPW_Canalisation")
    assert spawn == 34, f"the zone is entered at frame 30 and the crawler spawns at 34, not {spawn}"
    # no stinger, however long the crawler is alive: the kit's object is in a sector nobody raised
    assert STINGER not in voices, f"{STINGER} played at frame {voices[STINGER]} in the crawlspace"
    assert "Mus_Fear_TowerWater_Stinger_DEF.set" not in voices, "the sewer scare's stinger played"
    # the music: the player's tests pass with the spawn; its delay (0.7 s) puts the request 42 frames later
    assert request(log, "SND_Chill_Tunnel_Fear.obj: start tests passed (music 10, delay 0.700 s)") == spawn
    ask = request(log, "SND_Chill_Tunnel_Fear.obj asks for music 10 priority 140")
    assert ask == spawn + round(0.7 * FPS), f"the cuckoo music was asked at frame {ask}, the spawn was at {spawn}"
    assert voices[FEAR] == ask, f"the music's voice starts at frame {voices[FEAR]}, its request was at {ask}"
    # killed (the paf lands at 6 s, frame 361): the outro, priority 141, in the same frame, and no stinger either
    dead = request(log, "SND_Chill_Tunnel_FearOutro.obj: start tests passed (music 11, delay 0.000 s)")
    assert dead >= 360 and request(log, "SND_Chill_Tunnel_FearOutro.obj asks for music 11 priority 141") == dead
    assert voices[OUTRO] == dead, f"the outro's voice starts at frame {voices[OUTRO]}, the kill was at {dead}"
    assert voices[FEAR] < voices[OUTRO]
    return spawn, ask, dead


def sector21(folder, spawn):
    # at 3 s (frame 180) the player stands where the stinger's object is: its sector turns active, the kit is applied
    # again (0x630A10) and its condition (the crawler alive) holds
    log = run(folder, "--wog", WOG, "--start", START, "--input", "500 .", "--every", "1", "--music", "--sound-voices",
              "--zombie", "LD_SPW_Canalisation", "--teleport", ZONE, "--teleport", "3,-231.8,-53.2,-17.4,0")
    voices = first_voices(log)
    assert spawn_frame(log, "LD_SPW_Canalisation") == spawn
    assert STINGER in voices, "the stinger never played, even beside its object"
    at = voices[STINGER]
    assert 180 <= at <= 184, f"the stinger played at frame {at}, not as the player reached its sector (frame 180)"
    assert voices[FEAR] < at, "the music came after the stinger"
    return at


def boouh(folder):
    log = run(folder, "--wog", WOG, "--start", START, "--input", "400 .", "--every", "1", "--music", "--sound-voices",
              "--zombie", "LD_SPW_Boouh", "--teleport", "0.5,-259.875,-47.86,-26.12,90")
    voices = first_voices(log)
    spawn = spawn_frame(log, "LD_SPW_Boouh")
    stinger = voices["Mus_Fear_TowerWater_Stinger_DEF.set"]
    music = voices["Mus_Fear_TowerWater_Lp_DEF.set"]
    assert stinger <= spawn <= music and music - stinger <= 3, (stinger, spawn, music)
    assert STINGER not in voices
    return spawn, stinger, music


def main():
    assert DATA.is_dir(), f"shipped Data missing: {DATA}"
    with tempfile.TemporaryDirectory(prefix="zd-tunnel-crawler-") as scratch:
        root = Path(scratch)
        spawn, ask, dead = crawlspace(root / "a")
        print(f"crawlspace: the crawler spawns at frame {spawn}, no stinger; the cuckoo music at {ask} "
              f"({(ask - spawn) / FPS:.2f} s later), the outro at the kill, frame {dead}")
        at = sector21(root / "b", spawn)
        print(f"sector 21: the player reaches the stinger's object at frame 180, the stinger plays at {at}")
        bspawn, stinger, music = boouh(root / "c")
        print(f"Boouh: spawn {bspawn}, its stinger {stinger}, its music {music}")
    print("ok  tunnel crawler: no stinger up front (the kit's sector is inactive), the music 0.7 s after, the outro at the kill")


if __name__ == "__main__":
    main()
