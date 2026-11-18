#include "Script/Registry.h"

#include <array>
#include <cstring>
#include <stdexcept>

#include "Camera/CameraModifier.h"
#include "K3D/MaterialAnimation/MaterialAnimationProjector.h"
#include "K3D/Visual/VisualModifier.h"
#include "Math/MathNatives.h"
#include "Objects/ObjectNatives.h"
#include "Sound/SoundNatives.h"
#include "Strings/StringNatives.h"
#include "Time/Time.h"
#include "Particles/ParticleModifier.h"
#include "World/WorldNatives.h"
#include "Abi/Reflection.h"
#include "AiNative/ClassRegistrator.h"
#include "AiNative/AiNativeModifier.h"
#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Script/Evaluator.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"
#include "K3D/MaterialAnimation/MaterialAnimation.h"
#include "Objects/ObjectModifier.h"
#include "Script/ScriptModifier.h"

// Registry (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Registry.cpp                      (no class of its own)
//   ScriptNatives.cpp                 (no class of its own)
//   Environment.cpp                   (no class of its own)

namespace LyN::Script {

void Registry::add(u32 word, Native native) { natives_[word] = std::move(native); }

const Native* Registry::find(u32 word) const {
    const auto found = natives_.find(word);
    return found == natives_.end() ? nullptr : &found->second;
}

const Registry& natives() {
    static const Registry table = [] {
        Registry r;

        // 0x657520's natives
        LyN::Script::scrRegister(r);
        LyN::Time::scrRegister(r);
        LyN::Strings::scrRegister(r);
        LyN::Math::scrRegister(r);
        LyN::Camera::scrRegister(r);

        // 0xB7E6E0's AI native wrappers
        LyN::Objects::scrRegister(r);
        LyN::World::scrRegister(r);

        // the components' interfaces: visual 3 (0x7D7630), particles 10 (0x7EEA90), sound kits
        // 22 (0x80CDC0)
        LyN::K3D::visScrRegister(r);
        LyN::K3D::matAnimScrRegister(r);
        LyN::Particles::scrRegister(r);
        LyN::Sound::scrRegister(r);

        return r;
    }();

    return table;
}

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

Environment::Environment(LyN::World::Objects& world, LyN::Objects::Modifier* script) : world_(world), script_(script) {}

std::optional<u32> Environment::script() {
    return script_ && world_.worldModifierAlive(script_) ? std::optional<u32>(handle(script_)) : std::nullopt;
}

std::vector<u8>* Environment::scriptGlobals(u32 id) {
    // 0x6F7630's selected modifier read as an SCR modifier: its live variables
    auto* selected = dynamic_cast<LyN::Script::Modifier*>(modifier(id));
    return selected ? selected->globals() : nullptr;
}

bool Environment::sectionInactive(u16 sector) const { return world_.sectorInactive(sector); }

LyN::Objects::GameObject* Environment::object(u32 keyOrToken) {
    // A resolved SCR object reference is a pointer on PC. The world's 32-bit token retains
    // its live object serial, including copies that share a resource key (0x606D50); the
    // gamecode's raw-stock methods resolve the same words (wor::Objects::scrObject).
    const bool loaded = world_.loadedObject(keyOrToken) != nullptr;
    LyN::Objects::GameObject* result = world_.scrObject(keyOrToken);
    if (result && !loaded && result->key() == keyOrToken && Gear::traceOn(Gear::Channel::Scr))
        Gear::trace(Gear::Channel::Scr, "SCR take-in %08X %s\n", keyOrToken,
                    world_.library().nameOf(keyOrToken).c_str());

    return result;
}

std::optional<u32> Environment::objectRef(u32 serial) {
    // 0x66E120 -> 0x606D50 returns null for a dead or absent reference. The DLL's
    // Exec_GetPlayerObject (0x102DF010) obtains OBJ_ObjRefGet; its 64-bit host wrapper
    // returns the object's serial to the SCR interpreter [I, T108].
    if (!serial) return 0;
    LyN::Objects::GameObject* selected = world_.loadedObjectBySerial(serial);
    if (!selected) return 0;
    const u32 word = world_.scrObjectWord(selected);
    if (!word) return std::nullopt;

    return word;
}

u32 Environment::nextToken() {
    // The PC stores an even pointer. The bytecode is 32-bit, so a 64-bit host keeps an
    // even stable ID and maps it back at the native boundary (T108).
    const u32 id = nextHandle_;
    nextHandle_ += 2;

    return id;
}

u32 Environment::handle(LyN::Objects::Modifier* modifier) {
    if (!modifier) return 0;
    if (const auto found = reverseHandles_.find(modifier); found != reverseHandles_.end()) return found->second;
    const u32 id = nextToken();
    handles_.emplace(id, Handle{modifier->owner() ? modifier->owner()->serial : 0, modifier});
    reverseHandles_.emplace(modifier, id);

    return id;
}

LyN::Objects::Modifier* Environment::modifier(u32 id) const {
    if (!id) return nullptr;
    const auto found = handles_.find(id);
    if (found == handles_.end()) return nullptr;
    if (!found->second.ownerSerial)
        return world_.worldModifierAlive(found->second.pointer) ? found->second.pointer : nullptr;
    LyN::Objects::GameObject* owner = world_.loadedObjectBySerial(found->second.ownerSerial);
    if (!owner) return nullptr;
    for (const auto& item : owner->modifiers())
        if (item.get() == found->second.pointer) return item.get();

    return nullptr;
}

std::optional<u32> Environment::modifierRef(u32 reference, u32 selectedObject) {
    // 0x66E140: bit 0 marks an encoded reference, bits 17..31 its component type,
    // bits 1..15 its ordinal, and bit 16 selects the main world rather than the
    // object in the SCR interpreter's +0x24008 slot (0x6FBD40).
    if (!(reference & 1u)) return reference;
    const u32 type = reference >> 17;
    const i32 ordinal = i32((reference & 0xffffu) >> 1);
    LyN::Objects::Modifier* selected = nullptr;

    if (reference & 0x10000u) {
        // [I, T108] The host's combined world-modifier list represents the PC
        // main world at DAT_00D32724+0xC. The type/ordinal lookup itself is
        // 0x6A2980 -> 0x6A2B50.
        selected = world_.worldModifierByGlobalIndex(type, ordinal);
    } else {
        LyN::Objects::GameObject* target = object(selectedObject);
        selected = target ? LyN::Objects::Modifier::from(LyN::Objects::OBJ_MDFGet(target, type, ordinal)) : nullptr;
    }

    return handle(selected);  // PC 0x6339A0 returns null for an absent component.
}

u32 Environment::animHandle(LyN::K3D::MatAnimInstance* instance) {
    if (!instance) return 0;
    if (const auto old = reverseAnimHandles_.find(instance); old != reverseAnimHandles_.end()) {
        const auto live = animHandles_.at(old->second).lock();
        if (live && live.get() == instance) return old->second;
    }

    const u32 id = nextToken();
    animHandles_[id] = instance->shared_from_this();
    reverseAnimHandles_[instance] = id;
    return id;
}

std::shared_ptr<LyN::K3D::MatAnimInstance> Environment::anim(u32 id) const {
    const auto found = animHandles_.find(id);
    return found == animHandles_.end() ? nullptr : found->second.lock();
}

u32 Environment::subFxToken(u32 modifierHandle, LyN::Particles::Emitter* emitter) {
    if (!emitter) return 0;
    if (auto found = reverseSubFxTokens_.find(emitter); found != reverseSubFxTokens_.end()) return found->second;
    const u32 token = nextToken();
    subFxTokens_.emplace(token, SubFx{modifierHandle, emitter});
    reverseSubFxTokens_.emplace(emitter, token);

    return token;
}

std::optional<Environment::SubFx> Environment::subFx(u32 token) const {
    const auto found = subFxTokens_.find(token);
    return found == subFxTokens_.end() ? std::nullopt : std::optional<SubFx>(found->second);
}

u32 Environment::materialToken(u32 visualHandle) {
    const u32 token = nextToken();
    materialTokens_.emplace(token, visualHandle);
    return token;
}

std::optional<u32> Environment::materialVisual(u32 token) const {
    const auto found = materialTokens_.find(token);
    return found == materialTokens_.end() ? std::nullopt : std::optional<u32>(found->second);
}

}  // namespace LyN::Script
