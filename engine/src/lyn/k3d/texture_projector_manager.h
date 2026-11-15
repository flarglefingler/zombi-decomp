#pragma once

#include <map>
#include <memory>
#include <vector>

#include "abi/texture_projector.h"
#include "k3d/texture_projector.h"
#include "k3d/visibility.h"

// K3D_TextureProjectorManager (0x5233F0; instance 0xD30588), the engine's side of the interface the
// gamecode gets as "Interface" (abi/texture_projector.h): the projectors by id (a map, 0x523450 /
// 0x523650), each registered in the sectors its box touches when it's made (0x523970); there's no
// cap and no budget (docs/gameplay/gore.md 6.3). The renderer draws them after the CrackDirt
// decals (Renderer::setTextureProjectors). [I] The commands go through the render queue in the exe
// (0x477AF0, run at the next render's start, before the views, so in the frame that made them);
// here they run at once (docs/deviations.md T43).
namespace k3d {

class TextureProjectorManager final : public K3D_TextureProjectorManager {
public:
    // The loaded sectors, which the projectors are registered in (null or empty: sector 0)
    void setSectors(const SectorSystem* sectors) { sectors_ = sectors; }

    // The render's clock, the projectors' creation time (+0xFC, the render's +0x33C)
    void setClock(f32 seconds) { clock_ = seconds; }

    i32 zd_Create(const zd_TextureProjectorDesc* desc) override;
    void zd_Release(i32 id, i32 now) override;
    void zd_Update(i32 id, const zd_TextureProjectorDesc* desc) override;
    i32 zd_CountGet() override { return i32(projectors_.size()); }
    void zd_SizeSet(i32 id, const f32* size) override;
    void zd_MatrixSet(i32 id, const core::Mat4* matrix) override;
    void zd_FarSet(i32 id, f32 farPlane) override;
    void zd_AlphaSet(i32 id, f32 alpha) override;

    // The projectors in id order, for the renderer. [I] The view collects them sector by sector
    // (0x4A93C0), in the order its traversal reaches them.
    std::vector<TextureProjector> projectors() const;

    // The world's end: every projector gone (the exe has no clear-all: they leak, [I])
    void clear() { projectors_.clear(); }

private:
    TextureProjector* find(i32 id);  // 0x523710
    void place(TextureProjector& p) const;  // 0x523970's sector query and registration

    std::map<i32, TextureProjector> projectors_;
    i32 next_ = 0;  // 0xD9505C
    const SectorSystem* sectors_ = nullptr;
    f32 clock_ = 0;
};

}  // namespace k3d
