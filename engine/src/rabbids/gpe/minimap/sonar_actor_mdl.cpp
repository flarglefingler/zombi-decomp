#include "rabbids/gpe/minimap/sonar_actor_mdl.h"

#include "rabbids/interfaces.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {

// The hooks' and the methods' (0x101F13A0, 0x101F1370)
void callbackApplyOn(ai::Model* m) {
    if (auto* s = dynamic_cast<SonarActorMdl*>(m)) s->applyOn();
}

void callbackApplyOff(ai::Model* m) {
    if (auto* s = dynamic_cast<SonarActorMdl*>(m)) s->applyOff();
}

i32 methodApplyOn(ai::Model* m, const reflx::zd_MethodParams*) {
    callbackApplyOn(m);
    return 1;
}

i32 methodApplyOff(ai::Model* m, const reflx::zd_MethodParams*) {
    callbackApplyOff(m);
    return 1;
}

reflx::zd_Method g_methods[] = {
    {"ApplyOn_CB", 0, 0, &methodApplyOn},    // 0x101F13A0
    {"ApplyOff_CB", 0, 0, &methodApplyOff},  // 0x101F1370
};

}  // namespace

SonarActorMdl::SonarActorMdl(const reflx::View&) {
    // 0x101F1540 (0x101F0F30: the entry's constructor)
}

SonarActorMdl::~SonarActorMdl() {
    // 0x101F13D0
    if (sonar_.registered) sonar_.unregister();
}

void SonarActorMdl::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void SonarActorMdl::zd_Reset() {
    // 0x101F1500
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOn, modifier, &callbackApplyOn);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &callbackApplyOff);
    sonar_.reset();
}

void SonarActorMdl::zd_Init() {
    // 0x101F1470
    sonar_.registerAs(object);
}

void SonarActorMdl::zd_Update(f32) {
    // 0x101F1490
    if (!sonar_.registered) return;
    core::Vec3 p{};
    g_AIFunctionTable->OBJ_PosGet(object, &p);
    sonar_.position = p;
    sonar_.detectable = true;
}

void SonarActorMdl::applyOn() {
    // 0x101F1450
    sonar_.registerAs(object);
}

void SonarActorMdl::applyOff() {
    // 0x101F1440
    sonar_.unregister();
}

}  // namespace rabbids
