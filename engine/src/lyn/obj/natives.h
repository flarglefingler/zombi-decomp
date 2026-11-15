#pragma once

#include "abi/handles.h"
#include "gear/math.h"

// The OBJ_* and MDF_* natives of the AI function table (abi/ai_function_table.h), on game
// objects (obj/game_object.h) and their modifiers (obj/modifier.h). A null object or modifier
// does nothing (reads give 0 or null).
namespace scr {
class Registry;
}

namespace obj {

void OBJ_ControlApplySet(zd_OBJ* object, i64 apply);              // 0x6CD450
void OBJ_ControlRenderSet(zd_OBJ* object, i64 render);            // 0x6CD6A0 -> 0x63E620
i64 OBJ_ApplyRankGet(zd_OBJ* object);                             // 0x6CC910
void OBJ_ApplyRankSet(zd_OBJ* object, i64 rank);                  // 0x6CC9B0
i64 OBJ_CustomBitsGet(zd_OBJ* object);                            // 0x6CDA30: +0x20
void OBJ_CustomBitsSet(zd_OBJ* object, i64 set, i64 clear);       // 1074, 0x6CDBA0: +0x20 |= set, &= ~clear
i64 OBJ_IsRender(zd_OBJ* object);                                 // 0x6CF070: control +0x14 & 0x40
void OBJ_OldPosGet(zd_OBJ* object, core::Vec3* out);              // 0x6CFFB0: the old transform's position
void MDF_ControlApplySet(zd_MDF* modifier, i64 apply);            // 0x752A30: apply flag 2
void MDF_ControlRenderSet(zd_MDF* modifier, i64 render);          // 653, 0x752BE0: render flag 8
i64 MDF_IsApply(zd_MDF* modifier);                                // 661, 0x7536E0: +0xC & 2
i64 OBJ_IsApply(zd_OBJ* object);                                  // 1096, 0x6CED50: control +0x14 & 0x400
i64 OBJ_IsDuplicated(zd_OBJ* object);                             // 1097, 0x6CEE10: +0x18 & 0x10000000
i64 OBJ_IsDying(zd_OBJ* object);                                  // 1098, 0x6CEED0: +0x18 & 2 (destroyed)

// 1118 (0x6D0510): the transform's position (+0x80, after 0x62F340 when the block is out of date),
// as zd_OBJ::zd_PosGet (vt+0x18) reads it
void OBJ_PosGet(zd_OBJ* object, core::Vec3* out);
void OBJ_ControlOldPosSet(zd_OBJ* object, i64 on);               // 1068, 0x6CD5D0: control bit 0x100
void OBJ_ControlSet(zd_OBJ* object, i64 set, i64 clear);          // 1070, 0x6CD790
zd_OBJRef* OBJ_ObjRefGet(zd_OBJ* object);                         // 1115, 0x6541B0: +0x5C
void OBJ_MdfMergeById(zd_OBJ* object, zd_OBJ* from, i64 type, i64 id);  // 2250, 0x6CFCD0 -> 0x631C70
void OBJ_DestroyRequest(zd_OBJ* object);                          // 2414, 0x6CDE20 -> 0x6CDCF0(1)
i64 OBJ_RenderRankGet(zd_OBJ* object);                            // 1125, 0x6D0D50: +0x25
void OBJ_RenderRankSet(zd_OBJ* object, i64 rank);                 // 1126, 0x6D0DF0: +0x25

// 1119 / 1154 / 1061 (0x6D05C0 / 0x6D3180 / 0x6CD120): the initial transform's (zd_OBJ_GetInitTransform,
// 0x633B70) position (+0x80), sight (+0x50) and banking (+0x60)
void OBJ_PosInitGet(zd_OBJ* object, core::Vec3* out);
void OBJ_SightInitGet(zd_OBJ* object, core::Vec3* out);

// 1153 (0x6D30D0): the transform's sight (+0x50, after 0x62F340 when the block is out of date, +0x18
// & 0x8000000), as zd_OBJ::zd_SightGet (vt+0x2C) reads it
void OBJ_SightGet(zd_OBJ* object, core::Vec3* out);
void OBJ_BankingInitGet(zd_OBJ* object, core::Vec3* out);
i64 MDF_GetType(zd_MDF* modifier);                                // 655, 0x752EC0: +0x10, the component class
i64 MDF_IDGet(zd_MDF* modifier);                                  // 659, 0x7534A0: +0x14, its header's mu16_ID
i64 OBJ_MdfCountGet(zd_OBJ* object);                              // 1110, 0x6CF9C0: +0x2C
zd_MDF* OBJ_MdfByRankGet(zd_OBJ* object, i64 rank);               // 1109, 0x6CF800: +0x28[rank], null past the end
zd_OBJ* OBJ_Duplicate(zd_OBJ* model);                             // 0x6CE3F0

// 2411 (0x6CE340): OBJ_Duplicate with the model's transform block at that position (0x48F550,
// 0x633320(1, block, 1)), then the copy's initialisation (0x632560)
zd_OBJ* OBJ_DuplicatePosSet(zd_OBJ* model, const core::Vec3* position);

// 1062 (0x6CD210): the axes from a banking and a sight (0xB63390), the position kept (0x62FA40)
// 1055 (0x6CCB90 -> 0x631930): the centre of the object's bounding volume (its components'). [I]
// The engine keeps a volume only for the level's objects (GameObject::volume): zero for another
void OBJ_BVCenterGet(zd_OBJ* object, core::Vec3* out);

// 1057 / 1058 (0x6CCD80 / 0x6CCE10 -> 0x631930's +0x18 / +0xC): the corners of the object's
// bounding box, its own axes from its position. [I] As OBJ_BVCenterGet: zero for an object without
// a volume here
void OBJ_BVMaxGet(zd_OBJ* object, core::Vec3* out);
void OBJ_BVMinGet(zd_OBJ* object, core::Vec3* out);

// 1059, 0x6CCF80: the object's bounding box (0x631930: its modifiers' boxes, vt+0xB4, merged; ±0.2
// without one) through its matrix into viewport `viewport`'s view (0x615560, 0x48AEA0: cam::
// View3Dto2DRect); 1 when a corner is on screen, 0 without an object. [I] The box is the object's
// volume's (its components' vt+0x4C, as OBJ_BVCenterGet's), the run-time objects' none: ±0.2
i64 OBJ_BVView3Dto2DRect(zd_OBJ* object, i64 viewport, core::Vec3* min, core::Vec3* max);
void OBJ_BankingSet(zd_OBJ* object, const core::Vec3* banking, const core::Vec3* sight);

// 1145 (0x6D2900 -> 0x6D2AC0): the object's scale, which its rotation keeps (GameObject::zd_ScaleSet)
void OBJ_ScaleSet(zd_OBJ* object, f32 x, f32 y, f32 z);
zd_OBJ* OBJ_OwnerGet(zd_OBJ* object);  // 2376, 0x6D0480: +0x58's first word
zd_MDF* OBJ_MDFGet(zd_OBJ* object, i64 type, i64 index);          // 0x754850 -> 0x633A10
zd_MDF* OBJ_MDFGetByID(zd_OBJ* object, i64 type, i64 id);         // 0x754830 -> 0x633930
i64 OBJ_MdfCountGetByType(zd_OBJ* object, i64 type);              // 0x6CF9A0 -> 0x633F00
void OBJ_PosSetCut(zd_OBJ* object, const core::Vec3* position);   // 0x6D0730
void OBJ_VecLocalToGlobal(zd_OBJ* object, const core::Vec3* v, core::Vec3* out);  // 0x6D3CA0
void OBJ_VecGlobalToLocal(zd_OBJ* object, const core::Vec3* v, core::Vec3* out);  // 0x6D3AB0
zd_OBJ* MDF_OwnerGet(zd_MDF* modifier);                           // 0x753D60: +0x20
void OBJ_SetViewportVisibility(zd_OBJ* object, i64 value, i64 mask);  // 2409, 0x6D2F10 -> 0x632B40

// The hierarchy: the object follows a father (1091, 0x6CEA60), or no more (1090, 0x6CE9C0); its
// father (1088, 0x6CE960); it takes another's transform (1124, 0x6D0C20)
void OBJ_HieSetFather(zd_OBJ* object, zd_OBJ* father);
zd_OBJ* OBJ_HieGetFather(zd_OBJ* object);
void OBJ_HieResetFather(zd_OBJ* object);

// It moves to another's position (1123, 0x6D0C70)
void OBJ_Rejoin(zd_OBJ* object, zd_OBJ* to);
void OBJ_RejoinAndOrient(zd_OBJ* object, zd_OBJ* to);

// The rotations in radians, X then Y then Z, each skipped at 0, scaled while an event modifier
// applies its tracks (eve::zd_eventCueScale): about the object's own axes (1135, 0x6D1A00; the
// SCR's OBJ_RotateLocalX/Y/Z 0x6D1820/0x6D18F0/0x6D19C0 give one angle), or the axes of its space,
// the world's or its father's (1131, 0x6D1500; OBJ_RotateGlobalZ 0x6D14C0)
void OBJ_RotateLocal(zd_OBJ* object, f32 x, f32 y, f32 z);
void OBJ_RotateGlobal(zd_OBJ* object, f32 x, f32 y, f32 z);

// A modifier's parameters: the key the modifier's class answers is param | index << 16.
f32 MDF_Getf(zd_MDF* modifier, i64 param, i64 index);                 // 0x753020 -> vt+0x8C
void MDF_Setf(zd_MDF* modifier, i64 param, i64 index, f32 value);     // 0x7540F0 -> vt+0x80
void MDF_Seti(zd_MDF* modifier, i64 param, i64 index, i64 value);     // 0x7542A0 -> vt+0x7C
void MDF_Setv(zd_MDF* modifier, i64 param, i64 index, const core::Vec3* value); // 671, 0x7545E0 -> vt+0x84
i64 MDF_Geti(zd_MDF* modifier, i64 param, i64 index);                 // 657, 0x7531D0 -> vt+0x88

// The OBJ_ and MDF_ natives' stack wrappers, which 0xB7E6E0 registers for the scripts (the ...FFFF
// words): on ultraobj's object and ultramdf's modifier (scr::Evaluator::takeObject, takeModifier)
void zd_ScrRegister(scr::Registry& registry);

}  // namespace obj
