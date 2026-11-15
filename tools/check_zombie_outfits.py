#!/usr/bin/env python3
"""Compare spawned outfit material instances with the shipped reflection tables.

Runs nine fixed-second level states (the Tower at second 4, the others at 0), then four placed
next to the spawners that make the rarer families (a spawner makes its zombie only once the player is near it): the Tower's prison
(LD_SPW_Prison_001, BeefEater only: the red tunic), the revisited Palace's kitchen
(SPW_Zombi_Cuisine_Crawl($AFD)_0/_1, Cook only), the Tower's sleeper by the grille
(LD_SPW_Sleeper_Grille, Casual or RavenOfDee) and Spitalfields' CinePNJ_FATHER (Father only).
Saves and diagnostic output stay outside the repo. ZD_ZOMBI and ZD_DUMP can select an
isolated build.
"""

from collections import defaultdict
from pathlib import Path
import atexit
import os
import re
import shutil
import subprocess
import tempfile

from check_saves import DATA, ROOT


from zombi_app import HEADLESS, ZOMBI
# The runs' settings folder, never the user's (made fresh for each process)
CONFIG = Path(tempfile.mkdtemp(prefix="zd-outfits-config-"))
atexit.register(shutil.rmtree, CONFIG, True)
DUMP = Path(os.environ.get("ZD_DUMP", ROOT / "engine/build/zd_dump"))

WOGS = {
    "safehouse": "M01M02_SafeHouseSUBtoSafeHouseSAS1",
    "front": "M04M05_FrontGatestoFrontGatesSASshelter",
    "palace": "M06_PalacetoPalaceSAS1",
    "bunker": "M05_BunkerHUBtoBunkerRQ",
    "tower": "M10_TowerBeachtoTowerSAS1",
    "church": "M13_ChurchCatacombstoChurchCircus",
    "palace_revisit": "M15_PalacetoPalaceSAS1",
    "spitalfields": "WOG_To_Bin_SpitaFieldsGreen",
    "ravens": "M08_RavensFlatSASStoRavensFlat",
}
# The clock's second a run's gamecode reads (--local-second: the characters manager's reseed of its
# random numbers), 0 when not named. The Tower's two RavenOfDee spawners (LD_SPW_Sleeper_Grille,
# LD_Spawner_Template_01) pick their outfit from the shared random table: at second 0 both pick the
# female body since the level's objects apply in the load's order (deviations.md T22); second 4
# gives the male one, the grille's run below keeping the female. LD_Spawner_Template_01 (stance 23)
# lies its zombie dead, so its first status is 1 and --outfits lists its look then (a status 0 row
# alone left the male body unseen once a dead stance was mirrored)
SECONDS = {"tower": 4}
# name: (level state, the spawners the run starts as a script would, the player's start). The
# spawners' family sets are m_FamilySet in their reflected values (zombies.md 7.7)
NEAR = {
    "tower_prison": ("M10_TowerBeachtoTowerSAS1", "LD_SPW_Prison_001", "-215.7,-36,-26.3,270"),
    "palace_kitchen": ("M15_PalacetoPalaceSAS1", "SPW_Zombi_Cuisine_Crawl", "-252,99,5.1,90"),
    "tower_grille": ("M10_TowerBeachtoTowerSAS1", "LD_SPW_Sleeper_Grille", "-269,-45,-22.7,270"),
    "spitalfields_father": ("WOG_To_Bin_SpitaFieldsGreen", "CinePNJ_FATHER", "-297.9,110,0.2,270"),
}

OUTFIT = re.compile(
    r"outfit (\S+) family (\d+) .*?skin (\d+)/(\d+) up (\d+)/(\d+) low (\d+)/(\d+) "
    r"accessory \d+ hat \d+ skinDraw ([0-9A-F]{8})/([0-9A-F]{8}) "
    r"([0-9A-F]{8})/([0-9A-F]{8}) ([0-9A-F]{8})/([0-9A-F]{8}) "
    r"clothDraw ([0-9A-F]{8}) ([0-9A-F]{8}) clothTint ([0-9A-F]{6}) ([0-9A-F]{6})"
    r".*? subs (-?\d+)/(-?\d+) (-?\d+)/(-?\d+)"
)
FIELD = re.compile(r"\[(\d+)\]/(\S+)\s+f32 .*? u32 (\d+)")


