#!/usr/bin/env python3
"""The script methods the data names that the gamecode registered late (docs/gameplay/flow/scripts.md 2,
Methods registered late).

Each case runs a level state headless with the trigger trace (ZD_TRIGGER_TRACE, ZD_INTEREST_TRACE) and checks
that the method is bound and gives its DLL result; the sequencer tests also run the activation or execution
triggers of a sequencer directly (`--eval-triggers`) when the level script would only reach them later.
Uses the installed game Data and temporary save/config folders; nothing enters the repo.

  death        Test_PlayerHealthRatio: M17's SEQ_Dialog_Death fires when the player dies, with and without the
               panacea, and CineEVT_BK_FinalEVAC_EndVideo starts (the route's end, Exec_SaveAndGoToMainMenu,
               is the ending branch's)
  player       Test_CheckInputs (the handgun tutorial hides on aim), Exec_ResetPlayerHealthAndFlashLight,
               Test_IsFlashLightDisplayed (the Nightmare's), Test_CheckIsShooting (the supermarket's),
               Test_IsJapanVersion (PC: false)
  spawners     Test_ZombieHealthRatio (a wounded Gatling zombie), Test_ZombiSpawnedDead, Exec_RemoveAllPlayerZombies
  world        Exec_NavLinkEnable, Exec_ChangeLinkType, Exec_ActivatorAddInterestingPointForZombie,
               Exec_AddLinearImpulse, Exec_ComputeStartStop, Exec_AllowFriendZombies, Test_PaffableOnPaf,
               Exec_DisplayText (M03's empty text for 2 s)
  registry     every method above is in `--script-methods`
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import DATA, ROOT
from zombi_app import HEADLESS


def run(folder, *args, trace="", env=None):
    """(stdout, stderr) of a headless run; `trace` filters ZD_TRIGGER_TRACE."""
    environment = {**os.environ, "ZD_SAVE_DIR": str(folder), "ZD_CONFIG_DIR": str(folder / "config"),
                   "ZD_EVE_TRACE": "1", "ZD_INTEREST_TRACE": "1", **(env or {})}
    if trace:
        environment["ZD_TRIGGER_TRACE"] = trace
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, text=True, errors="backslashreplace",
                            capture_output=True, env=environment)
    assert result.returncode == 0, result.stderr[-2000:]
    return result.stdout, result.stderr


def results(stderr, method):
    """[(clock, result)] of a method's traced results, in order."""
    return [(float(t), int(r)) for t, r in
            re.findall(rf"^trigger {method} object [0-9A-F]+ t=([\d.]+) -> (-?\d+)$", stderr, re.M)]


def sequences(stdout, name):
    """{sequence: frame} of a sequencer's completed sequences (--seq)."""
    return {int(s): int(f) for f, s in re.findall(rf"^ *(\d+) seq {re.escape(name)}\.obj (\d+) complete$", stdout, re.M)}


def death(root):
    paf = ("--paf", "0x1008001,1000,2", "--paf-count", "1")
    wog = ("--wog", "MThaTo_M17_RunToEvac", "--seq", "--flow", "--videos", *paf, "--input", "300 .", "--every", "300")
    for name, extra, expected in (("without", (), {0, 1}), ("with", ("--give-item", "522,1,0"), {0})):
        out, err = run(root / f"death-{name}", *wog, *extra, trace="Test_PlayerHealthRatio")
        hit = int(re.search(r"^ *(\d+) +[\d.]+ paf to ", out, re.M)[1])
        done = sequences(out, "SEQ_Dialog_Death")
        assert set(k for k in done if k in (0, 1)) == expected, f"{name} the panacea: {done}"
        assert all(frame == hit + 1 for frame in done.values() if frame > hit - 5), (hit, done)
        ratio = results(err, "Test_PlayerHealthRatio")
        assert ratio and ratio[0][1] == 0 and ratio[-1][1] == 1, ratio
        # CineEVT_BK_FinalEVAC_EndVideo: its first cue (the Uplay stub) answers 1 and the video plays
        assert re.search(r"^EVE A6D032BE track 5 cue 0: trigger -> 1$", err, re.M), err[-800:]
        assert re.search(r"^ *\d+ video target \d+ display 0 full 1 time", out, re.M), "no ending video"
        print(f"ok  death {name} the panacea: SEQ_Dialog_Death {sorted(expected)} complete at frame {hit + 1} "
              f"(the hit's +1), health ratio {ratio[0][1]} -> {ratio[-1][1]}, EndVideo's cue answered, video playing")


