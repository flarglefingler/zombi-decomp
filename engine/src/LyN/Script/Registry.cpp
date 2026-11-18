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

// The SCR interpreter's native table, the SCR_* natives and the world an SCR evaluation acts on (Script/Registry.h).
// In this order:
//   Registry     add / find, and natives(): the engine's table, each module registering its own natives
//   SCR_*        the script module's natives (their words, the method-name hash) and scrRegister
//   Environment  the object, modifier, animation, sub-effect and material words of the 32-bit bytecode
// Was: registry.cpp, natives.cpp, environment.cpp.
// Specified by docs/gameplay/flow/scripts.md and docs/engine.md.

namespace LyN::Script {

namespace {

// The words of the bytecode that the SCR natives answer to (0x657520 registers them; the address of each native's
// stack wrapper is cited where the handler is registered)
constexpr u32 kWordResetStock = 0x1BE80000;             // SCR_ResetStock
constexpr u32 kWordRuleUnPause = 0x1BDA0000;            // SCR_RuleUnPause
constexpr u32 kWordRulePause = 0x1BDB0000;              // SCR_RulePause
constexpr u32 kWordRulePauseMe = 0x1BE10000;            // SCR_RulePauseMe
constexpr u32 kWordTrackCurStop = 0x1BC00000;           // SCR_TrackCurStop
constexpr u32 kWordTrackCurChangeNow = 0x1BBE0000;      // SCR_TrackCurChangeNow
constexpr u32 kWordMdfMe = 0x1BC20000;                  // SCR_MdfMe
constexpr u32 kWordMainActorSet = 0x1BC50000;           // SCR_MainActorSet
constexpr u32 kWordMainActorClear = 0x1BC60000;         // SCR_MainActorClear
constexpr u32 kWordMainActorGet = 0x1BC70000;           // SCR_MainActorGet
constexpr u32 kWordObjRefResolve = 0x222E0000;          // SCR_ObjRefResolve
constexpr u32 kWordCallAiNativeOperation = 0x1C050000;  // SCR_CallAINativeOperation
constexpr u32 kWordDbgError = 0x17780000;               // DBG_Error

// The script's raw stock: its size (0x8C, 140 bytes), its class id for the AI native's parameters, and the offset
// where Test_ActorPivotInBV's zone word sits (only the trace reads it)
constexpr size_t kStockSize = 0x8C;
constexpr u32 kStockClassHash = 0xA423B612u;
constexpr size_t kStockZoneOffset = 0x28;

// SCR_RulePause / SCR_RuleUnPause: the size of the rule literal that holds the name
constexpr size_t kRuleNameSize = 64;

// The four main-actor slots (DAT_00DA7338..0xDA7344)
constexpr size_t kMainActorSlotCount = 4;

// The method-name hash (0x680C20): the multiplier, the bias taken from each character (0x20) and the half a 64-bit
// product folds with
constexpr u64 kMethodHashMultiplier = 61;
constexpr i64 kMethodHashCharacterBias = 0x20;
constexpr int kMethodHashHighShift = 32;

// DAT_00DA7338: SCR_MainActorGet/Set/Clear's pointers. No call to Set or Clear is reachable from
// the shipped DLL or exe outside their unused script wrappers, so its zero-initialised slots stay
// empty. [I] Four slots: the exe has no bound check.
std::array<u32, kMainActorSlotCount> mainActors{};

// ZOMBI.exe 0x680C20, also the DLL's 0x1000B040. Use the engine's own copy of the hash so the
// SCR dispatcher does not link to the gamecode reflection implementation. Its width argument is
// 0x20 from 0x6688B0 (0x668916 PUSH 0x20); per character the 64-bit h·61 (__allmul) is XORed with
// MOVSX c − 0x20 sign-extended to 64 bits by CDQ (0x680C69..0x680C73), then h = low32(p ^ (p >> 32))
// with the high word cleared and masked by (1 << 32) − 1.
u32 methodHash(std::string_view name) {
    u32 hash = 0;

    for (const char character : name) {
        const u64 product = (u64(hash) * kMethodHashMultiplier) ^
                            u64(i64(static_cast<signed char>(character)) - kMethodHashCharacterBias);
        hash = u32(product >> kMethodHashHighShift) ^ u32(product);
    }

    return hash;
}

}  // namespace

// ---- Registry ----

void Registry::add(u32 word, Native native) { natives_[word] = std::move(native); }

const Native* Registry::find(u32 word) const {
    const auto found = natives_.find(word);

    return found == natives_.end() ? nullptr : &found->second;
}

const Registry& natives() {
    static const Registry table = [] {
        Registry registry;

        // 0x657520's natives
        LyN::Script::scrRegister(registry);
        LyN::Time::scrRegister(registry);
        LyN::Strings::scrRegister(registry);
        LyN::Math::scrRegister(registry);
        LyN::Camera::scrRegister(registry);

        // 0xB7E6E0's AI native wrappers
        LyN::Objects::scrRegister(registry);
        LyN::World::scrRegister(registry);

        // the components' interfaces: visual 3 (0x7D7630), particles 10 (0x7EEA90), sound kits
        // 22 (0x80CDC0)
        LyN::K3D::visScrRegister(registry);
        LyN::K3D::matAnimScrRegister(registry);
        LyN::Particles::scrRegister(registry);
        LyN::Sound::scrRegister(registry);

        return registry;
    }();

    return table;
}

// ---- The SCR_* natives ----

void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d) {
    // 0x667E20 -> 0x63C7C0 on the world's context (the AI's 64-bit values' low words)
    LyN::World::queryFilters().add(u32(filter), u32(a), u32(b), u32(c), u32(d));
}

