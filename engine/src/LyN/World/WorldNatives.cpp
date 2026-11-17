#include "World/WorldNatives.h"

#include "Objects/ObjectModifier.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"
#include "Objects/GameObject.h"

// WorldNatives (source): the WOR_* natives and the world's query filters.
//   The natives act on the world set with nativesSet (PTR_DAT_00D32724): the pause, unpause and reinit, the
//   sector update, the world-modifier and object-list queries, and the script wrappers (scrRegister).
//   QueryFilters keeps the filters SCR_AddFilter queues for the next zone or ray query and tests the objects and
//   modifiers against them (objectPasses, modifierPasses).
// Was: natives.cpp (the natives), query_filters.cpp (QueryFilters).
// Docs: docs/gameplay/flow/scripts.md (the WOR_* wrappers), docs/engine.md (the World and Script modules),
// docs/deviations.md T22 and T26.

namespace LyN::World {

namespace {

Objects* g_world = nullptr;  // PTR_DAT_00D32724

// A modifier class and a filter's type are the integer's low 16 bits
constexpr u32 kClassMask = 0xFFFF;
constexpr u32 kFilterTypeMask = 0xFFFF;

// "All ones" in a filter's mask value a: the flags and custom bits test passes without any of a's bits set
constexpr u32 kAllBits = 0xFFFFFFFFu;

// The lists of QueryFilters: the filter type is the index (types 2 to 4 have a list too, nothing queues them)
constexpr u32 kObjectFilters = 0;
constexpr u32 kModifierFilters = 1;

// The AI-native words 0xB7E6E0 registers for the scripts (the ...FFFF words)
constexpr u32 kScriptWorldModifierByIndex = 0x3AB7FFFF;  // WOR_GetMdfWorScript (0x7555B0)
constexpr u32 kScriptWorldModifierById = 0x3AABFFFF;     // WOR_MDFGetByID (0x755890)
constexpr u32 kScriptPauseIsActive = 0x2777FFFF;         // WOR_PauseIsActive (0x6B30C0)

// The object filter ids (type 0, 0x63CDB0). a, b, c, d are the filter's four values.
constexpr u32 kQueryObjectHasClassA = 0x10000;                // has a modifier of class a
constexpr u32 kQueryObjectHasClassAOrB = 0x20000;             // of class a or b
constexpr u32 kQueryObjectHasClassAOrBOrC = 0x30000;          // a, b or c
constexpr u32 kQueryObjectHasClassAOrBOrCOrD = 0x40000;       // a, b, c or d
constexpr u32 kQueryObjectCustomBits = 0x50000;               // custom bits (+0x20): none of b's, some of a's
constexpr u32 kQueryObjectCustomBitsEqual = 0x60000;          // custom bits equal a
constexpr u32 kQueryObjectRunTimeFlags = 0x70000;             // run-time flags (+0x18), as 0x50000
constexpr u32 kQueryObjectControlFlags = 0x80000;             // control flags (+0x14), as 0x50000
constexpr u32 kQueryObjectLeaveOutA = 0x90000;                // left out: the object a ...
constexpr u32 kQueryObjectLeaveOutAOrB = 0xA0000;             // ... a or b
constexpr u32 kQueryObjectLeaveOutAOrBOrC = 0xB0000;          // ... a, b or c
constexpr u32 kQueryObjectLeaveOutAOrBOrCOrD = 0xC0000;       // ... a, b, c or d
constexpr u32 kQueryObjectLeaveOutClassA = 0xD0000;           // left out when it has a modifier of class a
constexpr u32 kQueryObjectLeaveOutClassesAAndB = 0xE0000;     // ... of both classes a and b
constexpr u32 kQueryObjectLeaveOutClassesAToC = 0xF0000;      // ... of classes a, b and c
constexpr u32 kQueryObjectLeaveOutClassesAToD = 0x100000;     // ... of classes a, b, c and d

// The modifier filter ids (type 1, 0x63CBF0)
constexpr u32 kQueryModifierClassA = 0x10001;         // of class a
constexpr u32 kQueryModifierClassAOrB = 0x20001;      // of class a or b
constexpr u32 kQueryModifierClassAOrBOrC = 0x30001;   // a, b or c
constexpr u32 kQueryModifierClassAToD = 0x40001;      // a, b, c or d
constexpr u32 kQueryModifierClassAVirtual = 0x50001;  // of class a and its vt+0x2C(b, c, d)
constexpr u32 kQueryModifierIdA = 0x90001;            // of ID a (its mu16_ID, +0x14)

}  // namespace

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
    LyN::Objects::GameObject* object = g_world->levelObject(u32(key), false);
    return object;  // (a GameObject is its OBJ)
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
    LyN::Objects::Modifier* modifier = g_world ? g_world->worldModifierById(u32(u16(type)), i32(id)) : nullptr;
    return modifier ? modifier->handle() : nullptr;
}