def command(*args, save_dir=None):
    env = os.environ.copy()
    env.setdefault("ZD_CONFIG_DIR", str(CONFIG))
    if save_dir is not None:
        env["ZD_SAVE_DIR"] = str(save_dir)
    result = subprocess.run(args, cwd=ROOT, env=env, capture_output=True,
                            text=True, errors="replace")
    assert result.returncode == 0, f"{args[0]} failed: {result.stderr[-1500:]}\n{result.stdout[-1500:]}"
    return result.stdout


def table(resource, klass, array, fields, count):
    paths = [f"{array}[{i}]/{field}" for i in range(count) for field in fields]
    output = command(str(DUMP), str(DATA), "--reflx", resource, klass, *paths)
    rows = defaultdict(dict)
    for line in output.splitlines():
        if match := FIELD.search(line):
            rows[int(match[1])][match[2]] = int(match[3])
    assert len(rows) == count and all(len(r) == len(fields) for r in rows.values()), resource
    return rows.values()


def main():
    assert DATA.is_dir() and ZOMBI.is_file() and DUMP.is_file(), "set ZD_DATA, ZD_ZOMBI and ZD_DUMP"
    skins = {}
    for row in table("MNG_SkinSet_List.reflx", "rabbids::EnumSkinSetManager", "m_SkinSetList",
                     ("m_SetId/m_value", "m_HeadId/m_value", "m_UpBodyId/m_value", "m_LowBodyId/m_value"), 24):
        skins.setdefault(row["m_SetId/m_value"],
                         tuple(row[f"m_{part}Id/m_value"] for part in ("Head", "UpBody", "LowBody")))
    materials = {}
    for row in table("MNG_Material_Definition.reflx", "rabbids::EnumMtaManager", "m_MtasList",
                     ("m_Id/m_value", "m_Mta/m_key"), 157):
        materials.setdefault(row["m_Id/m_value"], row["m_Mta/m_key"])
    colors = {}
    for row in table("MNG_Color_Definition.reflx", "rabbids::EnumColorManager", "m_ColorsList",
                     ("m_Id/m_value", "m_Color"), 172):
        colors.setdefault(row["m_Id/m_value"], row["m_Color"])
    seen = set()
    required = ("ScotGuard_Third_Z_Test.obj", "Ch_Gen_Mil_Z_M_Reg_Third.obj",
                "Ch_Gen_Ome_Z_M_Reg_Third.obj", "Trader_Third_Z_F_Reg.obj",
                "Casual_Third_Z_F_Reg($38D).obj", "BeefEater_Z_Blue.obj",
                "BeefEater_Z_Red.obj", "Chav_Third_Z_M_Reg_Test.obj",
                "ChGen_Cook_Third_Z.obj", "Z_M_Father_Generic.obj",
                "Ch_Gen_Rav_Z_M_Reg_Third.obj", "Ch_Gen_Rav_Z_F_Reg_Third.obj")
    valid = unknown = lower_without_skin = cloth = colour_checks = 0
    undefined_colours = set()
    with tempfile.TemporaryDirectory(prefix="zd-zombie-outfits-") as tmp:
        runs = [(name, wog, ".obj", None, SECONDS.get(name)) for name, wog in WOGS.items()]
        runs += [(name, *spec, None) for name, spec in NEAR.items()]
        # The Tower's RavenOfDee spawners pick their body from the shared random table: the male one (the
        # representative Ch_Gen_Rav_Z_M_Reg_Third.obj) comes with the run's draws, second 4 until the survivor puppet's
        # draws moved (SetupPuppets' order, 2026-11-14) and another second after. The other families have no such
        # draw, so when a required one is still missing once the runs are done the Tower is run again at the next
        # second, up to 16, each run checked like the others
        retry = iter(range(0, 16))
        index = 0
        while index < len(runs):
            name, wog, spawners, start, second = runs[index]
            index += 1
            where = ["--start", start] if start else []
            where += ["--local-second", str(second)] if second is not None else []
            output = command(*HEADLESS, str(DATA), "--wog", wog, *where, "--outfits", "--zapply", spawners,
                             "--input", "100 .", "--every", "1000", save_dir=Path(tmp) / name)
            rows = [OUTFIT.search(line) for line in output.splitlines()]
            rows = [row.groups() for row in rows if row]
            assert rows, f"no outfits in {name}"
            print(f"ok  {name}: {len(rows)} spawned outfits")
            for row in rows:
                outfit, family, skin, colour, up_id, up_colour, low_id, low_colour, *draw = row
                seen.add(outfit)
                skin, colour, up_id, up_colour, low_id, low_colour = (
                    int(v) for v in (skin, colour, up_id, up_colour, low_id, low_colour))
                (head_key, head_tint, up_key, up_tint, low_key, low_tint,
                 up_cloth, low_cloth, up_cloth_tint, low_cloth_tint) = (int(key, 16) for key in draw[:10])
                up_skin_sub, up_cloth_sub, low_skin_sub, low_cloth_sub = (int(v) for v in draw[10:])
                # Each part's drawn materials by sub-material (the tool prints subs 0 and 1). The
                # part definition's m_SubTab puts the garment on its sub 1 entry (none without,
                # 0x10279D90) before the skin on its sub 0 entry (0 without, 0x10279880); the first
                # instance on a sub-material stays (0x4EB170)
                parts = (("up", {0: up_key, 1: up_cloth}, up_skin_sub, up_cloth_sub, up_id),
                         ("low", {0: low_key, 1: low_cloth}, low_skin_sub, low_cloth_sub, low_id))
                if skin in skins:
                    expected = tuple(materials[ident] for ident in skins[skin])
                    assert head_key == expected[0], (name, outfit, skin, draw, expected)
                    tint = colors[colour]
                    assert (head_tint, up_tint, low_tint) == (tint, tint, tint), (name, outfit, skin, colour, draw)
                    colour_checks += 3
                    for (part, keys, skin_sub, cloth_sub, ident), want in zip(parts, expected[1:]):
                        sub = 0 if skin_sub == -1 else skin_sub
                        if ident and cloth_sub == sub:
                            continue  # the garment's instance holds that sub-material
                        actual = keys.get(sub)
                        if part == "low" and actual == 0:
                            # These covered lower meshes do not use material entry 0. The original
                            # 0x4D0C90 also leaves an unused entry without an instance.
                            assert outfit.startswith(("Ch_Gen_Armo_Z_", "BeefEater_Z_")), (name, outfit, skin)
                            lower_without_skin += 1
                        elif actual is not None:
                            assert actual == want, (name, outfit, skin, part, draw, expected)
                    valid += 1
                elif skin:
                    # 557 is picked by shipped head lists, but has no SkinSet definition.
                    assert skin == 557 and (head_key, up_key, low_key) == (0, 0, 0), (name, outfit, skin)
                    unknown += 1
                for (part, keys, skin_sub, cloth_sub, ident), colour_id, actual_tint in zip(
                        parts, (up_colour, low_colour), (up_cloth_tint, low_cloth_tint)):
                    if ident and cloth_sub != -1:
                        actual = keys.get(cloth_sub)
                        assert actual is None or actual == materials[ident], (name, outfit, part, ident, actual)
                        cloth += 1
                    if colour_id:
                        if colour_id not in colors:
                            undefined_colours.add(colour_id)
                        # 0x102C60A0 returns 0x7F000000 for a missing colour ID.
                        assert actual_tint == colors.get(colour_id, 0x7F000000) & 0xFFFFFF, (
                            name, outfit, colour_id, actual_tint)
                        colour_checks += 1
            if index == len(runs) and any(name not in seen for name in required):
                second = next(retry, None)
                if second is not None:
                    runs.append((f"tower_second_{second}", WOGS["tower"], ".obj", None, second))
    missing = [name for name in required if name not in seen]
    assert not missing, f"representative families did not spawn: {missing}"
    print(f"ok  {valid} defined skin sets match head/upper materials; "
          f"{lower_without_skin} covered lower meshes have no skin entry; "
          f"{cloth} picked garment materials and {colour_checks} tint applications match; "
          f"{unknown} references to undefined shipped skin set 557; "
          f"undefined garment colours {sorted(undefined_colours)}")


if __name__ == "__main__":
    main()
