#pragma once

#include "Resource/ResourceContainer.h"

// The navmesh mobile obstacle (.nmo, tag NMOB, resource type 148; an object modifier of class 0x51,
// "ViD_ENGTYPE_NavmeshMOB", "Navmesh Mobile Obstacle", 0x110 bytes, constructor 0x76BC90; loader
// 0x76C890): the Pilot actor an object is, which the navmeshes of the same actor id ride (the Ravens
// Flat elevator's two in BrickLane_CommonRavensFlat.nav; docs/formats/nav.md 4). At AfterLoading
// (0x76C700) it makes the actor (EditorInterface vt+0x28) and pushes its object's matrix (vt+0x3C).
// The live modifier and its delayed spatial refresh are in NavigationModifier/Nmob/.
namespace LyN::NavigationModifier {

constexpr u16 kNmobClass = 0x51;

struct Nmob {
    u16 id = 0;                     // +0x30 m_id: the Pilot actor's id
    f32 minimumDelayToCheck = 0;    // +0xD0 m_MinimumDelayToCheckToApplyToNavmesh
    f32 maxAllowedError = 0;        // +0xD4 m_MaxAllowedErrorBeforeApplyToNavmesh
    f32 minimumDelayToApply = 0;    // +0xD8 m_MinimumDelayToApplyExactPositionToNavmesh
    u32 affectedLayerMask = 0;      // +0x108 m_affectedLayerMask: bit i, layer i
};

// Throws core::LoadError.
Nmob parseNmob(const LyN::Resource::Resource& resource);

}  // namespace LyN::NavigationModifier
