#!/usr/bin/env python3
"""Only type-24 filters opting into SLib propagation may take a wall cutoff."""

import os
from pathlib import Path
import re
import subprocess
import tempfile
import wave

from check_saves import DATA, ROOT


SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))


def command(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(SOUND), str(DATA), *args], env=env, cwd=ROOT,
                            capture_output=True, text=True, errors="backslashreplace")
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def probe(folder, name, source):
    output = folder / "probe.wav"
    log = command(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--source-set", name,
                  "--source", source, "--source-only", "--camera", "-76,4,59",
                  "--seconds", "1", "--probe-propagation", "--render", str(output))
    cutoffs = [int(value) for value in re.findall(r"source voice .*low-pass (\d+) Hz", log)]
    assert cutoffs, log
    with wave.open(str(output)) as wav:
        assert wav.getnframes() > 0 and any(wav.readframes(wav.getnframes())), "silent decode"
    return cutoffs


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-propagation-flags-") as temporary:
        folder = Path(temporary)
        plain = "Wea_Imp_Bullet_Dirt"
        requested = "Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl"
        horde_opening = "Zmb_Hord3_Vox_ChaseScream_Rd_M00_Part1_A"
        for name, flag in ((plain, "00000000"), (horde_opening, "00000000"),
                           (requested, "40000000")):
            assert re.search(rf"filter: .* flags {flag},", command(folder, "--inspect-set", name))
        results = {}
        for name in (plain, horde_opening, requested):
            for label, source in (("clear", "-76,8,59"), ("wall", "-72,4,59")):
                part = folder / f"{name}-{label}"
                part.mkdir()
                results[name, label] = probe(part, name, source)
        assert results[plain, "clear"] == results[plain, "wall"], results
        assert all(value == 12064 for value in results[plain, "wall"]), results
        assert results[horde_opening, "clear"] == results[horde_opening, "wall"], results
        assert min(results[requested, "wall"]) < min(results[requested, "clear"]), results
        print("ok  shipped bullet filter 00000000: wall leaves its 12064 Hz distance cutoff unchanged")
        print("ok  shipped zombie filter 40000000: wall propagation still lowers its cutoff")
        print("ok  Nightmare opening-horde filter 00000000: wall leaves its authored cutoff unchanged")
        # Horde resources without a filter never request propagation. They must
        # retain their authored routing rather than gaining an invented wall filter.
        horde = command(folder, "--inspect-set", "Zmb_Hord3_Vox_ChaseScream_Rd_M00_Part2")
        assert "wave " in horde and "filter:" not in horde, horde
        print("ok  Nightmare second-horde set has no filter insert; its authored routing is unchanged")


if __name__ == "__main__":
    main()
