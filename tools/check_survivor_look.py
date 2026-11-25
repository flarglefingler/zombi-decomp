#!/usr/bin/env python3
"""The shipped first three survivor identities, their bodies, and save continuation."""

from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, run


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


def bound_voice(row):
    match = re.search(r"\bvoice \d+ ([0-9A-F]{8}) bound ([0-9A-F]{8})\b", row)
    assert match and int(match[2], 16) == int(match[1], 16) + 1, f"wrong live voice bank: {row}"
    return int(match[1], 16)


def check_chase_voice(folder, survivor, expected_voice):
    # The slot was saved at the death, so the continue plays the rebirth film and the wake-up (the
    # zombies locked, the survivor walked out of the bed) before the chase: the player is moved
    # in front of the subway's roamer once the wake-up has put her in the bed (its frame 270, play
    # frame ~875), and the roamer goes for her when the wake-up's lock ends
    output = run(folder, "--continue", "0", "--teleport", "15.5,-5.01,8.13,55.5,-20",
                 "--zombie", "Roaming_00", "--input", "1400 .", "--every", "60",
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
                         r"control ([0-9A-F]{8}) at .* owner (.+?) sectors ([0-9,]+) dynamic \d+ sh \d+$")
    for line in output.splitlines():
        match = pattern.match(line)
        if match:
            frame, label, name, serial, control, owner, sectors = match.groups()
            rows.setdefault(int(frame), {}).setdefault(label, []).append(
                (name, int(serial), int(control, 16), owner, sectors))
    return rows


def visual(rows, frame, label, name):
    matches = [row for row in rows.get(frame, {}).get(label, []) if row[0] == name]
    assert len(matches) == 1, f"frame {frame}: expected one {label} {name}, got {matches}"
    return matches[0]


def check_first_survival_preview(folder):
    output = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--input", "180 .",
                 "--every", "60", "--survivor-visuals")
    rows = visual_rows(output)
    head = "ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj"
    preview = [row for row in rows.get(120, {}).get("liveHead", [])
               if row[0] == head and row[3] == "CinePj_Survivor.obj"]
    assert len(preview) == 1, "first-survival cinematic lost its retained head/table link"
    assert not (preview[0][2] & 0x40), "the cinematic head should begin hidden"
    print("ok  first-survival cinematic retains its head through world reinit and hides it at entry")


