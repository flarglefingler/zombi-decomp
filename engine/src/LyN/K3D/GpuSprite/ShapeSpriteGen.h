#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Material.h"
#include "Resource/ResourceContainer.h"
#include "BigFile/Archive.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "Objects/ObjectModifier.h"

// The shape sprite generator, the rain's surface splashes: the .ssg file's data, the generator that spawns sprites
// from it, and the modifier that puts the generator on an object. In this order:
//   ShapeSpriteGenFile      the parsed .ssg: subsystems (rate, reach, colour...), the shape's parts and triangles
//   ShapeSpriteGen          the K3D_ShapeSpriteGen visual: each render update it spawns GPU sprites near the cameras
//   ShapeSpriteGenModifier  the class-0x56 modifier: makes the generator, posts its commands, joins the update list
// Was: shape_sprite_gen.h / shape_sprite_gen.cpp, shape_sprite_gen_file.h / shape_sprite_gen_file.cpp,
// shape_sprite_gen_modifier.h / shape_sprite_gen_modifier.cpp (each part keeps its comments, addresses and markers).
// Specified in docs/formats/gpu_sprite.md and docs/gameplay/weather.md.

namespace LyN::K3D {

class Assets;
class SpritePackManager;

// The .ssg file (tag SSG, resource version 1): a K3D_ShapeSpriteGen, "Shape Sprite Generator",
// the visual engine type 0x56 (ViD_ENGTYPE_ShapeSpriteGen, registered at 0x6CC13F). A set of
// subsystems that spawn GPU sprites on a shape's triangles around the cameras: the rain's surface
// splashes. Format notes: docs/formats/gpu_sprite.md.
struct ShapeSpriteGenFile {
    // A subsystem (0x74 bytes, defaults 0xC150B0, read by 0xC15F50; its fields by their offsets)
    struct Subsystem {
        // The flags' bits (+0)
        static constexpr u32 kFlagRandomFlipX = 1;                                       // a random X flip
        static constexpr u32 kFlagRandomFlipY = 2;                                       // a random Y flip
        static constexpr u32 kFlagRandomRotation = kFlagRandomFlipX | kFlagRandomFlipY;  // either: a random rotation
        static constexpr u32 kFlagRandomPhase = 4;                                       // a random animation phase
        static constexpr u32 kFlagOnAtReset = 8;  // on at the reset (0xC152E0)
        static constexpr u32 kFlagOn = 0x10;  // on (runtime)

        // The defaults of 0xC150B0
        static constexpr u32 kDefaultFlags = 0x18;  // +0: on, and on at the reset
        static constexpr f32 kDefaultRadius = 10;  // +0x10
        static constexpr f32 kDefaultFade = 0.1f;  // +0x1C
        static constexpr u32 kDefaultColor = 0xFFFFFFFF;  // +0x6C: opaque white

        // +0: 1 a random X flip, 2 a random Y flip (either: a random rotation), 4 a random
        // animation phase, 8 on at the reset (0xC152E0), 0x10 on (runtime); below version 6 the
        // loader adds 8
        u32 flags = kDefaultFlags;
        u8 materialIndex = 0;  // +4: the entry of the material list whose first layer it draws
        f32 rate = 1;  // +8: sprites per square metre per second (MDF_Getf 5)
        f32 radius = kDefaultRadius;  // +0x10: the reach around the point ahead of each camera
        f32 innerRadius = 0;  // +0x14 (version 5): none within this of a camera (0: no test)
        f32 ahead = 0;  // +0x18 (version 3): how far ahead of each camera that point is
        f32 fade = kDefaultFade;  // +0x1C (version 3): the far fade's share of ahead + radius

        // (version 2) m_positionOffsetMin / Max, m_initSpeedMin / Max: world space
        Gear::Vec3 positionOffsetMin;  // +0x20
        Gear::Vec3 positionOffsetMax;  // +0x2C
        Gear::Vec3 initSpeedMin;  // +0x38
        Gear::Vec3 initSpeedMax;  // +0x44
        f32 scaleMin[2] = {1, 1};  // +0x50: m_scaleMin
        f32 scaleMax[2] = {1, 1};  // +0x58: m_scaleMax
        f32 lifeMin = 1;  // +0x60: times the material's lifetime
        f32 lifeMax = 1;  // +0x64: times the material's lifetime
        u32 color = kDefaultColor;  // +0x6C: D3DCOLOR (A in the top byte)
        u32 id = 0;  // +0x70 (version 7): what MDF_Geti 4 answers
    };

