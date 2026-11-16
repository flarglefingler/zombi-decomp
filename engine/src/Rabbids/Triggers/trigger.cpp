#include "Rabbids/Triggers/trigger.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Library/Interfaces.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

namespace ai {

namespace {
constexpr u32 kTriggerClass = 0x334E832A;  // ai::Trigger
}

Trigger::Trigger(const reflx::View& v) {
    operation_ = v.u32Field("m_operationId").value_or(0);
    objectKey_ = v.keyField("m_obj").value_or(0);
    classId_ = v.u32Field("m_classId").value_or(0);
    paramId_ = v.u32Field("m_paramId").value_or(0);
    paramsSize_ = v.bufferSize("m_fileBuffer");
    params_ = v.buffer("m_fileBuffer");
}

void Trigger::bind(MDF* owner) {
    using namespace Rabbids;
    method_ = nullptr;
    modifier_ = nullptr;

    // 0x6DBA50: m_obj 0 (DAT_00DAC7BC) names the AI being loaded (vt+0x34): its instance's class must
    // be m_classId; else the object's (DAT_00DB9258 vt+0x28: the world's object of that key) first AI
    // modifier of that class
    auto classOf = [](MDF* m) -> u32 {
        const char* name = g_ai_EngineInterface->modelClassNameGet(m);
        return name ? reflx::hashName(name) : 0;
    };
    if (objectKey_ == 0) {
        if (owner && classOf(owner) == classId_) modifier_ = owner;
    } else if (OBJ* o = g_ai_EngineInterface->levelObjectGet(objectKey_)) {
        for (i64 i = 0;; i++) {
            MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
            if (!m) break;
            if (classOf(m) == classId_) {
                modifier_ = m;
                break;
            }
        }
    }

    // 0x102FE760: with the modifier, the class registrator's method (vt+0x48(class, m_operationId))
    if (modifier_) method_ = g_reflx_ClassRegistratorInterface->methodGet(classId_, operation_);
    const bool traceUnbound = Gear::traceOn(Gear::Channel::TriggerUnbound);
    if (traceUnbound && !method_ && operation_)
        Gear::trace(Gear::Channel::TriggerUnbound,
                    "trigger unbound at bind: operation %08X class %08X object %08X (%s)\n", operation_, classId_,
                    objectKey_, modifier_ ? "no such method" : "no such instance");
}

i32 Trigger::run() const {
    // 0x102FE8D0
    if (!method_) {
        // Tools: ZD_TRIGGER_TRACE_UNBOUND prints each unbound trigger once (its operation hash and object)
        const bool traceUnbound = Gear::traceOn(Gear::Channel::TriggerUnbound);
        if (traceUnbound && traceLast_ != -2) {
            traceLast_ = -2;
            Gear::trace(Gear::Channel::TriggerUnbound, "trigger unbound operation %08X class %08X object %08X\n",
                        operation_, classId_, objectKey_);
        }

        return -2;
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

    const reflx::MethodParams view{this, 0x80, kTriggerClass, true};  // 0x102FE670
    const i32 result = method_->function(instance, &view);
    trace(result);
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
    if (!method_) return -2;
    if (!modifier_) return -1;
    ai::Model* instance = Rabbids::g_ai_EngineInterface->modelGet(modifier_);
    if (!instance) return -1;
    std::array<u8, 0x8c> stock{};
    std::memcpy(stock.data(), &lineKey, sizeof(lineKey));
    std::memcpy(stock.data() + 0x14, &cueDuration, sizeof(cueDuration));
    const reflx::MethodParams view{stock.data(), u32(stock.size()), 0xA423B612u, false};

    return method_->function(instance, &view);
}

const Trigger* Trigger::from(const reflx::MethodParams* p) {
    return p && p->classHash == kTriggerClass ? static_cast<const Trigger*>(p->data) : nullptr;
}

namespace {
class TriggerStock final : public reflx::TriggerStock {
public:
    explicit TriggerStock(const reflx::View& view) : trigger_(view) {}

    i32 run(OBJ* owner) override {
        // 0x700CD0: resolve the target instance and call the loaded stock.
        MDF* ai = owner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(owner, 0x45, 0) : nullptr;
        trigger_.bind(ai);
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
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9011, "sound trigger stock: %s", e.what());
    }

    return nullptr;
}

i32 eventTriggerRun(const u8* stock, u64 size, OBJ* eventOwner) {
    if (!stock || size < 16) return -2;
    try {
        // 0x7AC550 deserializes the EVE cue's KUHC into the registered
        // ai::Trigger (0x334E832A); 0x700CD0 rewinds the parameter reader,
        // binds the target AI instance, then invokes the method. The same
        // gamecode Trigger reader handles the serialized stock here.
        const reflx::Resource resource{stock, size, nullptr, 0};
        reflx::Reflected reflected(resource, nullptr);
        if (reflected.view().rawNode()->hash != 0x334E832Au) return -2;
        Trigger trigger(reflected.view());
        MDF* ownerAI = eventOwner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(eventOwner, 0x45, 0) : nullptr;
        trigger.bind(ownerAI);

        return trigger.run();
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9012, "EVE trigger stock: %s", e.what());
        return -2;
    }
}

i32 eventDialogueRun(const u8* stock, u64 size, OBJ* eventOwner, u32 lineKey, f32 cueDuration) {
    if (!stock || size < 16) return -2;
    try {
        const reflx::Resource resource{stock, size, nullptr, 0};
        reflx::Reflected reflected(resource, nullptr);
        if (reflected.view().rawNode()->hash != kTriggerClass) return -2;
        Trigger trigger(reflected.view());
        MDF* ownerAI = eventOwner ? Rabbids::g_AIFunctionTable->OBJ_MDFGet(eventOwner, 0x45, 0) : nullptr;
        trigger.bind(ownerAI);

        return trigger.runCueStock(lineKey, cueDuration);
    } catch (const std::exception& e) {
        Gear::logCoded("Rabbids", Gear::Severity::Warning, 9013, "EVE dialogue stock: %s", e.what());
        return -2;
    }
}

}  // namespace ai