def check_puppet_lifecycle(folder):
    # Two backpack opens, a fall, rebirth, then the woman's life to her own death (the second fall: her third person
    # is made when the death's camera wants it, frame ~1700; the backpack key does nothing for her).
    # Serial stability tests that a switch does not rerun TBL_SetShape after +0xF0 clears;
    # the live-head count tests the separate Shape_Manager::release path on replacement.
    output = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                 "--start", "-11,-14.278,60.92,180", "--give-item", "520,1,30",
                 "--give-item", "532,1,40", "--paf", "0x400000,1000,9",
                 "--input", "200 .;1 Tab;150 .;1 Tab;100 .;1 Tab;120 .;1 Tab;60 .;"
                            "600 .;2 Enter;700 .",
                 "--every", "60", "--survivor-visuals")
    rows = visual_rows(output)
    man_upper = "ChGen_Cas_H_M_Reg_UpBody01.obj"
    man_head = "ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj"
    upper_serials = {visual(rows, frame, "upper", man_upper)[1] for frame in (300, 360, 540, 660)}
    head_serials = {visual(rows, frame, "head", man_head)[1] for frame in (300, 360, 540, 660)}
    assert len(upper_serials) == len(head_serials) == 1, "backpack switches rebuilt the man's outfit"
    old_head = visual(rows, 1320, "corpseHead", man_head)
    assert old_head[3] == "Casual_Third_H_M_Reg_TEST.obj", "corpse head lost its table link"
    # The cinematic survivor keeps its own copy of the new survivor's head linked (0x102D9470:
    # the preview never releases it); every other live head belongs to a body
    # The new survivor's third-person body isn't made until a view wants it (SetupPuppets, 0x100E47B0: her first
    # backpack view, below), so the heads alive now are the dying man's body's and the cinematic's copy of hers
    live = rows[1320].get("liveHead", [])
    cine = [h for h in live if h[3] == "CinePj_Survivor.obj"]
    bodies = [h for h in live if h[3] != "CinePj_Survivor.obj"]
    assert len(cine) == 1 and old_head in bodies and len(bodies) == 1 and all(
        h[3] == "Casual_Third_H_M_Reg_TEST.obj" for h in bodies), (
        "the rebirth left an orphan head or made the new survivor's third person before a view wanted it", live)

    woman_head = visual(rows, 1800, "head", "ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj")
    woman_hair = visual(rows, 1800, "accessory", "ChGen_Nak_H_F_Reg_Hair00_Blonde.obj")
    woman_upper = visual(rows, 1800, "upper", "ChGen_Cas_H_F_Reg_UpBody03.obj")
    assert woman_head[3] == woman_hair[3] == woman_upper[3] == "Casual_Third_H_F_Reg.obj"
    assert len([h for h in rows[1800].get("liveHead", []) if h[3] != "CinePj_Survivor.obj"]) == 2, (
        "the woman has an extra head")
    arms = visual(rows, 1320, "arms", "ChGen_Cas_H_F_Reg_Arms03.obj")
    assert arms[2] & 0x40 and arms[3] == "Casual_First_F_M_Reg.obj", "reborn arms not shown"
    arms_after_bag = visual(rows, 1560, "arms", "ChGen_Cas_H_F_Reg_Arms03.obj")
    assert arms_after_bag[1] == arms[1], "arms rebuilt during the woman's life"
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
    # The new woman's cached third-person puppet now gets its head at her own spawn;
    # only the dying first actor's head must remain the first man's.
    dying_heads = [(frame, head) for frame, head in head_rows if frame <= 500]
    assert dying_heads and all(head[0] == man_head for _, head in dying_heads), dying_heads[-8:]
    corpse_rows = [(frame, head) for frame, parts in rows.items()
                   for head in parts.get("corpseHead", [])
                   if head[3] == "Casual_Third_Z0_M_Reg_TEST.obj"]
    assert corpse_rows and all(head[0] == man_head for _, head in corpse_rows), corpse_rows
    expect(looks(output), "survivor 1", "corpse zombie body Casual_Third_Z0_M_Reg_TEST.obj",
           "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj", "material 05D1919D/05D19052")
    print("ok  infected corpse keeps the first survivor's head object and uses its associated zombie skin")


def check_body_sectors_after_move(folder):
    # The owner starts in sector 10 and moves to sector 26 before its first backpack view.
    # 0x63D960 copies the owner's sector when the outfit shape is made; 0x63E1E0 never
    # re-places shape objects. They must be made while the unplaced puppet is in sector 0.
    output = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--profile", "rebirth",
                 "--give-item", "520,1", "--give-item", "532,1",
                 "--teleport", "3,3.99,6.3,55.5,270", "--input", "200 .;1 Tab;120 .",
                 "--every", "300", "--survivor-visuals")
    rows = visual_rows(output)
    owner = visual(rows, 300, "third", "Casual_Third_H_M_Reg_TEST.obj")
    head = visual(rows, 300, "head", "ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj")
    upper = visual(rows, 300, "upper", "ChGen_Cas_H_M_Reg_UpBody01.obj")
    lower = visual(rows, 300, "lower", "ChGen_Cas_H_M_Reg_LoBody00.obj")
    assert owner[4] == head[4] == "26", (owner, head)
    assert upper[4] == lower[4] == "0", (upper, lower)
    print("ok  third-person outfit stays in sector 0 after moving from spawn sector 10 to 26")


