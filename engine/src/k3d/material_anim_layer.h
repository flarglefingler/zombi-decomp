#pragma once

#include <memory>

#include "k3d/curve.h"
#include "k3d/material.h"

// A layer of a material animation instance (k3d/material_anim.h): the copy its class makes of a .mta's
// layer (vt+0x4C; SplashRabbids 0x5031F0: a new object of the class, then 0x501420 -> 0x4ED7E0, a
// memcpy of the source's bytes), so its header flags (+0x08: bit 0 inactive), its group (+0x14) and
// its class's run-time values are its own from then on. The class data stays the source's (the parsed
// .mta's k3d::MaterialLayer, shared); what the MATANIM calls and the class's per-frame update change is
// kept here. Of the classes, SplashRabbids' parameters and update are mirrored (0x501310, 0x500CA0,
// 0x503580); a layer of another class answers as the base class does (K3D_material, vtable 0xC6D048:
// GetFloat -1 0x4ED740, GetInt -1 0x4ED770, SetFloat and SetInt "changed" 0x5F7880).
// docs/formats/material.md, Material animation instances.
namespace k3d {

class MatAnimLayer {
public:
    // The source: layer `index` of the .mta `mtaKey`; its curves (+0xF4, +0xFC, +0x104, +0x10C) are
    // the material's, from `curves` (null where there's none).
    MatAnimLayer(std::shared_ptr<const Material> mta, u32 mtaKey, u16 index, const std::shared_ptr<const Curve> curves[4]);

    u32 mtaKey() const { return mtaKey_; }
    u16 index() const { return index_; }
    const MaterialLayer& source() const { return mta_->layers[index_]; }
    bool splash() const { return splash_; }

    // +0x08, copied with the layer: bit 0 inactive (the draw loop skips it, 0x4D3DE0); SetInt
    // 0x10000001 changes it (0x499850)
    u32 flags = 0;
    bool active() const { return (flags & 1) == 0; }
    u32 group() const { return source().groupId; }  // +0x14: MATANIM_CustomBitsGetInst's answer

    // The class's parameters: vt+0x68 GetFloat, vt+0x6C SetFloat, vt+0x78 GetInt, vt+0x7C SetInt.
    // A set returns whether the layer changed (the caller's vt+0x44 then sets it up again, which
    // nothing here needs).
    f32 getFloat(u32 param) const;
    bool setFloat(u32 param, f32 value);
    i32 getInt(u32 param) const;
    bool setInt(u32 param, i32 value);

    // vt+0x1C, once a frame (SplashRabbids 0x503580: its +0x5C holds the frame it last ran): the
    // material clock and f4_Curves, with the frame's dt (TIME's, DAT_00D93A64)
    void update(f32 dt);

    // What the renderer draws the layer with (SplashRabbids): f4_Curves as the last update left them
    // (threshold, opacity, U and V translation) and slot 0's colour alpha (+0x7C, param 0x10006)
    const f32* curves() const { return curvesNow_; }
    f32 colorAlpha() const { return colorAlpha_; }
    f32 clock() const { return clock_; }

private:
    f32 curveAt(int k) const;  // 0x500BA0 / 0x500BE0 / 0x500C20 / 0x500C60

    std::shared_ptr<const Material> mta_;
    u32 mtaKey_ = 0;
    u16 index_ = 0;
    bool splash_ = false;
    // SplashRabbids' run-time values
    f32 clock_ = 0;                // +0x50: the material clock. [I] The copy takes the source's, which
                                   // a library layer (inactive) never runs: 0 (docs/deviations.md)
    f32 values_[4] = {};           // +0xF8, +0x100, +0x108, +0x110: threshold, opacity, U and V speeds
    f32 colorAlpha_ = 1;           // +0x7C: slot 0's colour alpha
    std::shared_ptr<const Curve> curves_[4];  // +0xF4, +0xFC, +0x104, +0x10C
    f32 curvesNow_[4] = {};        // f4_Curves (0x503580's locals, into VS_MatConst)
};

}  // namespace k3d
