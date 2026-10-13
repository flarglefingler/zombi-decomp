#include "wor/natives.h"

#include "wor/objects.h"

namespace wor {

namespace {
Objects* g_world = nullptr;  // PTR_DAT_00D32724
}

void nativesSet(Objects* world) { g_world = world; }
Objects* nativesWorld() { return g_world; }

i64 ViD_SectoUpdateApply(const core::Vec3* position, i64 max, i64, u32* previous, i64 previousCount) {
    if (!g_world || !position || !previous || max <= 0 || previousCount < 0) return previousCount;
    return g_world->sectorUpdateApply(*position, u32(max), previous, u32(previousCount));
}

void WOR_PauseApply(i64 level, i64, i64 now, i64 flag) {
    // 0x6B3060
    if (!g_world) return;
    g_world->unpauseDeferredSet(0);  // +0x760C
    if (now == 0 && flag == 0) {
        g_world->pauseDeferredSet(i32(level) + 1);  // +0x7608
        return;
    }
    g_world->pauseDeferredSet(0);
    g_world->pauseApply(i32(level));  // 0x601720
}

void WOR_UnPauseApply(i64 level, i64, i64 now, i64 flag) {
    // 0x6B3970
    if (!g_world) return;
    g_world->pauseDeferredSet(0);  // +0x7608
    if (now == 0 && flag == 0) {
        g_world->unpauseDeferredSet(i32(level) + 1);  // +0x760C
        return;
    }
    g_world->unpauseDeferredSet(0);
    g_world->unpauseApply(i32(level));  // 0x6021F0
}

void WOR_Reinit() {
    // 0x6B3650: +0x7600 = 1
    if (g_world) g_world->reinitRequest();
}

zd_OBJ* OBJ_IsLoaded(i64 key) {
    if (!g_world || !key) return nullptr;
    obj::GameObject* o = g_world->levelObject(u32(key), false);
    return o;  // (a GameObject is its zd_OBJ)
}

zd_OBJ* LST_ObjectGet(i64 list, i64 world, i64 index, i64) {
    if (!g_world || world != 0 || list < 0 || index < 0) return nullptr;
    return g_world->listObject(u32(list), size_t(index));
}

i64 LST_ObjectNbGet(i64 list, i64 world) {
    if (!g_world || world != 0 || list < 0) return 0;
    return i64(g_world->listCount(u32(list)));
}

zd_MDF* WOR_MDFGetByID(i64 type, i64 id) {
    obj::Modifier* m = g_world ? g_world->worldModifierById(u32(u16(type)), i32(id)) : nullptr;
    return m ? m->handle() : nullptr;
}

i64 WOR_PauseIsActive(i64 level, i64 second) {
    // 0x6B3160: the world's flags +8 & 0x1000 for (0, 0), & 0x2000 for (1, 0), else false
    if (!g_world || second != 0 || (level != 0 && level != 1)) return 0;
    return g_world->paused(i32(level)) ? 1 : 0;
}

}  // namespace wor
