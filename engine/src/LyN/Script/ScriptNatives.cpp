#include "Script/ScriptNatives.h"

#include <array>
#include <cstring>
#include <stdexcept>

#include "Abi/Reflection.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/AiNativeModifier.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "Script/Registry.h"
#include "World/Objects.h"
#include "World/QueryFilters.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Script {
namespace {

// DAT_00DA7338: SCR_MainActorGet/Set/Clear's pointers. No call to Set or Clear is reachable from
// the shipped DLL or exe outside their unused script wrappers, so its zero-initialised slots stay
// empty. [I] Four slots: the exe has no bound check.
std::array<u32, 4> g_mainActors{};

// ZOMBI.exe 0x680C20, also the DLL's 0x1000B040. Use the engine's own copy of the hash so the
// SCR dispatcher does not link to the gamecode reflection implementation. Its width argument is
// 0x20 from 0x6688B0 (0x668916 PUSH 0x20); per character the 64-bit h·61 (__allmul) is XORed with
// MOVSX c − 0x20 sign-extended to 64 bits by CDQ (0x680C69..0x680C73), then h = low32(p ^ (p >> 32))
// with the high word cleared and masked by (1 << 32) − 1.
u32 methodHash(std::string_view name) {
    u32 hash = 0;
    for (const char c : name) {
        const u64 value = (u64(hash) * 61) ^ u64(i64(static_cast<signed char>(c)) - 32);
        hash = u32(value >> 32) ^ u32(value);
    }

    return hash;
}

}  // namespace

void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d) {
    // 0x667E20 -> 0x63C7C0 on the world's context (the AI's 64-bit values' low words)
    LyN::World::queryFilters().add(u32(filter), u32(a), u32(b), u32(c), u32(d));
}

OBJ* SCR_ObjRefResolve(OBJRef* ref) { return LyN::Objects::GameObject::resolve(ref); }

void mainActorsClear() { g_mainActors = {}; }

i32 SCR_CallAINativeOperation(LyN::Objects::GameObject& object, const LyN::AiNative::ClassRegistrator& classes,
                              std::string_view name, std::span<u8> stock) {
    if (stock.size() != 0x8c) return -1;
    const u32 operation = methodHash(name);
    for (const auto& item : object.modifiers()) {
        if (item->type() != LyN::AiNative::kComponent) continue;
        const auto* modifier = dynamic_cast<const LyN::AiNative::Modifier*>(item.get());
        if (!modifier || !modifier->model()) continue;
        const u32 classHash = methodHash(modifier->component().className);
        const reflx::Method* method = classes.method(classHash, operation);
        if (!method || !method->function) continue;
        const reflx::MethodParams params{stock.data(), 0x8c, 0xA423B612u, false};

        return method->function(modifier->model(), &params);
    }

    return -1;
}