OBJ* SCR_ObjRefResolve(OBJRef* ref) { return LyN::Objects::GameObject::resolve(ref); }

void mainActorsClear() { mainActors = {}; }

i32 SCR_CallAINativeOperation(LyN::Objects::GameObject& object, const LyN::AiNative::ClassRegistrator& classes,
                              std::string_view name, std::span<u8> stock) {
    if (stock.size() != kStockSize) return -1;

    const u32 operation = methodHash(name);

    for (const auto& item : object.modifiers()) {
        if (item->type() != LyN::AiNative::kComponent) continue;

        const auto* modifier = dynamic_cast<const LyN::AiNative::Modifier*>(item.get());
        if (!modifier || !modifier->model()) continue;

        const u32 classHash = methodHash(modifier->component().className);
        const reflx::Method* method = classes.method(classHash, operation);
        if (!method || !method->function) continue;

        const reflx::MethodParams params{stock.data(), kStockSize, kStockClassHash, false};

        return method->function(modifier->model(), &params);
    }

    return -1;
}

// The registration stays whole (one lambda per native, in the order of 0x657520): cut into groups, the compiler names
// every lambda after its enclosing function, so the object code changes for all of them and the check cannot prove
// the cut harmless.
void scrRegister(Registry& registry) {
    registry.add(kWordResetStock, [](Evaluator& evaluator) {  // 0x66E5A0 -> 0x66E5F0 -> 0x618010: SCR_ResetStock
        const Evaluator::Address stock = evaluator.popAddress();
        if (stock.size < kStockSize) throw std::runtime_error("SCR stock is smaller than 140 bytes");
        if (!stock.writable) throw std::runtime_error("SCR stock is not writable");

        std::memset(stock.bytes, 0, kStockSize);

        return NativeResult{};
    });

    // SCR_RuleUnPause / SCR_RulePause (0x66EAF0 / 0x66E900): the rule literal's name, resolved
    // against the current model on first use (0x6EF000, RuleControl)
    for (const u32 word : {kWordRuleUnPause, kWordRulePause}) {
        registry.add(word, [word](Evaluator& evaluator) {
            if (!evaluator.ruleControl()) return NativeResult::stop("SCR rule control has no model host");

            const Evaluator::Address ref = evaluator.popAddress();
            if (ref.size < kRuleNameSize) throw std::runtime_error("SCR rule reference is too small");

            const auto end = static_cast<const u8*>(std::memchr(ref.bytes, 0, kRuleNameSize));
            if (!end) throw std::runtime_error("SCR rule name is unterminated");

            const std::string_view name(reinterpret_cast<const char*>(ref.bytes), size_t(end - ref.bytes));
            if (word == kWordRuleUnPause)
                evaluator.ruleControl()->unpause(name);
            else
                evaluator.ruleControl()->pause(name);

            return NativeResult{};
        });
    }

    registry.add(kWordRulePauseMe, [](Evaluator& evaluator) {  // 0x66E860: SCR_RulePauseMe, the running rule
        if (!evaluator.ruleControl()) return NativeResult::stop("SCR rule control has no model host");

        evaluator.ruleControl()->pauseCurrent();

        return NativeResult{};
    });

    // 0x672A10: SCR_TrackCurStop, the current function slot and its PC
    registry.add(kWordTrackCurStop, [](Evaluator& evaluator) {
        if (!evaluator.trackControl()) return NativeResult::stop("SCR track control has no model host");

        evaluator.trackControl()->stopCurrentTrack();

        return NativeResult{};
    });

    // 0x672840: SCR_TrackCurChangeNow, an EFC key into the slot
    registry.add(kWordTrackCurChangeNow, [](Evaluator& evaluator) {
        if (!evaluator.trackControl()) return NativeResult::stop("SCR track control has no model host");

        evaluator.trackControl()->changeCurrentTrack(evaluator.popWord());

        return NativeResult{};
    });

    registry.add(kWordMdfMe, [](Evaluator& evaluator) {  // 0x66DBB0: SCR_MdfMe, the frame's +0x24014
        Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR current modifier has no world host");

        const auto modifier = environment->script();
        if (!modifier) return NativeResult::stop("SCR current modifier is unresolved");

        evaluator.pushWord(*modifier);

        return NativeResult{};
    });

    // 0x66DB00 -> 0x66DB30: SCR_MainActorSet(slot, actor)
    registry.add(kWordMainActorSet, [](Evaluator& evaluator) {
        const u32 actor = evaluator.popWord();
        const i32 slot = i32(evaluator.popWord());
        if (slot < 0 || size_t(slot) >= mainActors.size()) return NativeResult::stop("SCR main actor slot is invalid");

        mainActors[size_t(slot)] = actor;

        return NativeResult{};
    });

    // 0x66D990 -> 0x66D9C0: SCR_MainActorClear(slot)
    registry.add(kWordMainActorClear, [](Evaluator& evaluator) {
        const i32 slot = i32(evaluator.popWord());
        if (slot < 0 || size_t(slot) >= mainActors.size()) return NativeResult::stop("SCR main actor slot is invalid");

        mainActors[size_t(slot)] = 0;

        return NativeResult{};
    });

    // 0x66DA00 -> 0x66DA80: SCR_MainActorGet(slot)
    registry.add(kWordMainActorGet, [](Evaluator& evaluator) {
        const i32 slot = i32(evaluator.popWord());
        if (slot < 0 || size_t(slot) >= mainActors.size()) return NativeResult::stop("SCR main actor slot is invalid");

        evaluator.pushWord(mainActors[size_t(slot)]);

        return NativeResult{};
    });

    registry.add(kWordObjRefResolve, [](Evaluator& evaluator) {  // 0x66E120 -> 0x606D50: SCR_ObjRefResolve
        Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR object reference has no world host");

        const auto object = environment->objectRef(evaluator.popWord());
        if (!object) return NativeResult::stop("SCR object reference is unresolved");

        evaluator.pushWord(*object);

        return NativeResult{};
    });

    // 0x6687B0 -> 0x6688B0: SCR_CallAINativeOperation
    registry.add(kWordCallAiNativeOperation, [](Evaluator& evaluator) {
        Environment* environment = evaluator.environment();
        if (!environment) return NativeResult::stop("SCR AI native has no world host");

        const Evaluator::Address stock = evaluator.popAddress();
        if (stock.size < kStockSize) throw std::runtime_error("SCR AI native stock is invalid");

        const std::string_view method = evaluator.popNarrowString();  // 0x6687B0: **name
        const u32 selected = evaluator.takeObject();  // 0x6687B0 copies the saved context into the current slot

        // 0x6688B0 receives the selected SCR object context. The PC has already loaded the
        // level's objects; the host takes a placed object in on demand (T22) before searching
        // class 69.
        LyN::Objects::GameObject* target = environment->object(selected);
        const std::span<u8> bytes{stock.bytes, kStockSize};
        const i32 result =
            target ? SCR_CallAINativeOperation(*target, environment->world().classes(), method, bytes) : -1;

        if (Gear::traceOn(Gear::Channel::Scr)) {
            if (method == "Test_ActorPivotInBV") {
                u32 zone = 0;
                std::memcpy(&zone, bytes.data() + kStockZoneOffset, sizeof zone);

                Gear::trace(Gear::Channel::Scr, "SCR AI %08X %.*s zone %08X -> %d\n", selected, int(method.size()),
                            method.data(), zone, result);
            } else {
                Gear::trace(Gear::Channel::Scr, "SCR AI %08X %.*s -> %d\n", selected, int(method.size()), method.data(),
                            result);
            }
        }

        evaluator.pushWord(u32(result));

        return NativeResult{};
    });

    registry.add(kWordDbgError, [](Evaluator&) {  // DBG_Error: 0x657520 registers it to 0x829D80, an empty body
        return NativeResult{};
    });
}

