#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "BigFile/Archive.h"
#include "K3D/Visibility.h"
#include "Objects/ObjectModifier.h"
#include "Resource/ResourceContainer.h"

// Lens flares (.lns, tag LNS): the flare file and the modifier that carries it on an object.
//   LensFlare          the parsed .lns: the fade settings and the list of screen-space sprites (Element)
//   LensFlareModifier  the lens flare component (class 83) of a run-time object: its render registration and the
//                      intensity MDF_Setf drives
// Was: lensflare.h / lensflare.cpp (the file), lensflare_modifier.h / lensflare_modifier.cpp (the modifier).
// Specified in docs/formats/postprocess.md, Lens flares.
namespace LyN::K3D {

// What a new flare or element holds before the file says (the defaults of the exe's structures).
constexpr u32 kFlareAllViewports = 0xFFFF;     // LensFlare::viewports: every viewport
constexpr f32 kFlareDefaultSmoothing = 0.25f;  // LensFlare::smoothing
constexpr u32 kFlareBlendSourceAlphaOne = 14;     // Element::blend: SrcAlpha / One
constexpr u32 kFlareColorWhite = 0xFFFFFFFF;   // Element::color: bytes 0xFF, 0xFF, 0xFF, 0xFF

// Lens flares (.lns, tag LNS, version 6 everywhere). An object carries one as component
// class 83. Loader 0x8342A0; drawn by 0xC13C60 into the post chain's lens flare buffer
// (lighting/lensFlare.fx). Format notes: docs/formats/postprocess.md.
struct LensFlare {
    // One screen-space sprite (0x44 bytes in the engine).
    struct Element {
        u32 texture = 0;  // +0x00: samp_LensFlare
        u32 dirt = 0;     // +0x04: samp_dirtTex, sampled in screen space (USE_DIRT_TEXTURE)
        u32 flags = 0;    // +0x08: 1 rotate toward the light, 2 size / 4 aspect / 8 alpha lerp by
                          //        the light's distance from the screen centre, 0x20 world size
        u32 blend = kFlareBlendSourceAlphaOne;  // +0x0C: blend state; 14 = SrcAlpha / One
        f32 size[2] = {1, 1};                // +0x10, +0x14: height, in screen heights (or metres with flag 0x20)
        f32 position = -1;                   // +0x18: along the flare axis; -1 at the light, 1 mirrored
        f32 edgeFade = 1;                    // +0x1C: alpha * (1 - sqrt(2) * distance from the centre), clamped
        f32 intensity = 1;                   // +0x20: colour multiplier
        u32 color = kFlareColorWhite;        // +0x24: bytes x, y, z (first byte into the constant's x)
        f32 alpha[2] = {1, 1};               // +0x28, +0x2C
        f32 aspect[2] = {1, 1};              // +0x30, +0x34: width / height
        f32 extra[2] = {};                   // +0x38, +0x3C
        f32 rotation = 0;                    // +0x40: degrees
    };

    u32 modifierFlags = 0;  // the header's mu32_Flags: bit 2 rendered from the start (0x63EBC0)
    u32 viewports = kFlareAllViewports;
    u32 flags = 0;                          // +0x28: 2 fade in with distance, 4 fade out with distance
    f32 fadeIn[2] = {};                     // +0x2C, +0x30: distances (metres)
    f32 fadeOut[2] = {};                    // +0x34, +0x38
    f32 smoothing = kFlareDefaultSmoothing;  // +0x3C: per-frame approach of the visibility
    f32 intensity = 1;                      // +0x44 (clamped to 0..1)
    u32 curve = 0;                          // optional .crv
    f32 boxMin[3] = {};                     // occlusion query box, object space
    f32 boxMax[3] = {};
    std::vector<Element> elements;
};

LensFlare parseLensFlare(const LyN::Resource::Resource& resource);  // throws core::LoadError

// The lens flare modifier (component class 83, .lns; constructor 0x76D1D0, vtable 0xCA6768, made by
// the loader 0x8342A0 -> 0x76D5F0) of a run-time object (World/Objects.h). It holds a render instance
// (+0x2C, 0x4D0790: the visual kind, +0x71 = 0) whose data is the flare (0xC14600, vtable 0xD1FE90,
// K3D_LensFlare), drawn by 0xC14A10 -> 0xC13C60 from the view's lists while the instance is
// registered with the visibility manager. The level's flares are still the scene's
// (k3d::SceneLensFlare); the renderer follows this modifier's state through the object's placement
// (k3d::ObjectPlacement::lensFlares). docs/formats/postprocess.md, Lens flares.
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
    void stateChange(u32 changes) override;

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