i64 WOR_CountGet() { return g_world ? i64(g_world->worldCount()) : 0; }

MDF* WOR_MDFGetByIndex(i64 world, i64 type, i64 index) {
    LyN::Objects::Modifier* modifier =
        g_world && world >= 0 ? g_world->worldModifierAt(size_t(world), u32(u16(type)), i32(index)) : nullptr;
    return modifier ? modifier->handle() : nullptr;
}

i64 WOR_PauseIsActive(i64 level, i64 second) {
    // 0x6B3160: the world's flags +8 & 0x1000 for (0, 0), & 0x2000 for (1, 0), else false
    if (!g_world || second != 0 || (level != 0 && level != 1)) return 0;
    return g_world->paused(i32(level)) ? 1 : 0;
}

void scrRegister(LyN::Script::Registry& registry) {
    // 0x7555B0 -> 0x755780 -> 0x6A2980: WOR_GetMdfWorScript
    registry.add(kScriptWorldModifierByIndex, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR world modifier has no host");
        const i32 index = i32(evaluator.popWord());
        const u32 type = evaluator.popWord() & kClassMask;

        // 0x755780 checks bit 0x40 on its selected SCR world modifier, then 0x6A2980 indexes
        // that modifier's own world by type and ordinal
        const u32 script = evaluator.takeModifier();
        LyN::Objects::Modifier* source = environment->modifier(script);
        if (!source || source != environment->scriptModifier())
            return LyN::Script::NativeResult::stop("SCR world modifier source is unresolved");
        evaluator.pushWord(
            environment->handle(environment->world().worldModifierByIndex(source->objectKey(), type, index)));

        return LyN::Script::NativeResult{};
    });

    // 0x755890 -> 0x6CC350: WOR_MDFGetByID(type, id)
    registry.add(kScriptWorldModifierById, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR WOR_MDFGetByID has no world host");
        const i32 id = i32(evaluator.popWord());
        const u32 type = evaluator.popWord() & kClassMask;

        // the last matching world's own modifier
        evaluator.pushWord(environment->handle(environment->world().worldModifierById(type, id)));
        return LyN::Script::NativeResult{};
    });

    // 0x6B30C0 -> 0x6B3160: WOR_PauseIsActive(level)
    registry.add(kScriptPauseIsActive, [](LyN::Script::Evaluator& evaluator) {
        LyN::Script::Environment* environment = evaluator.environment();
        if (!environment) return LyN::Script::NativeResult::stop("SCR world pause has no host");
        const i32 level = i32(evaluator.popWord());

        // only levels 0 and 1 read the world's pause bits
        evaluator.pushWord((level == 0 || level == 1) && environment->world().paused(level) ? 1u : 0u);
        return LyN::Script::NativeResult{};
    });
}

void QueryFilters::add(u32 id, u32 a, u32 b, u32 c, u32 d) {
    // 0x63C7C0 (a list holds 16 filters, 0x140 bytes: [I] a 17th would write into the next list in the exe)
    const u32 type = id & kFilterTypeMask;
    if (type < kTypeCount) lists_[type].push_back({id, a, b, c, d});
}

void QueryFilters::clear() {
    // 0x63C8C0 (and DAT_00DAC49C = 0, a filter context's other user: not mirrored)
    for (auto& list : lists_) list.clear();
}

