#!/usr/bin/env python3
"""Six lives in one process: session kits, outfit templates, heads and skin."""

import os
from pathlib import Path
import re
import struct
import tempfile

from check_saves import DATA, child, read_save, run, value
from check_survivor_look import bound_voice, looks
from zombi.bfz import BfzLibrary
from zombi.reflection import parse
from zombi.resource import Resource


def check(output):
    lib = BfzLibrary(DATA)
    # Mng_Player.reflx: 0x102D8FB0 advances through this database; 0x1026E3A0
    # draws only from the selected entry's tables. Later heads are not fixed.
    database = child(parse(Resource(lib.read(0xF6000B6D)).data)[0], "m_NameDatabase")
    templates = (
        ("Casual_First_H_M_Reg_Test", "Casual_Third_H_M_Reg_TEST"),
        ("Casual_First_F_M_Reg", "Casual_Third_H_F_Reg"),
        ("COP_H_M_First_Reg_Test", "COP_Third_H_M_Reg_Test"),
        ("Trader_First_H_M_Reg", "Trader_Third_H_M_Reg_Test"),
        ("Chav_First_H_F_Reg", "Chav_Third_H_F_Reg"),
        ("Ch_Gen_Mil_H_M_Reg_First", "Ch_Gen_Mil_H_M_Reg_Third"),
    )
    rows = looks(output)
    previous = None
    for index, (first, third) in enumerate(templates):
        # A life's third person is made when a view wants it, at its death's camera (docs/player.md, The survivor's
        # puppets), after the DNA moved on to the next survivor. So the spawn's row (no third person yet, the life's
        # own survivor number) gives the DNA's family and template and the voice bound with its bank, and the death's
        # row, found by the two templates, the third person's picks
        spawn = [r for r in rows if r.startswith(f"survivor {index} ") and f"first {first}.obj " in r
                 and " third - " in r]
        assert spawn, f"life {index + 1}: no spawn row with the first person's template {first}"
        matching = [r for r in rows if f"first {first}.obj " in r and f"third {third}.obj " in r]
        assert matching, f"life {index + 1}: missing matching first/third-person templates"
        row = matching[-1].split(" corpse ", 1)[0]  # after the material-channel update, not during the load
        label = re.search(r"family (\d+) outfit (\d+)", spawn[-1])
        picks = re.search(r"head-id (\d+).* skin (\d+)/(\d+) material", row)
        assert label and picks, (spawn[-1], row)
        fields = (label[1], label[2], *picks.groups())
        spawn_row = spawn[-1]
        spawn_database = child(database.children[index], "m_SpawnData")
        for name, actual in zip(("m_FamilyTab", "m_TemplateTab", "m_HeadIdTab", "m_SkinSetTab",
                                 "m_SkinColorTab"), map(int, fields)):
            allowed = [value(e, "m_value") for e in child(spawn_database, name).children]
            if index and allowed and allowed != [0]:
                assert actual in allowed, f"life {index + 1}: {name} {actual} outside {allowed}"
        if index == 0:
            assert tuple(map(int, fields)) == (12, 1, 10518, 10, 13), row
        sex = "F" if int(fields[1]) in (2, 4) else "M"
        assert re.search(r" head ChGen_Nak_H_" + sex + r"_", row), row
        head, upper, lower = re.search(r" tint (\w+)/(\w+)/(\w+)", row).groups()
        assert head == upper == lower, f"life {index + 1}: mixed skin colours"
        first_skin = re.search(r" first-skin (\d+)/(\d+)", row).groups()
        assert first_skin == (fields[3], fields[4]), f"life {index + 1}: arms use another skin set"
        bound_voice(spawn_row)
        if previous:
            corpse = matching[-1].split(" corpse ", 1)[1]
            old_body, old_head = previous
            assert corpse.startswith(f"human body {old_body}.obj head {old_head} "), (
                f"life {index + 1}: previous survivor did not spawn from its own kit: {corpse}")
        previous = (third, re.search(r" head (\S+)", row)[1])
        print(f"ok  life {index + 1}: shipped family/template/head choices, matching body/arms skin and voice")
    print("ok  all five previous survivors spawn with their recorded head and outfit")


def check_wrap(folder):
    # Keep the used flags earned by the preceding six lives and jump the
    # selection cursor to the last shipped entry in this disposable save.
    profile = read_save(folder, "ZombiU_data_0", 2)
    flags = child(child(profile, "playerManager"), "characters").children
    assert len(flags) == 29 and all(value(flag, "seen") for flag in flags[:3])
    dna = child(child(child(profile, "player"), "state"), "character")
    name = child(dna, "name")
    assert name.value == 5
    path = folder / "ZombiU_data_0"
    data = bytearray(path.read_bytes())
    struct.pack_into("<I", data, name.off, len(flags) - 1)
    checksum = sum(struct.unpack_from(f"<{(len(data) - 16) // 4}I", data, 16))
    struct.pack_into("<I", data, 4, checksum & 0xFFFFFFFF)
    path.write_bytes(data)

    run(folder, "--continue", "0", "--local-second", "37", "--input", "2200 .",
        "--paf", "0x400000,1000,30", "--paf-count", "1", "--flow", "--every", "2200")
    after = read_save(folder, "ZombiU_data_0", 2)
    next_dna = child(child(child(after, "player"), "state"), "character")
    assert value(next_dna, "name") == 3, "roster wrap should skip the three already-used starter entries"
    print("ok  roster wrap after continue skips the three used non-reusable survivors")



def main():
    with tempfile.TemporaryDirectory(prefix="zd-survivor-sequence-") as tmp:
        folder = Path(tmp)
        os.environ["ZD_CONFIG_DIR"] = str(folder / "config")
        output = run(folder / "saves", "--wog", "M01M02_SafeHouseSUBtoSafeHouseSAS1",
                     "--start", "-11,-14.278,60.92,180", "--local-second", "37",
                     "--paf", "0x400000,1000,8", "--paf-count", "5",
                     "--input", "700 .;2 Enter;500 .;2 Enter;500 .;2 Enter;400 .;2 Enter;700 .;2 Enter;700 .",
                     "--every", "1000", "--survivor-look")
        check(output)
        check_wrap(folder / "saves")


if __name__ == "__main__":
    main()
