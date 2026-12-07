#include "Rabbids/Triggers/Trigger.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

// ai::Trigger (class hash 0x334E832A, registration 0x102FEB90): a call, by its method name's hash, to a script
// method of an object's AI instance, with its parameters (docs/gameplay/flow/scripts.md 2). This file holds the
// trigger itself (read from its reflected values, bound to the object's AI modifier, run with the parameters'
// view, or with an SCR stock of class 0xA423B612 for the event cues, 0x841960), the EXE's EVE stock path that
// reaches it (0x83B340 -> 0x700CD0), and the helpers every script method's body shares: the methods' class
// registration (sharedLib::TriggerExec's 0x10027890), the parameters' view, the SCR stock's words and objects,
// and the objects a parameter names.
// Was: trigger.h / trigger.cpp (ai::Trigger and the stock path), methods.h / methods.cpp (the Rabbids helpers).

namespace {

// The SCR stock a script's native call passes in place of a trigger (0x6688B0: a 140-byte struct)
constexpr u32 kScrStockSize = 0x8C;
constexpr u32 kScrStockClass = 0xA423B612u;  // its class hash
constexpr size_t kStockWordSize = 4;         // a stock's field: one 32-bit word

// OBJ_MDFGet's type argument for the AI modifier (component class 69)
constexpr i64 kAiModifierClass = 0x45;

}  // namespace

