#!/usr/bin/env python3
"""A zombie killed in the rain lets its rain effects go at once (open-traces OT-1223).

The death behaviour's start (`0x10095D50`, BunnyActor vt+0x1A8) calls the puppet's CharacterVFX `0x10266250` for
every zombie with a puppet, after the interest drop and before the super zombie's, the spitter's and the screamer's
releases: the three rain attachments (the shoulders' and the head's particle copies, +0x278..+0x28C) are unlinked and
destroyed. Until the decay's start (`0x10265D90`, which calls it too) a corpse used to keep them. The weather channel
stays (+0x1B0 is only the rain's switch, 0x10269EA0), so the corpse is still wet, only without the falling-rain copies.

The Safe House's SAS-side room, rain from 0.5 s, the first zombie of `LD_Spawner_Scripted_Roaming_00` killed at 5.0 s
with a bat blow to the head (`--zpaf`): `--zombies --weather` prints its rain row (channel 2, three copies) until the
frame of the death, `--corpse-rain` the corpses' rows after it (the level's own 18 corpses were never alive and
never wet: channel 0). Isolated save folders; nothing is written into the repository.
"""
import os
from pathlib import Path
import re
import tempfile

from check_saves import run

# The outcome rides on a fixed run of the gamecode's random draws (the zombie's look, the idle fidgets)
os.environ["ZD_NO_IDLE_VARIATIONS"] = "1"

SPAWNER = "LD_Spawner_Scripted_Roaming_00.obj"
WEATHER = re.compile(r"^\s*(\d+)\s+[\d.]+ zombie " + re.escape(SPAWNER) + r" rain channel (\d+) exposed (\d) fx (\d)$",
                     re.M)
CORPSE = re.compile(r"^\s*(\d+)\s+[\d.]+ corpse-rain (\S+) channel (\d+) exposed (\d) fx (\d)$", re.M)
DEATH_FRAME = 300  # --zpaf at 5.0 s: the blow lands in frame 301


def main():
    with tempfile.TemporaryDirectory(prefix="zd-rain-death-") as scratch:
        log = run(Path(scratch) / "rain", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                  "--start", "4.43,7.12,55.5,-95", "--weather", "--weather-set", "2,0.5",
                  "--zombies", "--zombie", "Roaming_00", "--zpaf", "0x100032,1000,6,6,5,0.3,1",
                  "--corpse-rain", "--melee", "--input", "400 .", "--every", "5")

    # Alive in the rain: the weather channel and the three copies (the shoulders' and the head's)
    alive = {int(f): (int(c), int(fx)) for f, c, e, fx in WEATHER.findall(log) if int(f) <= DEATH_FRAME}
    assert alive.get(DEATH_FRAME) == (2, 3), f"the zombie wasn't wet before the blow: {alive.get(DEATH_FRAME)}"

    # The corpses that were wet when the zombie died: the zombie's own body, the level's old corpses never were
    after = [(int(f), name, int(c), int(fx)) for f, name, c, e, fx in CORPSE.findall(log) if int(f) > DEATH_FRAME]
    wet = {name for _, name, channel, _ in after if channel != 0}
    assert len(wet) == 1, f"expected one wet corpse after the blow, found {sorted(wet)}"
    body = wet.pop()
    rows = [(f, channel, fx) for f, name, channel, fx in after if name == body and channel != 0]
    assert rows and rows[0][0] <= DEATH_FRAME + 10, f"the dead zombie's corpse row is missing: {rows[:2]}"

    # Its rain copies went with the death, not with the decay
    assert all(fx == 0 for _, _, fx in rows), f"{body}: rain copies kept after the death: {rows[:3]}"
    assert all(channel == 2 for _, channel, _ in rows), f"{body}: the wet channel changed: {rows[:3]}"
    print(f"ok  rain death: {body} had 3 rain copies at frame {DEATH_FRAME}, 0 from frame {rows[0][0]} "
          f"({len(rows)} rows, channel 2 kept)")


if __name__ == "__main__":
    main()