def player(root):
    out, err = run(root / "tuto", "--wog", "M01M02_SafeHouseRoomSASS", "--profile", "rebirth", "--give",
                   "WPN_HandGunBrowningMP_Entity,6,9", "--input", "300 .;240 RMB;60 .", "--seq", "--hud",
                   "--every", "1000", trace="Test_CheckInputs")
    done = sequences(out, "SEQ_Default_TUTO_HANDGUN")
    assert 0 in done and 1 in done and done[1] in range(301, 304), done
    shown = [(int(f), s) for f, s in re.findall(r'^ *(\d+) +[\d.]+ hud 4 DisplayTutoWindowEvent\("([01])", "Press and hold', out, re.M)]
    assert shown == [(2, "1"), (done[1], "0")], shown
    inputs = results(err, "Test_CheckInputs")
    assert inputs[0][1] == 0 and inputs[-1][1] == 1, inputs
    print(f"ok  Test_CheckInputs: the handgun tutorial shows at frame 2 and hides at frame {done[1]}, "
          f"the frame the aim is held (input {inputs[0][1]} -> {inputs[-1][1]})")

    out, err = run(root / "reset", "--wog", "M01M02_SafeHouseRoomSASS", "--input", "60 .", "--every", "1000",
                   trace="Exec_ResetPlayerHealthAndFlashLight")
    assert [r for _, r in results(err, "Exec_ResetPlayerHealthAndFlashLight")] == [1], err[-500:]
    print("ok  Exec_ResetPlayerHealthAndFlashLight: M01's SEQ_Walkthrough_Mission_01 runs it, answer 1")

    out, err = run(root / "torch", "--wog", "M00_Nightmare", "--opening", "--input", "400 .;1 F;100 .;1 F;100 .",
                   "--every", "1000", trace="Test_IsFlashLightDisplayed")
    torch = results(err, "Test_IsFlashLightDisplayed")
    assert [r for _, r in torch][:2] == [0, 1] and len(torch) >= 4, torch
    # the two F presses (6.67 s and 8.4 s) flip the answer within a frame or two
    flips = [t for t, _ in torch[2:]]
    assert 6.6 < flips[0] < 7.0 and 8.3 < flips[1] < 8.8, flips
    print(f"ok  Test_IsFlashLightDisplayed: answers {[r for _, r in torch]}, flipping at {flips[0]:.2f} s and "
          f"{flips[1]:.2f} s with the two F presses")

    out, err = run(root / "shoot", "--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--profile", "rebirth", "--give",
                   "WPN_HandGunBrowningMP_Entity,6,9", "--input", "60 .;120 RMB;2 RMB+LMB;60 RMB;60 .", "--every",
                   "1000", trace="Test_CheckIsShooting")
    shooting = results(err, "Test_CheckIsShooting")
    assert [r for _, r in shooting] == [0, 1, 0], shooting
    print(f"ok  Test_CheckIsShooting: false, true at {shooting[1][0]:.2f} s (the shot, behaviour 0x20), false at "
          f"{shooting[2][0]:.2f} s")

    out, err = run(root / "japan", "--wog", "M12_NurserytoNurserySAS1", "--eval-triggers", "SEQ_Japon_NoCharnier,0.5,1",
                   "--input", "120 .", "--every", "1000", trace="Test_IsJapanVersion")
    assert [r for _, r in results(err, "Test_IsJapanVersion")] == [0], err[-500:]
    assert "SEQ_Japon_NoCharnier: 0 passed" in out
    print("ok  Test_IsJapanVersion: false on the PC build (the Nursery keeps its charnel house)")