namespace ai {

namespace {

constexpr u32 kTriggerClass = 0x334E832A;  // ai::Trigger
constexpr u32 kTriggerStructSize = 0x80;   // its struct's size, as the view of its own parameters says (0x102FE670)

// The cue stock 0x841960 starts (its local_e4): the first word is the OLI key, +0x14 the cue's remaining duration
constexpr size_t kCueStockDuration = 0x14;

// The smallest serialized stock the EVE path reads (a KUHC header's worth) [I]
constexpr u64 kMinSerializedStock = 16;

// The run's result without a bound method (a test never true, an exec never run)
constexpr i32 kResultUnbound = -2;

}  // namespace

Trigger::Trigger(const reflx::View& values) {
    operation_ = values.u32Field("m_operationId").value_or(0);
    objectKey_ = values.keyField("m_obj").value_or(0);
    classId_ = values.u32Field("m_classId").value_or(0);
    paramId_ = values.u32Field("m_paramId").value_or(0);
    paramsSize_ = values.bufferSize("m_fileBuffer");
    params_ = values.buffer("m_fileBuffer");

    // Ours (co-op): a hash of the trigger's fields and its parameters' bytes (FNV-1a)
    u64 hash = 14695981039346656037ull;
    auto mix = [&hash](u64 value) {
        for (int i = 0; i < 8; i++) hash = (hash ^ ((value >> (8 * i)) & 0xFF)) * 1099511628211ull;
    };
    mix(operation_);
    mix(objectKey_);
    mix(classId_);
    mix(paramId_);
    for (size_t i = 0; i < paramsSize_; i++) mix(values.byteElement("m_fileBuffer", i).value_or(0));
    contentHash_ = hash;
}

namespace {
// The bound triggers by their coop id (the host's exec names one, a guest runs its own)
std::unordered_map<u64, const Trigger*>& coopRegistry() {
    static std::unordered_map<u64, const Trigger*> registry;

    return registry;
}

// The scripts' execs the host runs alone: spawns and waves, the zombies' own doings, the movers' starts (their places
// travel), the sequencers' starts (a guest's sequencers do not run), the area loads and the flow's
constexpr const char* kHostOnlyExecs[] = {"Exec_ActivateTrap",
                                          "Exec_ActivateZonePaf",
                                          "Exec_ActivatorAddInterestingPointForZombie",
                                          "Exec_AddLinearImpulse",
                                          "Exec_AIDirector_MissionSet",
                                          "Exec_Break",
                                          "Exec_ChangeLinkType",
                                          "Exec_ChangeZombiPerception",
                                          "Exec_DoHeadShot",
                                          "Exec_DuplicateObj",
                                          "Exec_KillWave",
                                          "Exec_OnOffWave",
                                          "Exec_OnOffPersistant",
                                          "Exec_RemoveAllPlayerZombies",
                                          "Exec_RemoveSpawnedZombie",
                                          "Exec_Screamer_ForceScream",
                                          "Exec_SendPaf",
                                          "Exec_WakeUpSleeper",
                                          "Exec_ZombieInfoGet",
                                          "Exec_Move",
                                          "Exec_SeqStart",
                                          "Exec_Load",
                                          "Exec_ShortcutLoadingLocking",
                                          "Exec_SaveAndGoToMainMenu",
                                          "Exec_LaunchCredits",
                                          "Exec_StartRebirthLoading",
                                          "Exec_SetGameInPause",
                                          "Exec_SetSpecificRebirthRule",
                                          "Exec_CancelSpecificRebirthRule",
                                          "Exec_RessourcesManager_Reroll",
                                          "Exec_ComputeStartStop",
                                          "Exec_NavLinkEnable",
                                          "Exec_AllowFriendZombies",
                                          "Exec_GetPlayerObject"};

bool isExec(const char* name) { return name && std::strncmp(name, "Exec_", 5) == 0; }

bool isHostOnly(const char* name) {
    for (const char* hostOnly : kHostOnlyExecs)
        if (std::strcmp(name, hostOnly) == 0) return true;

    return false;
}
}  // namespace

Trigger::~Trigger() {
    if (!coopId_) return;

    const auto found = coopRegistry().find(coopId_);
    if (found != coopRegistry().end() && found->second == this) coopRegistry().erase(found);
}

const Trigger* Trigger::coopFind(u64 id) {
    const auto found = coopRegistry().find(id);

    return found == coopRegistry().end() ? nullptr : found->second;
}

i32 Trigger::runReplayed() const {
    Rabbids::CoopLink::replayingSet(true);
    const i32 result = run();
    Rabbids::CoopLink::replayingSet(false);

    return result;
}

void Trigger::bind(MDF* owner) {
    using namespace Rabbids;
    method_ = nullptr;
    modifier_ = nullptr;

    // Ours: a re-bound trigger leaves the registry first
    if (coopId_) {
        const auto found = coopRegistry().find(coopId_);
        if (found != coopRegistry().end() && found->second == this) coopRegistry().erase(found);
        coopId_ = 0;
    }

    // 0x6DBA50: m_obj 0 (DAT_00DAC7BC) names the AI being loaded (vt+0x34): its instance's class must
    // be m_classId; else the object's (DAT_00DB9258 vt+0x28: the world's object of that key) first AI
    // modifier of that class
    auto classOf = [](MDF* aiModifier) -> u32 {
        const char* name = g_ai_EngineInterface->modelClassNameGet(aiModifier);
        return name ? reflx::hashName(name) : 0;
    };
    if (objectKey_ == 0) {
        if (owner && classOf(owner) == classId_) modifier_ = owner;
    } else if (OBJ* object = g_ai_EngineInterface->levelObjectGet(objectKey_)) {
        for (i64 i = 0;; i++) {
            MDF* candidate = g_AIFunctionTable->OBJ_MDFGet(object, kAiModifierClass, i);
            if (!candidate) break;

            if (classOf(candidate) == classId_) {
                modifier_ = candidate;
                break;
            }
        }
    }

    // 0x102FE760: with the modifier, the class registrator's method (vt+0x48(class, m_operationId))
    if (modifier_) method_ = g_reflx_ClassRegistratorInterface->methodGet(classId_, operation_);

    // Ours: its name for a co-op session: the content and the object whose instance it runs on
    if (method_ && modifier_ && isExec(method_->name)) {
        if (const ai::Model* instance = g_ai_EngineInterface->modelGet(modifier_); instance && instance->object) {
            coopId_ = contentHash_ ^ (u64(instance->object->saveKeyGet()) * 0x9E3779B97F4A7C15ull);
            if (coopId_) coopRegistry()[coopId_] = this;
        }
    }
    const bool traceUnbound = Gear::traceOn(Gear::Channel::TriggerUnbound);
    if (traceUnbound && !method_ && operation_)
        Gear::trace(Gear::Channel::TriggerUnbound,
                    "trigger unbound at bind: operation %08X class %08X object %08X (%s)\n", operation_, classId_,
                    objectKey_, modifier_ ? "no such method" : "no such instance");
}

i32 Trigger::run() const {
    // Ours (co-op): on a guest the scripts' execs are the host's, replayed (runReplayed); not run from here
    if (Rabbids::CoopLink::guest() && method_ && isExec(method_->name) && !Rabbids::CoopLink::replaying()) return 0;

    // 0x102FE8D0
    if (!method_) {
        // Tools: ZD_TRIGGER_TRACE_UNBOUND prints each unbound trigger once (its operation hash and object)
        const bool traceUnbound = Gear::traceOn(Gear::Channel::TriggerUnbound);
        if (traceUnbound && traceLast_ != kResultUnbound) {
            traceLast_ = kResultUnbound;
            Gear::trace(Gear::Channel::TriggerUnbound, "trigger unbound operation %08X class %08X object %08X\n",
                        operation_, classId_, objectKey_);
        }

        return kResultUnbound;
    }

    // (the reader's vt+0x24(0), its data and size from m_fileBuffer, vt+0x30: the size)
    if (paramsSize_ == 0 || !modifier_) {
        trace(-1);
        return -1;
    }

    ai::Model* instance = Rabbids::g_ai_EngineInterface->modelGet(modifier_);

    // [I] The original calls the method with a null instance when the modifier has none; here none is
    // possible only for a class the gamecode doesn't implement, which has no methods
    if (!instance) {
        trace(-1);
        return -1;
    }

    const reflx::MethodParams callParams{this, kTriggerStructSize, kTriggerClass, true};  // 0x102FE670
    const i32 result = method_->function(instance, &callParams);
    trace(result);

    // Ours: the host names the exec it ran, for the guests (the host-only ones stay)
    if (coopId_ && Rabbids::CoopLink::host() && !isHostOnly(method_->name))
        Rabbids::CoopLink::execSend(coopId_, method_->name);

    return result;
}

void Trigger::trace(i32 result) const {
    // Tools: ZD_TRIGGER_TRACE=<text> prints, to stderr, each result a trigger of a method whose name
    // contains <text> returns when it differs from its last one: "trigger <name> object <key> t=<clock> -> r"
    const char* filter = Gear::traceText(Gear::Channel::Trigger);
    if (!filter || result == traceLast_) return;
    traceLast_ = result;
    if (!std::strstr(method_->name, filter)) return;
    Gear::trace(Gear::Channel::Trigger, "trigger %s object %08X t=%.3f -> %d\n", method_->name, objectKey_,
                f64(Rabbids::g_AIFunctionTable->TIME_Get()), result);
}

i32 Trigger::runCueStock(u32 lineKey, f32 cueDuration) const {
    // 0x841960's local_e4 starts the 0x8C-byte A423B612 stock. The first
    // word is the OLI key and +0x14 is the cue's remaining duration.
    if (!method_) return kResultUnbound;
    if (!modifier_) return -1;
    ai::Model* instance = Rabbids::g_ai_EngineInterface->modelGet(modifier_);
    if (!instance) return -1;
    std::array<u8, kScrStockSize> stock{};
    std::memcpy(stock.data(), &lineKey, sizeof(lineKey));
    std::memcpy(stock.data() + kCueStockDuration, &cueDuration, sizeof(cueDuration));
    const reflx::MethodParams callParams{stock.data(), u32(stock.size()), kScrStockClass, false};

    return method_->function(instance, &callParams);
}

const Trigger* Trigger::from(const reflx::MethodParams* params) {
    return params && params->classHash == kTriggerClass ? static_cast<const Trigger*>(params->data) : nullptr;
}

namespace {
class TriggerStock final : public reflx::TriggerStock {
public:
    explicit TriggerStock(const reflx::View& view) : trigger_(view) {}

