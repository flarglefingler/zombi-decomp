#pragma once

#include <functional>
#include <vector>

#include "abi/handles.h"

// The DLL's helpers that drive the material animation instances of an object's visuals by group: the
// group (+0x14) of a sub-material library's layers is the "channel" the gamecode switches (rain, blood,
// putrefaction...; docs/gameplay/gore.md 7.1, docs/formats/material.md, Material animation instances).
// 0x1005C470 runs a list of calls on every level of that group, 0x10010E20 switches them on or off; the
// player's close headshot blood uses both on the weapon in hand (0x100DC660), the weapons' pickup and
// highlight their own (0x1005F1C0, 0x100E1EF0, 0x101DFB80). Unnamed in the DLL: zd_ names.
namespace rabbids {

// A call on a matching level (the DLL's functors, vt+0(instance, level); a list of them is its
// vtable 0x103207B4's, whose vt+4, 0x1005CC60, runs each in order)
using zd_MatAnimCall = std::function<void(i64 inst, i64 level)>;

// 0x1005C470(object, index, group, calls, first): the object's visual modifier `index` (−1: each from the
// first, OBJ_MDFGet class 3, until there's none), each entry of its .mat (VIS_MaterialGet,
// MAT_SubCountGet): its instance (MATANIM_CreateInstanceAnim) and, for each of the instance's levels
// (MATANIM_GetInt 0x10000002) whose group the .mat gives as `group` (MATANIM_CustomBitsGet), the calls in
// order; `first` stops at the first match. How many levels matched.
i32 zd_MatAnimGroupApply(zd_OBJ* object, i64 index, i64 group, const std::vector<zd_MatAnimCall>& calls, bool first);

// 0x10010E20(object, index, group, on, first): the same, each matching level switched on or off
// (MATANIM_SetInt 0x10000001, the value 32-bit)
i32 zd_MatAnimGroupEnable(zd_OBJ* object, i64 index, i64 group, bool on, bool first);

// The functors: vtable 0x103207AC (0x1005CC30: MATANIM_SetInt(instance, level, +0x10, +8)) and 0x103207B0
// (0x1005CBF0: MATANIM_SetFloat(instance, level, +8, +4))
zd_MatAnimCall zd_MatAnimSetIntCall(i64 param, i32 value);
zd_MatAnimCall zd_MatAnimSetFloatCall(i64 param, f32 value);

}  // namespace rabbids
