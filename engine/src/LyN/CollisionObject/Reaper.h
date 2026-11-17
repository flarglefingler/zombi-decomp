#pragma once

// Reaper (header): the mesh "reaper", the engine's navigation/collision cleanup object (JD4 COB_b_LaFaucheuse*,
// "la faucheuse") that walks a COB's surface from a point.
//   ReaperParams   the RAY reaper parameters (ViD_tt_MeshReaperParams, globals at 0xDAC4A8): the stop rules
//   ReaperResult   where the walk ended (the globals at 0xDAC560)
//   reaperStartOnDynCol  COB_b_LaFaucheuse_StartOnDynCol (0x6B87A0), the walk itself
// Specified by docs/formats/physics.md, 2.4 (Max step).

#include "CollisionObject/COB.h"

// The mesh "reaper" (JD4 COB_b_LaFaucheuse*, "la faucheuse"): walks a COB's surface from a point,
// triangle to triangle across shared edges, until a stop rule fires. The DYN uses it to measure a
// wall's height (MaxStep); scripts reach it through RAY_ReaperCast / RAY_MeshReaperCast.
// docs/formats/physics.md, 2.4 (Max step).
namespace LyN::CollisionObject {

// The RAY reaper parameters (ViD_tt_MeshReaperParams, the globals at 0xDAC4A8, set by
// RAY_ReaperParamSetI / F and reset by 0x63D1E0 after each use). Each stop rule has a value and
// a flag: when the rule fires, the walk ends at that edge; the flag decides whether that counts as
// a success (1) or stops with a failure (0).
struct ReaperParams {
    u32 elementValue = 0, elementFlag = 0;  // I0 (+4, +0): stop when crossing into another element
    u32 wallValue = 0, wallFlag = 0;        // I1 (+0xC, +8): stop on a triangle that isn't floor-like
    u32 floorValue = 0, floorFlag = 0;      // I2 (+0x14, +0x10): stop on a floor-like triangle
    f32 floorCos = 0.5f;      // F0 (+0x2C): floor-like when the normal's world z > this ...
    f32 ceilingCos = -1.0f;   // F4 (+0x4C): ... or < this
    f32 creaseCos = -1.0f;    // F1 (+0x34): stop when two faces' normals dot below this
    u32 creaseFlag = 0;       // (+0x30)
    f32 maxDistance = -1.0f;  // F2 (+0x3C): stop past this distance from the start (off when ≤ 0)
    u32 maxDistanceFlag = 0;  // (+0x38)
    f32 maxHeight = -1.0f;    // F3 (+0x44): stop past this |Δz| from the start (off when ≤ 0)
    u32 maxHeightFlag = 0;    // (+0x40)
    u32 maxIterations = 100;  // I4 (+0x54)
};

// Where the walk ended (the globals at 0xDAC560).
struct ReaperResult {
    Gear::Vec3 point;       // +0xB8 (0xDAC560)
    Gear::Vec3 normal;      // +0xC4: the last triangle's normal (world)
    Gear::Vec3 nextNormal;  // +0xD0: the triangle it stopped before (world), 0 if none
    static constexpr u32 kNone = 0xFFFFFFFF;  // element / triangle when the walk ended on none

    u32 element = kNone, triangle = kNone;  // +0xE8, +0xEC
};

// COB_b_LaFaucheuse_StartOnDynCol (0x6B87A0): from `start` (world) on triangle (element, triangle)
// of `geometry`, placed by `matrix`, walking up the surface: the direction on each triangle is
// whichever of dirA / dirB lies more in its plane, pushed into the plane along the other.
// Returns the last rule's flag (0 when the walk failed); the point is set either way.
u32 reaperStartOnDynCol(const LyN::Math::TrMatrix& matrix, Gear::Vec3 start, Gear::Vec3 dirA, Gear::Vec3 dirB,
                        const Geometry& geometry, u32 element, u32 triangle, const ReaperParams& params,
                        ReaperResult& result);

}  // namespace LyN::CollisionObject
