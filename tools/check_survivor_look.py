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


def check_chase_voice(folder, survivor, expected_voice):
    output = run(folder, "--continue", "0", "--start", "-5.01,8.13,55.5,-20",
                 "--zombie", "Roaming_00", "--input", "300 .", "--every", "60",
                 "--survivor-look", "--breath", "--sound")
    current = expect(looks(output), f"survivor {survivor}")
    assert voice(current) == expected_voice, "the active chase used another survivor's bank"
    assert "MC_State 1" in output, "the enemy manager never entered Stress"
    suffix = f"SRV{'W' if survivor == 1 else 'M'}{expected_voice[0] + 1}"
    assert f"sound ONO_ISANXIOUS_{suffix}.set" in output and f"ONO_GUNAIMBRE_PANIC_{suffix}.set" in output, (
        "a non-limited VO sound occupied Pc_Onos and dropped the survivor's anxious voice")
    print(f"ok  survivor {survivor} chase plays anxious voice and aim-breath layer from the selected bank")


def visual_rows(output):
    rows = {}
    pattern = re.compile(r"^\s*(\d+)\s+[\d.]+ visual (\w+) (.+?) serial (\d+) "
                         r"control ([0-9A-F]{8}) at .* owner (.+?) sectors [0-9,]+ dynamic \d+ sh \d+$")
    for line in output.splitlines():
        match = pattern.match(line)
        if match:
            frame, label, name, serial, control, owner = match.groups()
            rows.setdefault(int(frame), {}).setdefault(label, []).append(
                (name, int(serial), int(control, 16), owner))
    return rows


def visual(rows, frame, label, name):
    matches = [row for row in rows.get(frame, {}).get(label, []) if row[0] == name]
    assert len(matches) == 1, f"frame {frame}: expected one {label} {name}, got {matches}"
    return matches[0]


def check_puppet_lifecycle(folder):
    # Two backpack opens, a fall, rebirth, then the woman's backpack open and close.
    # Serial stability tests that a switch does not rerun TBL_SetShape after +0xF0 clears;
    # the live-head count tests the separate Shape_Manager::release path on replacement.
    output = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                 "--start", "-11,-14.278,60.92,180", "--give-item", "520,1,30",
                 "--give-item", "532,1,40", "--paf", "0x400000,1000,9",
                 "--input", "200 .;1 Tab;150 .;1 Tab;100 .;1 Tab;120 .;1 Tab;60 .;"
                            "600 .;2 Enter;120 .;1 Tab;180 .;1 Tab;65 .",
                 "--every", "60", "--survivor-visuals")
    rows = visual_rows(output)
    man_upper = "ChGen_Cas_H_M_Reg_UpBody01.obj"
    man_head = "ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj"
    upper_serials = {visual(rows, frame, "upper", man_upper)[1] for frame in (300, 360, 540, 660)}
    head_serials = {visual(rows, frame, "head", man_head)[1] for frame in (300, 360, 540, 660)}
    assert len(upper_serials) == len(head_serials) == 1, "backpack switches rebuilt the man's outfit"
    old_head = visual(rows, 1320, "corpseHead", man_head)
    assert old_head[3] == "Casual_Third_H_M_Reg_TEST.obj", "corpse head lost its table link"
    assert rows[1320].get("liveHead") == [old_head], "old puppet left an orphan head after rebirth"

    woman_head = visual(rows, 1440, "head", "ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj")
    woman_hair = visual(rows, 1440, "accessory", "ChGen_Nak_H_F_Reg_Hair00_Blonde.obj")
    woman_upper = visual(rows, 1440, "upper", "ChGen_Cas_H_F_Reg_UpBody03.obj")
    assert woman_head[3] == woman_hair[3] == woman_upper[3] == "Casual_Third_H_F_Reg.obj"
    assert len(rows[1440].get("liveHead", [])) == 2, "the woman has an extra head"
    arms = visual(rows, 1320, "arms", "ChGen_Cas_H_F_Reg_Arms03.obj")
    assert arms[2] & 0x40 and arms[3] == "Casual_First_F_M_Reg.obj", "reborn arms not shown"
    arms_after_bag = visual(rows, 1560, "arms", "ChGen_Cas_H_F_Reg_Arms03.obj")
    assert arms_after_bag[1] == arms[1], "arms rebuilt during the woman's backpack view"
    print("ok  repeated backpack switches keep one outfit; corpse and next survivor retain one linked head each")


