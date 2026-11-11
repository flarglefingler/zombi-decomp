#!/usr/bin/env python3
"""The GamePad (DRC) applications table (docs/formats/census.md 2.3): what the data lists, what the gamecode
registers, and which entries nothing can open.

The DRC manager (`Mng_DRC.obj`, rabbids::DRCManager, 0x102AFF70) reads one list, `m_AvailableApplications` (24
entries {m_Object, m_Type, m_Group}); the data's other list of the manager (15 older entries, field hash
0x46DDADFD) is no field of the DLL's class and is never read. The manager's init (0x102AB360) fills its table
(0x21 entries of 0x1C bytes from +0x54) for 21 types (10, which no listed object has, among them); the listed 6, 14 and 15 stay empty. This checks, from
the data and the engine's registrations (`--script-classes`):

  - the 24 entries (type, object, class, group) are the ones census.md 2.3 lists;
  - the engine registers the class of each table type it mirrors (18 of the 20 listed types the table fills; the two others,
    28 APPPaintSpray and 31 APPOnline, are dormant: nothing opens them, census.md 2.3), the sniper's APPAim twice
    (the Binocular object lists type 7 again and is never the first of its type);
  - the entries 6 (APPDefend), 14 (DoorInteraction) and 15 (AppRadar), and the five DRC objects no list names
    (AppBM, ControlTuner, AppDoorHacking, Apps_DRC, Apps_FPS), are classes the gamecode does not register;
  - a play through the Supermarket's scanner opens only the applications the engine mirrors.

Uses the installed game Data and temporary save/config folders; nothing enters the repo.
"""
import os
from pathlib import Path
import re
import sys
import tempfile

from check_data_census import DATA, ROOT, run, zombi

sys.path.insert(0, str(ROOT / "tools"))
import level_scripts as L  # noqa: E402

# (type, object, class, group) of m_AvailableApplications, in the data's order
LISTED = [
    (7, "DRC_AppSniper", "rabbids::APPAim", 0), (11, "DRC_AppMiniMap", "rabbids::MiniMap", 2),
    (12, "DRC_AppInventory", "rabbids::AppInventory", 1), (7, "DRC_AppBinocular", "rabbids::APPAim", 0),
    (6, "DRC_AppDefend", "rabbids::APPDefend", 0), (14, "DRC_AppDoorInteraction", "rabbids::DoorInteraction", 0),
    (15, "DRC_AppRadar", "rabbids::AppRadar", 0), (16, "DRC_AppSlider", "rabbids::AppSlider", 0),
    (17, "DRC_AppDoorPicking", "rabbids::AppDoorPicking", 0), (18, "DRC_AppScanner", "rabbids::APPAim", 0),
    (19, "DRC_AppMountedWeapon", "rabbids::AppMountedWeapon", 0), (24, "DRC_APPMacromap", "rabbids::APPMacroMap", 1),
    (25, "DRC_APPNotebook", "rabbids::APPNotebook", 1), (20, "DRC_AppQuestItems", "rabbids::APPQuestItems", 1),
    (21, "DRC_AppMissionRecap", "rabbids::MissionRecap", 1), (22, "DRC_APPCharacterID", "rabbids::APPCharacterID", 1),
    (23, "DRC_AppWeaponLevel", "rabbids::APPWeaponLevel", 1), (26, "DRC_AppWorkbench", "rabbids::APPWorkbench", 0),
    (27, "DRC_AppCCTV", "rabbids::APP_CCTV", 0), (28, "DRC_AppPaintSpray", "rabbids::APPPaintSpray", 0),
    (29, "DRC_AppDigicode", "rabbids::APPDigicode", 0), (30, "DRC_AppMashing", "rabbids::APPMashing", 0),
    (31, "DRC_AppOnline", "rabbids::APPOnline", 0), (32, "DRC_APPGameManual", "rabbids::APPGameManual", 1),
]
# The types 0x102AB360 fills (the first listed object of each); the other listed types stay empty
FILLED = {7, 11, 12, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32}
DORMANT = {28: "rabbids::APPPaintSpray", 31: "rabbids::APPOnline"}
EMPTY = {6: "rabbids::APPDefend", 14: "rabbids::DoorInteraction", 15: "rabbids::AppRadar"}
UNLISTED = {"DRC_AppBM": "rabbids::BonjourMadame", "DRC_AppControlTuner": "rabbids::ControlTuner",
            "DRC_AppDoorHacking": "rabbids::APPDoorHacking", "DRC_Apps_DRC": "rabbids::AppDRC",
            "DRC_Apps_FPS": "rabbids::AppFPS"}


def listed_in_data():
    depot = DATA.parent
    d = L.Data(DATA, depot)
    out = None
    for _ok, on, c, rk in d.instances("rabbids::DRCManager"):
        assert on == "Mng_DRC.obj"
        root, refs = d.reflx(rk)
        for r in root:
            for n in r.children:
                if d.names(n.hash) == "m_AvailableApplications":
                    out = L.value_text(d, n, refs)
    assert out, "m_AvailableApplications not found"
    entries = []
    for e in out[len("m_AvailableApplications=["):-1].split("; "):
        fields = dict(kv.split("=", 1) for kv in e.split(", "))
        entries.append((int(fields["m_Type"]), fields["m_Object"], int(fields["m_Group"])))
    classes = {}
    for _ok, on, c, _rk in d.instances():
        if on.startswith("DRC_") and c != "rabbids::CAM_BaseCamera":
            classes.setdefault(on.removesuffix(".obj"), c)
    return entries, classes


def main():
    with tempfile.TemporaryDirectory(prefix="zd-drc-apps-") as scratch:
        folder = Path(scratch)
        entries, classes = listed_in_data()
        got = [(t, o, classes[o], g) for t, o, g in entries]
        assert got == LISTED, [x for x in zip(got, LISTED) if x[0] != x[1]]
        print("ok  m_AvailableApplications: 24 entries (type, object, class, group) as census.md 2.3 lists them")

        registered, _ = zombi(folder, "--wog", "M00_Nightmare", "--script-classes")
        names = set(re.findall(r"rabbids::\w+", registered))
        for t, o, c, _g in LISTED:
            if t in EMPTY or t in DORMANT:
                assert c not in names, f"{c} (type {t}) is registered: update the dormant/empty lists"
            else:
                assert c in names, f"{c} (type {t}, {o}) isn't registered"
        for o, c in UNLISTED.items():
            assert classes[o] == c and c not in names, (o, c)
        assert {t for t, *_ in LISTED} - FILLED == set(EMPTY), "the empty types are 6, 14 and 15"
        print("ok  classes: the 18 mirrored types are registered; the table's 6, 14 and 15 (empty) and 28 and 31 (dormant)"
              " are not; the five unlisted DRC objects' classes are not registered")

        log, _ = zombi(folder, "--wog", "M02_SupermarketSAS1", "--teleport", "0.3,-130.0,61.0,-4.2,90",
                       "--input", "60 .;40 c;3 c 0,-10;257 c;300 .", "--every", "30", "--scanner", "--drc",
                       "--drc-level", "2,10")
        current = set(int(c) for c in re.findall(r"drc ready 1 current (-?\d+)", log))
        assert current <= {-1, 18, 11, 12}, f"applications current in the run: {current}"
        assert 18 in current, "the scanner (18) never was current"
        print(f"ok  a Supermarket scan makes the applications {sorted(current - {-1})} current, none of 6, 14, 15, 28, 31")


if __name__ == "__main__":
    main()
