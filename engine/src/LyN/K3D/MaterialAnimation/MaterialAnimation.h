#pragma once

#include <memory>
#include <vector>
#include <functional>
#include <optional>

#include "Gear/Types.h"
#include "K3D/Curve.h"
#include "K3D/Material.h"
#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"

// MaterialAnimation (header): the material animation instances the gamecode drives with the MATANIM_* natives.
//   MatAnimLayer      one layer of an instance: the copy of a .mta layer with its own flags and run-time values
//                     (SplashRabbids' clock and curves, a Projector layer's projections, a SkyMat's colours).
//   MatAnimDraw       an instance as the renderer draws it (the layers' state, copied out).
//   MatAnimInstance   a render instance's own copy of the layers of one .mat entry (and of its libraries).
//   MatAnimCommands   the render command list: the sets are posted to it and run at the next render's start.
// Was: material_anim_layer.h / material_anim_layer.cpp (MatAnimLayer) +
// material_anim.h / material_anim.cpp (MatAnimDraw, MatAnimInstance) +
// material_anim_commands.h / material_anim_commands.cpp (MatAnimCommands).
// Specified in docs/formats/material.md (Material animation instances) and docs/gameplay/gore.md 7.

namespace LyN::K3D {

class Assets;
class MatAnimCommands;
class MatAnimInstance;

// A layer of a material animation instance (K3D/MaterialAnimation/MaterialAnimation.h): the copy its class makes of a .mta's
// layer (vt+0x4C; SplashRabbids 0x5031F0: a new object of the class, then 0x501420 -> 0x4ED7E0, a
// memcpy of the source's bytes), so its header flags (+0x08: bit 0 inactive), its group (+0x14) and
// its class's run-time values are its own from then on. The class data stays the source's (the parsed
// .mta's k3d::MaterialLayer, shared); what the MATANIM calls and the class's per-frame update change is
// kept here. Of the classes, SplashRabbids' parameters and update are mirrored (0x501310, 0x500CA0,
// 0x503580) and Projector's projections (K3D/MaterialAnimation/MaterialAnimationProjector.h: its AddProjDesc, update and
// GetInt 0xB0101); a layer of another class answers as the base class does (K3D_material, vtable
// 0xC6D048: GetFloat -1 0x4ED740, GetInt -1 0x4ED770, SetFloat and SetInt "changed" 0x5F7880,
// AddProjDesc -1 0x4ED7D0).
// docs/formats/material.md, Material animation instances.
class MatAnimLayer {
public:
    static constexpr u32 kInactiveFlag = 1;  // +0x08 bit 0: the layer is inactive
    static constexpr int kCurveCount = 4;    // f4_Curves: threshold, opacity, U and V translation

    // The source: layer `index` of the .mta `mtaKey`; its curves (+0xF4, +0xFC, +0x104, +0x10C) are
    // the material's, from `curves` (null where there's none).
    MatAnimLayer(std::shared_ptr<const Material> mta, u32 mtaKey, u16 index,
                 const std::shared_ptr<const Curve> curves[kCurveCount]);

    u32 mtaKey() const { return mtaKey_; }
    u16 index() const { return index_; }
    const MaterialLayer& source() const { return mta_->layers[index_]; }
    bool splash() const { return splash_; }

    // +0x08, copied with the layer: bit 0 inactive (the draw loop skips it, 0x4D3DE0); SetInt
    // 0x10000001 changes it (0x499850)
    u32 flags = 0;
    bool active() const { return (flags & kInactiveFlag) == 0; }
    u32 group() const { return source().groupId; }  // +0x14: MATANIM_CustomBitsGetInst's answer

    // The class's parameters: vt+0x68 GetFloat, vt+0x6C SetFloat, vt+0x78 GetInt, vt+0x7C SetInt.
    // A set returns whether the layer changed (the caller's vt+0x44 then sets it up again, which
    // nothing here needs).
    f32 getFloat(u32 param) const;
    bool setFloat(u32 param, f32 value);
    bool setFloat4(u32 param, const f32 value[4]);
    i32 getInt(u32 param) const;
    bool setInt(u32 param, i32 value);

