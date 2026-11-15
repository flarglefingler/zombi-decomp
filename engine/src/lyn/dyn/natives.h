#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// The DYN_* natives of the AI function table (abi/ai_function_table.h), on a DYN modifier
// (dyn/modifier.h). The exe's natives (addresses there) read and write the DYN's fields; these
// forward to dyn::Dyn. A handle that isn't a DYN modifier does nothing (reads give zeros).
namespace dyn {

// 404 (0x7B2460): the crossable mask (+0x2BC) |= set, &= ~clear; a COB or a triangle's material
// whose crossable bits meet it doesn't stop the DYN (formats/physics.md, The candidates)
void DYN_CrossableSet(zd_MDF* dyn, i64 set, i64 clear);

// 405 (0x7B2600): the DYN's flags (+0x308; 0x10000000 its last apply ran out of iterations)
i64 DYN_FlagsGet(zd_MDF* dyn);
void DYN_FlagsSet(zd_MDF* dyn, i64 set, i64 clear);
void DYN_FrictionGet(zd_MDF* dyn, core::Vec3* friction);
void DYN_FrictionModel_MinSpeedSet(zd_MDF* dyn, f32 minSpeed);
void DYN_FrictionModel_MinTractionSet(zd_MDF* dyn, f32 minTraction);
void DYN_FrictionModel_TimeToStopSet(zd_MDF* dyn, f32 timeToStop);
void DYN_FrictionSet(zd_MDF* dyn, const core::Vec3* friction);
void DYN_GravitySet(zd_MDF* dyn, const core::Vec3* gravity);
i64 DYN_HasGroundReport(zd_MDF* dyn);
i64 DYN_HasWallReport(zd_MDF* dyn);
void DYN_MaxRecSet(zd_MDF* dyn, i64 count);
void DYN_MaxStepSet(zd_MDF* dyn, f32 maxStep);

// 0x7B46E0 -> 0x7BA2E0: an integer field of the n-th kept report of the type (docs/formats/physics.md, 2.7)
i64 DYN_ReportGetI(zd_MDF* dyn, i64 n, i64 typeMask, i64 field);
void DYN_ReportGetV(zd_MDF* dyn, i64 n, i64 typeMask, i64 field, core::Vec3* out);
void DYN_SpeedGet(zd_MDF* dyn, core::Vec3* speed);
void DYN_SpeedSet(zd_MDF* dyn, const core::Vec3* speed);

// 0x7B4E20: the traction (+0x2F0)
void DYN_TractionGet(zd_MDF* dyn, core::Vec3* traction);
void DYN_TractionSet(zd_MDF* dyn, const core::Vec3* traction);

// 433 (0x7B50E0) / 434 (0x7B5260): the DYN stops (or starts again) colliding with the object, and
// so does the object's own DYN (its first, 0x6339A0(0x15, 0)) with the DYN's owner
void DYN_UnColAdd(zd_MDF* dyn, zd_OBJ* object);
void DYN_UnColRemove(zd_MDF* dyn, zd_OBJ* object);
void DYN_WallCosAngleSet(zd_MDF* dyn, f32 wallCos);
void DYN_ZDMFlagsSet(zd_MDF* dyn, i64 zdm, i64 set, i64 clear);

// 447 (0x7B69D0): the ZDM's shape type (+0x2A8 + 0x28·i, byte 0), −1 past the last
i64 DYN_ZDMTypeGet(zd_MDF* dyn, i64 zdm);

// 439, 0x7B5AE0: a shape's flags (byte 1 of its 0x28-byte record: 1 not scaled, 2 disabled, 4
// wall-only), −1 past the last
i64 DYN_ZDMFlagsGet(zd_MDF* dyn, i64 zdm);

// 441 (0x7B5F10): a shape's centre in the world; out untouched past the last
void DYN_ZDMGlobalPosGet(zd_MDF* dyn, i64 zdm, core::Vec3* position);
void DYN_ZDMLocalPosGet(zd_MDF* dyn, i64 zdm, core::Vec3* center);  // 442
f32 DYN_ZDMSizeGet(zd_MDF* dyn, i64 zdm);                          // 444
void DYN_ZDMSizeSet(zd_MDF* dyn, i64 zdm, const core::Vec3* size);   // 445
void DYN_ZDMLocalPosSet(zd_MDF* dyn, i64 zdm, const core::Vec3* center);

}  // namespace dyn
