#!/usr/bin/env python3
"""An armored zombie's helmet comes off: what is heard (docs/gameplay/zombie_types.md 4.4, docs/formats/sound.md).

M06_PalacetoPalaceSAS1, Feu_Armor hit with three bat blows, first injected (zpaf 0x100032), then by the player's
own swings (the bat given, RMB raised, LMB struck): the third takes the helmet off (0x1008CA20: the hat thrown,
its sound parameter 10 to 0, item 0x1B through the sound helper). Checks, in both runs:

- every blow's helmet clang (Wea_Imp_Bat_Zmb_Armo_Helmet_Hit.set) starts at its distance level (-300 mB,
  well above the emulation threshold) and none of these voices asks for propagation, so the new probe's
  mute (-10000 mB until the first cutoff, 0x5F5250 / 0x5F52A0) cannot swallow the ejecting blow's sound;
- the third blow is the one with the helmet off (parameter 10 goes 1, 1, 0) and the hat then lands and is
  heard (GPE_PHY_ArmoredHat_Impact_Rd.set, above -2000 mB); no hat contact sound plays while it is worn
  (the unapplied start of the .mtn's bodies, docs/formats/census.md 2.2);
- the pop, item 0x1B, Zmb_Armo_Sfx_Hit_Helmet_Explo.set, starts once, within a few frames of the third blow
  and not before it, above the emulation threshold, and before the hat lands; and zd_sound's kit player
  plays the item. The set has a play limitation of 3 (steal the lowest frequency) and a maximum of 0, which
  SLib's admission (0x5C9030: the count 0 is already "full", and there is no other instance of the set to
  steal from) refuses in the exe as traced. It is the only set of the shipped data with a limitation of 1 to 4
  and no maximum, and the engine admits it (deviations.md T323, known-bugs.md 239: the maintainer hears the pop in
  retail). Without that deviation this check fails here.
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
POP = "Zmb_Armo_Sfx_Hit_Helmet_Explo.set"
EMULATION_THRESHOLD = -6500  # SND_EmulationThreshold: quieter voices are virtualised (silent)
# The player's own swings: the bat raised (RMB), struck (LMB) every 44 frames; blows land at 156, 335 and 512
SWINGS = "60 .;70 RMB" + ";2 RMB+LMB;42 RMB" * 14 + ";100 ."
PALACE = ["--wog", "M06_PalacetoPalaceSAS1", "--start", "-307.85,78.5,6.0,270"]


def sound_tool(folder, *args):
    result = subprocess.run([str(SOUND), str(DATA), *args], cwd=ROOT, capture_output=True, text=True,
                            errors="backslashreplace",
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")})
    assert result.returncode == 0, result.stderr + result.stdout
    return result.stdout


def heard(log, label):
    """Checks one run's three blows, the pop and the hat's landing; returns (ejection frame, pop frame, hat frame)."""
    starts = []  # (frame, set, level in mB) of every sound the gamecode started
    for line in log.splitlines():
        if re.match(r"^\s*\d+\s+\S+ sound (?!filter|mute|snapshot)", line):
            frame = int(line.split()[0])
            starts += [(frame, name, int(level)) for name, level in re.findall(r"(\S+\.set) \((-?\d+) mB", line)]
    clangs = [(int(f), float(p10)) for f, p10 in re.findall(
        r"^\s*(\d+)\s+\S+ sound filter " + re.escape(CLANG) + r": p10 (\d+)", log, re.M)]
    assert len(clangs) == 3, (label, clangs)
    assert [p for _, p in clangs] == [1, 1, 0], (label, clangs)  # the third blow takes the helmet off
    levels = [level for _, name, level in starts if name == CLANG]
    assert len(levels) == 3 and all(level > -1000 for level in levels), (label, levels)  # at its distance level
    assert CLANG not in re.findall(r"sound mute (\S+):", log), f"{label}: the helmet clang asks for propagation"
    ejection = clangs[2][0]

    hat = [(frame, level) for frame, name, level in starts if name == HAT]
    assert hat and hat[0][0] > ejection and hat[0][1] > -2000, (label, hat)  # the thrown hat lands, and is heard
    rubbing = [frame for frame, name, _ in starts if name == "GPE_PHY_ArmoredHat_Friction_LP.set" and frame < ejection]
    assert not rubbing, (label, rubbing)  # the worn hat's bodies are not applied

    pop = [(frame, level) for frame, name, level in starts if name == POP]
    assert len(pop) == 1, (label, "the helmet's pop must start once", pop)
    assert ejection <= pop[0][0] <= ejection + 5, (label, "the pop starts with the third blow", pop, ejection)
    assert pop[0][0] < hat[0][0] and pop[0][1] > EMULATION_THRESHOLD, (label, pop, hat)
    return ejection, pop[0], hat[0]


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-helmet-ejection-") as temporary:
        folder = Path(temporary)
        injected = run(folder / "injected", *PALACE, "--input", "300 .", "--every", "300", "--zombie", "Feu_Armor",
                       "--zpaf", "0x100032,65,6,6,1.5,1.0,3", "--melee", "--sound", "--sound-filters", "--sound-mute")
        swung = run(folder / "swung", *PALACE, "--give", "WPN_BaseballBat_Entity", "--input", SWINGS, "--every", "600",
                    "--zombie", "Feu_Armor", "--melee", "--sound", "--sound-filters", "--sound-mute")
        items = sound_tool(folder / "kit", "--kit", "C2D03CDB", "--item", "27")
        limits = sound_tool(folder / "limits", "--scan-limits")

    first = heard(injected, "injected blows")
    second = heard(swung, "the player's swings")
    assert POP in items and "nothing plays" not in items, items
    refused = [line for line in limits.splitlines() if line.startswith("refused by the exe")]
    assert len(refused) == 1 and POP in refused[0], refused  # the only set whose maximum is missing

    for label, (ejection, pop, hat) in (("injected", first), ("swung", second)):
        print(f"ok  helmet ({label}): the third blow (frame {ejection}) takes the helmet off; the pop starts at frame "
              f"{pop[0]} at {pop[1]} mB; the hat lands at frame {hat[0]} at {hat[1]} mB")
    print("ok  helmet: item 0x1B (Zmb_Armo_Sfx_Hit_Helmet_Explo.set, limitation 3, maximum 0, refused by the exe's "
          "admission as traced) is admitted by deviations.md T323, the only such set in the data")


if __name__ == "__main__":
    main()