def spawners(root):
    # The player starts beside the Gatling spawner, so that `--zpaf` (the nearest zombie) wounds its zombie: from the
    # world's origin the level's intro sequence now runs at 0.43 s (since the zones became bodies of the physics
    # library, 2026-11-11, a zone pair appears at step 24: ZD_ZONE_TRACE), applies the Armored spawners and plays
    # its dialogue, and the nearest zombie at 4 s is another one (the run's draws shift as well).
    out, err = run(root / "wound", "--wog", "M04M05_FrontSwamptoFrontGates", "--start", "-13.5,16.5,-0.1,180",
                   "--obj-apply", "LD_SPT_Seq_Gatling_A1,1,1",
                   "--eval-triggers", "SEQSAV_LD_Seq_Gatling,0.5,1", "--zpaf", "0x100032,30,6,6,4,0.5,2", "--input",
                   "400 .", "--every", "1000", "--zombies", trace="Test_ZombieHealthRatio")
    ratio = results(err, "Test_ZombieHealthRatio")
    wounded = [t for t, r in ratio if r == 1]
    assert len(ratio) == 4 and [r for _, r in ratio] == [0, 0, 0, 1] and 4.0 < wounded[0] < 5.5, ratio
    print(f"ok  Test_ZombieHealthRatio: three Gatling spawners answer 0; the first zombie (350 health) is wounded "
          f"at 4.0 s and its spawner answers 1 at {wounded[0]:.2f} s (m_HealthRatio 99)")

    out, err = run(root / "dead", "--wog", "M10_TowerBeachtoTowerSASS", "--eval-triggers", "SEQ_BeachZone_Clear,0.5,1",
                   "--input", "120 .", "--every", "1000", trace="Test_ZombiSpawnedDead")
    dead = results(err, "Test_ZombiSpawnedDead")
    assert [r for _, r in dead] == [0], dead
    assert "SEQ_BeachZone_Clear: 0 passed" in out
    print("ok  Test_ZombiSpawnedDead: the Mission 10 beach's six spawners are not all dead at the start (false)")

    out, err = run(root / "players", "--wog", "MBrkLnCh_M14_SaveYourArse", "--eval-triggers",
                   "SEQ_Mission_14,1,1000,1,0", "--input", "120 .", "--every", "1000",
                   trace="Exec_RemoveAllPlayerZombies")
    assert [r for _, r in results(err, "Exec_RemoveAllPlayerZombies")] == [1], err[-500:]
    print("ok  Exec_RemoveAllPlayerZombies: registered on rabbids::EnemyManager (0x0D0E422E), answer 1")