void scrRegister(Registry& r) {
    r.add(0x1BE80000, [](Evaluator& e) {  // 0x66E5A0 -> 0x66E5F0 -> 0x618010: SCR_ResetStock
        const Evaluator::Address stock = e.popAddress();
        if (stock.size < 0x8c) throw std::runtime_error("SCR stock is smaller than 140 bytes");
        if (!stock.writable) throw std::runtime_error("SCR stock is not writable");
        std::memset(stock.bytes, 0, 0x8c);

        return NativeResult{};
    });

    // SCR_RuleUnPause / SCR_RulePause (0x66EAF0 / 0x66E900): the rule literal's name, resolved
    // against the current model on first use (0x6EF000, RuleControl)
    for (const u32 word : {0x1BDA0000u, 0x1BDB0000u}) {
        r.add(word, [word](Evaluator& e) {
            if (!e.ruleControl()) return NativeResult::stop("SCR rule control has no model host");
            const Evaluator::Address ref = e.popAddress();
            if (ref.size < 64) throw std::runtime_error("SCR rule reference is too small");
            const auto end = static_cast<const u8*>(std::memchr(ref.bytes, 0, 64));
            if (!end) throw std::runtime_error("SCR rule name is unterminated");
            const std::string_view name(reinterpret_cast<const char*>(ref.bytes), size_t(end - ref.bytes));
            if (word == 0x1BDA0000u)
                e.ruleControl()->unpause(name);
            else
                e.ruleControl()->pause(name);

            return NativeResult{};
        });
    }

    r.add(0x1BE10000, [](Evaluator& e) {  // 0x66E860: SCR_RulePauseMe, the running rule
        if (!e.ruleControl()) return NativeResult::stop("SCR rule control has no model host");
        e.ruleControl()->pauseCurrent();
        return NativeResult{};
    });

    r.add(0x1BC00000, [](Evaluator& e) {  // 0x672A10: SCR_TrackCurStop, the current function slot and its PC
        if (!e.trackControl()) return NativeResult::stop("SCR track control has no model host");
        e.trackControl()->stopCurrentTrack();
        return NativeResult{};
    });

    r.add(0x1BBE0000, [](Evaluator& e) {  // 0x672840: SCR_TrackCurChangeNow, an EFC key into the slot
        if (!e.trackControl()) return NativeResult::stop("SCR track control has no model host");
        e.trackControl()->changeCurrentTrack(e.popWord());
        return NativeResult{};
    });

    r.add(0x1BC20000, [](Evaluator& e) {  // 0x66DBB0: SCR_MdfMe, the frame's +0x24014
        Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR current modifier has no world host");
        const auto modifier = env->script();
        if (!modifier) return NativeResult::stop("SCR current modifier is unresolved");
        e.pushWord(*modifier);

        return NativeResult{};
    });

    r.add(0x1BC50000, [](Evaluator& e) {  // 0x66DB00 -> 0x66DB30: SCR_MainActorSet(slot, actor)
        const u32 actor = e.popWord();
        const i32 slot = i32(e.popWord());
        if (slot < 0 || size_t(slot) >= g_mainActors.size())
            return NativeResult::stop("SCR main actor slot is invalid");
        g_mainActors[size_t(slot)] = actor;

        return NativeResult{};
    });

    r.add(0x1BC60000, [](Evaluator& e) {  // 0x66D990 -> 0x66D9C0: SCR_MainActorClear(slot)
        const i32 slot = i32(e.popWord());
        if (slot < 0 || size_t(slot) >= g_mainActors.size())
            return NativeResult::stop("SCR main actor slot is invalid");
        g_mainActors[size_t(slot)] = 0;

        return NativeResult{};
    });

    r.add(0x1BC70000, [](Evaluator& e) {  // 0x66DA00 -> 0x66DA80: SCR_MainActorGet(slot)
        const i32 slot = i32(e.popWord());
        if (slot < 0 || size_t(slot) >= g_mainActors.size())
            return NativeResult::stop("SCR main actor slot is invalid");
        e.pushWord(g_mainActors[size_t(slot)]);

        return NativeResult{};
    });

    r.add(0x222E0000, [](Evaluator& e) {  // 0x66E120 -> 0x606D50: SCR_ObjRefResolve
        Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR object reference has no world host");
        const auto object = env->objectRef(e.popWord());
        if (!object) return NativeResult::stop("SCR object reference is unresolved");
        e.pushWord(*object);

        return NativeResult{};
    });

    r.add(0x1C050000, [](Evaluator& e) {  // 0x6687B0 -> 0x6688B0: SCR_CallAINativeOperation
        Environment* env = e.environment();
        if (!env) return NativeResult::stop("SCR AI native has no world host");
        const Evaluator::Address stock = e.popAddress();
        if (stock.size < 0x8c) throw std::runtime_error("SCR AI native stock is invalid");
        const std::string_view method = e.popNarrowString();  // 0x6687B0: **name
        const u32 selected = e.takeObject();  // 0x6687B0 copies the saved context into the current slot

        // 0x6688B0 receives the selected SCR object context. The PC has already loaded the
        // level's objects; the host takes a placed object in on demand (T22) before searching
        // class 69.
        LyN::Objects::GameObject* target = env->object(selected);
        const std::span<u8> bytes{stock.bytes, 0x8c};
        const i32 result = target ? SCR_CallAINativeOperation(*target, env->world().classes(), method, bytes) : -1;

        if (Gear::traceOn(Gear::Channel::Scr)) {
            if (method == "Test_ActorPivotInBV") {
                u32 zone = 0;
                std::memcpy(&zone, bytes.data() + 0x28, 4);
                Gear::trace(Gear::Channel::Scr, "SCR AI %08X %.*s zone %08X -> %d\n", selected, int(method.size()),
                            method.data(), zone, result);
            } else {
                Gear::trace(Gear::Channel::Scr, "SCR AI %08X %.*s -> %d\n", selected, int(method.size()), method.data(),
                            result);
            }
        }

        e.pushWord(u32(result));
        return NativeResult{};
    });

    r.add(0x17780000, [](Evaluator&) {  // DBG_Error: 0x657520 registers it to 0x829D80, an empty body
        return NativeResult{};
    });
}

}  // namespace LyN::Script