def check_same_session_rebirths(folder):
    # Five deaths in one process. Separate --continue runs missed retained kit banks and
    # world copies, so check the actor only after each loading state has made it.
    output = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                 "--start", "-11,-14.278,60.92,180", "--local-second", "37",
                 "--paf", "0x400000,1000,8", "--paf-count", "5",
                 "--input", "700 .;2 Enter;500 .;2 Enter;500 .;2 Enter;400 .;2 Enter;700 .",
                 "--every", "1000", "--survivor-look")
    rows = looks(output)
    for index, first, third, head_material, body_material, garment in (
        (1, "Casual_First_F_M_Reg.obj", "Casual_Third_H_F_Reg.obj",
         "05D19E0B", "05D1A2B9", "C5001AA2/C500216A"),
        (2, "COP_H_M_First_Reg_Test.obj", "COP_Third_H_M_Reg_Test.obj",
         "05D1904B", "05D1904C", "05D1905C/05D1905C"),
    ):
        # The next DNA is selected on death while the dying actor and its body
        # remain on screen; compare voice only as the newly loaded actor appears.
        # A life's third person is made at its death (a view wants it then), after the DNA moved on to the next
        # survivor: the spawn's row (no third person yet) is the life's, its voice bound with its bank, and the
        # death's row, found by the two templates, carries the third person's look
        spawned = expect(rows, f"survivor {index} ", f"first {first}", "third - ")
        bound_voice(spawned)
        expect(rows, f"first {first}", f"third {third}")
        expect(rows, f"third {third}", f"first {first}",
               f"material {head_material}/{body_material}/{body_material}", f"cloth {garment}")
    trader = expect(rows, "first Trader_First_H_M_Reg.obj", "third Trader_Third_H_M_Reg_Test.obj")
    trader_spawn = expect(rows, "survivor 3 ", "first Trader_First_H_M_Reg.obj", "third - ")
    # The sector-gated spawners consume a different number of character draws. Both
    # human head skins and both upper-garment selections occur in this shipped outfit;
    # check the selected life and its corpse agree instead of fixing one RNG outcome.
    head_material = re.search(r"\bmaterial (05D1905[78]|05D1904F|C5000890|05D1904B)/(05D1904[EC])/\2\b", trader)
    # MNG_SkinSet_List set 16 -> material id 15 -> C5000890,
    # ChCom_M_Head00_Skin_AS_H_AsiatMale_D.mta (human). Reinit's corrected
    # request order can select this third variant. Keep its selected head/skin
    # identity check, as well as the matching corpse check below.
    # Skin set 12 selects human Caucasian head material 12 (05D1904F).
    # Loading the requested outfit kit restores this valid draw too.
    if head_material and head_material[1] == "05D1904F":
        assert "skin 12/" in trader, trader
    # Skin set 11 (the police survivor's dark head, material 05D1904B over the lower-body 05D1904C) is
    # a draw of the same sets: a change in the gamecode's draws before this life (Round 3's) moved this
    # run's onto it. The exe colours the arms of a skin set whose head
    # material is 11 with the police RGBA whatever the skin colour (0x1027A0C0, Shape_ManagerMerged.cpp), so
    # the arms' and the body's tints agree only for the other skins (below)
    if head_material and head_material[1] == "05D1904B":
        assert "skin 11/" in trader, trader
    if head_material and head_material[1] == "C5000890":
        assert "head-id 9 accessory 0 - skin 16/" in trader, trader
    # The human trader's third-person part definitions name no garment sub-material
    # (m_SubTab, 0x1027AA10), so 0x10279D90 applies no garment material: the row printed as the puppet is made.
    # A frame later the weather channels SetupPuppets sets on every puppet it makes (0x100E47B0: channels 1 and 2
    # off, then the weather's state on) have built their map and switch the outfit's own dirt layers on, the
    # trader's shirt (ChGen_Trd_M_UpBody00_Misc_Dirt0_Chemisette, 05D192A6) and trousers (..._LoBody00_Misc_Dirt0_Pant_D,
    # 05D192A5); the third person the host used to make at the actor's creation never got those sets
    # (the trader's upper body is a draw too: the shirt, UpBody00, or the vest, UpBody02, 05D192A7, which the
    # particles' shared draws, M010, put on this life)
    assert head_material and re.search(r"\bcloth (00000000/00000000|05D192A[67]/05D192A5)\b", trader), trader
    bound_voice(trader_spawn)
    assert "arms ChGen_Trd_H_M_Reg_Arms" in trader
    # 0x102D9470 resolves the new survivor's skin colour before kind-1 arms
    # are made. The later kind-2 body must carry that exact colour too.
    assembled_trader = expect(rows, "first Trader_First_H_M_Reg.obj",
                            "third Trader_Third_H_M_Reg_Test.obj")
    arms_tint = re.search(r"\barmsDraw [0-9A-F]{8}/([0-9A-F]{8})\b", assembled_trader)
    body_tint = re.search(r"\btint ([0-9A-F]{8})/([0-9A-F]{8})/([0-9A-F]{8})\b", assembled_trader)
    if head_material[1] == "05D1904B":
        assert arms_tint and arms_tint[1] == "FF757989", f"skin set 11's arms aren't the police colour: {assembled_trader}"
    else:
        assert arms_tint and body_tint and all(arms_tint[1] == channel for channel in body_tint.groups()), (
            f"new-character preview did not commit the selected colour before arm creation: {assembled_trader}")
    # The body and corpse must agree on the selected human material.
    expect(rows, "corpse human body Trader_Third_H_M_Reg_Test.obj",
           f"material {head_material[1]}/{head_material[2]}")
    # After the fifth death the profile has advanced again, but this script does
    # not confirm the sixth loading state. Match the loaded fifth actor only. Who the fifth survivor is
    # is a draw (the particles draw the shared table too, so a change in their draws moves it, M010): take
    # the spawn's own first-person template and check that life's third person.
    fifth_spawn = expect(rows, "survivor 4 ", "third - ")
    bound_voice(fifth_spawn)
    fifth_first = re.search(r"\bfirst (\S+\.obj)", fifth_spawn)
    assert fifth_first, fifth_spawn
    fifth_rows = [row for row in rows if f"first {fifth_first[1]}" in row and re.search(r"\bthird (?!- )\S+\.obj", row)
                  and "head ChGen_Nak_H_" in row]
    assert fifth_rows, f"the fifth survivor ({fifth_first[1]}) has no third person with a head: {rows[-3:]}"
    next_survivor = fifth_rows[-1]
    arms_tint = re.search(r"\barmsDraw [0-9A-F]{8}/([0-9A-F]{8})\b", next_survivor)
    body_tint = re.search(r"\btint ([0-9A-F]{8})/([0-9A-F]{8})/([0-9A-F]{8})\b", next_survivor)
    if "material 05D1904B/" in next_survivor:
        # skin set 11's arms are the police colour whatever the skin (as for the trader above)
        assert arms_tint and arms_tint[1] == "FF757989", f"skin set 11's arms aren't the police colour: {next_survivor}"
    else:
        assert arms_tint and body_tint and all(arms_tint[1] == channel for channel in body_tint.groups()), (
            f"the fifth survivor's arms/body skin colour diverged: {next_survivor}")
    assert "Head02_skA_SecondPlayer" not in next_survivor, "the fifth survivor reused the second's head"
    print("ok  five deaths in one process retain human H outfits, matching arms/body tint and selected voice banks")


