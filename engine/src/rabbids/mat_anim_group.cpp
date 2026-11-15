#include "rabbids/mat_anim_group.h"

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {

constexpr i64 kComponentVisual = 3;
constexpr i64 kLevelCount = 0x10000002;
constexpr i64 kLevelEnable = 0x10000001;

}  // namespace

i32 zd_MatAnimGroupApply(zd_OBJ* object, i64 index, i64 group, const std::vector<zd_MatAnimCall>& calls, bool first) {
    // 0x1005C470
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 matched = 0;
    i64 visual = index < 0 ? 0 : index;
    zd_MDF* mdf = ai.OBJ_MDFGet(object, kComponentVisual, visual);
    bool stop = false;
    while (mdf) {
        const i64 subs = ai.MAT_SubCountGet(ai.VIS_MaterialGet(mdf));
        for (i64 sub = 0; sub < subs; sub++) {
            const i64 inst = ai.MATANIM_CreateInstanceAnim(mdf, sub);
            const i64 levels = ai.MATANIM_GetInt(inst, 0, kLevelCount);  // (-1 without an instance: none)
            for (i64 level = 0; !stop && level < levels; level++) {
                if (ai.MATANIM_CustomBitsGet(mdf, sub, level) != group) continue;
                for (const zd_MatAnimCall& call : calls) call(inst, level);  // the list's vt+4, 0x1005CC60
                matched++;
                if (first) stop = true;
            }

            if (stop) break;
        }

        if (index >= 0) break;  // one visual
        mdf = ai.OBJ_MDFGet(object, kComponentVisual, ++visual);
        if (stop) break;
    }

    return matched;
}

i32 zd_MatAnimGroupEnable(zd_OBJ* object, i64 index, i64 group, bool on, bool first) {
    // 0x10010E20: 0x1005C470's walk with the switch in place of the calls
    return zd_MatAnimGroupApply(object, index, group, {zd_MatAnimSetIntCall(kLevelEnable, on ? 1 : 0)}, first);
}

zd_MatAnimCall zd_MatAnimSetIntCall(i64 param, i32 value) {
    // 0x1005CC30: the level as 32-bit, as the DLL pushes it
    return [param, value](i64 inst, i64 level) { g_AIFunctionTable->MATANIM_SetInt(inst, i32(level), param, value); };
}

zd_MatAnimCall zd_MatAnimSetFloatCall(i64 param, f32 value) {
    // 0x1005CBF0
    return [param, value](i64 inst, i64 level) { g_AIFunctionTable->MATANIM_SetFloat(inst, level, param, value); };
}

}  // namespace rabbids