    // vt+0x8C: a projection (Projector 0x4FD980, its slot; the others -1, 0x4ED7D0). `renderInstance`:
    // the instance's +0x10
    i32 addProjDesc(const TextureProjectorDesc& desc, i32 rank, bool attach, const VisualModifier* renderInstance);

    // vt+0x1C, once a frame (SplashRabbids 0x503580: its +0x5C holds the frame it last ran): the
    // material clock and f4_Curves, with the frame's dt (TIME's, DAT_00D93A64); Projector's 0x4FE8D0:
    // its projections followed into the world through the render instance
    void update(f32 dt, const VisualModifier* renderInstance);

    // A Projector layer's projections (null for another class)
    const MatAnimProjector* projector() const { return projector_.get(); }

    // What the renderer draws the layer with (SplashRabbids): f4_Curves as the last update left them
    // (threshold, opacity, U and V translation) and slot 0's colour alpha (+0x7C, param 0x10006)
    const f32* curves() const { return curvesNow_; }
    f32 colorAlpha() const { return colorAlpha_; }

    // PostProcessMask's +0x180 (its constructor's 1; SetInt 0x1000001, 0x4F3B90): without it the layer's pass mask loses 0x80000
    bool maskEnabled() const { return maskEnabled_; }
    f32 clock() const { return clock_; }
    const std::optional<MaterialLayer::Sky>& sky() const { return sky_; }

private:
    f32 curveAt(int curveIndex) const;  // 0x500BA0 / 0x500BE0 / 0x500C20 / 0x500C60

    std::shared_ptr<const Material> mta_;
    u32 mtaKey_ = 0;
    u16 index_ = 0;
    bool splash_ = false;

    // SplashRabbids' run-time values
    f32 clock_ = 0;  // +0x50: the material clock. [I] The copy takes the source's, which
                     // a library layer (inactive) never runs: 0 (docs/deviations.md)
    f32 values_[kCurveCount] = {};  // +0xF8, +0x100, +0x108, +0x110: threshold, opacity, U and V speeds
    f32 colorAlpha_ = 1;  // +0x7C: slot 0's colour alpha (BasicRabbids' +0x78, VertexLitTransparency's +0x1C0)
    bool maskEnabled_ = true;  // +0x180 of a PostProcessMask layer
    bool basic_ = false;  // a BasicRabbids layer: colorAlpha_ is its +0x78 (parameter 0x10006)
    bool vertexLit_ = false;  // a VertexLitTransparency layer: colorAlpha_ is its +0x1C0
    std::shared_ptr<const Curve> curves_[kCurveCount];  // +0xF4, +0xFC, +0x104, +0x10C
    f32 curvesNow_[kCurveCount] = {};  // f4_Curves (0x503580's locals, into VS_MatConst)

    // Projector's run-time part (+0x90..+0x3DC); the copy starts with the source's, which has none
    std::unique_ptr<MatAnimProjector> projector_;
    std::optional<MaterialLayer::Sky> sky_;
};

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
        f32 curves[MatAnimLayer::kCurveCount] = {};  // f4_Curves
        f32 colorAlpha = 1;  // f4_Color.w
        std::optional<MaterialLayer::Sky> sky;  // the SkyMat instance's mutable copy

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
                                                   MatAnimCommands* commands, u32 specifiedMaterial = 0);

    u16 count() const { return u16(layers_.size()); }  // +0x2
    MatAnimLayer& layer(u16 level) { return layers_[level]; }
    const MatAnimLayer& layer(u16 level) const { return layers_[level]; }
    MatAnimCommands* commands() const { return commands_; }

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
    void addProjDesc(i32 level, const TextureProjectorDesc& desc, i32 rank, bool attach);

    // 0x499E80: every layer's update (vt+0x1C)
    void update(f32 dt);

    // +0x10: the render instance it was made for (0x4D0B30), which a Projector layer's projections
    // follow
    void renderInstanceSet(const VisualModifier* renderInstance) { renderInstance_ = renderInstance; }

    MatAnimDraw draw(u32 sub) const;

    // draw() into `out`, whatever it held (its layers' storage reused)
    void drawInto(u32 sub, MatAnimDraw& out) const;

