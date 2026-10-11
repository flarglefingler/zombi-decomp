#pragma once

#include <memory>

#include "big/archive.h"
#include "obj/modifier.h"
#include "snd/snk/kit.h"

// The sound kit modifier (component class 22, .skm; vtable 0xCA4B50, loader 0x80B8B0) of a
// run-time object (wor/objects.h): its kit, whose banks (+0x3C, count +0x38) the gamecode plays
// items of through snk::Interface and slib::ai (snd/snk/snk_interface.h, snd/slib/slib_ai.h). The kit's
// own player (play and stop modes, zones) isn't run here: the objects that have one are still
// the scene's (snd/world.h), and the player's kits are bank-only (mode 0).
namespace snd {

class KitModifier final : public obj::Modifier {
public:
    KitModifier(u32 fileKey, u32 objectKey, SoundKit kit)
        : obj::Modifier(kComponentSoundKit, fileKey, objectKey), kit_(std::move(kit)) {
        appliedSet((kit_.modifierFlags & 1) != 0);
    }
    // Reads the .skm. Throws core::LoadError.
    static std::unique_ptr<KitModifier> load(const big::Library& library, u32 skmKey, u32 objectKey);
    std::unique_ptr<obj::Modifier> copy() const override { return std::make_unique<KitModifier>(*this); }
    void zd_ApplyChanged(bool applies, bool flag) override;

    const SoundKit& kit() const { return kit_; }

private:
    SoundKit kit_;
};

}  // namespace snd
