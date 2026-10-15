#pragma once

#include "k3d/render_params_manager.h"
#include "obj/modifier.h"
#include "wor/world.h"

// RDP (vtable 0xCA3878, constructor 0x746EE0, load callback 0x7ABCA0): a render-parameter block
// (.rdp, component class 0x28; docs/formats/postprocess.md). A world's own one (its .mdf list: the
// world code sets its flag 0x40) is a global source of render settings while applied: each frame
// the prepare pass registers it with K3D's render parameters (0x6A2270 -> vt+0x3C). Scripts and the
// gamecode switch it with MDF_ControlApplySet (WOR_MDFGetByID(0x28, id): the fades' FadeBlack and
// FadeWhite, the cinematics' borders, the scopes) and set its fade times with MDF_Setf. [I] Only the
// worlds' own blocks are modifiers here; the objects' volumes stay the scene's, applied at load
// (deviations.md T165).
namespace rdp {

class Modifier final : public obj::Modifier {
public:
    static constexpr u32 kType = 0x28;
    // The block of file `fileKey` in world `worldKey`, its header's flags (bit 0: applied at load,
    // 0x63EBC0; 0x10000: a copy of the settings kept, which the reinit restores), registering with
    // `manager`
    Modifier(u32 fileKey, u32 worldKey, u32 headerFlags, const wor::RenderSettings& settings,
             k3d::RenderParamsManager* manager);
    ~Modifier() override;

    // vt+0x3C (0x747380): a world's block joins the frame's sources (+0x4A78) while applied
    void prepare() override;
    // vt+0x80 (0x7AA910): params 0x67 and 0x68 the fade-in and fade-out (+8, +0xC). [I] Its other
    // parameters (the colours, the fog, the post's values) aren't mirrored: the renderer keeps the
    // file's (deviations.md T165)
    void zd_Setf(u64 key, f32 value) override;
    // vt+0x1C (0x7475B0) at the world's reinit: the copy of the settings back (flag 0x10000), then
    // the header's flags again (0x63EBC0: applied from bit 0)
    void zd_Reinit() override;

    const k3d::RenderParamsManager::Block& block() const { return block_; }

private:
    u32 headerFlags_ = 0;
    k3d::RenderParamsManager::Block block_;
    f32 fileFadeIn_ = 0, fileFadeOut_ = 0;  // +0x30's copy (flag 0x10000)
    k3d::RenderParamsManager* manager_ = nullptr;
};

}  // namespace rdp
