#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "K3D/lensflare.h"
#include "K3D/Visibility.h"
#include "Objects/modifier.h"

// The lens flare modifier (component class 83, .lns; constructor 0x76D1D0, vtable 0xCA6768, made by
// the loader 0x8342A0 -> 0x76D5F0) of a run-time object (World/Objects.h). It holds a render instance
// (+0x2C, 0x4D0790: the visual kind, +0x71 = 0) whose data is the flare (0xC14600, vtable 0xD1FE90,
// K3D_LensFlare), drawn by 0xC14A10 -> 0xC13C60 from the view's lists while the instance is
// registered with the visibility manager. The level's flares are still the scene's
// (k3d::SceneLensFlare); the renderer follows this modifier's state through the object's placement
// (k3d::ObjectPlacement::lensFlares). docs/formats/postprocess.md, Lens flares.
namespace LyN::K3D {

constexpr u32 kComponentLensFlare = 83;

class LensFlareModifier final : public LyN::Objects::Modifier {
public:
    LensFlareModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const LensFlare> flare);

    // Reads the .lns (0x8342A0). Throws core::LoadError.
    static std::unique_ptr<LensFlareModifier> load(const LyN::BigFile::Library& library, u32 lnsKey, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // vt+0x40 (0x76D550): 0x63F550 on the render instance, the visual kind's rule: with change
    // flag 1 it's registered in the object's sectors while the modifier renders and is active
    // ((+0xC & 0x1008) == 8) and the object draws its visuals (+0x18 & 0x800, which 0x63DB30 takes
    // from the object's control 0x20), and taken out otherwise
    void stateChange(u32 flags) override;

    // vt+0xA0 (0x6375C0): MDF_ControlRenderSet changed the render flag: vt+0x40 with flag 1
    void renderChanged(bool) override { stateChange(1); }

    // MDF_Setf (vt+0x80, 0x76D390): key 1 queues render command 0x100C01 (0xC14EB0), which the
    // flare's handler (0xC14C90) makes its intensity (+0x44 and +0x4C), clamped to 0..1; the other
    // keys do nothing (rabbids::SynchronizedBlink drives its lenses with it)
    void setf(u64 key, f32 value) override;

    // vt+0x4C (0x76D370): the render instance's volume (k3d::lensFlareVolume)
    std::optional<ObjectVolume> volume() const override;

    const LensFlare& flare() const { return *file_; }
    bool registered() const { return registered_; }
    f32 intensity() const { return intensity_; }

private:
    std::shared_ptr<const LensFlare> file_;
    f32 intensity_ = 1;        // the render data's +0x4C (the file's +0x44 until MDF_Setf 1)
    bool registered_ = false;  // its render instance registered with the visibility manager
    SectorList sectors_;
};

}  // namespace LyN::K3D