bool QueryFilters::objectPasses(const LyN::Objects::GameObject& object) const {
    // 0x63CDB0, each object filter in turn (the first that fails ends it). `has(c)` is 0x633D90's
    // lookup of a modifier of class c (c & 0xFFFF) in the object. An object is a 32-bit address in
    // the exe: a filter's object values are its handle's low word here.
    const u32 self = u32(reinterpret_cast<uintptr_t>(static_cast<const OBJ*>(&object)));
    auto has = [&](u32 modifierClass) { return object.modifierCount(modifierClass & kClassMask) != 0; };

    for (const Filter& filter : lists_[kObjectFilters]) {
        switch (filter.id) {
            case kQueryObjectHasClassA:  // has a modifier of class a
                if (!has(filter.a)) return false;
                break;
            case kQueryObjectHasClassAOrB:  // of class a or b
                if (!has(filter.b) && !has(filter.a)) return false;
                break;
            case kQueryObjectHasClassAOrBOrC:  // a, b or c
                if (!has(filter.c) && !has(filter.b) && !has(filter.a)) return false;
                break;
            case kQueryObjectHasClassAOrBOrCOrD:  // a, b, c or d
                if (!has(filter.d) && !has(filter.c) && !has(filter.b) && !has(filter.a)) return false;
                break;
            case kQueryObjectCustomBits:  // custom bits (+0x20): none of b's, and some of a's unless a is all ones
                if ((object.customBits & filter.b) != 0) return false;
                if ((object.customBits & filter.a) == 0 && filter.a != kAllBits) return false;
                break;
            case kQueryObjectCustomBitsEqual:  // custom bits equal a
                if (object.customBits != filter.a) return false;
                break;
            case kQueryObjectRunTimeFlags:  // run-time flags (+0x18), as 0x50000
                if ((object.flags & filter.b) != 0) return false;
                if ((object.flags & filter.a) == 0 && filter.a != kAllBits) return false;
                break;
            case kQueryObjectControlFlags:  // control flags (+0x14), as 0x50000
                if ((object.control & filter.b) != 0) return false;
                if ((object.control & filter.a) == 0 && filter.a != kAllBits) return false;
                break;
            case kQueryObjectLeaveOutA:  // left out: the object a ...
                if (self == filter.a) return false;
                break;
            case kQueryObjectLeaveOutAOrB:  // ... a or b
                if (self == filter.b || self == filter.a) return false;
                break;
            case kQueryObjectLeaveOutAOrBOrC:  // ... a, b or c
                if (self == filter.c || self == filter.b || self == filter.a) return false;
                break;
            case kQueryObjectLeaveOutAOrBOrCOrD:  // ... a, b, c or d
                if (self == filter.d || self == filter.c || self == filter.b || self == filter.a) return false;
                break;
            case kQueryObjectLeaveOutClassA:  // left out when it has a modifier of class a
                if (has(filter.a)) return false;
                break;
            case kQueryObjectLeaveOutClassesAAndB:  // ... of both classes a and b
                if (has(filter.b) && has(filter.a)) return false;
                break;
            case kQueryObjectLeaveOutClassesAToC:  // ... of classes a, b and c
                if (has(filter.c) && has(filter.b) && has(filter.a)) return false;
                break;
            case kQueryObjectLeaveOutClassesAToD:  // ... of classes a, b, c and d
                if (has(filter.d) && has(filter.c) && has(filter.b) && has(filter.a)) return false;
                break;
            default:
                break;
        }
    }

    return true;
}

bool QueryFilters::modifierPasses(const LyN::Objects::Modifier& modifier) const {
    // 0x63CBF0: the modifier's class (+0x10) and ID (+0x14, a u16) against each modifier filter
    const u32 modifierClass = modifier.type();
    for (const Filter& filter : lists_[kModifierFilters]) {
        switch (filter.id) {
            case kQueryModifierClassA:
                if (modifierClass != filter.a) return false;
                break;
            case kQueryModifierClassAOrB:
                if (modifierClass != filter.b && modifierClass != filter.a) return false;
                break;
            case kQueryModifierClassAOrBOrC:
                if (modifierClass != filter.c && modifierClass != filter.b && modifierClass != filter.a) return false;
                break;
            case kQueryModifierClassAToD:
                if (modifierClass != filter.d && modifierClass != filter.c && modifierClass != filter.b &&
                    modifierClass != filter.a)
                    return false;
                break;
            case kQueryModifierClassAVirtual:
                // (and the modifier's vt+0x2C(b, c, d): [I] not traced, passes)
                if (modifierClass != filter.a) return false;
                break;
            case kQueryModifierIdA:
                if (u32(u16(modifier.id())) != filter.a) return false;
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
