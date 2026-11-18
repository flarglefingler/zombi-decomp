#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "K3D/Lights.h"
#include "K3D/Scene.h"
#include "Objects/ObjectModifier.h"

// The light modifier (component class 9, .lig; K3D_tt_LightModifier in the JD4 ELF; constructor
// 0x7591D0, vtable 0xCA43E0) of a run-time object (World/Objects.h): its own copy of the light (at
// +0x30 in the exe, so the light's +0xA4 flags are the modifier's +0xD4 and its +0xB0 multiplier
// +0xE0), which the gamecode drives with MDF_Getf / MDF_Setf / MDF_Seti, and the light's item.
// When its object's state changes (vt+0x40, 0x759340) it takes the object's matrix and registers
// the item with the visibility manager in the object's sectors while the object shows its lights
// and the light is active (0x63F550); the renderer draws the registered items (k3d::LightItem).
// The level's own lights are still the scene's (K3D/Scene.h).
// Lights.h holds the light itself; this file stays apart from it (the two were only renamed, not merged: this one
// includes Scene.h, which includes Lights.h, so merged they would be an include cycle).
// Was: light_modifier.h / light_modifier.cpp.
// Specified in docs/formats/lighting.md.
namespace LyN::K3D {

constexpr u32 kComponentLight = 9;  // the .lig's component class (constructor 0x7591D0)

class LightModifier final : public LyN::Objects::Modifier {
public:
    LightModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const Light> light);

    // Reads the .lig (the load callback 0x7E7530). Throws core::LoadError.
    static std::unique_ptr<LightModifier> load(const LyN::BigFile::Library& library, u32 ligKey, u32 objectKey);

    // A copy has the light as it is now, not the registration.
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // 0x759340: with change flag 1 the light is active when it's enabled (flag 1) and live
    // (0x507140: not baking-only, +0x91 != 1), or the probe cloud (modifier flag 0x1000 when not);
    // then 0x63F550: flag 2 gives the item its object's matrix (0x50A4D0), flag 1 registers it in
    // the object's sectors when the object shows its lights (+0x18 & 0x1000) and the modifier
    // renders and is active ((+0xC & 0x1008) == 8), or takes it out.
    void stateChange(u32 changes) override;

    // vt+0xA0 (0x6375C0): MDF_ControlRenderSet changed the render flag: vt+0x40 with flag 1
    void renderChanged(bool) override { stateChange(1); }

    // The .lig header's bit 2, which the object's init makes the modifier's render flag (vt+0x1C,
    // 0x7592F0 -> 0x63EBC0: +0xC bit 8): the scene's lights are the ones that render from it
    bool fileRendered() const { return (file_->header.flags & kModifierFlagRendered) != 0; }
    void enterWorld() override;

    // vt+0x1C (0x7592F0): a light with the flag 0x10000 takes back the values it kept (0x505910;
    // its flags, colour, mask, multiplier and, past the types with none, its type data), then
    // 0x63EBC0 (the object's init, the render flag from the file: made by the constructor here)
    void init() override;

    // vt+0x4C (0x7671E0): +0x90, the light item's volume (its +0x60: 0x506800, k3d::lightVolume)
    std::optional<ObjectVolume> volume() const override;

    // MDF_Seti (0x7E9060): 1 the colour (not done), 2 enables (flag bit 0 |= value & 1), 3
    // disables (&= ~(value & 1)); a change of the enabled bit runs the object's 0x63DB30(1).
    void seti(u64 key, i64 value) override;

    // MDF_Setf (0x7E8750): 1 the multiplier; keys 100..0x1F6 type-gated parameters.
    void setf(u64 key, f32 value) override;

    // MDF_Getf (0x7E7730): 1 the multiplier (+0xE0), then the implemented per-type parameters.
    f32 getf(u64 key) const override;

    const Light& light() const { return *current_; }
    LightType type() const { return current_->type; }
    f32 multiplier() const { return multiplier_; }
    u32 flags() const { return flags_; }
    bool registered() const { return registered_; }

    // The registered item as the renderer takes it.
    LightItem item() const;

private:
    std::shared_ptr<const Light> file_;  // the .lig's values
    std::shared_ptr<Light> current_;     // the modifier's mutable light data (+0x30 in the exe)

    // The record of a light with the flag 0x10000 (+0xDC in the light, 0x18 bytes, made by 0x505890 at
    // the file's load and by the copy constructor 0x505690, both through 0x506690): the light as it was
    // then, flags and multiplier included
    std::unique_ptr<Light> initial_;
    void initialKeep();
    u32 flags_ = 0;                      // +0xD4 (the light's +0xA4)
    f32 multiplier_ = 0;                 // +0xE0 (the light's +0xB0)
    bool inactive_ = false;              // modifier flag 0x1000 (0x759340)
    Gear::Mat4 matrix_;                  // the item's matrix (the light's +0x20, 0x50A4D0)
    bool registered_ = false;            // registered with the visibility manager (the item's +0x78)
    SectorList sectors_;                 // the sectors it's registered in
};

// AI table 612 (the exe's LIG_TypeGet): valid only for a light modifier.
i64 LIG_TypeGet(MDF* light);

}  // namespace LyN::K3D
