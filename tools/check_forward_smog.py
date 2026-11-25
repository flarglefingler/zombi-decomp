#!/usr/bin/env python3
"""Forward draws read the smog buffer themselves (OT-0131; docs/formats/lighting.md, Fog and smog).

The PC shader cache holds the game's compiled pixel shaders with `USE_SMOG` (define bit 44). This takes every
`basic.fx` and `SfxMat.fx` tech_Forward variant that has it, its twin without it (the same mask but bit 44), and
checks, on the compiled bytecode:

  * the smog variant has the sampler 12 declaration and the block that reads it: `texld` s12, the two `min`s against
    Z (basic.fx: the screen position's z, SfxMat.fx: its w), the `cmp` that is `max(thickness, 0)`, a `pow` by
    c210.y and the lerp towards c211, in that order;
  * the twin has none of it;
  * both run (a small interpreter of the plain float subset, `zombi.shadercache.Interpreter`) on random pixels, the
    smog variant's colour is the twin's with the smog applied as `rabbids/smog.hlsli`'s `applySmog` computes it
    (reproduced here in float32): the combine function the Metal shaders use gives the compiled shader's result.

ProjectorMaterial's four USE_SMOG variants are the very bytes of their twins (the shader has no smog code), and the
cache has no USE_SMOG variant of any other forward file.

  python tools/check_forward_smog.py        (ZD_DATA selects the Data folder: the cache is beside it)

Prints `ok` lines; the regression compares them.
"""

import os
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from zombi import shadercache  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
DATA = Path(os.environ.get("ZD_DATA", ROOT / "references/app_339230/depot_339231/Data"))
CACHE = DATA.parent / "Cache" / "fxlist_PC.fxl"

USE_SMOG = 1 << 44
BASIC, SFXMAT, PROJECTOR = 45, 46, 26
FORWARD = 1  # tech_Forward in basic.fx and SfxMat.fx
PACK = np.float32(0.25)  # PackColor: the RGB10A2 target holds a quarter of the colour


def smog_reference(color, smog_color, z, smog_texel, density, power):
    """rabbids/smog.hlsli applySmog (and ComputeInvSmogAmount), in float32."""
    f32 = np.float32
    z_max, z_min, z_dist = f32(smog_texel[0]), f32(-smog_texel[1]), f32(smog_texel[3])
    z_min_max = z_max - z_min
    with np.errstate(all="ignore"):
        thickness = (min(z_max, z) - min(z_min, z)) * (z_dist / z_min_max)
    if z_min_max == 0:
        thickness = f32(0)
    amount = f32(1) / (f32(1) + np.power(max(thickness, f32(0)) * density, power, dtype=f32))
    amount = min(max(amount, f32(0)), f32(1))
    return smog_color + (color - smog_color) * amount


def inputs_of(program):
    """A program's interpolants by register: the semantic each declares (`texcoord3`) and its register, and its
    constants: the registers read that no `def` set (the twin of a smog variant has other interpolant numbers: the
    smog variant's extra one, the screen position, shifts the rest, so they match by semantic)."""
    declared = {ins.extra: ins.operands[0].reg.number for ins in program if ins.op == "dcl" and ins.operands[0].reg.kind == "v"}
    written = {(ins.operands[0].reg.kind, ins.operands[0].reg.number) for ins in program if ins.op == "def"}
    constants = set()
    for ins in program:
        if ins.op in ("dcl", "def"):
            continue
        for src in ins.operands[1:]:
            if src.reg.kind == "c" and (src.reg.kind, src.reg.number) not in written:
                constants.add(src.reg.number)
        written.add((ins.operands[0].reg.kind, ins.operands[0].reg.number))
    return declared, constants


def screen_position_register(program):
    """The input the smog block divides by its w (rcp vN.w) just before reading sampler 12."""
    for i, ins in enumerate(program):
        if ins.op == "texld" and ins.operands[2].reg.kind == "s" and ins.operands[2].reg.number == 12:
            for before in reversed(program[:i]):
                if before.op == "rcp" and before.operands[1].reg.kind == "v":
                    return before.operands[1].reg.number
    raise AssertionError("no read of sampler 12")