private:
    std::vector<MatAnimLayer> layers_;
    u32 mtaKey_ = 0;  // +0xC: the .mta it copies
    const VisualModifier* renderInstance_ = nullptr;  // +0x10
    MatAnimCommands* commands_ = nullptr;
};

// MATANIM_CustomBitsGet's walk (0x4D2610): the group (+0x14) of level `level` of the instance that
// entry `sub` of the .mat would make, read from the .mta and its libraries without making one (the
// levels past the .mta's own run on through each library's .mta files, in the instance's order); 0 when
// there's none.
i32 matAnimCustomBits(const std::vector<u32>& mat, u32 sub, i64 level, Assets& assets);

// The render command list (DAT_00D93CB0) as the material animations use it: the MATANIM natives post
// their messages to [0xD304BC] (the object at 0xD945E8, vtable 0xC6CEF0) through 0x477AF0 -> 0xB60BA0,
// and the render runs them in order at its next start (0xB60CF0 -> vt+4, 0x4EB250 by command), before
// it collects the views, so in the frame that posted them (as the texture projectors' commands,
// docs/gameplay/gore.md 6.3): 1 an instance registered with its render instance (0x4D1180),
// 4 SetFloat (0x4EAF10), 7 SetInt (0x4EAF40), 12 MATANIM_AddProjDesc (0x4EAF80). A get reads the
// instance at once, so a set and a get in the same frame read the value from before the set.
// docs/formats/material.md, Material animation instances. (The exe's other commands, 0 a material made
// again, 2, 3, 5, 6, 10 and 13, aren't mirrored.)
class MatAnimCommands {
public:
    // A message for the next render's start; `target` is the render instance it names, so a render
    // instance that goes before then takes its messages with it (forget)
    void post(const void* target, std::function<void()> command) {
        Message message;
        message.target = target;
        message.command = std::move(command);
        pending_.push_back(std::move(message));
    }

    // The sets the scripts and the AI make every frame (4 SetFloat, 7 SetInt, and SetFloat4), as messages of their own
    // that hold the instance and the values (a std::function would allocate for each); `instance` is the target.
    void postSetFloat(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, f32 value);
    void postSetFloat4(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, const f32 value[4]);
    void postSetInt(std::shared_ptr<MatAnimInstance> instance, u32 level, u32 param, i32 value);

    // A message to a function with three words, for the generators' (the shape sprite generator's rate and switch)
    using WordsFunction = void (*)(void* context, u32 a, u32 b, u32 c);
    void postWords(const void* target, WordsFunction function, void* context, u32 firstWord, u32 secondWord,
                   u32 thirdWord);

    // 0xB60CF0: every message, in the order they were posted
    void run();
    void forget(const void* target);
    bool empty() const { return pending_.empty(); }

private:
    struct Message {
        enum class Kind : u8 { Call, SetFloat, SetFloat4, SetInt, Words };
        const void* target = nullptr;
        Kind kind = Kind::Call;
        std::function<void()> command;  // Call
        std::shared_ptr<MatAnimInstance> instance;  // the sets: kept until the message has run
        u32 level = 0;
        u32 param = 0;
        f32 floats[4] = {};
        i32 integer = 0;
        WordsFunction function = nullptr;  // Words: function(context, level, param, integer as words)
        void* context = nullptr;
    };

    std::vector<Message> pending_;
    std::vector<Message> spare_;  // run()'s list, emptied: its storage is the next frame's pending_
};

}  // namespace LyN::K3D
