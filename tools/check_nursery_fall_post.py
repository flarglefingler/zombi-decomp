#!/usr/bin/env python3
"""The Nursery's floor fall switches the post-processing off and it comes back gradually, over 2 seconds.

`CineEVT_RTC_BrKLnNur_A_M01_FallInNursery` applies the render-parameter block
`BrKLnNur_A_M01_FallInNursery_RTC_CINE.rdp` (priority 255, fade in 0.2 s, fade out 2.0 s; groups 0x581: the
viewports, the bloom with its effect switched off, DOF and the colour grade) and switches it off at the event's end.
The Nursery's own bloom and grade are the render-parameter volumes' composite (priority 65 to 70, `+0x770`), which is
one of the sources of the view's update (`0x6A6940`, `k3d::RenderParamsManager::viewUpdate`): when the block goes,
its priority falls, so the group cross-fades from the block to the composite over the block's fade-out (2 s), at the
factor `t * lerp(from strength, to strength, t)` (`--render-params-blend`: the composite's strength is its coverage,
1 in the Nursery's rooms). This reads the update's log:

  - the bloom group (0x80) goes from the cinematic's block to the composite over 2.00 s at the event's end, and the
    DOF group (0x100) to the defaults over 2.00 s;
  - from that frame the bloom's blend factor rises from 0 to 1 in 120 frames, linearly, one frame at a time (it did
    not: the composite was blended over the result at once, so the bloom came back in a single frame);
  - the composite is a source of the update from the level's start (the Nursery's volumes take colours, fog, bloom
    and the grade).

Then the window's offscreen render of the same run, a frame at a time (`--play-shots 1`, `ZD_LOG_VIEW`): the view's
bloom weight and saturation, which the group's blend moves, are 0 and 1.2 while the cinematic holds the group and come
back to 1.6 and 0.5 over those 120 frames, one step a frame.

Isolated state: the saves and config go to a temporary folder.
"""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT, ZOMBI, run

GROUP = "0x80"
CINEMATIC = "BrKLnNur_A_M01_FallInNursery_RTC_CINE.rdp"
SWITCH = re.compile(r"^\s*(\d+)\s+[\d.]+ render params group (0x[0-9a-f]+) (\S+(?: \S+)?) -> (\S+(?: \S+)?) over ([\d.]+) s "
                    r"\(priority (\d+)\)", re.M)
VIEW = re.compile(r"view settings: effects ([0-9A-F]+);.*? weight ([\d.]+) radius [\d.]+.*?; saturation ([\d.]+);")
BLEND = re.compile(r"^\s*(\d+)\s+[\d.]+ render params blend group 0x80 \S+ t ([\d.]+) strength ([\d.]+) b ([\d.]+)", re.M)


def main():
    with tempfile.TemporaryDirectory(prefix="zd-nursery-fall-post-") as scratch:
        # Item 505 is the medicine the sequencer asks for (check_nursery_approach.py): the fall starts by itself
        log = run(Path(scratch), "--wog", "M12_NurserySAS1toNursery", "--start", "62.33,201.64,-16.073,90",
                  "--give-item", "505,1,20", "--input", "900 .", "--seq", "--render-params",
                  "--render-params-blend", GROUP, "--every", "900")
        switches = [(int(f), g, a, b, float(d), int(p)) for f, g, a, b, d, p in SWITCH.findall(log)]
        composite_at_start = {g for f, g, a, b, d, p in switches if f == 0 and b == "volumes' composite"}
        assert {"0x2", "0x80", "0x400"} <= composite_at_start, f"the volumes' composite is not a source: {composite_at_start}"
        print("ok  the render-parameter volumes' composite is one of the update's sources from the level's start")

        into = [s for s in switches if s[1] == GROUP and s[2] == "volumes' composite" and s[3] == CINEMATIC]
        out = [s for s in switches if s[1] == GROUP and s[2] == CINEMATIC and s[3] == "volumes' composite"]
        assert len(into) == 1 and len(out) == 1, (into, out)
        start, duration = out[0][0], out[0][4]
        assert abs(into[0][4] - 0.2) < 1e-6 and abs(duration - 2.0) < 1e-6, (into, out)
        assert [s for s in switches if s[1] == "0x100" and s[0] == start and s[3] == "defaults" and s[4] == 2.0], \
            "DOF does not go to the defaults over 2 s with it"
        print(f"ok  at frame {start} the bloom group goes from the cinematic's block to the composite over {duration:g} s")

        rows = {int(f): (float(t), float(s), float(b)) for f, t, s, b in BLEND.findall(log) if int(f) >= start}
        assert rows[start][2] < 0.01, f"the bloom's blend starts at {rows[start]}: it comes back at once"
        assert abs(rows[start + 60][2] - 0.5) < 0.02 and rows[start + 120][2] > 0.99, (rows[start + 60], rows[start + 120])
        assert all(abs(rows[start + 60][1] - 1.0) < 1e-6 for _ in (0,)), "the composite's strength is not 1 in the room"
        steps = [rows[f + 1][2] - rows[f][2] for f in range(start, start + 119)]
        assert all(0 < s < 0.02 for s in steps), f"the blend is not a gradual ramp: max step {max(steps):.3f}"
        print(f"ok  the bloom's blend factor rises {rows[start][2]:.3f} -> {rows[start + 60][2]:.3f} -> "
              f"{rows[start + 120][2]:.3f} over 120 frames, at most {max(steps):.4f} a frame")

        # The renderer's view settings, each frame of the run
        out = Path(scratch) / "shots"
        out.mkdir()
        env = {**os.environ, "ZD_SAVE_DIR": str(Path(scratch) / "render"), "ZD_CONFIG_DIR": str(Path(scratch) / "render/config"),
               "ZD_HIDE_GAME_HUD": "1", "ZD_LOG_VIEW": "1"}
        result = subprocess.run(
            [str(ZOMBI), "--data", str(DATA), "--size", "160x90", "--wog", "M12_NurserySAS1toNursery", "--play",
             "--play-start", "62.33,201.64,-16.073,90", "--play-give-item", "505,1,20", "--play-input", "580 .",
             "--play-shots", "1", "--screenshot", str(out / "frame.png")],
            cwd=ROOT, env=env, text=True, errors="backslashreplace", capture_output=True)
        assert result.returncode == 0, result.stdout[-1500:] + result.stderr[-1500:]
        frames = [(float(w), float(sat)) for _, w, sat in VIEW.findall(result.stdout + result.stderr)]
        held = [i for i, (w, _) in enumerate(frames) if w < 0.005 and i > 100]
        assert held, "the cinematic never switched the bloom off"
        back = held[-1]  # the last frame with the bloom off
        ramp = [w for w, _ in frames[back:back + 125]]
        full = next(i for i, w in enumerate(ramp) if w > 1.59)
        assert 115 <= full <= 125, f"the bloom comes back in {full} frames, not about 120"
        assert all(0 < ramp[i + 1] - ramp[i] < 0.03 for i in range(full - 1)), "the bloom's weight is not a gradual ramp"
        assert frames[back][1] > 1.19 and abs(frames[back + full][1] - 0.5) < 0.02, (frames[back], frames[back + full])
        print(f"ok  the view's bloom weight comes back 0.00 -> 1.60 in {full} frames (saturation 1.20 -> 0.50), "
              f"a frame at a time")


if __name__ == "__main__":
    main()
