#!/usr/bin/env python3
"""Shipped room snapshots: auxiliary-send units and preset weight normalization."""

from pathlib import Path
import re
import tempfile

from check_audio_propagation_flags import command


def probe(folder, *snapshots):
    args = []
    for snapshot in snapshots:
        args.extend(("--snapshot", snapshot))
    return command(folder, *args, "--source-only", "--probe-reverb", "--seconds", "1",
                   "--render", str(folder / "room.wav"))


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-room-mix-") as scratch:
        folder = Path(scratch)
        # A lone preset is copied without its snapshot weight (0x5DE740).
        single = probe(folder, "SafeHouse_Room_Living,0.25")
        assert "reverb: active 1 wet -1200 reflection 30 late 50 decay 2.0000" in single, single
        assert "reverb bus 30: present 1 flags 0 level -500" in single, single
        print("ok  one quarter-weight Living snapshot: preset remains -1200 mB; its send is -500 mB")

        # Both have priority 128. Normalize the parameter sum, but combine sends
        # in mB. The EXE includes group level on the subsequent send only.
        forward = probe(folder, "SafeHouse_Room_Living,0.25", "SafeHouse_Subway_Corridors,0.75")
        reverse = probe(folder, "SafeHouse_Subway_Corridors,0.75", "SafeHouse_Room_Living,0.25")
        for log in (forward, reverse):
            rows = re.findall(r"reverb: active 1 wet (-?\d+) reflection (\d+) late (\d+) decay ([\d.]+)", log)
            assert rows and rows[-1] == ("-975", "29", "49", "2.0000"), rows
            assert "reverb bus 2: present 0" in log, log
        assert "reverb bus 30: present 1 flags 0 level -1400" in forward, forward
        assert "reverb bus 30: present 1 flags 0 level -1466" in reverse, reverse
        print("ok  Living/Corridors 25/75 blend: -975 mB preset; native integer delay truncation retained")
        print("ok  auxiliary sends: -1400/-1466 mB in each registration order, matching 0x5DFB20")
        print("ok  absent source-bus sends remain absent; no room-wide reverb opt-in")


if __name__ == "__main__":
    main()