    i32 run(OBJ* owner) override {
        // 0x700CD0: resolve the target instance and call the loaded stock.
        MDF* ownerAI = owner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(owner, kAiModifierClass, 0) : nullptr;
        trigger_.bind(ownerAI);
        return trigger_.run();
    }

    void reset() override { trigger_.resetState(); }  // 0x7AC660

    void describe(u32& classHash, u32& methodHash) const override {
        classHash = trigger_.classId();
        methodHash = trigger_.operation();
    }

private:
    Trigger trigger_;
};
}  // namespace

std::unique_ptr<reflx::TriggerStock> triggerStockCreate(const reflx::Resource& resource) {
    try {
        const reflx::Reflected reflected(resource, nullptr);
        const reflx::View view = reflected.view();
        if (view.rawNode() && view.rawNode()->hash == kTriggerClass) return std::make_unique<TriggerStock>(view);
    } catch (const std::exception& error) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9011, "sound trigger stock: %s", error.what());
    }

    return nullptr;
}

i32 eventTriggerRun(const u8* stock, u64 size, OBJ* eventOwner) {
    if (!stock || size < kMinSerializedStock) return kResultUnbound;
    try {
        // 0x7AC550 deserializes the EVE cue's KUHC into the registered
        // ai::Trigger (0x334E832A); 0x700CD0 rewinds the parameter reader,
        // binds the target AI instance, then invokes the method. The same
        // gamecode Trigger reader handles the serialized stock here.
        const reflx::Resource resource{stock, size, nullptr, 0};
        reflx::Reflected reflected(resource, nullptr);
        if (reflected.view().rawNode()->hash != kTriggerClass) return kResultUnbound;
        Trigger trigger(reflected.view());
        MDF* ownerAI = eventOwner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(eventOwner, kAiModifierClass, 0) : nullptr;
        trigger.bind(ownerAI);

        // Ours (co-op): a cue's exec is a trigger made for the cue alone, which a guest cannot find by the host's name of it; the events
        // that take every player (the chute: CoopLink::cuesLocal) run their cues on the guest's own player as the host's do on its own,
        // and any event's cinematic camera cues run on the guest's own copy
        if (Rabbids::CoopLink::cuesLocal(eventOwner, trigger.methodName())) {
            Rabbids::CoopLink::replayingSet(true);
            const i32 result = trigger.run();
            Rabbids::CoopLink::replayingSet(false);
            Rabbids::CoopLink::cueRan(eventOwner, trigger.methodName());
            return result;
        }

        return trigger.run();
    } catch (const std::exception& error) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9012, "EVE trigger stock: %s", error.what());
        return kResultUnbound;
    }
}

