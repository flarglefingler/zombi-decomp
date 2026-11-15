#!/usr/bin/env python3
"""The enemy manager's ragdoll slots (docs/formats/motion.md 5.4): its count against the puppets' own idle
flags, the cap on awake ragdolls, and the hold of a slot.

`ZOMBI --headless --ragdoll-slots` prints a row whenever the count (the enemy manager's +0x298) or a ragdoll's
flags and sleeping bodies change, and a `slots cmd` line for each effector command the gamecode sends."""

from pathlib import Path
import re
import tempfile

from check_saves import run


def rows_of(log):
    rows = []
    for line in log.splitlines():
        m = re.match(r"\s*(\d+)\s+([\d.]+) slots awake (\d+)/(\d+) asleep-ragdolls \d+(.*)", line)
        if m:
            entries = re.findall(r"\[#(\d+) \S+ fl([0-9A-F]+) c([0-9A-F]+) s([0-9A-F]+) e([0-9A-F]+) v\S+ w\S+ d(\S+) p", m.group(5))
            rows.append((int(m.group(1)), float(m.group(2)), int(m.group(3)), int(m.group(4)), entries))
    return rows


def commands_of(log):
    out = []
    for line in log.splitlines():
        m = re.match(r"\s*(\d+)\s+([\d.]+) slots cmd #(\d+) \S+ awake (\d+)/(\d+): (.*)", line)
        if m and "0xE(" not in m.group(6):
            out.append((float(m.group(2)), int(m.group(3)), int(m.group(4)), int(m.group(5)), m.group(6)))
    return out


def kill_spree(folder, period):
    # The supermarket's zombies near the player (its level spawners and two horde templates, which stand a few
    # metres off on the street: a spawner forced to apply 50 m away has no floor under it), one killed every
    # `period` s from 3 s on with the bat's kill paf; 40 s, longer than any of these bodies takes to lie still
    log = run(folder, "--wog", "M02_SupermarketEXTtoSupermarketSAS1", "--start", "-29,106,0.1,180",
              "--local-second", "4", "--zapply", "Spawn_",
              "--zplace", "ZombiSpawnTemplateHorde.obj,-23.5,108.4,0.08,180", "--zapply", "ZombiSpawnTemplateHorde.obj",
              "--zplace", "ZombiSpawnTemplateHordeCop,-25.5,109.0,0.08,180", "--zapply", "ZombiSpawnTemplateHordeCop",
              "--zpaf", f"0x100032,1000,6,6,3,{period},20", "--input", "2400 .", "--every", "100000", "--ragdoll-slots")
    rows, commands = rows_of(log), commands_of(log)
    assert len(rows) > 10 and commands, "no ragdoll rows"
    cap = rows[0][3]
    assert cap == 5, f"RagdollMaxCount is 5 (0x645530, DAT_00D32700; 0x5FEA10 is only given a fixed string): {cap}"
    # 0x10275F30: the manager's count is the number of puppets whose idle flag (+0x281, bit 2) is clear
    for frame, t, awake, _, entries in rows:
        nonidle = sum(1 for _, fl, *_ in entries if not int(fl, 16) & 2)
        assert awake == nonidle, f"frame {frame}: count {awake} against {nonidle} puppets with a ragdoll awake"
    assert rows[-1][2] == 0, f"{rows[-1][2]} ragdolls still awake at {rows[-1][1]} s"
    # The bodies that were ragdolled at their kill (0x32 from the death, 0x35 from a hit on a body already down)
    first = {}
    for t, index, awake, c, text in commands:
        if ("0x32" in text or "0x35" in text) and index not in first:
            first[index] = (t, awake)
    return rows, first, cap


def spree(folder):
    # 0x10276530: seven kills in 0.6 s, which is less than the 0.85 s the quickest body needs to lie still
    # (its fall, then 0.4 s under 0.85 m/s and 0.75 rad/s: Fixed_Part_skeleton.mtn), so no slot is back:
    # exactly the cap is ragdolled
    rows, first, cap = kill_spree(folder / "quick", 0.1)
    quick = sorted(t for t, _ in first.values() if t < 3.85)
    assert len(quick) == cap, f"{len(quick)} ragdolled in the first 0.85 s of a spree: {quick}"
    assert max(r[2] for r in rows) == cap, "the quick spree didn't fill the slots exactly"
    # The cap counts awake ragdolls, not existing ones: spaced out, the kills go on being ragdolled as the first
    # fall asleep
    rows, first, cap = kill_spree(folder / "spaced", 0.3)
    assert len(first) > cap, f"{len(first)} ragdolled with kills 0.3 s apart"
    assert all(a <= cap for _, a in first.values()), "a body was ragdolled with the slots full"
    print(f"ok  ragdoll slots: count == puppets awake in every row; 7 kills in 0.6 s ragdoll exactly {cap}; "
          f"kills 0.3 s apart ragdoll {len(first)} (max awake {max(r[2] for r in rows)}/{cap}); none awake at the end")


def knockdown(folder):
    # A zombie knocked down by four 65-damage hits holds a slot while it lies and has given it back when it
    # sleeps, before it gets up (0x34). The ragdoll's hold is the length of one of the knockdown's variants (0x33's
    # value: genericDuration, 0x10273300, whose lookup draws the variant at random and keeps no pick, so it is the
    # length of one of the variants and not always of the one that plays): when the draw lands on a variant with no
    # length the puppet's own signal sends 0x34 ten frames after the fall, before any body can sleep (0.4 s under
    # the velocity limits), and the count is still 1 at the get-up whatever the slot's rules are. The scenario
    # needs the draw with a length, found by the run's seed (--local-second; the draw moved with the survivor
    # puppet's, 2026-11-14: seed 4 had it before).
    for seed in range(0, 16):
        log = run(folder / f"seed{seed}", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1", "--start", "3.99,9,55.5,270",
                  "--local-second", str(seed), "--zombie", "Roaming_00", "--zpaf", "0x100032,65,6,6,9,0.55,4",
                  "--input", "1500 .", "--every", "100000", "--ragdoll-slots")
        rows, commands = rows_of(log), commands_of(log)
        downs = [c for c in commands if "0x32" in c[4]]
        if downs and not re.search(r"0x33\(0\.000\)", downs[0][4]):
            break
    else:
        raise AssertionError("no seed in 0..15 drew a knockdown variant with a length")
    ups = [c for c in commands if "0x34" in c[4] and c[0] > 9]
    assert downs and ups, (downs, ups)
    down, up = downs[0], ups[0]
    assert up[0] > down[0], "got up before it fell"
    assert up[2] == 0, f"it was still counted ({up[2]}) when it got up"
    assert any(r[2] == 1 for r in rows if down[0] < r[1] < up[0]), "it held no slot while it lay"
    print(f"ok  ragdoll slots: a knockdown holds one slot from {down[0]:.2f} s and has given it back by its get-up at {up[0]:.2f} s")


def main():
    with tempfile.TemporaryDirectory(prefix="zd-ragdoll-slots-") as temp:
        folder = Path(temp)
        spree(folder)
        knockdown(folder / "knockdown")


if __name__ == "__main__":
    main()
