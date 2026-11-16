#include "World/WorldNatives.h"

#include "Objects/modifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"

namespace LyN::World {

namespace {
Objects* g_world = nullptr;  // PTR_DAT_00D32724
}

void nativesSet(Objects* world) { g_world = world; }
Objects* nativesWorld() { return g_world; }

i64 ViD_SectoUpdateApply(const Gear::Vec3* position, i64 max, i64, u32* previous, i64 previousCount) {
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

OBJ* OBJ_IsLoaded(i64 key) {
    if (!g_world || !key) return nullptr;
    LyN::Objects::GameObject* o = g_world->levelObject(u32(key), false);
    return o;  // (a GameObject is its OBJ)
}

OBJ* LST_ObjectGet(i64 list, i64 world, i64 index, i64) {
    if (!g_world || world != 0 || list < 0 || index < 0) return nullptr;
    return g_world->listObject(u32(list), size_t(index));
}

i64 LST_ObjectNbGet(i64 list, i64 world) {
    if (!g_world || world != 0 || list < 0) return 0;
    return i64(g_world->listCount(u32(list)));
}

MDF* WOR_MDFGetByID(i64 type, i64 id) {
    LyN::Objects::Modifier* m = g_world ? g_world->worldModifierById(u32(u16(type)), i32(id)) : nullptr;
    return m ? m->handle() : nullptr;
}

i64 WOR_CountGet() { return g_world ? i64(g_world->worldCount()) : 0; }

MDF* WOR_MDFGetByIndex(i64 world, i64 type, i64 index) {
    LyN::Objects::Modifier* m =
        g_world && world >= 0 ? g_world->worldModifierAt(size_t(world), u32(u16(type)), i32(index)) : nullptr;
    return m ? m->handle() : nullptr;
}

i64 WOR_PauseIsActive(i64 level, i64 second) {
    // 0x6B3160: the world's flags +8 & 0x1000 for (0, 0), & 0x2000 for (1, 0), else false
    if (!g_world || second != 0 || (level != 0 && level != 1)) return 0;
    return g_world->paused(i32(level)) ? 1 : 0;
}

void scrRegister(LyN::Script::Registry& r) {
    r.add(0x3AB7FFFF, [](LyN::Script::Evaluator& e) {  // 0x7555B0 -> 0x755780 -> 0x6A2980: WOR_GetMdfWorScript
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR world modifier has no host");
        const i32 index = i32(e.popWord());
        const u32 type = e.popWord() & 0xFFFFu;

        // 0x755780 checks bit 0x40 on its selected SCR world modifier, then 0x6A2980 indexes
        // that modifier's own world by type and ordinal
        const u32 script = e.takeModifier();
        LyN::Objects::Modifier* source = env->modifier(script);
        if (!source || source != env->scriptModifier())
            return LyN::Script::NativeResult::stop("SCR world modifier source is unresolved");
        e.pushWord(env->handle(env->world().worldModifierByIndex(source->objectKey(), type, index)));

        return LyN::Script::NativeResult{};
    });

    r.add(0x3AABFFFF, [](LyN::Script::Evaluator& e) {  // 0x755890 -> 0x6CC350: WOR_MDFGetByID(type, id)
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR WOR_MDFGetByID has no world host");
        const i32 id = i32(e.popWord());
        const u32 type = e.popWord() & 0xFFFFu;

        // the last matching world's own modifier
        e.pushWord(env->handle(env->world().worldModifierById(type, id)));
        return LyN::Script::NativeResult{};
    });

    r.add(0x2777FFFF, [](LyN::Script::Evaluator& e) {  // 0x6B30C0 -> 0x6B3160: WOR_PauseIsActive(level)
        LyN::Script::Environment* env = e.environment();
        if (!env) return LyN::Script::NativeResult::stop("SCR world pause has no host");
        const i32 level = i32(e.popWord());

        // only levels 0 and 1 read the world's pause bits
        e.pushWord((level == 0 || level == 1) && env->world().paused(level) ? 1u : 0u);
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::World
