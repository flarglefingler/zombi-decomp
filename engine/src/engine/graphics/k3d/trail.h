#pragma once

#include <array>
#include <memory>
#include <vector>

#include "big/archive.h"
#include "k3d/visibility.h"
#include "obj/modifier.h"

namespace k3d {

// K3D_Trail XMen (TRG type 4, component 39): 0x818F60 / 0x5435A0.
// The game's bullet trail has one bone and a 32-entry position history.
struct TrailDef {
    u32 materialKey = 0;
    u32 flags = 0;
    u32 drawMask = 0;
    u8 zList = 3;
    f32 interval = 0.05f;
    u32 history = 32;
    u32 mode = 3;
    f32 width = 0.08f;
    u32 color = 0xFFFFFFFF;
    f32 uvScale = 1;
};

TrailDef parseTrail(const res::Resource& resource);

struct TrailItem;
class TrailModifier final : public obj::Modifier {
public:
    TrailModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const TrailDef> def);
    static std::unique_ptr<TrailModifier> load(const big::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<obj::Modifier> copy() const override;
    void enterWorld() override;
    void stateChange(u32 flags) override;
    void zd_RenderChanged(bool) override { stateChange(1); }
    void zd_RenderUpdate(f32 dt) override;
    bool registered() const { return registered_; }
    TrailItem item() const;
    const TrailDef& def() const { return *def_; }
    // Ordered from oldest to newest. Repeated positions are retained: the XMen ring fills on
    // creation (0x543F40), and the renderer suppresses its zero-area segments.
    const std::vector<core::Vec3>& points() const { return points_; }
    const std::vector<f32>& alpha() const { return alpha_; }
    const SectorList& sectors() const { return sectors_; }

private:
    std::shared_ptr<const TrailDef> def_;
    std::vector<core::Vec3> points_;
    std::vector<f32> alpha_;
    SectorList sectors_;
    f32 clock_ = 0;
    bool registered_ = false;
};

struct TrailItem { const TrailModifier* trail = nullptr; };

}  // namespace k3d