def check_death_without_third_person(folder):
    # The first survivor never opens the backpack. Death is the first request for his
    # third-person puppet; the next survivor's DNA must not be read for that old actor.
    output = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                 "--start", "-11,-14.278,60.92,180", "--paf", "0x1008001,1000,2",
                 "--input", "500 .;2 Enter;75 .", "--every", "20", "--survivor-visuals",
                 "--survivor-look")
    rows = visual_rows(output)
    man_head = "ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj"
    head_rows = [(frame, head) for frame, parts in rows.items()
                 for head in parts.get("head", [])]
    assert head_rows and all(head[0] == man_head for _, head in head_rows), head_rows
    corpse_rows = [(frame, head) for frame, parts in rows.items()
                   for head in parts.get("corpseHead", [])
                   if head[3] == "Casual_Third_Z0_M_Reg_TEST.obj"]
    assert corpse_rows and all(head[0] == man_head for _, head in corpse_rows), corpse_rows
    expect(looks(output), "survivor 1", "corpse zombie body Casual_Third_Z0_M_Reg_TEST.obj",
           "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj")
    print("ok  death before any backpack view uses the first survivor's head on both dying puppet and infected corpse")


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
                "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj", "head-id 10518 accessory 0 - skin 10/13")
            voice(first_with_rebirth_items)
        print("ok  direct rebirth loadout: the first survivor's arms, body, head and voice remain together")

        first = fall(folder)
        man = expect(first, "survivor 0 family 12 outfit 1", "arms ChGen_Cas_H_M_Reg_Arms01.obj",
               "third Casual_Third_H_M_Reg_TEST.obj", "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "head-id 10518 accessory 0 - skin 10/13")
        female_new = expect(first, "survivor 1 family 12 outfit 2", "corpse human body Casual_Third_H_M_Reg_TEST.obj",
               "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1",
               "torch ChCom_H_M_Reg_Accs_flashlight_00.obj visible 1")
        voice(man)
        voice(female_new)
        print("ok  first survivor: male arms/body/head/voice; fall leaves his human body with bag and torch")

        check_chase_voice(folder, 1, voice(female_new))

        second = fall(folder, continued=True)
        woman = expect(second, "survivor 1 family 12 outfit 2", "arms ChGen_Cas_H_F_Reg_Arms03.obj",
               "third Casual_Third_H_F_Reg.obj", "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "head-id 10519 accessory 301 ChGen_Nak_H_F_Reg_Hair00_Blonde.obj skin 25/13",
               "material 05D19E0B/05D1A2B9/05D1A2B9")
        assert voice(woman) == voice(female_new), "the woman's voice changed across continue"
        police_new = expect(second, "survivor 2 family 26 outfit 1", "corpse human body Casual_Third_H_F_Reg.obj",
               "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "accessory ChGen_Nak_H_F_Reg_Hair00_Blonde.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1",
               "torch ChCom_H_M_Reg_Accs_flashlight_00.obj visible 1")
        voice(police_new)
        print("ok  second survivor: female arms/body/head, blonde head material and bun, voice; fall keeps her hair, bag and torch")

        third = looks(run(folder, "--continue", "0", "--input", "200 .;1 Tab;50 .", "--every", "1000",
                          "--survivor-look"))
        policeman = expect(third, "survivor 2 family 26 outfit 1", "arms ChGen_Cop_H_M_Reg_Arms00.obj",
               "third COP_Third_H_M_Reg_Test.obj", "head ChGen_Nak_H_M_Thk_Head00_skA_HeadKit.obj",
               "head-id 3 accessory 0 - skin 11/13", "material 05D1904B/05D1904C/05D1904C",
               "tint FFCCCCCC/FFCCCCCC/FFCCCCCC")
        assert voice(policeman) == voice(police_new), "the policeman's voice changed across continue"
        print("ok  third survivor after continue: police arms/body/head, dark skin materials and matching voice")

        check_chase_voice(folder, 2, voice(police_new))

        zombie = folder / "infected"
        zombie.mkdir()
        bitten = looks(run(zombie, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                           "--start", "-11,-14.278,60.92,180", "--paf", "0x1008001,1000,2",
                           "--input", "500 .;2 Enter;75 .", "--every", "1000", "--survivor-look"))
        expect(bitten, "survivor 1", "corpse zombie body Casual_Third_Z0_M_Reg_TEST.obj",
               "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1", "torch - visible 0")
        print("ok  zombie death: saved survivor in the infected body with bag; zombie outfit has no torch mesh")

        lifecycle = folder / "puppet-lifecycle"
        lifecycle.mkdir()
        check_puppet_lifecycle(lifecycle)

        no_backpack = folder / "death-no-backpack"
        no_backpack.mkdir()
        check_death_without_third_person(no_backpack)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
