#!/usr/bin/env python3
"""M11 alley: silence the chill/scream source on the real sequencer's deactivation."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-window-audio-") as temporary:
        log = run(Path(temporary), "--wog", "M11_GasStationSAS2toGasStation",
                  "--start", "-100.909,102.564,0.240,1.5", "--input", "60 .;300 w;240 .",
                  "--seq", "--music", "--sound-sources", "--sound-watch", "Amb_Sfx_FireChillFlat.set",
                  "--every", "20")
    rows = [(int(frame), int(count)) for frame, count in re.findall(
        r"^\s*(\d+)\s+\S+ sound watch Amb_Sfx_FireChillFlat.set live (\d+)", log, re.M)]
    assert rows and all(count == (1 if frame <= 140 else 0) for frame, count in rows), rows
    assert "142 seq SEQ_Window($AFD).obj 0 complete" in log
    assert "173 seq SEQ_Window($AFD).obj 1 complete" in log
    assert "asks for music 66 priority 140" in log
    print("ok  alley chill/scream source plays before approach and stops on the window trigger")
    print("ok  window sequence breaks the glass after 0.5 s and requests fear music after 1 s")


if __name__ == "__main__":
    main()
