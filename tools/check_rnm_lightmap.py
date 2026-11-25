#!/usr/bin/env python3
"""RNM lightmaps (docs/formats/lighting.md, Lightmaps; OT-0132): the exe's compiled USE_RNM shaders against the
engine's.

Type 3 `.lml` entries give a visual instance three lightmaps (slots 1 to 3, stages 9 to 11) and the exe lights it with
`USE_RNM`, which weighs the three by the pixel's tangent-space normal (precompLighting.fxh). This check

1. reads the PC shader cache (`Cache/fxlist_PC.fxl`, tools/zombi/shadercache.py) and finds the pixel shaders that carry
   USE_RNM (bit 35 of the pixel define mask): ten, all of rabbids/basic.fx (nine G-buffer variants and the forward
   one with both lighting terms), no other file;
2. runs each G-buffer variant's compiled bytecode (the lightmap output oC3.xyz) on random texels and normals, and the
   same inputs through a float32 mirror of the shader function (`rnmLightmap` and `convertNormalMap` in
   engine/shaders/lighting/precompLighting.hlsli and rabbids/basic.hlsli: the basis, the weights, the order of the sum, the scale
   and offset): every result agrees to within a few ulps (the bytecode's own partial precision, `_pp`, is not
   reproduced: on the PC GPU the sum runs in half precision);
3. checks the shader's basis constants against the bytecode's;
4. censuses the data with `zd_scene` (ZD_RNM_CENSUS): the RNM instances of the four lightmap lists that hold them, the
   layers they draw and that every BasicRabbids layer has a cached USE_RNM variant.
"""
import os
from pathlib import Path
import re
import subprocess
import sys

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from zombi import shadercache  # noqa: E402

F = np.float32
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
ZOMBI = Path(os.environ.get("ZD_ZOMBI", ROOT / "engine/build/ZOMBI.app/Contents/MacOS/ZOMBI"))
SCENE = ZOMBI.parents[3] / "zd_scene"  # ZOMBI.app/Contents/MacOS/ZOMBI: the build directory is four up

USE_RNM = 1 << 35
BASIC_FX = 45
# basic.fx's own defines, bit i of the file's mask (FxDescription_PC.fxd)
BUMP, BC5, ALPHABLEND = 7, 10, 4
SHADER_DIR = ROOT / "engine/shaders"


def ulps(a, b):
    """The distance between two float32 arrays in units in the last place."""
    ia = np.asarray(a, dtype=F).view(np.int32).astype(np.int64)
    ib = np.asarray(b, dtype=F).view(np.int32).astype(np.int64)
    ia = np.where(ia < 0, -(ia & 0x7FFFFFFF), ia)
    ib = np.where(ib < 0, -(ib & 0x7FFFFFFF), ib)
    return np.abs(ia - ib)


def metal_constants():
    """kRnmBasis1..3 of engine/shaders/lighting/precompLighting.hlsli as float32 vectors."""
    text = (SHADER_DIR / "lighting/precompLighting.hlsli").read_text()
    out = []
    for i in (1, 2, 3):
        m = re.search(r"kRnmBasis%d\s*=\s*float3\(([^)]*)\)" % i, text)
        assert m, "kRnmBasis%d missing from precompLighting.hlsli" % i
        out.append(np.array([F(float(x)) for x in m.group(1).split(",")], dtype=F))
    return out


