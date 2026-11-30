#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "Dynamics/Dyn.h"
#include "Objects/ObjectModifier.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The DYN modifier (component class 21, .dyn) and the DYN_* natives that drive it.
//   Modifier      the object's character controller: loads the .dyn, applies it in the object pass (0x74DA20 ->
//                 0x7BEC80) against the world's collision objects, and keeps the owner's transform at frame end.
//   DYN_*         the AI function table's natives on a DYN modifier (404 DYN_CrossableSet, 405 DYN_FlagsGet, 433 / 434
//                 DYN_UnColAdd / DYN_UnColRemove, 439..447 the ZDM shapes, ...): they forward to dyn::Dyn
//                 (Dynamics/Dyn.h); a handle that isn't a DYN modifier does nothing (reads give zeros).
// Was: DynamicsModifier.h / DynamicsModifier.cpp (the DYN modifier), DynamicsNatives.h / DynamicsNatives.cpp (the
// DYN_* natives).
// Docs: docs/formats/physics.md (2.4 the COB a ground contact parents to, 2.7 the reports, the DYN's fields),
// docs/formats/census.md (the .dyn files).

namespace LyN::Dynamics {

// The DYN modifier's component class (21, .dyn).
constexpr u32 kComponent = 21;

// The DYN modifier (component class 21, .dyn): the object's character controller. Its apply in
// the object pass is the DYN's apply pass (0x74DA20 -> 0x7BEC80), against the world's collision
// objects; the world's old-transform pass keeps the owner's transform for the next one. The
// gamecode drives it through the DYN_* natives (Dynamics/DynamicsModifier.h). A ground contact on a COB whose
// modifier has flag 0x20000 makes the COB's object the owner's father (a lift carries the
// character, docs/formats/physics.md 2.4).
class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(Dyn dyn, u32 fileKey, u32 objectKey)
        : LyN::Objects::Modifier(kComponent, fileKey, objectKey), dyn(std::move(dyn)) {}

    // Loads the .dyn. Throws core::LoadError.
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 dynKey, u32 objectKey);

    void apply(f32 dt) override;
    void frameEnd() override;

    // vt+0x9C (0x74DA40): its object's apply changed: the sweep-and-prune reference made or suspended
    void applyChanged(bool applies, bool flag) override;

    // 0x6316D0 -> 0x60CE30: the object's matrix was set: the reference's box is taken again at the next query
    void matrixSet() override { dyn.snpChanged(); }

    // The object is in the world: the matrix the reference follows is the object's
    void enterWorld() override;

    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    Dyn dyn;

private:
    void matrixSourceSet();
};

// The DYN_* natives of the AI function table (Abi/AiFunctionTable.h), on a DYN modifier
// (Dynamics/DynamicsModifier.h). The exe's natives (addresses there) read and write the DYN's fields; these
// forward to dyn::Dyn. A handle that isn't a DYN modifier does nothing (reads give zeros).

// 404 (0x7B2460): the crossable mask (+0x2BC) |= set, &= ~clear; a COB or a triangle's material
// whose crossable bits meet it doesn't stop the DYN (formats/physics.md, The candidates)
void DYN_CrossableSet(MDF* handle, i64 set, i64 clear);

// 405 (0x7B2600): the DYN's flags (+0x308; 0x10000000 its last apply ran out of iterations)
i64 DYN_FlagsGet(MDF* handle);
void DYN_FlagsSet(MDF* handle, i64 set, i64 clear);
void DYN_FrictionGet(MDF* handle, Gear::Vec3* friction);
void DYN_FrictionModel_MinSpeedSet(MDF* handle, f32 minSpeed);
void DYN_FrictionModel_MinTractionSet(MDF* handle, f32 minTraction);
void DYN_FrictionModel_TimeToStopSet(MDF* handle, f32 timeToStop);
void DYN_FrictionSet(MDF* handle, const Gear::Vec3* friction);
void DYN_GravitySet(MDF* handle, const Gear::Vec3* gravity);
i64 DYN_HasGroundReport(MDF* handle);
i64 DYN_HasWallReport(MDF* handle);
void DYN_MaxRecSet(MDF* handle, i64 count);
void DYN_MaxStepSet(MDF* handle, f32 maxStep);

// 0x7B46E0 -> 0x7BA2E0: an integer field of the n-th kept report of the type (docs/formats/physics.md, 2.7)
i64 DYN_ReportGetI(MDF* handle, i64 n, i64 typeMask, i64 field);
void DYN_ReportGetV(MDF* handle, i64 n, i64 typeMask, i64 field, Gear::Vec3* out);
void DYN_SpeedGet(MDF* handle, Gear::Vec3* speed);
void DYN_SpeedSet(MDF* handle, const Gear::Vec3* speed);

// 0x7B4E20: the traction (+0x2F0)
void DYN_TractionGet(MDF* handle, Gear::Vec3* traction);
void DYN_TractionSet(MDF* handle, const Gear::Vec3* traction);

// 433 (0x7B50E0) / 434 (0x7B5260): the DYN stops (or starts again) colliding with the object, and
// so does the object's own DYN (its first, 0x6339A0(0x15, 0)) with the DYN's owner
void DYN_UnColAdd(MDF* handle, OBJ* object);
void DYN_UnColRemove(MDF* handle, OBJ* object);
void DYN_WallCosAngleSet(MDF* handle, f32 wallCos);
void DYN_ZDMFlagsSet(MDF* handle, i64 zdm, i64 set, i64 clear);

// 447 (0x7B69D0): the ZDM's shape type (+0x2A8 + 0x28·i, byte 0), −1 past the last
i64 DYN_ZDMTypeGet(MDF* handle, i64 zdm);

// 439, 0x7B5AE0: a shape's flags (byte 1 of its 0x28-byte record: 1 not scaled, 2 disabled, 4
// wall-only), −1 past the last
i64 DYN_ZDMFlagsGet(MDF* handle, i64 zdm);

// 441 (0x7B5F10): a shape's centre in the world; out untouched past the last
void DYN_ZDMGlobalPosGet(MDF* handle, i64 zdm, Gear::Vec3* position);
void DYN_ZDMLocalPosGet(MDF* handle, i64 zdm, Gear::Vec3* center);  // 442
f32 DYN_ZDMSizeGet(MDF* handle, i64 zdm);                          // 444
void DYN_ZDMSizeSet(MDF* handle, i64 zdm, const Gear::Vec3* size);   // 445
void DYN_ZDMLocalPosSet(MDF* handle, i64 zdm, const Gear::Vec3* center);

}  // namespace LyN::Dynamics