def check_viewer_rebirth(folder):
    # This is the viewer's own scripted-play path. Before the actorless loading
    # frame was handled, ZD_PLAY_LOG dereferenced its missing puppet at frame 507;
    # the live Viewer::update and status used the same unguarded accessor.
    viewer = ZOMBI
    assert viewer.is_file(), f"viewer build missing: {viewer}"
    env = dict(os.environ, ZD_SAVE_DIR=str(folder), ZD_PLAY_LOG="1")
    result = subprocess.run([
        str(viewer), "--data", str(DATA), "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
        "--play", "--play-start", "-11,-14.278,60.92,180", "--play-paf", "0x1008001,1000,2",
        "--play-input", "500 .;2 Enter;75 .", "--screenshot", str(folder / "reborn.png"),
        "--size", "320x200"], env=env, text=True, capture_output=True)
    output = result.stdout + result.stderr
    assert result.returncode == 0, f"viewer died on Enter (code {result.returncode}): {output[-1800:]}"
    gap = re.search(r"play\s+(\d+): no player puppet \(loading\)", output)
    assert gap, "death confirmation did not exercise the actorless loading frame"
    later = re.findall(r"play\s+(\d+): speed .*feet (-?[\d.]+),(-?[\d.]+),(-?[\d.]+)", output)
    assert any(int(frame) > int(gap[1]) and abs(float(x) + 83.72) < .1 for frame, x, _, _ in later), (
        "the replacement survivor did not arrive after the actorless frame")
    assert (folder / "reborn.png").stat().st_size > 0, "the reborn view was not rendered"
    print("ok  viewer survives the actorless loading frame after death-screen Enter and renders the reborn survivor")


