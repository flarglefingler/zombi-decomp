#!/usr/bin/env python3
"""The Bunker lab: the zombies banging on the fence are muffled by the wall and the closed door.

M06_BunkerHUBtoBunkerLabo, the player in the lab at (-37.234, -35.000, -0.016): SPW_Zombie_Grille01 and
02 shake the fence (Zmb_Gen_Sfx_Barrier_Fence_Metal_Shake.set) behind a wall at x = -40. Its filter
insert asks for propagation (0x40000000, 0x5F5250), which gives the voice a probe (0x5CFBA0). Until
that probe has its first result (0x5E7860 leaves its cutoff at 0) the exe holds the voice at -10000 mB
(the filter insert instance's +0xC, 0x5F5250), and afterwards lets that offset fall by a quarter each
update (0x5F52A0), so a bang never reaches the ear through the open band the probe hasn't closed yet.
The same set with a clear line (a probe source in the lab itself) fades in to its distance level.
"""

from pathlib import Path
import re
import tempfile

from check_saves import run

SET = "Zmb_Gen_Sfx_Barrier_Fence_Metal_Shake.set"
NEAR = "Zmb_Bsc_M1_Vox_Hit_Door_LightGrowl.set"
EMULATION_THRESHOLD = -6500  # SND_EmulationThreshold: quieter voices are virtualised (silent)


def voices(log, name):
    """(frame, wave, level in mB, low-pass in Hz) of the watched set's voices, frame by frame."""
    return [(int(frame), wave, int(level), int(cutoff)) for frame, wave, level, cutoff in re.findall(
        r"^\s*(\d+)\s+\S+ sound watched voice " + re.escape(name) + r": (\S+) (-?\d+) mB bus \d+:-?\d+ "
        r"user -?\d+ low-pass (\d+) Hz", log, re.M)]


def first_voice(rows):
    """The rows of the first voice (one wave, from its first frame on)."""
    wave = rows[0][1]
    first = rows[0][0]
    out = []
    for row in rows:
        if row[1] != wave or row[0] - first != len(out):
            break
        out.append(row)
    return out


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-lab-fence-audio-") as temporary:
        folder = Path(temporary)
        wall = run(folder / "wall", "--wog", "M06_BunkerHUBtoBunkerLabo",
                   "--start", "-37.234,-35.0,-0.016,-113.9", "--input", "330 .", "--every", "1",
                   "--sound", "--sound-watch", SET)
        clear = run(folder / "clear", "--wog", "M06_BunkerHUBtoBunkerLabo",
                    "--start", "-37.234,-35.0,-0.016,-113.9", "--input", "60 .", "--every", "1",
                    "--sound", "--sound-probe", NEAR + ",-35.0,-35.0,0.9", "--sound-probe-every", "600",
                    "--sound-watch", NEAR)

    rows = voices(wall, SET)
    assert rows, "the fence zombies never shook the fence"
    # No voice is ever heard (above the emulation threshold) through an open band: while a bang is
    # audible at all its low-pass is the wall's, at most 500 Hz
    for frame, wave, level, cutoff in rows:
        assert level <= EMULATION_THRESHOLD or cutoff <= 500, (frame, wave, level, cutoff)
    first = first_voice(rows)
    assert first[0][2] == -10000, first[:3]  # held silent while the probe has no result
    held = [r for r in first if r[2] == -10000]
    # A new probe takes 0.07 s of timer (5 updates), the ray, its result with the paths, their pick: 8 frames (0x5CE550). The
    # shake is played with SLib's flag 0x20 (SND_Play, 0xC33040) and starts at the next update (0x5C24E0), and the follow
    # that comes right after the play (InstanceOwnerSet, 0x5C82B0) joins no keyed probe: the voice has no probe of its own
    # to follow until its filter insert's start event gave it one (0x5CFBA0), so it runs its own cold: its start is in
    # the update of its play, the probe's first step in the next (the propagation update 0x5CD310 comes first), so it is
    # held at -10000 mB for 9 frames (SA-035; before it joined the zombie's warm keyed probe and was held for 1 frame)
    assert len(held) == 9, len(held)
    rise = [r[2] for r in first[len(held):len(held) + 8]]
    assert rise == sorted(rise), rise  # then the quarter-steps bring it up
    steady = first[len(held) + 12:len(held) + 40]
    assert steady and all(-2700 <= r[2] <= -2000 and r[3] <= 300 for r in steady), steady
    print(f"ok  lab fence: {len(held)} frames at -10000 mB until the probe answers, then "
          f"{rise[0]} .. {steady[0][2]} mB")
    print(f"ok  lab fence: audible only at {max(r[3] for r in first[len(held):])} Hz or lower "
          f"(wall and closed door), never through the unfiltered band")

    near = voices(clear, NEAR)
    assert near, "the clear-line probe never played"
    start = first_voice(near)
    held = [r for r in start if r[2] == -10000]
    assert len(held) == 7 and start[len(held)][2] > -10000, start[:12]  # 5 updates, the ray, its result
    final = start[len(held) + 12]
    assert -1500 <= final[2] <= -300 and final[3] > 10000, final  # its distance level and cutoff
    print(f"ok  lab clear line: {len(held)} frames silent, then fades to {final[2]} mB at {final[3]} Hz "
          f"(the probe's 20 kHz leaves the distance cutoff)")


if __name__ == "__main__":
    main()
