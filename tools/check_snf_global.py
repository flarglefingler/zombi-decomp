#!/usr/bin/env python3
"""The sound fields' global update, the bind progressions and the aux slot 1 echo
(docs/formats/sound.md, Sound fields, Runtime; Environmental processing).

Each check runs zd_sound (no window, no gamecode) on a shipped level state and reads what the traced code
makes of it:
  - a field whose flags have bit 0 (0x69DE00: every one but the Brick Lane street's) is not updated alone:
    the global manager (0x7380B0) lets the listener's highest area win per layer and the other fields stand
    down (state 0, their beds stopped); the street's field (flags 2) updates alone (0x69DEB0);
  - the door quad's progression through the bind (0x84CBC0): the transition zone falls from 0.5 at the quad
    towards its far end, and the layer's beds follow by 0x6DD4F0 (linear to millibel);
  - the echo of aux slot 1 (class 0x5EC5B0): the preset's level, delay and feedback (EA55 / EA57), and its
    repeats (Sound/SLib/Mixer/AuxBus.h).
"""

import os
from pathlib import Path
import re
import subprocess

from check_saves import DATA, ROOT


SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))


def sound(*args):
    result = subprocess.run([str(SOUND), str(DATA), *args], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace")
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def probes(log):
    """{probe position: {'candidates': [...], 'states': [...], 'sources': [...]}} of a --probe-fields run."""
    out = {}
    current = None
    for line in log.splitlines():
        m = re.match(r"probe (\S+): ", line)
        if m:
            current = out[m.group(1)] = {"candidates": [], "states": [], "sources": []}
            continue
        if current is None:
            continue
        m = re.match(r"  candidate (\S+) L(\d) (area|bind) (\d+) z (\S+)", line)
        if m:
            current["candidates"].append(m.groups())
        m = re.match(r"  (\S+) L(\d) state (\d)(?:: (.*))?", line)
        if m:
            current["states"].append(m.groups())
        m = re.match(r"  source field (\S+) L(\d) (.*)", line)
        if m:
            current["sources"].append(m.groups())
    return out


def main():
    assert DATA.is_dir() and SOUND.is_file(), "provide ZD_DATA and ZD_SOUND"

    # The flags decide the path: the Nursery's fields go through the manager, the Brick Lane street's alone.
    nursery = sound("--wog", "M12_NurserySASStoNursery", "--list")
    assert re.search(r"field SND_BrickLane_Nursery_SNF.obj .* flags 3,", nursery)
    gas = sound("--wog", "M11_GasStationtoGasStationSAS1", "--list")
    assert re.search(r"field SND_BrickLane_SNF.obj .* flags 2,", gas)
    print("ok  field flags: the Nursery's through the global manager (3), the Brick Lane street's alone (2)")

    # The Tower beach: where the Beach and the Exterior fields' meshes both lie under the listener, the
    # Exterior's floor is higher, so it alone plays (the beach field stands down in both layers)
    tower = probes(sound("--wog", "M10_TowerBeachtoTowerSASS", "--probe-fields", "--path", "-266,-100,-15;-266,-94,-15"))
    for position, found in tower.items():
        fields = {f for f, _, _, _, _ in found["candidates"]}
        assert fields == {"SND_SNF_MThaToBe.obj", "SND_SNF_MThaToCE.obj"}, (position, found["candidates"])
        winners = {f for f, _, _, _ in found["states"]}
        assert winners == {"SND_SNF_MThaToCE.obj"}, (position, found["states"])
        assert {f for f, _, _ in found["sources"]} == {"SND_SNF_MThaToCE.obj"}, (position, found["sources"])
    print("ok  Tower beach: two fields over the listener, the higher floor's field alone plays (global update)")

    # The door quad (0x84CBC0) of the supermarket's Store-to-SAS bind: the progression on the store's side of
    # the quad runs up to 0.5 at it and on to 1 beyond; the beds are the linear-to-millibel levels of 1 - p and p
    market = sound("--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--probe-fields", "--path",
                   "185,179.6,4;186,179.6,4;187,179.6,4;188,179.6,4;189,179.6,4")
    expected = {"186.00,179.60,4.00": (0.2060, -200, -1372), "187.00,179.60,4.00": (0.7100, -1075, -298),
                "188.00,179.60,4.00": (0.8510, -1654, -140)}
    for position, (progression, low, high) in expected.items():
        m = re.search(r"probe " + re.escape(position) + r".*?\n.*?L0 state 2: bind StoreTOSas, LargeStore / Office, "
                      r"progression (\S+), open 1.00, volumes (-?\d+) / (-?\d+) mB", market)
        assert m, position
        assert abs(float(m[1]) - progression) < 6e-5 and (int(m[2]), int(m[3])) == (low, high), (position, m.groups())
    assert "185.00,179.60,4.00: LargeStore ·" in market and "189.00,179.60,4.00: Office ·" in market
    print("ok  supermarket door quad: progression 0.2060 / 0.7100 / 0.8510 across its transition zone, beds -200/-1372, -1075/-298, -1654/-140 mB")

    # The echoes (aux slot 1) the outdoor mixes and the stun carry: EA55 / EA57 -> level (mB), delay (s), feedback
    for mix, level, delay, feedback in (("Ext_Street_Large_REV_ECH", -1600, 0.3, 0.05), ("Ext_Street_Small_REV_ECH", -2200, 0.1, 0.0),
                                        ("Ext_Wide_Parc_ECH", -3000, 0.1, 0.01), ("PC_Sfx_Explo_Stun_Effect_SMX", -1000, 0.1, 0.5)):
        m = re.search(r"aux 1 echo: level (-?\d+) mB, delay (\S+) s, feedback (\S+)", sound("--inspect-mix", mix))
        assert m and int(m[1]) == level and abs(float(m[2]) - delay) < 1e-3 and abs(float(m[3]) - feedback) < 1e-3, (mix, m and m.groups())
    print("ok  echo presets: Street_Large -1600 mB 0.3 s fb 0.05, Street_Small -2200 mB 0.1 s fb 0, Parc -3000 mB 0.1 s fb 0.01, Stun -1000 mB 0.1 s fb 0.5")

    assert "repeats yes" in sound("--selftest-echo") and "NO" not in sound("--selftest-echo")
    print("ok  echo: an impulse returns once per delay, each repeat the feedback times the last")


if __name__ == "__main__":
    main()
