#!/usr/bin/env python3
"""The surface under the player and the noise it makes (docs/gameplay/zombies.md 5.11).

Raven's Flat: the broken glass of G_BrokenGlass_Small_Graph (game material 20, a MOTION mesh) on the
floor. Only the player's actor checks the material under it (PC_Actor's m_GMat_Check, 0x10255B50): its
ray down, sampled every 0.5 s once the first second has gone, finds material 20, and walking on it
drives the noise stimulus's radius up along Verre Brisé.crv by speed / maximum speed; off the glass
(material 23 under the floor) the radius eases back to 0. Standing still on it makes none.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-surface-") as temporary:
        log = run(Path(temporary), "--wog", "M08_RavensFlattoRavensFlatSAS1", "--start", "103.3,49.5,15.1,0",
                  "--input", "62 .;40 W;60 .", "--every", "5", "--surface")
    rows = [(int(f), int(m), float(n)) for f, m, n in re.findall(r"^\s*(\d+)\s+\S+ surface material (-?\d+) noise (\S+)$", log, re.M)
            if int(f) > 0]
    assert rows, "no surface rows"
    # The first sample comes after the timers' first second
    assert all(m == -1 for f, m, _ in rows if f < 55), rows
    glass = [(f, n) for f, m, n in rows if m == 20]
    assert glass and min(f for f, _ in glass) <= 65, rows
    standing = [n for f, n in glass if f <= 65]
    assert all(n == 0.0 for n in standing), standing
    walking = [n for f, n in glass if f > 65]
    assert max(walking) > 8.0, walking  # the curve's share of its 13 m at the walking speed
    assert rows[-1][2] < 1.0, rows[-5:]  # off the glass and still: the radius eased back
    print("ok  the player's ray down finds game material 20 (the broken glass)")
    print("ok  walking on it raises the noise's radius to %.1f m, standing still makes none, off it the radius eases to %.2f"
          % (max(walking), rows[-1][2]))


if __name__ == "__main__":
    main()
