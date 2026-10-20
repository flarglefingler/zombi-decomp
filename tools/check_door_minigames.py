#!/usr/bin/env python3
"""Exercise shipped padlock/keypad doors through input, then save and restore the keypad.

No answer is written into game state: surveys read the generated pin/code, and subsequent
runs supply mouse input. Saves and configuration live in a temporary directory.
"""
import math
import os
from pathlib import Path
import re
import subprocess
import tempfile

from check_saves import read_save, value
from check_save_records import world_record

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
PLAYER = Path(os.environ.get("ZD_PLAYER", ROOT / "engine/build/zd_player"))
GATES = "M04M05_FrontGatestoFrontGatesSASshelter"
MARKET = "M02_SupermarketEXTtoSupermarketSAS1"
PICK = ["--wog", GATES, "--teleport", "0.5,-31.3,7.5,-0.13,103"]
CODE = ["--wog", MARKET, "--teleport", "0.5,-160.2,94.7,0,0"]


def run(folder, args, inputs, *extra):
    folder.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([str(PLAYER), str(DATA), *args, "--input", inputs,
                             "--doors", "--drc", "--interact", "--sound", "--hud", "--every", "6000", *extra],
                            cwd=ROOT, env=env, text=True, errors="replace", capture_output=True)
    (folder / "run.log").write_text(result.stdout + result.stderr)
    assert result.returncode == 0, result.stderr[-1500:]
    return result.stdout


def click(x, y):
    return f"1 LMB pointer={x:.6f},{y:.6f};5 .;"


def code_input(code):
    points = {str(n): ((590 + ((n - 1) % 3) * 54) / 1280, (319 + ((n - 1) // 3) * 49) / 720)
              for n in range(1, 10)}
    points['0'] = (644 / 1280, 467 / 720)
    return ''.join(click(*points[n]) for n in f"{code:04d}") + "1 R;"


def main():
    with tempfile.TemporaryDirectory(prefix="zd-door-minigames-") as temp:
        root = Path(temp)
        missing = run(root / 'missing', PICK, "60 .;6 E;180 .")
        assert 'Need Lockpick' in missing and 'current 17 ' not in missing
        print('ok  padlock: missing tool refuses without entering the application')
        args = [*PICK, '--give-item', '504,1']
        survey = run(root / 'pick-survey', args, "60 .;6 E;60 .;6 Q;180 .")
        goal = float(re.search(r'lockpick pin 0 goal (-?[\d.]+)', survey)[1])
        assert 'locks 2 on 3' in survey and 'state 10 ' not in survey
        assert 'current 11 level 0 set 0 display 0' in survey
        print('ok  padlock: cancel leaves both sides locked and returns control')
        x = .5 - .2 * math.sin(goal)
        y = .355 + .2 * math.cos(goal)
        success = run(root / 'pick-success', args, f"60 .;6 E;40 .;85 LMB pointer={x},{y};180 .")
        assert 'lockpick pin 1 ' in success and re.search(r'door state PFB_GPE_Door_MetalRiot_LOCK001.obj state 12 .* on 0 ', success)
        assert 'quest 0:504/1' in success
        print('ok  padlock: hold completes pin, exit animation opens door, lockpick remains')
        three_args = ['--wog', GATES, '--teleport', '0.5,-99.25,-63,-6,0', '--give-item', '504,1']
        three = run(root / 'three-survey', three_args, '60 .;6 E;40 .')
        event = re.search(r'updateLockPickEvent\(([^\n]+)\)', three)[1]
        angles = re.findall(r'"([^"]*)"', event)[::3]
        holds = ''
        for angle in angles:
            goal = (90 - float(angle)) * math.pi / 180
            holds += f'90 LMB pointer={.5 - .2 * math.sin(goal)},{.355 + .2 * math.cos(goal)};'
        three = run(root / 'three-success', three_args, '60 .;6 E;40 .;' + holds + '180 .')
        assert all(f'lockpick pin {i} ' in three for i in range(4))
        assert re.search(r'door state GPE_Door_MetalFence02.obj state 12 .* on 0 ', three)
        print('ok  padlock: shipped three-pin template completes each pin and opens the fence')
        survey = run(root / 'code-survey', CODE, '60 .;6 E;60 .;6 Q;180 .')
        code = int(re.search(r'door code GPE_Door_MetalCodeLocker\(\$EFD\).obj (\d+)', survey)[1])
        assert 'keypad digits 0 accepted 0' in survey and 'state 10 ' not in survey
        inputs = '60 .;6 E;60 .;' + code_input((code + 1) % 10000) + '30 .;' + code_input(code) + '600 .'
        success = run(root / 'code-success', CODE, inputs, '--paf', '0x1008001,1000,8', '--paf-count', '1', '--flow')
        assert 'GPE_CodeDoor_Refuse_DRC.set' in success and 'keypad digits 4 accepted 1' in success
        assert re.search(r'door moves GPE_Door_MetalCodeLocker\(\$EFD\).obj .*enabled 1 .* on 0 ', success)
        profile = read_save(root / 'code-success' / 'save', 'ZombiU_data_0', 2)
        record = world_record(profile, 5, 'doors', 0xEFD031D0)
        assert value(record, 'code') == code and value(record, 'unlockedBlockers') == 3
        continued = run(root / 'code-success', ['--continue', '0', '--wog', MARKET], '120 .')
        assert re.search(r'door listed GPE_Door_MetalCodeLocker\(\$EFD\).obj .*locks 2 on 0', continued), continued[-10000:]
        assert re.search(r'door code GPE_Door_MetalCodeLocker\(\$EFD\).obj ' + f'{code:04d}', continued)
        print('ok  keypad: cancel, wrong-code clear, mouse digits, R validate, unlock, death save and continue')


if __name__ == '__main__':
    main()