i32 eventDialogueRun(const u8* stock, u64 size, OBJ* eventOwner, u32 lineKey, f32 cueDuration) {
    if (!stock || size < kMinSerializedStock) return kResultUnbound;
    try {
        const reflx::Resource resource{stock, size, nullptr, 0};
        reflx::Reflected reflected(resource, nullptr);
        if (reflected.view().rawNode()->hash != kTriggerClass) return kResultUnbound;
        Trigger trigger(reflected.view());
        MDF* ownerAI = eventOwner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(eventOwner, kAiModifierClass, 0) : nullptr;
        trigger.bind(ownerAI);

        return trigger.runCueStock(lineKey, cueDuration);
    } catch (const std::exception& error) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9013, "EVE dialogue stock: %s", error.what());
        return kResultUnbound;
    }
}

}  // namespace ai

namespace Rabbids {

void methodsRegister(const char* className, std::span<reflx::Method> methods) {
    const u32 classHash = reflx::hashName(className);
    for (reflx::Method& method : methods) {
        method.hash = reflx::hashName(method.name);  // (0x1000B040 with 0x20)
        g_reflx_ClassRegistratorInterface->methodRegister(classHash, &method);
    }
}

const reflx::View* methodParams(const reflx::MethodParams* params) {
    const ai::Trigger* trigger = ai::Trigger::from(params);
    return trigger && trigger->params().valid() ? &trigger->params() : nullptr;
}

std::span<const u8> methodStock(const reflx::MethodParams* params) {
    return params && params->data && params->size == kScrStockSize && params->classHash == kScrStockClass
               ? std::span<const u8>(static_cast<const u8*>(params->data), params->size)
               : std::span<const u8>{};
}

std::span<u8> methodStockOut(const reflx::MethodParams* params) {
    // [I] MethodParams keeps the PC's const view of a trigger's struct; 0x6688B0's stock is
    // the caller's writable SCR storage (the engine's SCR_CallAINativeOperation passes it from a mutable span).
    const auto stock = methodStock(params);
    return {const_cast<u8*>(stock.data()), stock.size()};
}

u32 stockWord(std::span<const u8> stock, size_t offset) {
    if (offset > stock.size() || stock.size() - offset < kStockWordSize) return 0;
    u32 word = 0;
    std::memcpy(&word, stock.data() + offset, kStockWordSize);
    return word;
}

f32 stockFloat(std::span<const u8> stock, size_t offset) {
    const u32 word = stockWord(stock, offset);
    f32 value = 0;
    std::memcpy(&value, &word, kStockWordSize);
    return value;
}

void stockWordSet(std::span<u8> stock, size_t offset, u32 value) {
    if (offset > stock.size() || stock.size() - offset < kStockWordSize) return;
    std::memcpy(stock.data() + offset, &value, kStockWordSize);
}

OBJ* stockObject(std::span<const u8> stock, size_t offset) {
    const u32 word = stockWord(stock, offset);
    return word && g_ai_EngineInterface ? g_ai_EngineInterface->scrObjectGet(word) : nullptr;
}

void stockObjectSet(std::span<u8> stock, size_t offset, OBJ* object) {
    stockWordSet(stock, offset, object && g_ai_EngineInterface ? g_ai_EngineInterface->scrObjectWordGet(object) : 0);
}

OBJ* paramObject(const reflx::View& values, const char* name) {
    const u32 key = values.keyField(name).value_or(0);
    return key ? g_AIFunctionTable->OBJ_IsLoaded(key) : nullptr;
}

std::vector<OBJ*> paramObjects(const reflx::View& values, const char* name) {
    std::vector<OBJ*> objects;
    for (size_t i = 0, count = values.arraySize(name); i < count; i++) {
        const u32 key = values.keyElement(name, i).value_or(0);
        objects.push_back(key ? g_AIFunctionTable->OBJ_IsLoaded(key) : nullptr);
    }

    return objects;
}

}  // namespace Rabbids
