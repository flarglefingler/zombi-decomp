#include "rabbids/scripts/trigger.h"

#include "rabbids/interfaces.h"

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

void Trigger::bind(zd_MDF* owner) {
    using namespace rabbids;
    method_ = nullptr;
    modifier_ = nullptr;
    // 0x6DBA50: m_obj 0 (DAT_00DAC7BC) names the AI being loaded (vt+0x34): its instance's class must
    // be m_classId; else the object's (DAT_00DB9258 vt+0x28: the world's object of that key) first AI
    // modifier of that class
    auto classOf = [](zd_MDF* m) -> u32 {
        const char* name = g_ai_EngineInterface->zd_ModelClassNameGet(m);
        return name ? reflx::hashName(name) : 0;
    };
    if (objectKey_ == 0) {
        if (owner && classOf(owner) == classId_) modifier_ = owner;
    } else if (zd_OBJ* o = g_ai_EngineInterface->zd_LevelObjectGet(objectKey_)) {
        for (i64 i = 0;; i++) {
            zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
            if (!m) break;
            if (classOf(m) == classId_) {
                modifier_ = m;
                break;
            }
        }
    }
    // 0x102FE760: with the modifier, the class registrator's method (vt+0x48(class, m_operationId))
    if (modifier_) method_ = g_reflx_ClassRegistratorInterface->zd_MethodGet(classId_, operation_);
}

i32 Trigger::run() const {
    // 0x102FE8D0
    if (!method_) return -2;
    // (the reader's vt+0x24(0), its data and size from m_fileBuffer, vt+0x30: the size)
    if (paramsSize_ == 0 || !modifier_) return -1;
    ai::Model* instance = rabbids::g_ai_EngineInterface->zd_ModelGet(modifier_);
    // [I] The original calls the method with a null instance when the modifier has none; here none is
    // possible only for a class the gamecode doesn't implement, which has no methods
    if (!instance) return -1;
    const reflx::zd_MethodParams view{this, 0x80, kTriggerClass, true};  // 0x102FE670
    return method_->function(instance, &view);
}

const Trigger* Trigger::from(const reflx::zd_MethodParams* p) {
    return p && p->classHash == kTriggerClass ? static_cast<const Trigger*>(p->data) : nullptr;
}

}  // namespace ai
