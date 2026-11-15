#pragma once

#include <memory>
#include <vector>

#include "k3d/material_anim/material_anim_layer.h"

// Material animation instances (MATANIM_CreateInstanceAnim; docs/formats/material.md, Material
// animation instances): a render instance's own copy of the material of one entry of its .mat (the
// "sub"), which the gamecode drives by layer ("level"). 0x4EB000(mat, sub): the instance (0x499DF0, 0x24
// bytes) takes the .mta's header and a copy of each of its layers (0x499B30, each layer's vt+0x4C),
// then, for each of those layers that names a sub-material (+0x20, a .mat: a "library" such as
// VFX_Zombies_Generic_Shaders.mat), a copy of every layer of every .mta of that library appended
// (0x4EA9F0 with -1), in order. The library's layers are all inactive; their group (+0x14) is the
// "channel" the gamecode switches them on by (docs/gameplay/gore.md 7.1). The render instance draws
// the instance's layers instead of the material's (0x4EAAA0), and its render collection runs their
// update every frame (0x529FF0 -> 0x52A470 -> 0x499E80).
namespace k3d {

class Assets;
class zd_MatAnimCommands;

// An instance as the renderer draws it (a k3d::VisualItem's): its .mat entry and each layer's source
// (the .mta and layer the renderer's material is), whether it's active, and its SplashRabbids values.
struct MatAnimDraw {
    u32 sub = 0;
    struct Layer {
        u32 mtaKey = 0;
        u16 index = 0;
        bool active = false;
        bool splash = false;
        bool maskEnabled = true;  // a PostProcessMask layer's +0x180
        f32 curves[4] = {};    // f4_Curves
        f32 colorAlpha = 1;    // f4_Color.w
        std::optional<MaterialLayer::Sky> sky; // the SkyMat instance's mutable copy

        // A Projector layer's projections as its update left them (null for another class, or
        // without a projection)
        std::shared_ptr<const MatAnimProjectorDraw> projector;
    };

    std::vector<Layer> layers;
};

// (Shared: the gamecode holds it by address, its render instance once it's registered, and the render
// list's messages until they run.)
class MatAnimInstance : public std::enable_shared_from_this<MatAnimInstance> {
public:
    // 0x4EB000(mat, sub), with the .mat's entries: null when the entry is past the last, empty, or its
    // .mta has no layer (0x4EA700). `commands`: the render list its sets go through.
    static std::shared_ptr<MatAnimInstance> create(const std::vector<u32>& mat, u32 sub, Assets& assets,
                                                   zd_MatAnimCommands* commands, u32 specifiedMaterial = 0);

    u16 count() const { return u16(layers_.size()); }  // +0x2
    MatAnimLayer& layer(u16 level) { return layers_[level]; }
    const MatAnimLayer& layer(u16 level) const { return layers_[level]; }
    zd_MatAnimCommands* commands() const { return commands_; }

    // The render list's commands 7 (0x4EAF40 -> 0x499850, SetInt) and 4 (0x4EAF10 -> 0x4997B0,
    // SetFloat): `level` -1 every layer, else its low 16 bits, clamped to the last layer; 0x10000001
    // switches the layer (value 0 inactive, else active), every other parameter goes to the layer's class.
    void setInt(u32 level, u32 param, i32 value);
    void setFloat(u32 level, u32 param, f32 value);
    void setFloat4(u32 level, u32 param, const f32 value[4]);

    // MATANIM_GetInt (0x499D00) and MATANIM_GetFloat (0x499C30), read at once: the level's low 16 bits
    // clamped to the last layer; GetInt's 0x10000001 is the layer's activity, 0x10000002 the layer
    // count; -1 without layers
    i32 getInt(u32 level, u32 param) const;
    f32 getFloat(u32 level, u32 param) const;

    // MATANIM_CustomBitsGetInst (0x4D2710): the layer's group (+0x14), 0 past the last
    i32 customBitsGet(i64 level) const;

    // The render list's command 12 (MATANIM_AddProjDesc, 0x4EAF80 -> 0x499A30): a level from 0 to the
    // last (else nothing), its low 16 bits; the layer's vt+0x8C with the render instance (then its
    // pass mask again, 0x499AA0, and the render instance's vt+0x10: nothing here needs them)
    void addProjDesc(i32 level, const zd_TextureProjectorDesc& desc, i32 rank, bool attach);

    // 0x499E80: every layer's update (vt+0x1C)
    void update(f32 dt);

    // +0x10: the render instance it was made for (0x4D0B30), which a Projector layer's projections
    // follow
    void renderInstanceSet(const VisualModifier* ri) { renderInstance_ = ri; }

    MatAnimDraw draw(u32 sub) const;

    // draw() into `d`, whatever it held (its layers' storage reused)
    void drawInto(u32 sub, MatAnimDraw& d) const;

private:
    std::vector<MatAnimLayer> layers_;
    u32 mtaKey_ = 0;  // +0xC: the .mta it copies
    const VisualModifier* renderInstance_ = nullptr;  // +0x10
    zd_MatAnimCommands* commands_ = nullptr;
};

// MATANIM_CustomBitsGet's walk (0x4D2610): the group (+0x14) of level `level` of the instance that
// entry `sub` of the .mat would make, read from the .mta and its libraries without making one (the
// levels past the .mta's own run on through each library's .mta files, in the instance's order); 0 when
// there's none.
i32 matAnimCustomBits(const std::vector<u32>& mat, u32 sub, i64 level, Assets& assets);

}  // namespace k3d