def world(root):
    out, err = run(root / "scan", "--wog", "M17_TowerBeachtoTowerSASS", "--eval-triggers", "SEQ_Scan,1,1000,1,0",
                   "--eval-triggers", "SEQ_Scan_2,1,1000,1,0", "--input", "120 .", "--every", "1000",
                   trace="Exec_ChangeLinkType")
    assert [r for _, r in results(err, "Exec_ChangeLinkType")] == [1, 1], err[-500:]
    out, err = run(root / "lift", "--wog", "M06_PalacetoPalaceSASS", "--eval-triggers",
                   "SEQ_Navlink_Ascenseur,1,1000,1,0", "--input", "120 .", "--every", "1000", trace="Exec_NavLinkEnable")
    assert [r for _, r in results(err, "Exec_NavLinkEnable")] == [1], err[-500:]
    print("ok  Exec_ChangeLinkType (the two scan doors' links) and Exec_NavLinkEnable (the lift's link) answer 1")

    out, err = run(root / "glass", "--wog", "M04M05_FrontUndergroundtoFrontGates", "--eval-triggers",
                   "PFB_BrokenGlass($81D),1,1000,1,0", "--input", "120 .", "--every", "1000",
                   trace="Exec_ActivatorAddInterestingPointForZombie")
    assert [r for _, r in results(err, "Exec_ActivatorAddInterestingPointForZombie")] == [0], err[-500:]
    assert re.search(r"^interest type 0x10 at -?[\d.]+,-?[\d.]+,-?[\d.]+ life 2.00 radius 8.00 path 8.00 priority 0 "
                     r"follow 0$", err, re.M), err[-800:]
    print("ok  Exec_ActivatorAddInterestingPointForZombie: a broken glass puts a type 0x10 stimulus (life 2 s, "
          "radius 8 m, priority 0) on the interest manager")

    ys = {}
    for name, extra in (("impulse", ("--eval-triggers", "ACT_PublicThrowsObjects,1,1000,1,0", "--eval-triggers",
                                     "ACT_PublicThrowsObjects,2,1000,1,1")), ("still", ())):
        out, err = run(root / name, "--wog", "MBrkLnCh_M14_SaveYourArse", *extra, "--motion", "--input", "200 .",
                       "--every", "20", trace="Exec_AddLinearImpulse")
        ys[name] = [float(y) for y in re.findall(r"motion PFB_GPE_PHY_BottleSoda\.obj/0\.0 rigid m0 g1 at "
                                                 r"[-\d.]+,([-\d.]+),", out)]
        if name == "impulse":
            assert [r for _, r in results(err, "Exec_AddLinearImpulse")] == [1], err[-500:]
    assert max(ys["still"]) - min(ys["still"]) < 0.01 and ys["impulse"][-1] - ys["impulse"][0] > 10.0, ys
    print(f"ok  Exec_AddLinearImpulse: the crowd's thrown bottle moves {ys['impulse'][-1] - ys['impulse'][0]:.1f} m "
          f"along y after the impulse (0 m without)")

    out, err = run(root / "chill", "--wog", "M10_TowerBeachtoTowerSASS", "--eval-triggers",
                   "SND_Chill_SewerBoo_Activation,1,1000,1,1", "--input", "120 .", "--every", "1000",
                   trace="Exec_ComputeStartStop")
    assert [r for _, r in results(err, "Exec_ComputeStartStop")] == [0], err[-500:]
    out, err = run(root / "friends", "--wog", "M01M02_SafeHouseRoomSASS", "--eval-triggers", "LD_Seq_COmmon,1,1000,1,16",
                   "--input", "120 .", "--every", "1000", trace="Exec_AllowFriendZombies")
    assert [r for _, r in results(err, "Exec_AllowFriendZombies")] == [1], err[-500:]
    out, err = run(root / "paffable", "--wog", "M04M05_FrontSwamptoFrontGates", "--eval-triggers",
                   "LD_ZDE_FlyCorbak,0.5,1", "--input", "120 .", "--every", "1000", trace="Test_PaffableOnPaf")
    assert [r for _, r in results(err, "Test_PaffableOnPaf")] == [0], err[-500:]
    print("ok  Exec_ComputeStartStop (0), Exec_AllowFriendZombies (1) and Test_PaffableOnPaf (0 until shot) are bound")

    # M03's "NO CCTV on Before Mission 03 BRIEFING" (sequence 25 of LD_MISSION_OBJECTIF_SEQ_M03_ALTER): an empty text
    # for 2 s through the numbered, timed STR store (`zd_dump --check-str-timed` checks the store itself)
    out, err = run(root / "display", "--wog", "M03M04_SafeHouseRoomSASS", "--eval-triggers",
                   "LD_MISSION_OBJECTIF_SEQ_M03_ALTER,1,1000,1,25", "--input", "200 .", "--every", "1000",
                   trace="Exec_DisplayText")
    assert [r for _, r in results(err, "Exec_DisplayText")] == [1], err[-500:]
    print("ok  Exec_DisplayText is bound and answers 1")


def registry(root):
    out, _ = run(root / "registry", "--wog", "M00_Nightmare", "--script-methods")
    names = set(re.findall(r"^script method [0-9A-F]+ [0-9A-F]+ (\S+)$", out, re.M))
    wanted = {"Exec_AddLinearImpulse", "Test_ZombieHealthRatio", "Exec_DoHeadShot", "Test_ZombiSpawnedDead",
              "Exec_NavLinkEnable", "Test_PlayerHealthRatio", "Exec_ActivatorAddInterestingPointForZombie",
              "Exec_ChangeLinkType", "Exec_AllowFriendZombies", "Test_IsFlashLightDisplayed", "Test_CheckIsShooting",
              "Test_PaffableOnPaf", "Test_CheckInputs", "Test_IsJapanVersion", "Exec_RemoveAllPlayerZombies",
              "Exec_ResetPlayerHealthAndFlashLight", "Exec_ComputeStartStop", "Exec_DisplayText"}
    assert wanted <= names, sorted(wanted - names)
    print(f"ok  --script-methods lists the {len(wanted)} methods registered late")


def main():
    cases = {"death": death, "player": player, "spawners": spawners, "world": world}
    chosen = sys.argv[1:] or [*cases, "registry"]
    with tempfile.TemporaryDirectory(prefix="zd-script-methods-") as tmp:
        for name in chosen:
            if name == "registry":
                registry(Path(tmp))
            else:
                cases[name](Path(tmp))


if __name__ == "__main__":
    main()
