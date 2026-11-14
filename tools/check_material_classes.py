#!/usr/bin/env python3
"""The material layer classes the engine used not to decode (OT-0144, docs/formats/material.md, Material layer
classes): every shipped .mta reads to its last layer and ends exactly, bar the one layer the exe has no class for;
the five newly decoded classes' fields; and the census of what binds them (data_census.py materials), which is the
proof that nothing visible reaches SimpleSprite and PixelLitTransparency and that LDRBloom, PostProcessMask and
CastShadowOnly are reached only through the objects the document names.

  python tools/check_material_classes.py        (ZD_DUMP selects the zd_dump build, ZD_DATA the Data folder)

Prints `ok` lines; the regression compares them.
"""

import os
from pathlib import Path
import re
import subprocess
import sys

from check_saves import DATA, ROOT

DUMP = Path(os.environ.get("ZD_DUMP", ROOT / "engine/build/zd_dump"))
PYTHON = sys.executable


def run(*args):
    result = subprocess.run(args, cwd=ROOT, text=True, errors="backslashreplace", capture_output=True)
    assert result.returncode == 0, f"{args[0]} failed:\n{result.stdout[-1500:]}\n{result.stderr[-1500:]}"
    return result.stdout


def census():
    out = run(DUMP, DATA, "--check-materials")
    assert "materials: 3945, 0 failed, 3944 read to the last layer (3944 end exactly)" in out, out[:600]
    assert re.search(r"^stopped at an undecoded layer:$", out, re.M), "a layer of an undecoded class is left"
    assert re.search(r"^layers whose class the exe doesn't register .*: 1$", out, re.M), out
    assert "71D01119 PLoPuddle.mta: layer 1 is 'SpecularEnvLight'" in out, "the unregistered class"
    wanted = {"LDRBloom": (4, 4, 1, 3, 1), "PostProcessMask": (68, 68, 3, 65, 1), "SimpleSprite": (17, 17, 17, 0, 0),
              "CastShadowOnly": (1, 1, 1, 0, 0), "PixelLitTransparency": (2, 2, 0, 2, 2)}
    for cls, counts in wanted.items():
        m = re.search(rf"^\s+{cls}\s+(\d+) layers,\s+(\d+) materials,\s+(\d+) base,\s+(\d+) later,\s+(\d+) followed$", out, re.M)
        assert m and tuple(map(int, m.groups())) == counts, (cls, m and m.groups())
    print("ok  census: 3,945 materials parse; 3,944 read to their last layer and end exactly (the five classes of the "
          "91 materials OT-0144 counted are decoded); the 3,945th, PLoPuddle.mta, has a second layer 'SpecularEnvLight' "
          "which the exe has no class for, so its load ends after the first")
    modes = {"modes 0 0 1, version 4, group 0, active at load": 1, "modes 0 0 2, version 4, group 0, active at load": 59,
             "modes 0 0 2, version 4, group 0, inactive at load": 3, "modes 0 0 2, version 4, group 31, active at load": 3,
             "modes 0 0 4, version 4, group 0, active at load": 1, "modes 2 0 2, version 4, group 32, active at load": 1}
    got = {m[1]: int(m[2]) for m in re.finditer(r"^  (modes [^:\n]+): (\d+)$", out, re.M)}
    assert got == modes, got
    print("ok  PostProcessMask channel modes (x = +0x178, y = +0x174, z = +0x17C): 0 0 2 in 65 layers (62 of group 0, 59 of "
          "them active at load, 3 inactive; 3 of group 31), 0 0 1 in one, 0 0 4 in one, 2 0 2 in one (group 32)")
    print("ok  classes (layers / materials / as base / after another / followed by another): LDRBloom 4/4/1/3/1, "
          "PostProcessMask 68/68/3/65/1, SimpleSprite 17/17/17/0/0, CastShadowOnly 1/1/1/0/0, PixelLitTransparency 2/2/0/2/2")


def layers(name):
    out = run(DUMP, DATA, name)
    return [ln.strip() for ln in out.splitlines() if ln.strip().startswith("layer ")]


