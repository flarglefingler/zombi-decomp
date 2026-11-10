#!/usr/bin/env python3
"""Focused game-flow package 7 death, rebirth and previous-survivor checks.

Uses the installed game Data and temporary save folders. No audio or game files enter the repo.
"""

from pathlib import Path
import os
import re
import shutil
import struct
import sys
import tempfile

from check_saves import DATA, HEADLESS, ZOMBI, child, read_save, run, value


def character(node):
    spawn = child(node, "m_SpawnData")
    return (value(child(spawn, "m_Family"), "m_value"),
            value(child(spawn, "m_Template"), "m_value"),
            value(spawn, "m_ShapeIdx"))


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and set ZD_ZOMBI/ZD_DATA"
    with tempfile.TemporaryDirectory(prefix="zd-death-check-") as tmp, \
            tempfile.TemporaryDirectory(prefix="zd-death-config-") as config:
        os.environ["ZD_CONFIG_DIR"] = config  # never the user's settings
        folder = Path(tmp)
        assert not list(folder.iterdir()), "death fixture must start without a save"
        result = run(folder, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                     "--start", "-11,-14.278,60.92,180",
                     "--give", "WPN_HandGunBrowningMP_Entity,6,9",
                     "--input", "500 .;2 Enter;100 W;75 .", "--every", "20",
                     "--paf", "0x1008001,1000,2", "--paf-count", "1",
                     "--flow", "--hud", "--sound", "--inventory", "--melee",
                     "--loot-zombie", "9.3")
        assert "flow event 0x15 posted" in result and "flow enter 0x1b" in result
        recap = re.search(r"(?:B)?(\d+) flow death: recap score (\d+) best (\d+) deaths (\d+)", result)
        assert recap and int(recap[1]) >= 300 and recap[4] == "1", "3-second recap failed"
        assert re.search(r'\b123\s+\S+ hud 8 displayDeadCampaignScreenEvent\("1",', result)
        assert re.search(r'\b304\s+\S+ hud 8 displayDeadCampaignScreenEvent\("1",.*"CONTINUE"\)', result)
        assert "flow level change: ADD190F0, map 1, mode 2" in result
        # FPS_DTH_W00_Hit's signal 1012 lowers the Browning at death.
        held = re.findall(r"melee hp .*dead ([01]).*weapon WPN_HandGunBrowningMP_Entity\.obj st (\d+)", result)
        assert ("0", "9") in held and {state for dead, state in held if dead == "1"} == {"6"}, held
        # 0x10095790/0x10253CB0 stop a zombie's controller and behaviours
        # while CineEvt_RebirthVIDEO has m_LockNPCs set. The animation's
        # movement signals must not emit roaming/footstep sounds over the Bink,
        # which plays from the rebirth's play state to the run's end. (The
        # death screen before it doesn't pause the world: the zombies near the
        # body may sound then.)
        change = re.search(r"^\s*(\d+) flow level change: ADD190F0", result, re.MULTILINE)
        film = next(int(m[1]) for m in re.finditer(r"^\s*(\d+) flow enter 0x14", result, re.MULTILINE)
                    if int(m[1]) > int(change[1]))
        assert not any(int(m[1]) >= film for m in re.finditer(r"^\s*(\d+)\s+\S+ sound Zmb_Bsc_", result,
                                                               re.MULTILINE)), "zombie AI kept sounding during rebirth"
        # 0x100EEBC0 / 0x100EFA70 / 0x10196E70 gate movement and
        # look reads with 0x10288D60 while the placed Bink event locks input.
        samples = {int(fields[0]): (float(fields[5]), float(fields[6]))
                   for line in result.splitlines() if (fields := line.split())
                   and fields[0].isdigit() and len(fields) > 20 and int(fields[0]) in (560, 600)}
        assert 560 in samples and 600 in samples, "rebirth input samples missing"
        assert max(abs(a - b) for a, b in zip(samples[560], samples[600])) < .005, \
            f"movement input moved the survivor during rebirth: {samples}"
        assert result.count("flow enter 0x14") == 2, "did not wake in the Safe House"
        assert re.search(r"player zombie spawned at -11\.000 -14\.278 60\.91\d, fake 0, loot 1", result)
        assert "player zombie loot handed over" in result
        assert re.search(r"inventory .*3:101 9/20", result), "old reserve ammunition not handed over"
        # 0x101BB790 -> 0x101BDDF0: the reborn torch's count and maximum 99 (the template's 1 of 1)
        assert re.search(r"inventory .*0:503 99/99 1:6 -1/-1 2:1 6/13", result), "rebirth loadout absent"

        profile = read_save(folder, "ZombiU_data_0", 2)
        read_save(folder, "ZombiU_info_0", 2)
        player = child(profile, "player")
        torch = child(child(child(player, "state"), "inventoryLayout"), "items").children[0]
        assert (value(torch, "type"), value(torch, "count"), value(torch, "countMax")) == (503, 99, 99), \
            "the saved reborn torch isn't full"
        assert character(child(child(player, "state"), "character")) == (12, 2, 19), "next survivor not casual woman"
        assert value(child(child(player, "state"), "character"), "name") == 1
        zombie = child(player, "lastZombie")
        assert character(child(zombie, "CharacterDNA")) == (12, 1, 18), "old survivor's body not retained"
        assert value(child(zombie, "world"), "m_value") == 1 and not value(zombie, "fakePlayerZombie")
        pos = value(zombie, "position")
        assert abs(pos[0] + 11) < .01 and abs(pos[1] + 14.278) < .01
        items = [(value(i, "type"), value(i, "count")) for i in child(child(zombie, "inventory"), "items").children]
        assert items == [(101, 9)], items
        assert value(child(player, "stats"), "deaths") == 1
        print("ok  no prior save: death, 3-second recap, casual-woman rebirth, loadout, old zombie and loot")

        continued = run(folder, "--continue", "0", "--input", "30 .", "--flow", "--inventory")
        assert "save: continued slot 0" in continued
        assert "player zombie spawned at -11.000 -14.278" in continued
        assert "0:503 99/99 1:6 -1/-1 2:1 6/13" in continued
        print("ok  fresh-process continue restores the new survivor and the old zombie")

        # The Prepper pad's level is the player's DRC_Level, outside the player state that the
        # rebirth replaces (0x101BFD50 -> 0x1019A920 saves it, 0x101BE380 -> 0x1019A420 gives it
        # back): a Continue after a death's rebirth keeps it, so Tab and C work for the survivor
        pad = folder / "pad"
        pad.mkdir()
        reborn = run(pad, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "-11,-14.278,60.92,180",
                     "--give-item", "532,1,20", "--give-item", "520,1,20", "--paf", "0x1008001,1000,6",
                     "--paf-count", "1", "--input", "700 .;2 Enter;1500 .", "--every", "300", "--inventory")
        assert value(child(read_save(pad, "ZombiU_data_0", 2), "player"), "DRC_Level") == 2, "pad level not saved"
        # The backpack (quest items, kept through the rebirth) sizes the reborn survivor's slots: the
        # actor's spawn (0x100E2BD0) makes the Inventory and loads the state's nb_slot 10, and only then
        # can the quest items' readiness (0x10210C10, waiting on PA+0xDB0) run 0x10211BA0 -> 0x101F9E80
        rebirth_line = re.findall(r"inventory nb (\d+) .*0:503 99/99 1:6 -1/-1 2:1 6/13", reborn)
        assert rebirth_line and set(rebirth_line) == {"14"}, f"reborn backpack's slots: {rebirth_line}"
        resumed = run(pad, "--continue", "0", "--input", "1500 .;150 C;100 .;1 Tab;300 .", "--every", "300",
                      "--drc", "--scanner", "--inventory")
        assert re.search(r"inventory nb 14 ", resumed) and not re.search(r"inventory nb 10 ", resumed), \
            "the continued survivor's backpack doesn't give 14 slots"
        assert re.search(r"drc ready 1 current 11 level 2 ", resumed), "pad level not restored by the continue"
        assert "scanner opened" in resumed, "C didn't raise the scanner after the continue"
        assert re.search(r"drc ready 1 current 12 level 2 .* 0x43 1 ", resumed), "Tab didn't open the backpack"
        print("ok  the pad's level and the backpack's 14 slots survive the rebirth and a continue: "
              "the scanner and the backpack open")

        # 0x102D93A0 destroys the previous actor before each new actor request.
        # A single rebirth can pass while a retained PlayerManager spawn flag
        # skips Inventory::load on later survivors in the same process.
        repeated = folder / "repeated-rebirth"
        repeated.mkdir()
        session = run(repeated, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                      "--start", "-11,-14.278,60.92,180", "--local-second", "37",
                      "--paf", "0x400000,1000,8", "--paf-count", "5",
                      "--input", "700 .;2 Enter;500 .;2 Enter;500 .;2 Enter;400 .;2 Enter;700 .",
                      "--every", "1000", "--inventory")
        loadouts = re.findall(r"inventory nb 10 .*0:503 99/99 1:6 -1/-1 2:1 6/13", session)
        assert len(loadouts) >= 4, f"later rebirths lost the torch, bat or Browning: {len(loadouts)}"
        print("ok  four consecutive rebirths retain the torch, bat and loaded Browning")

        # Mng_Score.reflx's 500/2000 boundaries drive 0x102373B0. Change only the
        # dead survivor's saved score, then let each fresh process spawn that corpse.
        score_field = child(zombie, "ScoreWhenDead")
        for score, expected, hp, door in ((499, None, None, None), (500, "evolved", 700, 2.0),
                                          (1999, "evolved", 700, 2.0), (2000, "super", 950, 1.0)):
            scored = folder / f"score-{score}"
            scored.mkdir()
            for original in folder.glob("ZombiU_*"):
                shutil.copy(original, scored / original.name)
            raw = bytearray((scored / "ZombiU_data_0").read_bytes())
            struct.pack_into("<I", raw, score_field.off, score)
            size = len(raw) - 16
            words = struct.unpack_from(f"<{size // 4}I", raw, 16)
            struct.pack_into("<I", raw, 4, sum(words) & 0xFFFFFFFF)
            (scored / "ZombiU_data_0").write_bytes(raw)
            output = run(scored, "--continue", "0", "--input", "30 .", "--flow")
            assert "player zombie spawned" in output
            variant = re.search(r"death: player zombie score \d+, variant (\w+), hp (\d+), door ([\d.]+)", output)
            assert (variant[1] if variant else None) == expected, (score, variant)
            if variant:
                assert int(variant[2]) == hp, (score, variant[2])
                assert float(variant[3]) == door, (score, variant[3])
        print("ok  previous survivor evolves at score 500 and becomes super at 2000")

        john = folder / "john"
        john.mkdir()
        fake = run(john, "--wog", "M01M02_SafeHouseRoomSASS", "--input", "60 .",
                   "--flow", "--inventory", "--loot-zombie", "0.3")
        assert "fake 1, loot 3" in fake and "backpack 1" in fake
        # The handover adds through the actor's inventory (0x1024A1C0), which takes a missing maximum
        # from the item's template: the pistol's clip 13, its ammunition's stack 1
        assert re.search(r"inventory .*1:1 8/13 2:101 9/20 3:202 1/1", fake)
        print("ok  John Doe hands over the bug-out bag and his three items")

        survival = folder / "survival"
        survival.mkdir()
        over = run(survival, "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                   "--start", "-11,-14.278,60.92,180", "--survival",
                   "--input", "500 .;2 Enter;30 .", "--every", "200",
                   "--paf", "0x1008001,1000,2", "--flow")
        assert "death: profile marked game over" in over and "flow enter 0x1c" in over
        assert "death: the previous survivor's zombie recorded" not in over
        assert "rebirth: player state replaced" not in over
        assert value(read_save(survival, "ZombiU_data_0", 2), "gameover") == 1
        print("ok  Survival death saves game-over and goes to credits")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