    // A triangle of the shape (0x2C bytes, 0xC15A50): its corners, its area and the areas of the
    // part's triangles before it
    struct Triangle {
        Gear::Vec3 a, b, c;
        f32 area = 0;
        f32 start = 0;
    };

    // A part (0x34 bytes, 0xC15830 / 0xC15A50): its triangles, their total area and its box
    struct Part {
        static constexpr f32 kBoxLimit = 1e7f;  // the empty box's corners start at plus and minus this

        std::vector<Triangle> triangles;
        f32 area = 0;  // +0xC
        Gear::Vec3 min{kBoxLimit, kBoxLimit, kBoxLimit}, max{-kBoxLimit, -kBoxLimit, -kBoxLimit};  // +0x1C, +0x28
    };

    u32 version = 0;  // the class data's (0xC15DF0); the shipped files are 7
    u32 materialListKey = 0;  // +0x14: the .mat (zd_MAT_LoadCallback)
    std::vector<Subsystem> subsystems;  // +0x30, count +0x34 (one below version 4)

    // The shape (+0x2C, version 1): read when the version isn't 0
    u32 shapeKey = 0;  // the .geo it was made from (flag 0x10000000: never loaded)
    std::vector<Part> parts;
    Gear::Vec3 min, max;  // the shape's box (+0x18, +0x24)
};

// 0xC15DF0 after the modifier header (0x6ECC80) and the visual item's 14-byte block. Throws
// core::LoadError.
ShapeSpriteGenFile parseShapeSpriteGen(const LyN::Resource::Resource& resource);

// K3D_ShapeSpriteGen (0xC15020, vtable 0xD1FFF8, 0x3C bytes): the class-86 modifier's visual
// (K3D/GpuSprite/ShapeSpriteGen.h). Every render update (0xC16A30) each subsystem
// that's on spawns sprites on the shape's triangles near a point ahead of each camera, at its rate
// per square metre per second, and hands them to the packs of its GPUSprite material.
// docs/formats/gpu_sprite.md.
class ShapeSpriteGen {
public:
    // A camera as the generator takes it: a render view's matrix (+0x88, 0x477FC0), whose third
    // row is the camera's sight and whose fourth its eye
    struct View {
        Gear::Vec3 eye, sight;
    };

    // A subsystem's run-time state (the file's 0x74-byte record)
    struct State {
        u32 flags = 0;  // +0: the file's, 0x10 on
        f32 rate = 0;  // +0xC: the current rate (the file's +8 at the reset, 0xC152E0)
        i32 spawnedPerSecond = 0;  // +0x68: the last update's spawns over its dt
        u8 materialIndex = 0;  // +4 (command 1)
    };

    ShapeSpriteGen(std::shared_ptr<const ShapeSpriteGenFile> file, Assets& assets);

    // vt+0xC (0xC152E0): every subsystem's rate back to its file's and on as its flag 8 says
    void reset();

    // vt+4 (0xC16270), the render command list's message 0x100C01 (K3D/MaterialAnimation/
    // MaterialAnimation.h) with (index << 24) | parameter: 0x1A sets flag 0x10 (on), 3 the
    // rate, 5 the rate as a factor of the file's (the others, the editor's, aren't mirrored)
    void command(u32 parameter, u32 index, u32 bits);

    // MDF_Geti / MDF_Getf through the modifier (0x834ED0, 0x834E60) read these at once
    u32 subsystemCount() const { return u32(states_.size()); }  // +0x34
    bool on(u32 index) const;  // 0xC15700: flag 0x10
    f32 rate(u32 index) const;  // 0xC157D0: +0xC
    f32 baseRate(u32 index) const;  // 0xC157F0: +8
    u32 id(u32 index) const;  // 0xC15810: +0x70
    const std::vector<State>& states() const { return states_; }
    const ShapeSpriteGenFile& file() const { return *file_; }

    // vt+0x5C (0xC16A30), from the render's update list (0x48D630) with the item's world matrix
    // (+0x20), its viewport mask (+0x1C), the frame's views and the render's dt (clamped to 0.05)
    void update(const Gear::Mat4& world, u32 viewportMask, const std::vector<View>& views, f32 dt,
                SpritePackManager& packs);

private:
    // 0xC15740: subsystem `index`'s material, the first layer of its .mat entry if it's a GPUSprite
    const MaterialLayer* material(u32 index, u32* mtaKey) const;

