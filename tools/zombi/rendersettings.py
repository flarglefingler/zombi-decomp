"""World render settings (0x48A200): the block after the four editor views in a .wor, and
the whole of an .rdp (render-parameter volume) after its modifier header.

Parsed as far as the post-process object (0x4D4180). Field names are the engine object
offsets; the ones the renderer uses have names. Mirrors engine/src/engine/world/wor/world.cpp.
"""

import struct

from .resource import Reader


class Walker(Reader):
    def __init__(self, data, pos=0):
        super().__init__(data)
        self.pos = pos
        self.ref_slots = []   # byte offsets where the loader reads a reference

    def ref(self):
        self.ref_slots.append(self.pos)
        return self.u32()


def read_settings(r):
    s = {}
    v = s["version"] = r.u32()
    if v < 0x13:
        raise ValueError(f"render settings version {v} not supported")
    s["byte0"], s["priority"] = r.u8(), r.u8()          # +0, +1: priority of the parameter groups
    s["layer"] = r.u8() if v > 0x11 else 0                # +4: the stacking layer of a volume (0x6ACED0)
    s["viewports"], s["byte3"] = r.u8(), r.u8()           # +2: viewport mask, +3
    s["color9c"], s["ambient"], s["colora4"] = r.u32(), r.u32(), r.u32()
    if v > 0x10:
        r.skip(1)
    s["light_factor"], s["env_intensity"], s["rim_color"] = r.f32(), r.f32(), r.u32()
    if v > 0x14:
        r.skip(16)
    r.u32()                                               # 0x489B10 (AO, group 0x8)
    s["ao_enabled"], s["ao_contrast"], s["ao_reserved"] = r.u32(), r.f32(), r.u32()
    cv = r.u32()                                          # 0x489DE0: the camera block (+0xD4..+0xF8, group 0x10)
    s["camera_far"] = r.f32()                             # +0xD4: clip planes (0x4B5FB0 -> 0x4A0910)
    if cv > 2: s["camera_near"] = r.f32()                 # +0xD8
    if cv > 3: s["camera_dc"] = r.f32()                   # +0xDC -> camera +0x120 (0x4A0C50)
    s["camera_e0"], s["object_distance"] = r.f32(), r.f32()  # +0xE0, +0xE4 -> view +0x358 (0x476EC0)
    s["camera_e8"], s["camera_e9"] = r.u8(), r.u8()       # +0xE8, +0xE9
    r.skip(2)
    s["camera_ec"], s["camera_f0"] = r.f32(), r.f32()     # +0xEC, +0xF0
    if cv >= 2: s["camera_f4"], s["camera_f8"] = r.f32(), r.f32()  # +0xF4, +0xF8
    fv = r.u32()                                          # 0x47A650: fog and smog (+0xFC, group 0x4)
    s["fog_flags"], s["fog_color"] = r.u32(), r.u32()     # 1 fog, 0x20 smog; bytes R, G, B, A
    if fv < 4: r.skip(8)
    s["fog_density"] = r.f32()                            # +0x108: (1 - k/10000)^metres
    if fv < 4: r.skip(4)
    s["fog_max"] = r.f32()                                # +0x10C
    if fv < 4: r.skip(0x20)
    if fv > 1:
        if fv < 4: r.skip(8)
        r.u32()                                           # an old texture reference, dropped
    if fv >= 3: s["fog_color2"], s["smog_density"] = r.u32(), r.f32()  # +0x104, +0x110
    if fv > 4: s["smog_texture"] = r.ref()                # +0x120
    if fv > 5: s["smog_tex_scale"] = r.floats(2)          # +0x118, +0x11C
    if fv > 6: s["smog_power"] = r.f32()                  # +0x114
    hv = r.u32()                                          # 0x47A920 (HDR)
    r.skip(24 + (12 if hv > 5 else 0) + 4 + 48 + 28)
    s["luminance_control"] = r.floats(4)
    av = r.u32()                                          # 0x489BF0: anti-aliasing (+0x1DC..)
    s["aa_enabled"], s["aa_flags"] = r.u32(), r.u32()
    if av > 1:
        s["aa_weights"] = r.floats(3)
        s["aa_threshold"], s["aa_z_weight"], s["aa_step"] = r.f32(), r.f32(), r.f32()
    bv = r.u32(); r.u32()                                 # 0x48A040
    if bv < 2: r.skip(8)
    else: r.u32()
    if bv > 2: r.skip(8)
    if v >= 4:
        s["post"] = read_post(r)
    # 0x48A200 continues: the parameter groups this block overrides, and its fade times.
    s["groups"] = r.u32() if v >= 6 else 0x3FFFFFFF        # +0x10
    if v < 0x10:
        g = s["groups"]
        s["groups"] = (g >> 1) & 0x7FFF0000 | (g & 0xFFFF)
    if v > 6:
        s["fade_in"], s["fade_out"] = r.f32(), r.f32()     # +8, +0xC
    if v > 0x13:
        s["groups"] &= ~0x2000                            # HDR is never overridden
    return s


