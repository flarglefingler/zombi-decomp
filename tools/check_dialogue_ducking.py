#!/usr/bin/env python3
"""The dialogue ducking: every spoken line lowers the other buses for its length plus a release (SA-001, SA-011).

The kit SND_Dialog_Ducking (an object of the kit world _kit_interne, sound kit play and stop mode 7) is a run-time
object: its kit modifier is stepped at its object's turn in the object pass (0x63D530 -> vt+0x38 = 0x6E0240). Its play
condition reads whether any set instance updated on bus 35 (DIALOG_WITH_DUCKING) or below it (0x5C8A20 counts each
one on its bus, 0x5DF210 adds a group's count to the groups above it and commits them, 0x6E1770 case 7); while it
holds the kit plays the snapshot SMX_DIALOG_Ducking (priority 250, 0.1 s fade in, 3 s fade out), and when it falls
the kit stops it (0x6E19C0).

The Safe House opening (Prepper's lines over the radio, docs/gameplay/flow/dialogues.md): while a line plays, the
buses sit at the snapshot's offsets (music -3.0 dB, ambience -1.9, zombies -4.3, GPE -5.2, weapons -3.1, the player's
-2.3), and once the last line has been over for the release they are back where they were. `ZOMBI --headless
--sound-mix` prints them.
"""

import os
import re
import subprocess
import tempfile
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))

# bus: the snapshot's offset in millibels (the audit's table, sound_audit/gaps.md SA-001: the engine's own busLevel)
OFFSETS = {"music": -304, "ambience": -189, "zombies": -425, "gpe": -520, "weapons": -312, "pc": -234}


def run(folder):
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", "M01M02_SafeHouseRoomSASS", "--opening", "--input", "2400 .", "--every", "30",
         "--dialogs", "--sound-mix"],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-ducking-") as temporary:
        out = run(Path(temporary))
    rows = []  # (frame, {bus: level}, dialogue group active)
    for m in re.finditer(r"^\s*(\d+)\s+[\d.]+ sound mix music (-?\d+) ambience (-?\d+) zombies (-?\d+) gpe (-?\d+) "
                         r"weapons (-?\d+) pc (-?\d+) dialogue-group (\d)", out, re.M):
        frame, *levels, active = (int(g) for g in m.groups())
        rows.append((frame, dict(zip(OFFSETS, levels)), bool(active)))
    assert len(rows) > 40, "no bus rows"
    assert any(active for _, _, active in rows), "no dialogue line ever held the dialogue bus"
    quiet = [levels for _, levels, active in rows[:4] if not active]
    assert quiet, "the run starts inside a line"
    base = quiet[0]
    # The first line, from the third second: from the second row after it starts (the 0.1 s fade in has run) to its
    # end, every bus is at its offset below the quiet level. (The lines after it overlap the release of the one before:
    # the snapshot's m_autoExclusiveDucking, which caps overlapping instances of one mix, is the mixer's SA-002.)
    first = next(i for i, (_, _, active) in enumerate(rows) if active)
    end = next(i for i in range(first, len(rows)) if not rows[i][2])
    settled = [(f, levels) for f, levels, _ in rows[first + 1:end]]
    assert len(settled) > 10, f"the first line held the dialogue bus for only {len(settled)} rows"
    for frame, levels in settled:
        for bus, offset in OFFSETS.items():
            got = levels[bus] - base[bus]
            assert abs(got - offset) <= 4, f"frame {frame}: bus {bus} is {got} mB off its quiet level, wanted {offset}"
    print(f"ok  while the first line plays: {', '.join(f'{b} {o:+d}' for b, o in OFFSETS.items())} mB from the quiet "
          f"level, {len(settled)} samples")
    # After the last line the release takes 3 s: the final rows are back at the quiet level
    last_active = max(f for f, _, active in rows if active)
    after = [(f, levels) for f, levels, active in rows if f >= last_active + 240]
    assert after, "the run ends before the release does"
    for frame, levels in after:
        for bus in OFFSETS:
            assert abs(levels[bus] - base[bus]) <= 2, f"frame {frame}: bus {bus} did not come back ({levels[bus]} vs {base[bus]})"
    print(f"ok  3 s after the last line the buses are back at the quiet level ({len(after)} samples)")
    # (and in the release the offsets shrink: the first row after the line is still partly ducked)
    release = [(f, levels) for f, levels, active in rows if last_active < f < last_active + 240]
    assert release and any(levels["music"] < base["music"] for _, levels in release), "no release was heard"
    print("ok  the release is a fade (the first rows after the line are still below the quiet level)")


if __name__ == "__main__":
    main()
