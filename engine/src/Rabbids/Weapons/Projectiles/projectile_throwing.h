#pragma once

#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Audio/Sound/sound_kit_player.h"

// rabbids::Projectile_Throwing (size 0x2A0, registration 0x1004B300, no reflected fields; base
// rabbids::Projectile_Base): a thrown projectile, a MOTION body that flies by itself: its sound
// kit (+0x298), its sound helper and two lists (+0x270, +0x284 untracked). rabbids::Projectile_SentFromHand
// (projectile_sent_from_hand.h) is the one the data uses. docs/gameplay/zombie_types.md 5.3.
namespace rabbids {

class Projectile_Throwing : public Projectile_Base {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Throwing";

    Projectile_Throwing(const reflx::View& values, const char* className)
        : Projectile_Base(values.base("rabbids::Projectile_Base"), className) {}
    explicit Projectile_Throwing(const reflx::View& values) : Projectile_Throwing(values, kClassName) {}

protected:
    // 0x1004B280: its object's custom bit 4 (OBJ_CustomBitsSet), its sound kit (+0x298, class
    // 0x16), its helper on the object's kits (0x10039B30) and the list +0x284 untracked (0x10039B10)
    void throwingReset();

    SoundInstanceList roll_;      // +0x270
    SoundInstanceList impacts_;   // +0x284
    SoundKitPlayer sounds_;
    MDF* kit_ = nullptr;          // +0x298
};

}  // namespace rabbids
