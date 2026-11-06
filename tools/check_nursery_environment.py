#!/usr/bin/env python3
"""The Nursery's authored fan EVE and interior-thunder SCR, using installed data."""

import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS


def main():
    with tempfile.TemporaryDirectory(prefix="zd-nursery-environment-") as scratch:
        folder = Path(scratch)
        result = subprocess.run(
            [*HEADLESS, str(DATA), "--wog", "M12_NurserySASStoNursery",
             "--start", "32.213,202.493,-12.099,0",
             "--teleport", "4,38.176,199.634,-11.848,0",
             "--teleport", "8,41.603,198.362,-11.848,0",
             "--input", "660 .", "--every", "660", "--sound", "--fields"],
            cwd=ROOT, capture_output=True, text=True, errors="backslashreplace", check=False,
            env={**os.environ, "ZD_SAVE_DIR": str(folder / "saves"),
                 "ZD_CONFIG_DIR": str(folder / "config"), "ZD_SND_LOG": "1", "ZD_SCR_TRACE": "1"})
        assert result.returncode == 0, result.stderr[-1500:]
        assert "stopped at word" not in result.stderr
        assert "event BFD011AB track 1 plays Amb_Sfx_FanOnBlinds_LP.set" in result.stderr
        assert "SCR 0804A57C rule Thunder_Aller" in result.stderr
        distant = re.findall(r"^\s*(\d+)\s+[\d.]+ sound Amb_Sfx_Thunder_Distant_Inside_Rd.set", result.stdout, re.M)
        crack = re.findall(r"Amb_Sfx_Thunder_Crack_Inside_Rd.set", result.stdout)
        assert distant == ["0", "241", "511"], distant
        assert len(crack) == 3, crack
        print("ok  Nursery fan: curtain EVE BFD011AB track 1 starts the shipped FanOnBlinds loop")
        print("ok  Nursery SCR: entry, room and vault zones play interior distant/crack thunder at frames 0, 241, 511")


if __name__ == "__main__":
    main()
