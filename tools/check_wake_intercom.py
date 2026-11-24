#!/usr/bin/env python3
"""The Prepper's wake-up voice in the Safe House (the Safe House's loudspeaker): what plays, and what it sends to the room.

After the Nightmare's death the player wakes in the Safe House bed and the Prepper starts talking (`SEQ_Dialogue_M01`
sequence 0, rank 51, "Wakey, wakey"). The line goes through the dialogue manager like every other
(`rabbids::DialogManager` line `0x102988A0`, docs/gameplay/flow/dialogues.md 3): the call names no speaker
(`m_Speaker` 0), so the voice is not placed at an object; its output is `HP-SAFEHOUSE` (bank 3 of the radio's kit: the
loudspeaker's click, then its static under the voice). What makes it sound like a room is in the set and the room's
mix, not in the manager: the Safe House loudspeaker's sets (`..._PREP_SAF_...`) send to the reverb slot at -25 mB and
to the echo slot at -588 mB, where the Prepper's radio sets (`..._PREP_DRC_...`) send -1331 mB to the reverb and nothing
to the echo; the room's scene mix (`SafeHouse_Room_Living.smx`) gives the reverb slot a 2 s room reverb (-1200 mB) and
no echo (-10000 mB). `ZOMBI --headless --sound-aux` prints the slots and the voices' sends.

The effects themselves are the engine's models, not XAudio2's (docs/sound_audit.md SA-024): this check pins the data
path (what is sent, where), not how loud the tail is. the model's output level is deviation 25 (+12 dB, set by ear against retail).
"""

import os
import re
import subprocess
import tempfile
from pathlib import Path

from zombi_app import HEADLESS

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
SOUND = Path(os.environ.get("ZD_SOUND", ROOT / "engine/build/zd_sound"))

LINE_SET = "VO_ACT2_M04_WORL_02_PREP_SAF_0006870"  # "Wakey, wakey"
RADIO_SET = "AI_MB_ZU_M02_MAIN_01_03_PREP_DRC_0011888"  # one of the Prepper's radio lines (CB-DRC)


def run(folder):
    result = subprocess.run(
        [*HEADLESS, str(DATA), "--wog", "M00_Nightmare", "--opening", "--paf", "0x1008001,1000,4", "--paf-count", "1",
         "--input", "1250 .", "--every", "50", "--dialogs", "--sound", "--sound-aux"],
        cwd=ROOT, env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout


def inspect(folder, name):
    result = subprocess.run(
        [str(SOUND), str(DATA), "--inspect-set", name], cwd=ROOT,
        env={**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config")},
        text=True, errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert result.returncode == 0, result.stderr[-2000:]
    return {int(m.group(1)): int(m.group(2)) for m in re.finditer(r"^\s*aux (\d): flags \S+, level (-?\d+) mB", result.stdout, re.M)}


def main():
    with tempfile.TemporaryDirectory(prefix="zombi-wake-intercom-") as temporary:
        folder = Path(temporary)
        out = run(folder)
        loudspeaker = inspect(folder, LINE_SET)
        radio = inspect(folder, RADIO_SET)

    # The line: priority 3, from the sequence, with the loudspeaker's click the same frame
    started = re.search(rf"^\s*(\d+) dialog {LINE_SET}(\S+) plays \(priority 3\): (\S+)", out, re.M)
    assert started and started.group(3) == "Wakey,", "the wake-up line did not play"
    frame = int(started.group(1))
    click = re.search(rf"^\s*{frame}\s+[\d.]+ sound (\S+) \(-?\d+ mB, bus 35\)", out, re.M)
    assert click and click.group(1) == "Sfx_Speaker_SafeHouse_On.set", \
        "the loudspeaker's click (HP-SAFEHOUSE, bank 3) did not start with the line"
    print("ok  the wake-up line plays at priority 3 with the Safe House loudspeaker's click, through the manager")

    # The sets: the loudspeaker's lines send to both slots, the radio's only to the reverb and far lower
    assert loudspeaker == {0: -25, 1: -588}, loudspeaker
    assert radio == {0: -1331}, radio
    print("ok  the loudspeaker's set sends -25 mB to the reverb and -588 mB to the echo; the radio's -1331 mB to the reverb only")

    # While the voice plays: not placed (2D), sends as the set says, into a room reverb with no echo
    sends = [m for m in re.finditer(
        r"^\s*(\d+)\s+[\d.]+ sound aux send (\S+) bus (\d+) (\S+) reverb ([\d.]+) echo ([\d.]+)", out, re.M)
        if int(m.group(1)) > frame and m.group(2) == LINE_SET + ".set"]
    assert sends, "the voice never showed in the aux sends"
    for m in sends:
        assert m.group(3) == "35" and m.group(4) == "2D", "the voice is placed at an object, but the call names no speaker"
        assert abs(float(m.group(5)) - 0.9716) < 0.001 and abs(float(m.group(6)) - 0.5082) < 0.001, m.group(0)
    print(f"ok  the voice is unplaced (2D) on bus 35 and sends reverb 0.9716, echo 0.5082 ({len(sends)} samples)")

    slots = [m for m in re.finditer(
        r"^\s*(\d+)\s+[\d.]+ sound aux reverb (\S+) wet ([\d.]+) decay ([\d.]+) s, echo (\S+) wet ([\d.]+)", out, re.M)
        if frame + 50 <= int(m.group(1)) <= frame + 200]
    assert slots, "no aux rows while the voice plays"
    for m in slots:
        assert m.group(2) == "on" and abs(float(m.group(3)) - 0.2512) < 0.001 and abs(float(m.group(4)) - 2.0) < 0.01, \
            m.group(0)
        assert float(m.group(6)) == 0.0, m.group(0)
    print(f"ok  the room's reverb is on (wet 0.2512, decay 2.00 s) and its echo is silent ({len(slots)} samples)")


if __name__ == "__main__":
    main()