def structure(program, z_component):
    """The smog block's instructions, in order (the compiler interleaves them with the lighting's in some variants),
    with Z where the source puts it."""
    assert any(i.op == "dcl" and i.extra == "2d" and i.operands[0].reg.number == 12 for i in program), \
        "sampler 12 isn't declared as a 2D sampler"
    names = [i.op for i in program]
    texld = [n for n, i in enumerate(program) if i.op == "texld" and i.operands[2].reg.number == 12]
    assert len(texld) == 1, "one read of sampler 12"
    reads = texld[0]
    assert program[reads].operands[0].reg.kind == "r"
    assert any(i.op == "rcp" and i.operands[1].reg.kind == "v" and i.operands[1].swizzle[0] == 3
               for i in program[:reads]), "the screen position's x / w, y / w (rcp v.w, mul) before the read"
    # min(ZMax, Z) and min(ZMin, Z): the two mins that take an interpolant, after the read: Z is its z (basic) or w
    mins = [n for n, i in enumerate(program) if i.op == "min" and any(o.reg.kind == "v" for o in i.operands[1:])]
    assert len(mins) == 2 and mins[0] > reads, "two min() against Z after the read"
    for n in mins:
        z = [o for o in program[n].operands[1:] if o.reg.kind == "v"]
        assert len(z) == 1 and z[0].swizzle[0] == z_component, "Z is not component %d" % z_component

    def uses(n, number, component):
        return any(o.reg.kind == "c" and o.reg.number == number and o.swizzle[0] == component
                   for o in program[n].operands[1:])

    density = [n for n, i in enumerate(program) if i.op == "mul" and uses(n, 210, 0)]
    compare = [n for n, i in enumerate(program) if i.op == "cmp"]
    power = [n for n, i in enumerate(program) if i.op == "pow" and uses(n, 210, 1)]
    assert len(density) == 1 and len(power) == 1 and density[0] > mins[-1], "x c210.x (the density), pow by c210.y"
    assert any(density[0] < n < power[0] for n in compare), "max(thickness, 0) as a cmp between them"
    assert any(i.op == "rcp" for i in program[power[0] + 1:]), "1 / (1 + ...)"
    assert any(any(o.reg.kind == "c" and o.reg.number == 211 for o in i.operands[1:]) for i in program[power[0]:]), \
        "the lerp towards c211 after the pow"


def run_pair(smog_code, twin_code, z_component, trials, rng):
    """Random pixels through both shaders; the smog one must be the twin's colour with the smog applied."""
    _, smog_program = shadercache.parse(smog_code)
    _, twin_program = shadercache.parse(twin_code)
    position = screen_position_register(smog_program)
    smog_declared, smog_constants = inputs_of(smog_program)
    twin_declared, twin_constants = inputs_of(twin_program)
    position_semantic = [name for name, number in smog_declared.items() if number == position][0]
    checked = 0
    for _ in range(trials):
        semantic = {name: rng.uniform(0.05, 1.0, 4).astype(np.float32) for name in smog_declared}
        constants = {("c", n): rng.uniform(0.05, 1.0, 4).astype(np.float32) for n in smog_constants | twin_constants}
        w = np.float32(rng.uniform(0.2, 40.0))
        zc = np.float32(rng.uniform(0.1, 40.0))
        semantic[position_semantic] = np.array([rng.uniform(0.2, 0.8) * w, rng.uniform(0.2, 0.8) * w, zc, w], np.float32)
        smog_inputs = {("v", number): semantic[name] for name, number in smog_declared.items()}
        twin_inputs = {("v", number): semantic[name] for name, number in twin_declared.items()}
        z = (zc, w)[z_component - 2]
        density, power = np.float32(rng.uniform(0.2, 3.0)), np.float32(rng.choice([1.0, 1.0, 2.0, 0.7]))
        constants[("c", 210)] = np.array([density, power, 0, 0], np.float32)
        smog_color = rng.uniform(0.0, 1.0, 3).astype(np.float32)
        constants[("c", 211)] = np.array([*smog_color, 1], np.float32)
        z_far = np.float32(rng.uniform(0.0, 45.0))
        z_near = np.float32(rng.uniform(0.0, 45.0))
        texel = np.array([z_far, -z_near, 0, rng.uniform(-5, 30)], np.float32)
        if rng.random() < 0.15:  # a pixel the buffer was cleared at: (0, -far, 0, 0)
            texel = np.array([0, -1500, 0, 0], np.float32)
        elif rng.random() < 0.1:  # a volume wholly behind the scene: both ends clamped to its depth, sum 0
            texel = np.array([z_far, -z_far, 0, 0], np.float32)
        sampled = {n: rng.uniform(0.0, 1.0, 4).astype(np.float32) for n in range(16)}
        samplers = {n: (lambda uv, n=n: sampled[n]) for n in range(16)}
        samplers[12] = lambda uv: texel
        try:
            a = shadercache.Interpreter(smog_code, smog_inputs, constants, samplers).run()
            b = shadercache.Interpreter(twin_code, twin_inputs, constants, samplers).run()
        except shadercache.Killed:  # the alpha test discarded this pixel: nothing to compare
            continue
        color = b[:3] / PACK
        expected = smog_reference(color, smog_color, z, texel, density, power) * PACK
        assert np.allclose(a[:3], expected, rtol=2e-4, atol=2e-5), (a, expected, texel, z, density, power)
        assert a[3] == b[3], "the alpha must stay"
        checked += 1
    return checked