def reference(basis, texel, mode, lm, scale, offset, reciprocal_root=True):
    """rnmLightmap (precompLighting.hlsli) in float32, with the normal map's texel decoded as convertNormalMap
    (rabbids/basic.hlsli): mode 0 no map (0, 0, 1), 1 RGB, 2 BC5. A BC5 map's z is rcp(rsq(1 - x^2 - y^2)) in the compiled
    blobs (`reciprocal_root`) and sqrt in rabbids/basic.hlsli: the GPU's rcp and rsq aren't correctly rounded either way."""
    if mode == 0:
        n = np.array([0, 0, 1], dtype=F)
    elif mode == 2:
        xy = texel[:2] * F(2) - F(1)
        v = F(1) + F(np.dot(xy, -xy))
        z = F(1) / (F(1) / np.sqrt(np.abs(v))) if reciprocal_root else np.sqrt(np.maximum(v, F(0)))
        n = np.array([xy[0], xy[1], z], dtype=F)
    else:
        n = texel[:3] * F(2) - F(1)

    # the weights and the sum in rnmLightmap's order (precompLighting.h): dp2add, dp3, dp3, then mul, mad, mad
    def mul(a, b):
        return F(a) * F(b)

    x, y, z = n
    w1 = F(mul(x, basis[0][0]) + mul(z, basis[0][2]))
    w2 = F(F(mul(x, basis[1][0]) + mul(y, basis[1][1])) + mul(z, basis[1][2]))
    w3 = F(F(mul(x, basis[2][0]) + mul(z, basis[2][2])) + mul(y, basis[2][1]))
    total = w2 * lm[1][:3]
    total = w1 * lm[0][:3] + total
    total = w3 * lm[2][:3] + total
    return total * scale + offset


