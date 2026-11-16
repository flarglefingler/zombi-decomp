#pragma once

#include <array>
#include <memory>

#include "BigFile/Archive.h"
#include "K3D/Visibility.h"
#include "Objects/modifier.h"

// EFF (.gfx) is component class 0x12. The shipped resources are both type-2
// line effects; the other EXE effect types are kept distinct from this class.
namespace LyN::K3D {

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
    Gear::Vec3 boundMin{}, boundMax{};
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

}  // namespace LyN::K3D
