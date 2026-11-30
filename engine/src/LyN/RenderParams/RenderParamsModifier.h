#pragma once

#include "K3D/RenderParamsManager.h"
#include "Objects/ObjectModifier.h"
#include "World/World.h"

// The render-parameter block of the world and of the objects: one class.
//   Modifier   RDP, component class 0x28 (kType): the .rdp's settings as a modifier, applied or waiting for a script,
//              registering with K3D's render parameters each frame; its fade times and parameters are set by
//              MDF_Setf / MDF_Seti (setf, seti)
// Was: modifier.h / modifier.cpp of rdp (RenderParams/); the file only keeps its name.
// Specified by docs/formats/postprocess.md (render parameters).
//
// RDP (vtable 0xCA3878, constructor 0x746EE0, load callback 0x7ABCA0): a render-parameter block
// (.rdp, component class 0x28; docs/formats/postprocess.md). A world's own one (its .mdf list: the
// world code sets its flag 0x40) is a global source of render settings while applied: each frame
// the prepare pass registers it with K3D's render parameters (0x6A2270 -> vt+0x3C). Scripts and the
// gamecode switch it with MDF_ControlApplySet (WOR_MDFGetByID(0x28, id): the fades' FadeBlack and
// FadeWhite, the cinematics' borders, the scopes) and set its fade times with MDF_Setf. An object's
// block (a render-parameter volume: the Safe House's rdp_MSafeHouseRo) is a modifier of its object
// too, which events set parameters of (the generator's lights, 0x83C3F0); [I] its volume's place
// among the view's sources stays the scene's, the renderer taking its live parameters from the
// object's placement (deviations.md T165, T170).
namespace LyN::RenderParams {

class Modifier final : public LyN::Objects::Modifier {
public:
    static constexpr u32 kType = 0x28;

    // The block of file `fileKey` in world `worldKey`, its header's flags (bit 0: applied at load,
    // 0x63EBC0; 0x10000: a copy of the settings kept, which the reinit restores), registering with
    // `manager`. With `volume` it is an object's block (the modifier's flag 0x40 clear, 0x747380): `worldKey` is its
    // object's key, and the manager keeps its box and weighs it (the volumes' list, +0x4A84)
    Modifier(u32 fileKey, u32 worldKey, u32 headerFlags, const LyN::World::RenderSettings& settings,
             LyN::K3D::RenderParamsManager* manager, bool volume = false);
    ~Modifier() override;

    // vt+0x3C (0x747380): a world's block joins the frame's sources (+0x4A78) while applied; a volume registers
    // itself in the volumes' list the first time it's prepared (+0x4C), and again after an apply-off took it out
    void prepare() override;

    // vt+0x9C (0x747420): a volume whose object stops applying is taken out of the list (0x6ABBB0) and clears its
    // registered flag (+0x4C); the apply-on callback does nothing, the next preparation registers it again
    void applyChanged(bool applies, bool flag) override;

    // vt+0x80 (0x7AA910): params 0x67 and 0x68 the fade-in and fade-out (+8, +0xC), 0x6E..0x71 the
    // precomputed light's group factors (+0xB0..+0xBC), 0x72 the environment intensity (+0xC0).
    // The border, AO, camera, fog, bloom, DOF, vignette, noise and radial-blur floats are also live.
    // [I] The fields the engine's settings don't keep aren't written (deviations.md T165 (4)).
    void setf(u64 key, f32 value) override;

    // vt+0x7C (0x7AB580): the block's integer fields (colours, fog flags and colour, the border
    // and anti-aliasing switches) and its effect switches
    void seti(u64 key, i64 value) override;

    // vt+0x1C (0x7475B0) at the world's reinit: the copy of the settings back (flag 0x10000), then
    // the header's flags again (0x63EBC0: applied from bit 0)
    void reinit() override;

    const LyN::K3D::RenderParamsManager::Block& block() const { return block_; }

    // +0x2C: the settings as the parameters set them (the file's to begin with)
    const LyN::World::RenderSettings& settings() const { return settings_; }

private:
    void effectSet(bool on, u32 effectBit);
    u32 headerFlags_ = 0;
    LyN::World::RenderSettings settings_;      // +0x2C
    LyN::World::RenderSettings fileSettings_;  // +0x30: the copy the reinit restores (header 0x10000)
    LyN::K3D::RenderParamsManager::Block block_;
    f32 fileFadeIn_ = 0, fileFadeOut_ = 0;  // +0x30's copy (flag 0x10000)
    LyN::K3D::RenderParamsManager* manager_ = nullptr;
    bool volume_ = false;      // an object's block, not a world's (+0xC & 0x40 clear)
    bool registered_ = false;  // +0x4C: a volume is in the list
};

}  // namespace LyN::RenderParams