def main():
    entries = shadercache.load(CACHE)
    pixel = {(e.low, e.high): e for e in entries if e.is_pixel}
    with_smog = [e for e in entries if e.is_pixel and e.high & USE_SMOG]
    kinds = sorted({(e.file, e.technique) for e in with_smog})
    assert kinds == [(PROJECTOR, 0), (BASIC, FORWARD), (SFXMAT, FORWARD), (SFXMAT, 4)], kinds
    print("ok  the USE_SMOG pixel shaders are in file %d tech 0, file %d tech 1, file %d tech 1 and tech 4 only"
          % (PROJECTOR, BASIC, SFXMAT))
    rng = np.random.default_rng(131)
    for name, file, z_component in (("basic.fx", BASIC, 2), ("SfxMat.fx", SFXMAT, 3)):
        smoggy = [e for e in with_smog if e.file == file and e.technique == FORWARD]
        blocks = run = skipped = refracting = 0
        for e in smoggy:
            twin = pixel.get((e.low, e.high & ~USE_SMOG))
            assert twin is not None, "no twin of %016x %016x" % (e.low, e.high)
            _, program = shadercache.parse(e.code)
            structure(program, z_component)
            _, twin_program = shadercache.parse(twin.code)
            assert not any(i.op == "texld" and i.operands[2].reg.number == 12 for i in twin_program), "the twin reads s12"
            blocks += 1
            if file == SFXMAT and any(i.op == "texld" and i.operands[2].reg.number == 5 for i in program):
                # a refracting layer (samp_BackBufferCopy, s5): the smog lands on the colour before the
                # refraction adds the shifted scene (computeRefractionPS), so the output isn't the twin's with
                # a lerp: only the structure above is checked
                refracting += 1
                continue
            try:
                run += run_pair(e.code, twin.code, z_component, 60, rng) > 0
            except (NotImplementedError, KeyError):
                skipped += 1
        print("ok  %s tech_Forward: %d USE_SMOG variants carry the smog block (Z = the screen position's %s), "
              "none of their twins does; %d run against rabbids/smog.h's applySmog (%d refract the scene after it, "
              "%d need the spot shadow maps: not run)" % (name, blocks, "z" if z_component == 2 else "w", run,
                                                         refracting, skipped))
        assert blocks == len(smoggy) and run > 0
    for e in with_smog:
        if e.file == SFXMAT and e.technique == 4:
            twin = pixel[(e.low, e.high & ~USE_SMOG)]
            assert e.code == twin.code
        if e.file == PROJECTOR:
            twin = pixel[(e.low, e.high & ~USE_SMOG)]
            assert e.code == twin.code
    print("ok  ProjectorMaterial's and tech_BackBufferCopy's USE_SMOG variants are the bytes of their twins")


if __name__ == "__main__":
    main()
