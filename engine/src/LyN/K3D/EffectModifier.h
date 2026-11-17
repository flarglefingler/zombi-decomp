#pragma once

#include <array>
#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "K3D/Visibility.h"
#include "Objects/ObjectModifier.h"

// The two effect modifiers that draw lines: the line effect and the bullet trail.
//   LineEffect, EffectModifier   the EFF (.gfx) line effect (component class 0x12): its parsed file (a type-2
//                                line, 0x52F840) and the modifier that keeps the object's copy of it, which the
//                                gamecode sets the colour, the width and the line's vectors of (seti / setf / setv).
//   TrailDef, TrailEdge,         the K3D_Trail XMen (TRG, component class 39): its parsed file, one edge pair of the
//   TrailModifier, TrailItem     ribbon, the modifier with its 32-entry position history, and the item the renderer
//                                draws it by.
// Was: effect_modifier.h / effect_modifier.cpp (the line effect), trail.h / trail.cpp (the trail).
// Docs: docs/formats/world.md (an object's volume: the effect's and the trail's), docs/formats/vfx.md (trails),
// docs/formats/census.md 2 (the trails' headers), docs/engine.md (K3D).

namespace LyN::K3D {

struct TrailItem;

// EFF (.gfx) is component class 0x12. The shipped resources are both type-2
// line effects; the other EXE effect types are kept distinct from this class.
constexpr u32 kComponentEffect = 0x12;

struct LineEffect {
    u32 materialKey = 0;
    u16 type = 0;
    u16 materialId = 0;
    u8 zList = 0;
    u32 flags = 0;
    u16 drawMask = 0;
    std::array<Gear::Vec3, 3> vectors{};  // A, B, Z: 0x52F840
    std::array<Gear::Vec3, 2> basis{};    // 150/151: item +0x38/+0x44 (0x5318A0)
    u32 color = 0;
    f32 width = 0;
    Gear::Vec3 boundMin{};
    Gear::Vec3 boundMax{};
};

LineEffect parseLineEffect(const LyN::Resource::Resource& resource);

// 0x52ECF0: the four corners of a type-2 effect for one camera position.
std::array<Gear::Vec3, 4> lineEffectCorners(const LineEffect& line, Gear::Vec3 camera);

class EffectModifier final : public LyN::Objects::Modifier {
public:
    EffectModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LineEffect> file);
    static std::unique_ptr<EffectModifier> load(const LyN::BigFile::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;
    void seti(u64 key, i64 value) override;
    void setf(u64 key, f32 value) override;
    bool setv(u64 key, const Gear::Vec3& value) override;
    void stateChange(u32 flags) override;
    void renderChanged(bool) override { stateChange(1); }

    // vt+0x4C (0x818E30: +0xF0): the volume object, made by 0xB6EF90 (a point at the origin) and handed the item's
    // box by the render's update (0x4DB480), which follows the object's first placement. [I] Not mirrored: the
    // box a moved effect is placed by later.
    std::optional<ObjectVolume> volume() const override { return volumeObjectAsMade(); }

    const LineEffect& effect() const { return current_; }
    bool registered() const { return registered_; }
    const SectorList& sectors() const { return sectors_; }

private:
    std::shared_ptr<const LineEffect> file_;
    LineEffect current_;
    SectorList sectors_;
    bool registered_ = false;
};

// The modifier header's mu32_Flags bits the trail reads (0x63EBC0)
constexpr u32 kTrailHeaderApplied = 1;   // bit 0: applied from the load
constexpr u32 kTrailHeaderRendered = 4;  // bit 2: rendered

// The trail generator's types (0x761F50)
constexpr u32 kTrailTypeDisabled = 0;  // a disabled generator: no payload, no vertices
constexpr u32 kTrailTypeXMen = 4;      // the XMen generator

// TrailDef's defaults: the game's bullet trail has one bone and a 32-entry position history
constexpr u8 kTrailDefaultZList = 3;            // [I] the draw list
constexpr f32 kTrailDefaultInterval = 0.05f;    // [I] seconds between two advances of the ring
constexpr u32 kTrailDefaultHistory = 32;        // the ring's entries
constexpr u32 kTrailMode = 3;                   // the XMen mode the data uses (0x5431E0 mode 3)
constexpr f32 kTrailDefaultWidth = 0.08f;       // [I] the ribbon's width
constexpr u32 kTrailDefaultColor = 0xFFFFFFFF;  // [I] the packed vertex colour: opaque white

// K3D_Trail XMen (TRG type 4, component 39): 0x818F60 / 0x5435A0.
// The game's bullet trail has one bone and a 32-entry position history.
struct TrailDef {
    // the modifier header's mu32_Flags: bit 0 applied from the load, bit 2 rendered (0x63EBC0)
    u32 headerFlags = kTrailHeaderApplied | kTrailHeaderRendered;

    // 0: disabled generator; 4: XMen (0x761F50)
    u32 type = kTrailTypeXMen;
    u32 materialKey = 0;
    u32 flags = 0;
    u32 drawMask = 0;
    u8 zList = kTrailDefaultZList;
    f32 interval = kTrailDefaultInterval;
    u32 history = kTrailDefaultHistory;
    u32 mode = kTrailMode;
    f32 width = kTrailDefaultWidth;
    u32 color = kTrailDefaultColor;
    f32 fadeSeconds = 1;
    f32 uvScale = 1;
};

TrailDef parseTrail(const LyN::Resource::Resource& resource);

struct TrailEdge {
    Gear::Vec3 first;
    Gear::Vec3 second;
};

class TrailModifier final : public LyN::Objects::Modifier {
public:
    TrailModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const TrailDef> def);
    static std::unique_ptr<TrailModifier> load(const LyN::BigFile::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;
    void enterWorld() override;
    void stateChange(u32 flags) override;
    void renderChanged(bool) override { stateChange(1); }
    void renderUpdate(f32 dt) override;
    void setViewBackward(Gear::Vec3 axis) { viewBackward_ = axis; }
    bool registered() const { return registered_; }
    TrailItem item() const;
    const TrailDef& def() const { return *def_; }

    // Ordered from oldest to newest. Repeated positions and their degenerate quads are retained,
    // as in the XMen ring and buffer builder (0x543F40 / 0x53B300).
    const std::vector<Gear::Vec3>& points() const { return points_; }
    const std::vector<f32>& alpha() const { return alpha_; }

    // 0x53B300: four refined edge pairs per history entry, in oldest-to-newest order.
    std::vector<TrailEdge> smoothedEdges() const;
    const SectorList& sectors() const { return sectors_; }

private:
    std::shared_ptr<const TrailDef> def_;
    std::vector<Gear::Vec3> points_;
    std::vector<TrailEdge> edges_;
    std::vector<f32> alpha_;
    SectorList sectors_;
    f32 clock_ = 0;
    Gear::Vec3 viewBackward_{};
    bool registered_ = false;
};

struct TrailItem {
    const TrailModifier* trail = nullptr;
};

}  // namespace LyN::K3D