def read_post(r):
    """The post-process object (0x4D4180). Reads versions up to 35."""
    p = {}
    v = p["version"] = r.u32()
    r.u32()
    p["flags2f8"] = r.u32() if v >= 5 else 0
    r.skip(8)                                             # +0x4 bloom on, +0x8 (the loader forces both to 1)
    p["luminance_weights"] = r.floats(4)                  # +0x30
    p["bloom_threshold"] = r.floats(4)                    # +0x40: f4_Threshold
    p["bloom_radius"] = r.f32()                           # +0x90 (0x488A80)
    if v >= 9: r.ref()                                    # +0x94: a .crv animating it
    p["bloom_weight"], p["bloom_alpha_weight"] = r.floats(2) if v != 0 else (1.0, 1.0)  # +0x50, +0x54
    if v > 3:
        p["stars"], p["bloom_feedback"], p["god_rays"] = r.u32(), r.u32(), r.u32()  # +0xC, +0x14, +0x10
        p["star_length"], p["star_gain"], p["field68"], p["field6c"] = r.floats(4)  # +0x64, +0x60, +0x68, +0x6C
        p["bloom_aspect"] = r.f32()                                                 # +0x58
    if v > 9:
        p["auto_luminance"] = r.u32()                     # +0x18 (FAKE_HDR_LUM)
        r.skip(16)                                        # +0xA0..+0xAC
    if v > 10: p["bloom_booster_a"] = r.f32()             # +0x5C
    if v > 11:
        r.skip(8)                                         # +0x70, +0x74
        if v > 0x1f: r.skip(4)                            # +0x78
    if v > 0x1a:
        p["field1c"], p["field20"] = r.u32(), r.u32()     # +0x1C, +0x20
        p["fields80"] = r.floats(4)                       # +0x80..+0x8C
    if v > 1:
        p["dof"] = r.u32() & 1                            # effects bit 2
        dof = r.floats(8)                                 # +0xF0..+0x10C
        p["dof_near"], p["dof_far"] = dof[1:3], dof[4:6]  # +0xF4, +0xF8; +0x100, +0x104
        p["dof_blur_spread"], p["dof_border"] = dof[6], dof[7]  # +0x108, +0x10C (+0xF0, +0xFC unused on PC)
        if v > 0x22: r.skip(4)                            # +0x110
    if v > 2:
        p["remap_enabled"] = r.u32() & 1
        p["remap_curves"] = [r.ref() for _ in range(4)]    # +0x138: R, G, B, master
    p["saturation"] = r.f32() if v > 5 else 1.0           # +0x124: f4_SaturationParams.a
    if v > 0xE: r.f32()                                   # +0x128
    p["refraction_flags"] = r.u32() if v > 0x19 else 0    # +0x16C: 2 REFRACTION_MASK, 8 half size
    if v > 6:                                             # remanence: +0x190 (alpha weight), +0x194 (blend factor cap, s), +0x1A0
        p["remanence"] = (r.f32(), r.f32(), r.u32())
    p["noise"] = r.f32() if v > 7 else 0.0                # +0x174: f4_NoiseParams = (n/4, -n/8)
    if v > 0xC: r.skip(16)
    if v > 0xD: r.skip(16)
    if v > 0xF: r.skip(28)
    if v > 0x11:
        r.skip(32)
        if v > 0x12:
            r.ref(); r.skip(16)
        if v > 0x13:
            for _ in range(4): r.ref()
            r.u32()
    if v > 0x14: r.skip(32)
    if v == 0x16: r.u32()
    if v > 0x18: r.skip(16)
    if v > 0x1B:
        r.u32()
        p["vignette_strength"] = r.f32()                  # +0x2D8
        p["vignette_texture"] = r.ref()                   # +0x2CC
    if v > 0x1C:
        p["vignette_center"], p["vignette_width"] = r.f32(), r.f32()  # +0x2DC, +0x2E0
    if v > 0x1D:                                          # fullscreen colour
        p["fullscreen_flags"], p["fullscreen_color"] = r.u32(), r.u32()  # +0x2E4, +0x2E8 (bytes R, G, B, A)
        p["fullscreen_mask_default"] = r.f32()            # +0x2EC
    if v >= 0x1F:                                         # bloom depth fog
        p["depth_fog"] = r.u32() & 1                      # +0x24
        p["fog_bloom_range"], p["fog_color_low"], p["fog_color_high"] = r.u32(), r.u32(), r.u32()  # +0xBC, +0xB4, +0xB8
        (p["fog_saturation"], p["bloom_merge_scale"], p["fog_density"],
         p["fog_depth_start"], p["fog_depth_end"]) = r.floats(5)  # +0xC0..+0xD0
        if v > 0x20: p["fog_strength"] = r.f32()          # +0xD4
    if v > 0x21:                                          # 0x488A00, on the sub-object at +0x2F0
        r.u32()
        p["chromatic_aberration"] = r.f32()               # +0x2F4
    return p


def read_rdp(data):
    """An .rdp section 1: modifier header, render settings, then (MDF version > 1) the
    inner and outer boxes, in the object's local space."""
    mdf_version = struct.unpack_from("<H", data, 4)[0]
    r = Walker(data, 18)
    s = read_settings(r)
    if mdf_version > 1:
        s["box_near"] = struct.unpack_from("<3f", data, len(data) - 24)
        s["box_far"] = struct.unpack_from("<3f", data, len(data) - 12)
    s["parsed_to"] = r.pos
    s["ref_slots"] = r.ref_slots
    return s
