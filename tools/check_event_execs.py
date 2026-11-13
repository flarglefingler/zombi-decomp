#!/usr/bin/env python3
"""The script methods only event track lists name (docs/gameplay/flow/scripts.md 3, Event lists' methods).

Three shipped events run headless, each with the cues' own parameters:
  - Exec_ShakeCamOfPlayer: the Front Gates' first napalm event (walked into with the USB key):
    its five cues queue their animations on the player's camera action list, and the camera
    object's kit plays the first entry's action;
  - Exec_TeleportObjectToPlayerBone: the Nightmare's fall: CINEVFX_Falling_Dust follows the
    player's bone down the shaft instead of waiting at the bottom;
  - Exec_UnlockUplayEndGame: the ending's video event: the cue's trigger is bound and answers 1
    (the PC method is a stub that changes nothing).
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS

# CineEVT_RTC_BuckFG_Napalm.tre's five cues: (animation, seconds), and the frames between them
NAPALM_SHAKES = ((9, 1.0), (15, 2.0), (9, 1.0), (9, 4.0), (14, 2.5))
NAPALM_GAPS = (11, 29, 42, 97)
END_VIDEO = "0xA6D032BF"  # CineEVT_BK_FinalEVAC_EndVideo($9CD).obj


def run(folder, *args):
    """The headless mode's stdout and stderr (the event trace, ZD_EVE_TRACE, goes to stderr)."""
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="backslashreplace",
                            capture_output=True,
                            env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"),
                                 "ZD_EVE_TRACE": "1"})
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def trigger_results(trace, event):
    """{(track, cue): [results]} of an event file's trigger cues."""
    out = {}
    for track, cue, result in re.findall(rf"EVE {event} track (\d+) cue (\d+): trigger -> (-?\d+)", trace):
        out.setdefault((int(track), int(cue)), []).append(int(result))
    return out


def shake(root):
    out, trace = run(root / "shake", "--wog", "M15_FrontGatestoFrontSwamp", "--start", "-32.19,4.0,0.4,90",
                     "--profile", "rebirth", "--give-item", "522,1,0", "--input", "60 .;150 W;400 .",
                     "--every", "600", "--flow", "--shakes")
    notes = [(int(f), int(a), float(d)) for f, a, d in
             re.findall(r"^ *(\d+) flow shake cam of player 0: animation (\d+) for ([\d.]+) s$", out, re.M)]
    assert [(a, d) for _, a, d in notes] == list(NAPALM_SHAKES), f"the napalm event's shakes: {notes}"
    frames = [f for f, _, _ in notes]
    gaps = tuple(b - a for a, b in zip(frames, frames[1:]))
    assert all(abs(g - want) <= 1 for g, want in zip(gaps, NAPALM_GAPS)), gaps

    states = [(int(f), int(n), int(first), int(kit)) for f, n, first, kit in
              re.findall(r"^ *(\d+) +[\d.]+ shakes (\d+) first action (-?\d+) camera kit action (-?\d+)$", out, re.M)]
    for frame, animation, _ in notes:
        queued = next(s for s in states if s[0] == frame)
        assert queued[1] >= 1 and queued[2] == animation, f"frame {frame}: the list after the cue: {queued}"
        played = next(s for s in states if s[0] > frame)
        assert played[3] == animation, f"frame {frame}: the camera kit plays {played[3]}, not {animation}"
    # Three are queued at once (the third cue), and the list empties once the last one's time is over
    assert max(s[1] for s in states) == 3, states
    last = notes[-1][0]
    # The last shake's entry leaves the list when its time is over (2.5 s, 150 frames after the cue). Since
    # SEQ_OnFire's burn paf (Exec_SendPaf) the yard's zombies are alight and one reaches the player about then: its
    # hit (the "hit marks" line) queues the player's own shake (animation 1), which the list puts first, so the list
    # needn't be empty and its first action can't tell. Where the zombie arrives depends on the AI generator the AI
    # director reseeds at the world's init (0x1029F3C0): at frame 586 before it was mirrored, at 571 since (the napalm's
    # entry, 14, was still second). The count tells: it falls when the entry leaves, and the camera kit then plays
    # no napalm shake
    emptied = next((b for a, b in zip(states, states[1:]) if b[0] > last and b[1] < a[1] and abs(b[0] - last - 150) <= 2),
                   None)
    assert emptied and emptied[3] != NAPALM_SHAKES[-1][0], f"the list after the last shake: {emptied}"
    cues = trigger_results(trace, "A6D02CEC")
    assert sorted(r for results in cues.values() for r in results) == [1] * 5, cues
    print(f"ok  Exec_ShakeCamOfPlayer: the napalm event queues {len(notes)} shakes from frame {frames[0]} "
          f"(gaps {gaps}); the camera kit plays each, and the last one's entry is gone at {emptied[0]}")


def teleport(root):
    out, trace = run(root / "teleport", "--wog", "M00_Nightmare", "--opening", "--teleport", "7,-2.81,-25.82,0.7,180",
                     "--input", "620 .", "--every", "30", "--object-transform", "CINEVFX_Falling_Dust")
    dust = {int(f): tuple(map(float, p.split(","))) for f, p in
            re.findall(r"^ *(\d+) +[\d.]+ object-state CINEVFX_Falling_Dust\.obj .* at ([-\d.,]+)$", out, re.M)}
    feet = {int(m[1]): (float(m[2]), float(m[3]), float(m[4])) for m in
            re.finditer(r"^\s*(\d+)\s+[\d.]+\s+\d+\s+\d+\s+[-\d.]+\s+([-\d.]+)\s+([-\d.]+)\s+([-\d.]+)\s", out, re.M)}
    falling = [f for f in sorted(dust) if f in feet and -27.0 < feet[f][2] < 0.0]
    assert len(falling) >= 3, f"the fall's samples: {falling}"
    for f in falling:
        offset = [d - p for d, p in zip(dust[f], feet[f])]
        assert abs(offset[0]) < 0.6 and abs(offset[1]) < 0.6 and 0.3 < offset[2] < 1.9, \
            f"frame {f}: the dust at {dust[f]}, the player's feet at {feet[f]}"
    drop = dust[falling[0]][2] - dust[falling[-1]][2]
    assert drop > 15.0, f"the dust fell {drop:.2f} m"
    cues = trigger_results(trace, "D49003FF")
    every_frame = max(cues.values(), key=len)
    assert len(every_frame) > 150 and set(every_frame) == {1}, {k: (len(v), set(v)) for k, v in cues.items()}
    print(f"ok  Exec_TeleportObjectToPlayerBone: the dust follows the falling player's bone "
          f"({len(falling)} samples, {drop:.1f} m down, {dust[falling[0]][2] - feet[falling[0]][2]:.2f} m above the feet); "
          f"the cue ran {len(every_frame)} frames")


def unlock(root):
    _, trace = run(root / "unlock", "--wog", "MThaTo_M17_RunToEvac", "--obj-apply", f"{END_VIDEO},1,1",
                   "--mdf-active", f"{END_VIDEO},69,0,1,1", "--input", "120 .", "--every", "120")
    cues = trigger_results(trace, "A6D032BE")
    assert cues.get((5, 0)) == [1], f"the end video's Exec_UnlockUplayEndGame cue: {cues}"
    print("ok  Exec_UnlockUplayEndGame: the end video's cue is bound and answers 1 (a stub on PC: no state changes)")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-event-execs-") as scratch:
        root = Path(scratch)
        shake(root)
        teleport(root)
        unlock(root)


if __name__ == "__main__":
    main()
