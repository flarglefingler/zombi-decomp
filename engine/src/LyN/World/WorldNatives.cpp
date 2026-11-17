#include "World/WorldNatives.h"

#include "Objects/ObjectModifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"
#include "Objects/GameObject.h"

// WorldNatives (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   WorldNatives.cpp                  (no class of its own)
//   QueryFilters.cpp                  (no class of its own)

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

void QueryFilters::add(u32 id, u32 a, u32 b, u32 c, u32 d) {
    // 0x63C7C0 (a list holds 16 filters, 0x140 bytes: [I] a 17th would write into the next list in the exe)
    const u32 type = id & 0xFFFF;
    if (type < 5) lists_[type].push_back({id, a, b, c, d});
}

void QueryFilters::clear() {
    // 0x63C8C0 (and DAT_00DAC49C = 0, a filter context's other user: not mirrored)
    for (auto& l : lists_) l.clear();
}

bool QueryFilters::objectPasses(const LyN::Objects::GameObject& object) const {
    // 0x63CDB0, each object filter in turn (the first that fails ends it). `has(c)` is 0x633D90's
    // lookup of a modifier of class c (c & 0xFFFF) in the object. An object is a 32-bit address in
    // the exe: a filter's object values are its handle's low word here.
    const u32 self = u32(reinterpret_cast<uintptr_t>(static_cast<const OBJ*>(&object)));
    auto has = [&](u32 c) { return object.modifierCount(c & 0xFFFF) != 0; };

    for (const Filter& f : lists_[0]) {
        switch (f.id) {
            case 0x10000:  // has a modifier of class a
                if (!has(f.a)) return false;
                break;
            case 0x20000:  // of class a or b
                if (!has(f.b) && !has(f.a)) return false;
                break;
            case 0x30000:  // a, b or c
                if (!has(f.c) && !has(f.b) && !has(f.a)) return false;
                break;
            case 0x40000:  // a, b, c or d
                if (!has(f.d) && !has(f.c) && !has(f.b) && !has(f.a)) return false;
                break;
            case 0x50000:  // custom bits (+0x20): none of b's, and some of a's unless a is all ones
                if ((object.customBits & f.b) != 0) return false;
                if ((object.customBits & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x60000:  // custom bits equal a
                if (object.customBits != f.a) return false;
                break;
            case 0x70000:  // run-time flags (+0x18), as 0x50000
                if ((object.flags & f.b) != 0) return false;
                if ((object.flags & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x80000:  // control flags (+0x14), as 0x50000
                if ((object.control & f.b) != 0) return false;
                if ((object.control & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x90000:  // left out: the object a ...
                if (self == f.a) return false;
                break;
            case 0xA0000:  // ... a or b
                if (self == f.b || self == f.a) return false;
                break;
            case 0xB0000:  // ... a, b or c
                if (self == f.c || self == f.b || self == f.a) return false;
                break;
            case 0xC0000:  // ... a, b, c or d
                if (self == f.d || self == f.c || self == f.b || self == f.a) return false;
                break;
            case 0xD0000:  // left out when it has a modifier of class a
                if (has(f.a)) return false;
                break;
            case 0xE0000:  // ... of both classes a and b
                if (has(f.b) && has(f.a)) return false;
                break;
            case 0xF0000:  // ... of classes a, b and c
                if (has(f.c) && has(f.b) && has(f.a)) return false;
                break;
            case 0x100000:  // ... of classes a, b, c and d
                if (has(f.d) && has(f.c) && has(f.b) && has(f.a)) return false;
                break;
            default:
                break;
        }
    }

    return true;
}

bool QueryFilters::modifierPasses(const LyN::Objects::Modifier& m) const {
    // 0x63CBF0: the modifier's class (+0x10) and ID (+0x14, a u16) against each modifier filter
    const u32 cls = m.type();
    for (const Filter& f : lists_[1]) {
        switch (f.id) {
            case 0x10001:
                if (cls != f.a) return false;
                break;
            case 0x20001:
                if (cls != f.b && cls != f.a) return false;
                break;
            case 0x30001:
                if (cls != f.c && cls != f.b && cls != f.a) return false;
                break;
            case 0x40001:
                if (cls != f.d && cls != f.c && cls != f.b && cls != f.a) return false;
                break;
            case 0x50001:
                // (and the modifier's vt+0x2C(b, c, d): [I] not traced, passes)
                if (cls != f.a) return false;
                break;
            case 0x90001:
                if (u32(u16(m.id())) != f.a) return false;
                break;
            default:
                break;
        }
    }

    return true;
}

QueryFilters& queryFilters() {
    static QueryFilters filters;
    return filters;
}

}  // namespace LyN::World
