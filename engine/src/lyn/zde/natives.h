#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// The ZDE_* natives of the AI function table (abi/ai_function_table.h), on ZDE modifiers
// (zde/modifier.h). A null or non-ZDE modifier reads as outside.
namespace zde {

// 2406, 0x80A610 -> 0x775D90: the zone is active and the point is inside it (0 or 1; EDX cleared)
i64 ZDE_OverlapBvPos(zd_MDF* zde, const core::Vec3* position);

// 2402, 0x80A9F0 -> 0x7752E0: the objects whose bodies the zone's body overlaps in the physics
// library's sweep-and-prune pairs (each once, of an active object, through the filters SCR_AddFilter
// queued, then cleared, 0x63C8C0), at most `max` into `out`; how many. [I] The pairs are the
// overlapping boxes of the zones' bodies (zde/world.h, docs/deviations.md T26).
i64 ZDE_OverlapSnPBvBvGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max);

// 2401, 0x80ABF0 -> 0x7752E0 with its point test: the same objects, only those whose position the zone
// holds, then the filters cleared
i64 ZDE_OverlapSnPBvPosGetAllObj(zd_MDF* zde, zd_OBJ** out, i64 max);

// 2404, 0x80A7F0 -> 0x7752E0 (its modifiers' flag): the same pairs, the zone modifiers rather than
// their objects (each once), then the filters cleared
i64 ZDE_OverlapSnPBvBvGetAllMdf(zd_MDF* zde, zd_MDF** out, i64 max);

// 1838, 0x809F00 -> 0x75CFA0: the zone's centre in the world (its object's matrix applied)
void ZDE_GlobalPosGet(zd_MDF* zde, core::Vec3* out);

// 1842, 0x80AEE0 -> 0x75D390: a sphere's radius, a box's largest extent (unscaled)
f32 ZDE_SizeGet(zd_MDF* zde);

// 1848 (0x80B1A0): the zone's shape (+0x32: 0 a sphere, 1..3 a box). [I] 0 without a zone, which
// the exe reads through
i64 ZDE_TypeGet(zd_MDF* zde);

// 1843 (0x80B030 -> 0x75E150): the zone's size (a sphere's radius size.x; a box's corners the centre
// -/+ size / 2), then the modifier's vt+0x64 ([I] not mirrored: the stand-in world reads the shape
// at each query)
void ZDE_SizeSet(zd_MDF* zde, const core::Vec3* size);

// 1829, 0x7E1490 (the same code as NET_GetNodeCount's: +0x38): the zone's custom bits
i64 ZDE_CustomBitsGet(zd_MDF* zde);

// 1830, 0x809440: the custom bits |= set, then &= ~clear
void ZDE_CustomBitsSet(zd_MDF* zde, i64 set, i64 clear);

// 1845, 0x80A1C0: the zone's layer (+0x30), its body moved to it (0x75E5D0)
void ZDE_LayerSet(zd_MDF* zde, i64 layer);

// The zone's shape in its object's space: its centre (1839, 0x80A300), and a box's min and max from
// the centre (1834 / 1833, 0x809DC0 / 0x809C80; a sphere's: its radius, 0, 0)
void ZDE_LocalPosGet(zd_MDF* zde, core::Vec3* out);
void ZDE_GetMin(zd_MDF* zde, core::Vec3* out);
void ZDE_GetMax(zd_MDF* zde, core::Vec3* out);

}  // namespace zde