    std::shared_ptr<const ShapeSpriteGenFile> file_;
    Assets& assets_;
    std::vector<State> states_;
};

// The shape sprite generator's modifier (component class 0x56, .ssg; vtable 0xCA6AF0, 0x30 bytes,
// made by 0x76FD80): its visual item (+0x2C, 0x4D0790) holds the K3D_ShapeSpriteGen
// (K3D/GpuSprite/ShapeSpriteGen.h). The weather's list-5 objects carry six (gameplay/weather.md,
// 0x102BAF10 sets their subsystems). docs/formats/gpu_sprite.md.
class ShapeSpriteGenModifier final : public LyN::Objects::Modifier {
public:
    static constexpr u32 kComponent = 0x56;

    // The modifier header's flag bits (mu32_Flags) that init reads (0x76FE90)
    static constexpr u32 kHeaderApply = 1;  // bit 0: applied (+0xC bit 2)
    static constexpr u32 kHeaderRender = 4;  // bit 2: rendered (+0xC bit 8)

    ShapeSpriteGenModifier(u32 fileKey, u32 objectKey, u32 headerFlags, std::shared_ptr<const ShapeSpriteGenFile> file);

    // Its messages still in the render command list go with it
    ~ShapeSpriteGenModifier() override;

    // Reads the .ssg (its loader 0xC15DF0). Throws core::LoadError.
    static std::unique_ptr<ShapeSpriteGenModifier> load(const LyN::BigFile::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // vt+0x1C (0x76FE90): the header's apply and render bits (0x63EBC0), the visual item made
    // (0x76FFB0) and, when its object applies (+0x14 & 0x400) and it's applied (+0xC & 2), put
    // in the render's update list (0x48D6C0 on DAT_00D940E0) for good: the class has no apply
    // change of its own (vt+0x9C, 0xBC68D0, does nothing); then the generator's reset (vt+0xC)
    void init() override;

    // The render's update list (0x48D630: each item's visual's vt+0x5C with the render's dt): the
    // generator's update at its object's matrix (the item's +0x20, 0x63F550 flag 2) for the views
    // (0x477FC0, below)
    void renderUpdate(f32 dt) override;

    // MDF_Seti (vt+0x7C, 0x835000): parameter 2 posts message 0x1A (on or off) to the render
    // command list (0xC16680 -> 0x477AF0); the others nothing
    void seti(u64 key, i64 value) override;

    // MDF_Setf (vt+0x80, 0x834F70): parameter 1 posts message 3 (the rate, 0xC166D0), 6 message 5
    // (a factor of the file's rate, 0xC16730)
    void setf(u64 key, f32 value) override;

    // MDF_Geti (vt+0x88, 0x834ED0): 2 whether the subsystem is on, 3 how many subsystems, 4 its ID
    i64 geti(u64 key) const override;

    // MDF_Getf (vt+0x8C, 0x834E60): 1 its rate, 5 its file's rate
    f32 getf(u64 key) const override;

    // In the render's update list (the tools' probes)
    bool registered() const { return registered_; }
    const ShapeSpriteGen* generator() const { return generator_.get(); }

private:
    // 0x76FFB0 / 0x770060: the visual item and its generator, made when first needed (MDF_Geti's
    // reads make it too)
    ShapeSpriteGen* generatorMake() const;
    void post(u32 parameter, u32 index, u32 bits);

    u32 headerFlags_ = 0;
    std::shared_ptr<const ShapeSpriteGenFile> file_;
    mutable std::unique_ptr<ShapeSpriteGen> generator_;
    MatAnimCommands* commands_ = nullptr;  // the render command list it posted to
    bool registered_ = false;
};

// The views the render collected this frame, as 0x477FC0 hands them to the generators: the
// viewports' (0x63BD40 -> 0x63C260 for each of the four without flag 0x80) whose render view
// isn't drawn to a texture (view flags 0xC1 clear: viewport flags 0x1800 clear), each with its
// matrix as CAM_ViewMatrixSet took it (0x4766D0 copies the viewport's +0x30, 0x4B5B40's rows
// X, -Z, Y, T: the third the sight, the fourth the eye)
std::vector<ShapeSpriteGen::View> generatorViews();

}  // namespace LyN::K3D
