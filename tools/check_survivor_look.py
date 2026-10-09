#!/usr/bin/env python3
"""The shipped first three survivor identities, their bodies, and save continuation."""

from pathlib import Path
import re
import sys
import tempfile

from check_saves import DATA, PLAYER, run


def looks(output):
    return [line.split(" look ", 1)[1] for line in output.splitlines() if " look survivor " in line]


def expect(rows, *parts):
    matches = [row for row in rows if all(part in row for part in parts)]
    assert matches, f"missing look with {parts}; last: {rows[-3:]}"
    return matches[-1]


def voice(row):
    match = re.search(r"\bvoice (\d+) ([0-9A-F]{8})\b", row)
    assert match, f"missing voice in {row}"
    index, bank = int(match.group(1)), int(match.group(2), 16)
    assert 0 <= index < 3 and bank != 0, f"invalid shipped voice choice: {row}"
    return index, bank


def fall(folder, continued=False):
    args = ("--continue", "0") if continued else ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1")
    return looks(run(folder, *args, "--start", "-11,-14.278,60.92,180",
                     "--give-item", "520,1,30", "--give-item", "532,1,40",
                     "--paf", "0x400000,1000,6", "--input", "200 .;1 Tab;150 .;1 Tab;600 .;2 Enter;100 .",
                     "--every", "1000", "--survivor-look"))


def main():
    assert DATA.is_dir() and PLAYER.is_file(), "set ZD_DATA and ZD_PLAYER to the shipped data and build"
    with tempfile.TemporaryDirectory(prefix="zd-survivor-look-") as tmp:
        folder = Path(tmp)
        direct = folder / "direct-rebirth-loadout"
        direct.mkdir()
        for second in (0, 37):
            fixture = looks(run(direct, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                                "--profile", "rebirth", "--give-item", "520,1", "--give-item", "532,1",
                                "--local-second", str(second), "--input", "200 .;1 Tab;120 .",
                                "--every", "1000", "--survivor-look"))
            first_with_rebirth_items = expect(fixture, "survivor 0 family 12 outfit 1",
                "arms ChGen_Cas_H_M_Reg_Arms01.obj", "third Casual_Third_H_M_Reg_TEST.obj",
                "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj", "head-id 10518 skin 10/13")
            voice(first_with_rebirth_items)
        print("ok  direct rebirth loadout: the first survivor's arms, body, head and voice remain together")

        first = fall(folder)
        man = expect(first, "survivor 0 family 12 outfit 1", "arms ChGen_Cas_H_M_Reg_Arms01.obj",
               "third Casual_Third_H_M_Reg_TEST.obj", "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "head-id 10518 skin 10/13")
        female_new = expect(first, "survivor 1 family 12 outfit 2", "corpse human body Casual_Third_H_M_Reg_TEST.obj",
               "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1",
               "torch ChCom_H_M_Reg_Accs_flashlight_00.obj visible 1")
        voice(man)
        voice(female_new)
        print("ok  first survivor: male arms/body/head/voice; fall leaves his human body with bag and torch")

        second = fall(folder, continued=True)
        woman = expect(second, "survivor 1 family 12 outfit 2", "arms ChGen_Cas_H_F_Reg_Arms03.obj",
               "third Casual_Third_H_F_Reg.obj", "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "head-id 10519 skin 25/13")
        assert voice(woman) == voice(female_new), "the woman's voice changed across continue"
        police_new = expect(second, "survivor 2 family 26 outfit 1", "corpse human body Casual_Third_H_F_Reg.obj",
               "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1",
               "torch ChCom_H_M_Reg_Accs_flashlight_00.obj visible 1")
        voice(police_new)
        print("ok  second survivor: female arms/body/head/voice; fall leaves her human body with bag and torch")

        third = looks(run(folder, "--continue", "0", "--input", "200 .;1 Tab;50 .", "--every", "1000",
                          "--survivor-look"))
        policeman = expect(third, "survivor 2 family 26 outfit 1", "arms ChGen_Cop_H_M_Reg_Arms00.obj",
               "third COP_Third_H_M_Reg_Test.obj", "head ChGen_Nak_H_M_Thk_Head00_skA_HeadKit.obj",
               "head-id 3 skin 11/13", "material 05D1904B/05D1904E/110007DF",
               "tint FFCCCCCC/FFCCCCCC/FFCCCCCC")
        assert voice(policeman) == voice(police_new), "the policeman's voice changed across continue"
        print("ok  third survivor after continue: police arms/body/head, dark skin materials and matching voice")

        zombie = folder / "infected"
        zombie.mkdir()
        bitten = looks(run(zombie, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                           "--start", "-11,-14.278,60.92,180", "--paf", "0x1008001,1000,2",
                           "--input", "500 .;2 Enter;75 .", "--every", "1000", "--survivor-look"))
        expect(bitten, "survivor 1", "corpse zombie body Casual_Third_Z0_M_Reg_TEST.obj",
               "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1", "torch - visible 0")
        print("ok  zombie death: saved survivor in the infected body with bag; zombie outfit has no torch mesh")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