// ---- Environment ----

namespace {

// The packed reference of 0x66E140 (Environment::modifierRef): bit 0 marks an encoded reference, bits 1..15 hold the
// ordinal, bit 16 selects the main world rather than the object, bits 17..31 the component type
constexpr u32 kReferenceEncodedBit = 1u;
constexpr u32 kReferenceOrdinalMask = 0xffffu;  // bits 0..15 (the ordinal shifted by its bit below)
constexpr u32 kReferenceOrdinalShift = 1;
constexpr u32 kReferenceMainWorldBit = 0x10000u;
constexpr u32 kReferenceTypeShift = 17;

}  // namespace

Environment::Environment(LyN::World::Objects& world, LyN::Objects::Modifier* script) : world_(world), script_(script) {}

std::optional<u32> Environment::script() {
    // (the shape of the original's ternary: it is the one expression that builds the optional)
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
    nextHandle_ += kTokenStep;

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

    for (const auto& item : owner->modifiers()) {
        if (item.get() == found->second.pointer) return item.get();
    }

    return nullptr;
}

std::optional<u32> Environment::modifierRef(u32 reference, u32 selectedObject) {
    // 0x66E140: bit 0 marks an encoded reference, bits 17..31 its component type,
    // bits 1..15 its ordinal, and bit 16 selects the main world rather than the
    // object in the SCR interpreter's +0x24008 slot (0x6FBD40).
    if (!(reference & kReferenceEncodedBit)) return reference;

    const u32 type = reference >> kReferenceTypeShift;
    const i32 ordinal = i32((reference & kReferenceOrdinalMask) >> kReferenceOrdinalShift);
    LyN::Objects::Modifier* selected = nullptr;

    if (reference & kReferenceMainWorldBit) {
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
