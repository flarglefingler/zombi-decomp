#!/usr/bin/env python3
"""The workbench's weapon upgrades (docs/gameplay/workbench.md).

A rebirth-loadout start in the Safe House's room, standing at the workbench (AI_Workbench, its
rabbids::GPE_Workbench) with the Prepper pad, a fire power kit (451), a clip capacity kit (455),
handgun rounds and the L9A1 in hand. The bench's AI isn't applied until mission 1's objective 7
("Equip BOB") is validated (LD_Seq_COmmon's sequence 3: Exec_MdfActive on its AI), so the bag is
given once the objective is active. Checks:
  - before the bag no prompt, after it the bench's prompt; E: the GamePad's workbench application
    on (26), the L9A1's statistics now and with each perk (setWeaponStatsEvent, the fire power's
    shown being fitted, 4, as its kit is selected), the four kits (setAvailablePerkInInventoryEvent);
  - E on the fire power kit: the popup; E (yes): the game player's bit, the weapon in hand's damage
    77 -> 88, the kit taken from the quest items (0x101F4450), the statistics' state 3; the score
    unchanged by the fit (the kits' 50 each counted when they came in, the score's event 5),
    and M01's objective rewards counted (50 at the start, 10 with objective 8: 260 in all);
  - the firing speed kit selected (D) with no kit held: E opens nothing (the refusal);
  - the clip capacity kit (D to the fourth): fitted, the weapon in hand's capacity 13 -> 16 and both
    L9A1 slots' maximum 16 (0x101FF700);
  - Q: the close asked, the bench's exit animation, the use ended, the application off;
  - R: the reload fills the clip to 16;
  - the bed's save: weaponProgression's L9A1 with its perks 0 and 2 active;
  - continued: the L9A1 in hand with its perks (0x10059B80's game player's bits): damage 88,
    capacity 16; the backpack's description of the L9A1 (Fire Power: 88, Capacity: 16).
Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""

import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from check_saves import child, read_save, value

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
from zombi_app import HEADLESS, ZOMBI

BENCH = re.compile(r"^\s*(\d+)\s+[\d.]+ workbench bench (\d) on (\d) ended (\d) prompt (\d) \| app (\d) on (\d) close (\d) "
                   r"cur (-?\d+) kit (\d+) popup (\d) choice (\d) strip (\d+) \| weapons([^|]*)\| kits([^|]*)\| hand (-?\d+) "
                   r"perks ([0-9A-F]+) damage ([\d.]+) timer (-?[\d.]+) angles ([\d.]+) ([\d.]+) capacity (-?\d+) clip (-?\d+)", re.M)
STATS = re.compile(r'^\s*(\d+)\s+[\d.]+ hud 1 setWeaponStatsEvent\((.*)\)$', re.M)
KITS = re.compile(r'^\s*(\d+)\s+[\d.]+ hud 1 setAvailablePerkInInventoryEvent\("(\d)", "(\d+)", "(\d)", "(\d+)", "([^"]*)"\)', re.M)
INVENTORY = re.compile(r"^\s*(\d+)\s+[\d.]+ inventory nb .*?\| (.*?) \| items", re.M)
SCORE = re.compile(r"^\s*(\d+)\s+[\d.]+ player score (\d+)", re.M)
QUEST = re.compile(r"^\s*(\d+)\s+[\d.]+ drc ready .*?\| quest (.*)$", re.M)


def run(folder, *args):
    env = {**os.environ, "ZD_SAVE_DIR": str(folder / "save"), "ZD_CONFIG_DIR": str(folder / "config")}
    result = subprocess.run([*HEADLESS, str(DATA), *args], cwd=ROOT, env=env, text=True, errors="replace",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise AssertionError(f"ZOMBI --headless exit {result.returncode}: {result.stderr[-2500:]}")
    return result.stdout


def bench_lines(out):
    rows = []
    for m in BENCH.finditer(out):
        rows.append({"frame": int(m.group(1)), "prompt": int(m.group(5)), "on": int(m.group(7)), "close": int(m.group(8)),
                     "ended": int(m.group(4)), "kit": int(m.group(10)), "popup": int(m.group(11)),
                     "weapons": m.group(14).strip(), "kits": m.group(15).strip(), "hand": int(m.group(16)),
                     "perks": int(m.group(17), 16), "damage": float(m.group(18)), "capacity": int(m.group(22)),
                     "clip": int(m.group(23))})
    return rows


def first(rows, test, what):
    for r in rows:
        if test(r):
            return r
    raise AssertionError(f"never: {what}")


def main():
    assert ZOMBI.is_file() and DATA.is_dir(), "build ZOMBI.app and provide the shipped Data"
    with tempfile.TemporaryDirectory(prefix="zd-workbench-") as temp:
        folder = Path(temp)
        (folder / "save").mkdir()
        (folder / "config").mkdir()
        # E at 30 (the bench), E at 132 (the fire power kit: the popup), E at 164 (yes); D at 196 (the
        # firing speed kit, none held), E at 228 (nothing); D held from 260 (to the fourth, the clip
        # capacity), E at 320 (the popup), E at 362 (yes); Q at 424; R at 486; the bed at 12 s
        out = run(folder, "--wog", "M01M02_SafeHouseRoomSASS", "--generator", "--profile", "rebirth",
                  "--give-item", "520,1", "--give-item", "451,1", "--give-item", "455,1", "--give-item", "101,20",
                  "--give", "WPN_HandGunBrowningMP_Entity", "--start", "-77.31,6.4,57.92,90",
                  "--mission", "activate,1,7,0.1", "--give-item", "532,1,12",
                  "--input", "30 .;2 E;100 .;2 E;30 .;2 E;30 .;2 D;30 .;2 E;30 .;30 D;30 .;2 E;40 .;2 E;60 .;2 Q;60 .;2 R;600 .",
                  "--teleport", "11.5,-83.3,-6.8,57.913,-90", "--bed-use", "WP_LD_Trigg_REST,12",
                  "--every", "6000", "--workbench", "AI_Workbench", "--hud", "--score", "--inventory", "--flow", "--drc")
        assert "save: slept at a bed" in out, "no bed save"
        rows = bench_lines(out)
        start = first(rows, lambda r: r["hand"] == 1, "the L9A1 in hand")
        assert start["prompt"] == 0 and start["damage"] == 77.0 and start["capacity"] == 13, f"the start: {start}"
        offered = first(rows, lambda r: r["prompt"] == 1, "the bench's prompt")
        print(f"the bench offered at frame {offered['frame']} (after the bag)")
        assert offered["frame"] >= 12, "the bench offered before mission 1's objective 7"
        opened = first(rows, lambda r: r["on"] == 1, "the application on")
        print(f"on at frame {opened['frame']}: weapons {opened['weapons']}, kits {opened['kits']}")
        assert opened["weapons"] == "1:4111", "the L9A1's states aren't the fire power's being fitted"
        stats = STATS.findall(out)
        assert stats, "no setWeaponStatsEvent"
        first_stats = stats[0][1]
        print(f"statistics: {first_stats}")
        assert first_stats == ('"L9A1 Pistol", "3", "4", "77", "88", "1", "0.30", "0.24", "1", "3.00", "2.50", "1", "13", '
                               '"16", "No", "No"'), "the L9A1's statistics"
        kits = [k for k in KITS.findall(out) if int(k[0]) == opened["frame"]]
        print("kits: " + ", ".join(f"{k[1]} icon {k[2]} state {k[3]} count {k[4]}" for k in kits))
        assert [(k[1], k[3], k[4]) for k in kits] == [("1", "2", "1"), ("2", "1", "0"), ("3", "1", "0"), ("4", "1", "1")], \
            "the four kits' lines"
        popup = first(rows, lambda r: r["popup"] == 1, "the popup")
        fitted = first(rows, lambda r: r["perks"] & 1, "the fire power fitted")
        print(f"popup at {popup['frame']}, fire power fitted at {fitted['frame']}: damage {fitted['damage']}, "
              f"weapons {fitted['weapons']}")
        assert fitted["damage"] == 88.0 and fitted["weapons"] == "1:3111", "the fire power's fit"
        quest = [q for q in QUEST.findall(out) if int(q[0]) >= fitted["frame"]]
        assert quest and "451/" not in quest[0][1] and "455/1" in quest[0][1], f"the kit not taken: {quest[:1]}"
        print(f"quest items after the fit: {quest[0][1]}")
        after = [s for s in stats if int(s[0]) > fitted["frame"]]
        assert after and after[0][1].startswith('"L9A1 Pistol", "3", "3", "88", "88"'), "the statistics after the fit"
        scores = [int(s[1]) for s in SCORE.findall(out)]
        print(f"scores: {scores}")
        # The pad's 100 and the two kits' 50 each, and the objective rewards (m_ScoreReward, 0x102E71B0 ->
        # 0x102A8160) that the mission's own sequences pay on the way: the 50 of M01's first four
        # objectives (10 10 10 20) that the direct start's opening validates at frame 0 (the score's 50
        # before the pad's) and the 10 of objective 8, which "Equip BOB" (LD_Seq_COmmon 3) validates once
        # objective 7 is done (frame 15: scores [0, 50, 250, 260]; docs/gameplay/score.md 4)
        assert scores[-1] == 260, "the score isn't the pad's 100, the two kits' 50 and M01's objective rewards 50 + 10"
        assert scores[:2] == [0, 50], f"the opening's first four objectives (10 10 10 20) didn't pay 50: {scores}"
        # The firing speed kit selected with none held: no popup until the capacity kit's
        refused = [r for r in rows if r["kit"] == 1]
        assert refused and all(r["popup"] == 0 for r in refused), "the firing speed kit with none held opened the popup"
        capacity = first(rows, lambda r: r["perks"] & 4, "the clip capacity fitted")
        print(f"capacity fitted at {capacity['frame']}: capacity {capacity['capacity']}, perks {capacity['perks']:02X}, "
              f"weapons {capacity['weapons']}, kits {capacity['kits']}")
        assert capacity["capacity"] == 16 and capacity["perks"] == 5 and capacity["weapons"] == "1:3113", "the capacity fit"
        slots = [i for i in INVENTORY.findall(out) if int(i[0]) >= capacity["frame"]]
        assert slots and "2:1 6/16" in slots[0][1] and "3:1 13/16" in slots[0][1], f"the slots' maximum: {slots[:1]}"
        closing = first(rows, lambda r: r["close"] == 1 and r["frame"] > capacity["frame"], "the close")
        ended = first(rows, lambda r: r["ended"] == 1, "the use's end")
        off = first(rows, lambda r: r["on"] == 0 and r["frame"] >= ended["frame"], "the application off")
        print(f"close asked at {closing['frame']}, the exit's end at {ended['frame']}, off at {off['frame']}")
        reloaded = first(rows, lambda r: r["clip"] == 16, "the clip at 16")
        print(f"reloaded to {reloaded['clip']} at {reloaded['frame']}")
        profile = read_save(folder / "save", "ZombiU_data_0", 2)
        weapons = child(child(child(profile, "player"), "weaponProgression"), "weapons")
        pistol = [w for w in weapons.children if value(w, "weaponType") == 1]
        assert pistol, "no L9A1 in the save's weapon progression"
        perks = {value(p, "perkType"): value(p, "active") for p in child(pistol[0], "perks").children}
        print(f"saved L9A1 perks: {perks}")
        assert perks == {0: 1, 1: 0, 2: 1, 3: 0, 4: 0, 5: 0}, "the save's perks"
        out = run(folder, "--continue", "0", "--input", "400 .;1 Tab;100 .;3 D;40 .", "--every", "6000",
                  "--workbench", "AI_Workbench", "--hud")
    assert "save: continued slot 0" in out, "the save didn't continue"
    rows = bench_lines(out)
    hand = first(rows, lambda r: r["hand"] == 1, "the L9A1 in hand after the continue")
    print(f"continued: hand perks {hand['perks']:02X}, damage {hand['damage']}, capacity {hand['capacity']}, clip {hand['clip']}")
    assert hand["perks"] == 5 and hand["damage"] == 88.0 and hand["capacity"] == 16, "the perks after the continue"
    info = re.findall(r'hud 2 displayItemInfoEvent\("1", "\d+", "L9A1 PISTOL", "([^"]*)"', out)
    assert info, "no L9A1 description in the backpack"
    print(f"backpack: {info[0]}")
    assert "Fire Power: 88" in info[0] and "Capacity: 16" in info[0], "the backpack's statistics"
    print("ok  the bench's prompt after the bag, the screen's statistics and kits, the fire power and capacity fits "
          "(88, 16, the kits taken), the refusal, the close, the reload to 16, the save's perks and the continue")


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        sys.exit(1)
