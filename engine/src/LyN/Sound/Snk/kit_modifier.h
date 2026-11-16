#pragma once

#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Objects/modifier.h"
#include "Sound/Snk/kit.h"
#include "Sound/Snk/kit_player.h"

// The sound kit modifier (component class 22, .skm; vtable 0xCA4B50, loader 0x80B8B0) of a
// run-time object (World/Objects.h): its kit, whose banks (+0x3C, count +0x38) the gamecode plays
// items of through snk::Interface and slib::ai (Sound/Snk/SnkInterface.h, Sound/SLib/SlibAI.h). The kit's
// own player (play and stop modes, zones) is stepped by the modifier's apply, at its object's turn in the object pass
// (vt+0x38, 0x6E0240), through the sound world (Sound/SoundWorld.h): the scene's sound objects, which the world takes in
// whole, are stepped by the world itself.
namespace LyN::Sound {

class KitModifier final : public LyN::Objects::Modifier {
public:
    KitModifier(u32 fileKey, u32 objectKey, SoundKit kit)
        : LyN::Objects::Modifier(kComponentSoundKit, fileKey, objectKey), kit_(std::move(kit)) {
        appliedSet((kit_.modifierFlags & 1) != 0);
    }

    // A copy has the kit, not its player: that is made when it first steps
    KitModifier(const KitModifier& o) : LyN::Objects::Modifier(o), kit_(o.kit_), merged_(o.merged_) {}

    // The unload (vt+0x10, 0x75F140): the player's instances destroyed
    ~KitModifier() override;

    // Reads the .skm. Throws core::LoadError.
    static std::unique_ptr<KitModifier> load(const LyN::BigFile::Library& library, u32 skmKey, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<KitModifier>(*this); }
    void applyChanged(bool applies, bool flag) override;

    // vt+0x38 (0x6E0240): the kit player's update
    void apply(f32 dt) override;

    // The kit's player (the data at +0x48): none until the modifier first steps in a sound world
    KitPlayer* player() const { return player_.get(); }
    void playerSet(std::unique_ptr<KitPlayer> player) { player_ = std::move(player); }

    const SoundKit& kit() const { return kit_; }

    // [I] A bank of this kit a merge replaced (snk::Interface::kitBankSet), owned by the sound system;
    // null for the kit's own
    const SnkBank* mergedBank(u32 bank) const { return bank < merged_.size() ? merged_[bank] : nullptr; }
    void mergedBankSet(u32 bank, const SnkBank* merged) {
        if (merged_.size() <= bank) merged_.resize(bank + 1, nullptr);
        merged_[bank] = merged;
    }

private:
    SoundKit kit_;
    std::unique_ptr<KitPlayer> player_;
    std::vector<const SnkBank*> merged_;
};

}  // namespace LyN::Sound
