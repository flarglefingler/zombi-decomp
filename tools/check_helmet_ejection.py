#!/usr/bin/env python3
"""An armored zombie's helmet comes off: what is heard (docs/gameplay/zombie_types.md 4.4, docs/formats/sound.md).

M06_PalacetoPalaceSAS1, Feu_Armor hit with three bat blows (zpaf 0x100032): the third takes the helmet off
(0x1008CA20: the hat thrown, its sound parameter 10 to 0, item 0x1B through the sound helper). Checks:

- every blow's helmet clang (Wea_Imp_Bat_Zmb_Armo_Helmet_Hit.set) starts at its distance level (-300 mB,
  well above the emulation threshold) and none of these voices asks for propagation, so the new probe's
  mute (-10000 mB until the first cutoff, 0x5F5250 / 0x5F52A0) cannot swallow the ejecting blow's sound;
- the third blow is the one with the helmet off (parameter 10 goes 1, 1, 0) and the hat then lands and is
  heard (GPE_PHY_ArmoredHat_Impact_Rd.set, above -2000 mB); no hat contact sound plays while it is worn
  (the unapplied start of the .mtn's bodies, docs/formats/census.md 2.2);
- item 0x1B, Zmb_Armo_Sfx_Hit_Helmet_Explo.set, is never started: the set has a play limitation of 3 (steal
  the lowest frequency) and a maximum of 0, which SLib's admission (0x5C9030: the count 0 is already "full",
  and there is no other instance of the set to steal from) never lets through, and it is the only set of the
  shipped data with a limitation of 1 to 4 and no maximum (known-bugs.md 239).
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT, run

SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))
CLANG = "Wea_Imp_Bat_Zmb_Armo_Helmet_Hit.set"
HAT = "GPE_PHY_ArmoredHat_Impact_Rd.set"
EMULATION_THRESHOLD = -6500  # SND_EmulationThreshold: quieter voices are virtualised (silent)


def sound_tool(folder, *args):
    result = subprocess.run([str(SOUND), str(DATA), *args], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")})
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-helmet-ejection-") as temporary:
        folder = Path(temporary)
        log = run(folder / "play", "--wog", "M06_PalacetoPalaceSAS1", "--start", "-307.85,78.5,6.0,270",
                  "--input", "300 .", "--every", "300", "--zombie", "Feu_Armor",
                  "--zpaf", "0x100032,65,6,6,1.5,1.0,3", "--melee", "--sound", "--sound-filters", "--sound-mute")
        items = sound_tool(folder / "kit", "--kit", "C2D03CDB", "--item", "27")
        limits = sound_tool(folder / "limits", "--scan-limits")

    starts = []  # (frame, set, level in mB) of every sound the gamecode started
    for line in log.splitlines():
        if re.match(r"^\s*\d+\s+\S+ sound (?!filter|mute|snapshot)", line):
            frame = int(line.split()[0])
            starts += [(frame, name, int(level)) for name, level in re.findall(r"(\S+\.set) \((-?\d+) mB", line)]
    clangs = [(int(f), float(p10)) for f, p10 in re.findall(
        r"^\s*(\d+)\s+\S+ sound filter " + re.escape(CLANG) + r": p10 (\d+)", log, re.M)]
    assert len(clangs) == 3, clangs
    assert [p for _, p in clangs] == [1, 1, 0], clangs  # the third blow takes the helmet off
    levels = [level for _, name, level in starts if name == CLANG]
    assert len(levels) == 3 and all(level > -1000 for level in levels), levels  # at its distance level
    assert CLANG not in re.findall(r"sound mute (\S+):", log), "the helmet clang asks for propagation"
    ejection = clangs[2][0]

    hat = [(frame, level) for frame, name, level in starts if name == HAT]
    assert hat and hat[0][0] > ejection and hat[0][1] > -2000, hat  # the thrown hat lands, and is heard
    rubbing = [frame for frame, name, _ in starts if name == "GPE_PHY_ArmoredHat_Friction_LP.set" and frame < ejection]
    assert not rubbing, rubbing  # the worn hat's bodies are not applied
    assert not [name for _, name, _ in starts if "Helmet_Explo" in name], "item 0x1B started"

    assert "nothing plays" in items, items
    never = [line for line in limits.splitlines() if line.startswith("never starts")]
    assert len(never) == 1 and "Zmb_Armo_Sfx_Hit_Helmet_Explo.set" in never[0], never
    print(f"ok  helmet: three clangs at {levels} mB, the third (frame {ejection}) with the helmet off; "
          f"the hat lands at frame {hat[0][0]} at {hat[0][1]} mB")
    print("ok  helmet: item 0x1B (Zmb_Armo_Sfx_Hit_Helmet_Explo.set, limitation 3, maximum 0) is refused by SLib's "
          "admission, the only such set in the data")


if __name__ == "__main__":
    main()