def main():
    entries = shadercache.load(DATA.parent / "Cache/fxlist_PC.fxl")
    rnm = [e for e in entries if e.is_pixel and e.mask & USE_RNM]
    assert len(rnm) == 10, len(rnm)
    assert all(e.file == BASIC_FX for e in rnm), [e.file for e in rnm]
    assert sorted(e.technique for e in rnm) == [0] * 9 + [1], [e.technique for e in rnm]
    print("ok  the cache has %d USE_RNM pixel shaders, all rabbids/basic.fx (%d G-buffer, %d forward)" % (len(rnm), 9, 1))
    # no other define combination in any file carries it, and the plain lightmap's variants exist alongside
    assert not [e for e in entries if e.is_pixel and e.mask & USE_RNM and e.file != BASIC_FX]

    basis = metal_constants()
    expected = [(0.8165, 0.0, 0.577), (-0.408, -0.707, 0.577), (-0.408, 0.707, 0.577)]
    for got, want in zip(basis, expected):
        assert np.array_equal(got, np.array(want, dtype=F)), (got, want)

    rng = np.random.default_rng(132)
    worst, exact, total, sqrt_error = 0, 0, 0, 0.0
    for e in rnm:
        lines = shadercache.disassemble(e.code)
        # the basis in the bytecode: its defs hold the three vectors' components (bump variants) or 0.577 (without a
        # normal map, where (0, 0, 1) weighs every map by the basis's z)
        defs = [l for l in lines if l.startswith("def")]
        text = "\n".join(defs)
        for needle in ("0.577000022",):
            assert needle in text, (e.index, text)
        if e.mask & (1 << BUMP):
            for needle in ("0.816500008", "-0.407999992", "-0.707000017", "0.707000017"):
                assert needle in text, (e.index, needle)
        forward = e.technique == 1
        mode = (2 if e.mask & (1 << BC5) else 1) if e.mask & (1 << BUMP) else 0
        if forward:
            continue  # the forward variant is compared by its listing above; its lighting needs the whole vertex shader
        for trial in range(200):
            scale = rng.uniform(0, 2, 4).astype(F)
            offset = rng.uniform(0, 0.3, 4).astype(F)
            lm = [rng.uniform(0, 1, 4).astype(F) for _ in range(3)]
            if mode == 2:  # BC5: x and y, the shader rebuilds z; a unit-disc xy
                r, a = np.sqrt(rng.uniform(0, 1)), rng.uniform(0, 2 * np.pi)
                tex = np.array([0.5 + 0.5 * r * np.cos(a), 0.5 + 0.5 * r * np.sin(a), 0, 1], dtype=F)
            else:
                v = rng.normal(size=3)
                v /= np.linalg.norm(v)
                tex = np.array([v[0] * 0.5 + 0.5, v[1] * 0.5 + 0.5, v[2] * 0.5 + 0.5, 1], dtype=F)

            # the samplers: 1 the normal map, 9 to 11 the lightmaps, the rest a grey diffuse that passes the alpha test
            samplers = {1: lambda uv: tex, 9: lambda uv: lm[0], 10: lambda uv: lm[1], 11: lambda uv: lm[2]}
            samplers.update({n: (lambda uv: np.array([0.5, 0.5, 0.5, 1], dtype=F)) for n in (0, 2)})
            constants = {("c", n): np.full(4, 0.5, dtype=F) for n in range(0, 24)}
            constants[("c", 5)] = np.ones(4, dtype=F)  # the diffuse multiplier, and the alpha threshold below
            constants[("c", 7)] = np.zeros(4, dtype=F)
            constants[("c", 19)], constants[("c", 20)] = scale, offset  # PS_LMScale, PS_LMOffset
            inputs = {("v", 0): [0, 0, 1, 1], ("v", 1): [0.3, 0.4, 0.6, 0.7], ("v", 2): [1, 0, 0, 0], ("v", 3): [0, 1, 0, 0],
                      ("v", 4): [0.5] * 4}
            shader = shadercache.Interpreter(e.code, inputs, constants, samplers)
            shader.run()
            result = shader.registers
            got = result[("oC", 3)][:3]
            want = reference(basis, tex, mode, lm, scale[:3], offset[:3])
            distance = ulps(got, want)
            # the compiled sum is the same three products added in the same order, except that the weights of the
            # normal-mapped variants come from dp2add / dp3 (another association of the same three terms)
            worst = max(worst, int(distance.max()))
            exact += int((distance == 0).all())
            total += 1
            # the Metal source's own z (sqrt) for a BC5 map: within float rounding of the blob's
            sqrt_version = reference(basis, tex, mode, lm, scale[:3], offset[:3], reciprocal_root=False)
            sqrt_error = max(sqrt_error, float(np.abs(sqrt_version - got).max()))
    print("ok  the nine G-buffer variants' bytecode and the Metal function agree on %d random cases: %d identical, "
          "at most %d ulps apart" % (total, exact, worst))
    assert worst == 0 and exact == total, worst
    print("ok  with rabbids/basic.h's sqrt for a BC5 map's z instead of the blobs' rcp(rsq): at most %.2g apart" % sqrt_error)
    assert sqrt_error < 1e-5, sqrt_error

    # the data: zd_scene's census
    if not SCENE.is_file():
        print("--  zd_scene not built (%s): the data census is left out" % SCENE)
        return
    # the level states whose worlds hold the four lightmap lists that have RNM entries (43 entries with slots 1, 2, 3 in the
    # file, 32 with 2, 1, 3; 75 in all): what each draws through them, and that no layer is left without a cached variant
    states = {"M01M02_SafeHouseRoomSASS": (2, 1), "M04M05_FrontGatestoFrontGatesSASshelter": (8, 1),
              "MBrkLnNur_TopoNIGHT": (32, 33), "MBrkLnNur_TopoDAY": (32, 33)}
    for state, (instances, basic) in states.items():
        run = subprocess.run([str(SCENE), str(DATA), "wog:" + state], env={**os.environ, "ZD_RNM_CENSUS": "1"}, text=True,
                             errors="backslashreplace", stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=600)
        assert run.returncode == 0, run.stderr[-2000:]
        lines = run.stdout.splitlines()
        summary = [l for l in lines if l.startswith("RNM instances")]
        assert summary, run.stdout[-2000:]
        print("    %-42s %s" % (state, summary[0]))
        assert "NO CACHED USE_RNM VARIANT" not in run.stdout, [l for l in lines if "NO CACHED" in l]
        m = re.match(r"RNM instances (\d+), their parts \d+, BasicRabbids layers (\d+) \((\d+) with", summary[0])
        assert (int(m[1]), int(m[2]), int(m[3])) == (instances, basic, basic), summary[0]
        # the three maps of each, by slot: RNM1 is the lightmap (slot 1), whatever order the file lists them in
        for line in lines:
            if line.startswith("rnm "):
                names = re.findall(r"(\S+_RNM\d)\.tex", line)
                assert [n[-4:] for n in names] == ["RNM1", "RNM2", "RNM3"][:len(names)], line
    print("ok  the census: every BasicRabbids layer on an RNM instance has a cached USE_RNM variant, and the engine's maps "
          "are in slot order")


if __name__ == "__main__":
    main()
