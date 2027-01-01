#!/usr/bin/env python3
"""Tower prison: entrance sequence, audible placed breath, death stop and sleeper wake."""

from pathlib import Path
import re
import tempfile

from check_saves import run


WOG = "M10_TowerBeachtoTowerCastleInterior"
BREATH = "Amb_Sfx_Zmb_Geole_Rd.set"


def breathing(folder):
    # Start in the authored entrance volume, then go to the maintainer's reported view.
    # Starting directly at that view would bypass SEQ_Zombis_Geole's activation volume.
    log = run(folder, "--wog", WOG, "--start", "-214.75,-59.8,-23.05,90",
              "--teleport", "2,-217.031,-52.158,-26.233,89.6",
              "--teleport", "20,-215.75,-41.5,-26.375,90",
              "--zpaf", "0x100032,1000,6,6,20.15,1,1", "--input", "1320 .",
              "--every", "60", "--zombies", "--seq", "--sound-sources", "--sound-watch", BREATH)
    assert "seq SEQ_Zombis_Geole.obj all complete" in log
    for name in ("Prison_000", "Prison_001", "Prison_003", "Prison_005", "Prison_Door"):
        assert f"spawner LD_SPW_{name}.obj applies 1" in log, name
    voices = re.findall(r"^\s*(\d+)\s+\S+ sound watched voice " + re.escape(BREATH) +
                        r": (\S+) (-?\d+) mB bus 2:(-?\d+) user 0", log, re.M)
    at_view = [(wave, int(level), int(bus)) for frame, wave, level, bus in voices if 240 <= int(frame) < 1200]
    # The ambience bus is at -634 mB, or under a Prepper line at the dialogue ducking's -189 mB (SMX_DIALOG_Ducking, the kit
    # SND_Dialog_Ducking of _kit_interne, 0.1 s in and 3 s out): -823 .. -634; never the 24 dB of a distant chill mix
    assert at_view and all(-823 <= bus <= -634 for _, _, bus in at_view), at_view
    assert all(-3000 < level < -1500 for _, level, _ in at_view), at_view
    assert any("BreathIn_" in wave for wave, _, _ in at_view), at_view
    assert any("BreathOut_" in wave for wave, _, _ in at_view), at_view
    assert re.search(r"spawner LD_SPW_Prison_001.obj status 1 .* hp 0.0/700.0", log)
    assert re.search(r"^\s*1260\s+\S+ sound watch .* live 0$", log, re.M), "breath outlived its zombie"
    print("ok  entrance sequence applies all five prison spawners")
    print("ok  breath alternates in/out at the reported view; distant chill mixes no longer duck it by 24.16 dB")
    print("ok  linked spawner death stops the placed breath")


def sleeper(folder):
    log = run(folder, "--wog", WOG, "--start", "-214.75,-59.8,-23.05,90",
              "--teleport", "2,-217.031,-52.158,-26.233,89.6",
              "--teleport", "6,-219.7,-47.2,-26.375,90", "--input", "600 .",
              "--every", "60", "--zombie", "Prison_005", "--seq")
    rows = [(int(frame), int(action)) for frame, action in re.findall(
        r"^\s*(\d+)\s+\S+ zombie LD_SPW_Prison_005.obj st 0 .*? act (\d+)", log, re.M)]
    assert any(frame < 360 and action == 415 for frame, action in rows), rows
    assert any(frame > 360 and action == 417 for frame, action in rows), rows
    assert any(frame >= 540 and action not in (415, 417) for frame, action in rows), rows
    print("ok  seated prisoner wakes through perception on approach, then leaves the get-up action")


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-tower-tomb-") as temporary:
        folder = Path(temporary)
        breathing(folder / "breath")
        sleeper(folder / "sleeper")


if __name__ == "__main__":
    main()
