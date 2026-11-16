#pragma once

#include "Gear/Math/Math.h"

// rabbids::WeaponHandling_Upgrade (0x10 bytes; a weapon's m_HandlingUpgrade, +0x35C, one per handling
// level): the recoil's factors at that level, which the first-person puppet's IK reads for the
// weapon in hand (0x10079530, at +0x35C + level × 0x10). docs/gameplay/firearms.md 7.5.
namespace Rabbids {

struct WeaponHandlingUpgrade {
    f32 recoilVerticalOffsetFactor = 0;     // +0x0 m_RecoilVerticalOffsetFactor
    f32 recoilHorizontalOffsetFactor = 0;   // +0x4 m_RecoilHorizontalOffsetFactor
    f32 recoilShootGaugeFactor = 0;         // +0x8 m_RecoilShootGaugeFactor
    f32 recoilShootVerticalAnimFactor = 0;  // +0xC m_RecoilShootVerticalAnimFactor
};

}  // namespace Rabbids
