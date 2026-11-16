#pragma once

#include <array>
#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "K3D/Visibility.h"
#include "Objects/modifier.h"

namespace LyN::K3D {

// K3D_Trail XMen (TRG type 4, component 39): 0x818F60 / 0x5435A0.
// The game's bullet trail has one bone and a 32-entry position history.
struct TrailDef {
    u32 headerFlags = 5;  // the modifier header's mu32_Flags: bit 0 applied from the load, bit 2 rendered (0x63EBC0)
    u32 type = 4; // 0: disabled generator; 4: XMen (0x761F50)
    u32 materialKey = 0;
    u32 flags = 0;
    u32 drawMask = 0;
    u8 zList = 3;
    f32 interval = 0.05f;
    u32 history = 32;
    u32 mode = 3;
    f32 width = 0.08f;
    u32 color = 0xFFFFFFFF;
    f32 fadeSeconds = 1;
    f32 uvScale = 1;
};

TrailDef parseTrail(const LyN::Resource::Resource& resource);

struct TrailEdge {
    Gear::Vec3 first, second;
};

struct TrailItem;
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