def fields():
    ldr = layers("Shelter_BaladeuseAtelier.mta")
    assert len(ldr) == 2 and ldr[0].startswith("layer LDRBloom       v2  decoded") and ldr[1].startswith("layer BasicRabbids"), ldr
    assert "texture 00000000 (used 0), colour 1.000 1.000 1.000 1.000 x 1.000" in ldr[0], ldr[0]
    rope = layers("STp_RopeLightAlpha.mta")
    assert len(rope) == 2 and rope[0].startswith("layer SplashRabbids") and "texture 00000000 (used 1)" in rope[1], rope
    print("ok  LDRBloom: the Shelter lamp's base layer (no texture, white, unit intensity) is followed by its "
          "BasicRabbids layer, which the white stand-in used to hide; the rope lights' second layer reads (use flag set, "
          "no texture: the white default)")

    plate = layers("PLoPlateSewer_D.mta")
    assert len(plate) == 3 and "PostProcessMask v4  decoded" in plate[1] and "modes 0 0 2" in plate[1], plate
    assert plate[2].startswith("layer SplashRabbids") and "group 51" in plate[2] and "blend 3" in plate[2], plate[2]
    assert len(layers("PLoPlateSewer_D_Activated.mta")) == 2
    print("ok  PostProcessMask: v4 with modes 0 0 2 in the manhole plate's layer; the Safe House manhole plate's "
          "pickable glow (SplashRabbids, group 51, additive) after it is reached")

    sprite = layers("DEBUG_01.mta")
    assert len(sprite) == 1 and "SimpleSprite   v7  decoded" in sprite[0], sprite
    assert "textures DB0110DE 00000000, colour 1.000 1.000 1.000 1.000 x 1.000, blend state 1" in sprite[0], sprite
    menu = layers("Editor_MenuBack.mta")
    assert "colour 1.000 1.000 1.000 0.502 x 1.000" in menu[0], menu  # the file stores +0x1DC (alpha) first
    print("ok  SimpleSprite: v7, texture slot 0, the colour stored alpha first (Editor_MenuBack's 0.5 is the alpha), "
          "blend state 1")

    shadow = layers("VFX_Nurse_Generic_Shaders_Invisible_CINE.mta")
    assert len(shadow) == 1 and "CastShadowOnly v0  decoded" in shadow[0], shadow
    assert "texture 00000000 (enabled 0), values 1.000 1.000 1.000 1.000 1.000, flags 00000000" in shadow[0], shadow
    print("ok  CastShadowOnly: loads whatever its version (0), no texture, five unit values, flags 0")

    glass = layers("Glass.mta")
    assert [ln.split()[1] for ln in glass] == ["BasicOpaque", "Refraction", "VertexLitTransparency",
                                               "PixelLitTransparency", "PostProcessMask"], glass
    assert all("decoded" in ln and "not decoded" not in ln for ln in glass), glass
    crystal = layers("LD_Crystal.mta")
    assert [ln.split()[1] for ln in crystal] == ["Refraction", "VertexLitTransparency", "PixelLitTransparency",
                                                 "PostProcessMask"], crystal
    print("ok  PixelLitTransparency: v9 read in full, Glass.mta and LD_Crystal.mta read to their PostProcessMask")


def binding():
    out = run(PYTHON, str(ROOT / "tools/data_census.py"), str(DATA), "materials")
    wanted = {
        "LDRBloom": (4, 2, 6, 17, 17, 3), "PostProcessMask": (68, 31, 631, 231, 231, 42),
        "SimpleSprite": (17, 1, 1, 1, 1, 1), "CastShadowOnly": (1, 1, 0, 3, 3, 0),
        "PixelLitTransparency": (2, 3, 575, 63, 63, 25), "SpecularEnvLight": (1, 1, 1, 1, 1, 1),
    }
    for cls, (mta, mat, geo, vii, obj, wor) in wanted.items():
        block = re.search(rf"^{cls}: (\d+) \.mta files\n((?:  .*\n)+)", out, re.M)
        assert block and int(block[1]) == mta, (cls, block and block[1])
        # lines are "  mat     2  names": the key is the extension
        got = {m[1]: int(m[2]) for m in re.finditer(r"^  (\w+)\s+(\d+)\s", block[2], re.M)}
        assert (got["mat"], got["geo"], got["vii"], got["obj"], got["wor"]) == (mat, geo, vii, obj, wor), (cls, got)
        assert got["ssg"] == got["trg"] == got["par"] == got["pam"] == 0, (cls, got)
    assert "wor     1  _kit_fixe.wor" in out and "obj     1  _fonts.obj" in out, "SimpleSprite binds only the font object"
    assert "mat     1  FONTS.mat" in out
    print("ok  binding: SimpleSprite's 17 layers are all in FONTS.mat, on _fonts.obj of _kit_fixe.wor (hidden at load, "
          "shader-audit.md); PixelLitTransparency is on level-design parts (LD_Material, LD_MaterialXYZ, LD_Surface: 63 "
          "objects in 25 worlds, hidden at load, shader-audit.md); no particle, trail or sprite pack names any of the classes")
    print("ok  binding: LDRBloom is on the Shelter lamp (MBukPaBFS, MThaToBe) and the Brick Lane church rope lights "
          "(MBrkLnCh, night); CastShadowOnly is on three nurse cinematic parts no world lists (CINE_Nurse.grp, the "
          "CINENurse tables); PLoPuddle's SpecularEnvLight is on one Gas Station object")


if __name__ == "__main__":
    census()
    fields()
    binding()
    print("material classes: all checks passed")