def fall(folder, continued=False):
    args = ("--continue", "0") if continued else ("--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1")
    return looks(run(folder, *args, "--start", "-11,-14.278,60.92,180",
                     "--give-item", "520,1,30", "--give-item", "532,1,40",
                     "--paf", "0x400000,1000,6", "--input", "200 .;1 Tab;150 .;1 Tab;600 .;2 Enter;100 .",
                     "--every", "1000", "--survivor-look"))


def main():
    assert DATA.is_dir() and ZOMBI.is_file(), "set ZD_DATA and ZD_ZOMBI to the shipped data and build"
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
        # Her first person is there from her spawn (survivor 1: the DNA the rebirth chose); her third person is made
        # when a view wants it, here the death's camera, which has already chosen the next DNA (survivor 2)
        woman_spawn = expect(second, "survivor 1 family 12 outfit 2", "first Casual_First_F_M_Reg.obj",
               "arms ChGen_Cas_H_F_Reg_Arms03.obj", "third - ")
        woman = expect(second, "arms ChGen_Cas_H_F_Reg_Arms03.obj",
               "third Casual_Third_H_F_Reg.obj", "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "head-id 10519 accessory 301 ChGen_Nak_H_F_Reg_Hair00_Blonde.obj skin 25/13",
               "material 05D19E0B/05D1A2B9/05D1A2B9")
        assert voice(woman_spawn) == voice(female_new), "the woman's voice changed across continue"
        police_new = expect(second, "survivor 2 family 26 outfit 1", "corpse human body Casual_Third_H_F_Reg.obj",
               "head ChGen_Nak_H_F_Reg_Head02_skA_SecondPlayer.obj",
               "accessory ChGen_Nak_H_F_Reg_Hair00_Blonde.obj",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1",
               "torch ChCom_H_M_Reg_Accs_flashlight_00.obj visible 1")
        voice(police_new)
        print("ok  second survivor: female arms/body/head, blonde head material and bun, voice; fall keeps her hair, bag and torch")

        # The continue plays the wake-up first (the backpack key does nothing before it ends: no third person then);
        # the backpack's kneel then asks the camera for the third person, and SetupPuppets makes his copy
        third = looks(run(folder, "--continue", "0", "--input", "900 .;1 Tab;120 .", "--every", "1000",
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
        # The body's part definitions name no garment sub-material (m_SubTab, 0x1027AA10), so
        # 0x10279D90 puts no garment material on it (zombies.md 7.7)
        expect(bitten, "survivor 1", "corpse zombie body Casual_Third_Z0_M_Reg_TEST.obj",
               "head ChGen_Nak_H_M_Reg_Head00_skA_FirstPlayer.obj",
               "material 05D1919D/05D19052", "cloth 00000000",
               "bag ChCom_H_M_Reg_Accs_BackPack.obj visible 1", "torch - visible 0")
        print("ok  zombie death: saved survivor in the infected body with bag; zombie outfit has no torch mesh")

        lifecycle = folder / "puppet-lifecycle"
        lifecycle.mkdir()
        check_puppet_lifecycle(lifecycle)

        first_survival = folder / "first-survival"
        first_survival.mkdir()
        check_first_survival_preview(first_survival)

        no_backpack = folder / "death-no-backpack"
        no_backpack.mkdir()
        check_death_without_third_person(no_backpack)

        moved = folder / "moved-body"
        moved.mkdir()
        check_body_sectors_after_move(moved)

        same_session = folder / "same-session"
        same_session.mkdir()
        check_same_session_rebirths(same_session)

        viewer_rebirth = folder / "viewer-rebirth"
        viewer_rebirth.mkdir()
        check_viewer_rebirth(viewer_rebirth)


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
