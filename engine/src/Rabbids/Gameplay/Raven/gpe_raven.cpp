#include "Rabbids/Gameplay/Raven/gpe_raven.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/tuning.h"

namespace rabbids {

GPE_Raven::GPE_Raven(const reflx::View& values)
    : ScannerPickable(values), pickup_(values.structField("m_PickableCallback")) {
    // 0x10180ED0 / 0x10182C70.
    const Tuning t(values, kClassName);
    animalType_ = t.i("m_AnimalType");
    ravenImpact_ = t.key("m_VFX_Impact_Raven");
    ratImpact_ = t.key("m_VFX_Impact_Rat");
}

GPE_Raven::~GPE_Raven() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &paf);
}

void GPE_Raven::reset() {
    // 0x10182C00: callback registration, ScannerPickable reset, sonar reset (raw instructions).
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &applyOff);
    ScannerPickable::reset();
    sonar_.reset();
    // ApplyOn_CB is 0x1002DF20 -> 0x101CB1F0, which only returns 1.
}

void GPE_Raven::init() {
    // 0x10182930.
    const auto& ai = *g_AIFunctionTable;
    if (!ai.OBJ_IsDuplicated(object)) dying_ = false;
    dead_ = bounced_ = false;
    fallTime_ = 0;
    skeleton_ = ai.OBJ_MDFGet(object, 6, 0);
    action_ = ai.OBJ_MDFGet(object, 0xF, 0);
    if (animalType_ == 0) {
        OBJ* kitOwner = g_ai_EngineInterface->objectGet(0x5AD05AD0);
        ai.ACT_KitMerge(action_, ai.OBJ_MDFGet(kitOwner, 0xF, 0), 1, 0x32, 0x37);
    }

    if (ai.ACT_CurGet(action_) < 0) ai.ACT_CurSet(action_, 0x32, 0);
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &paf);
    pafTarget_ = ai.OBJ_MdfByRankGet(object, 0);
    pafListenerAdd(pafTarget_, this, &paf);
    pickup_.objectSet(object, modifier);
    pickup_.reset();

    // 0x10161D40 registers the owner's BeforeDestroy_InteractiveTemplate_CB (0x10180E70).
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    pickup_.activationSet([this] { pickup(); });
    StringStruct text;
    text.owner = 0xA6D027CE;
    text.txdRank = 2;
    pickup_.textSet(text);
    sonar_.registerAs(object);
    pickedUp_ = false;
}

void GPE_Raven::start() {
    // 0x10182910 -> 0x1000B220: AfterPhysics_CB on world list 0, event 1.
    g_ai_EngineInterface->worldCallbackAdd(modifier, 0, 1, &afterPhysics);
}

void GPE_Raven::afterPhysics(ai::Model* model) {
    // 0x101813C0 -> 0x101828A0. A dead/unregistered animal retains its last point.
    auto* raven = static_cast<GPE_Raven*>(model);
    if (!raven->sonar_.registered) return;
    raven->scanPoint_ = raven->object->posGet();
    if (raven->skeleton_) g_AIFunctionTable->SKL_GlobalTranslationGet(raven->skeleton_, 0x530EC1CB, &raven->scanPoint_);
    raven->sonar_.position = raven->scanPoint_;
    raven->sonar_.detectable = true;
}

void GPE_Raven::applyOff(ai::Model* model) {
    // 0x10180E40 -> 0x101813D0.
    auto* raven = static_cast<GPE_Raven*>(model);
    raven->sonar_.unregister();
    if (GameManager* game = GameManager::instance()) game->markerRemove(raven->object, nullptr);
}

void GPE_Raven::beforeDestroy(ai::Model* model) {
    // 0x10180E70 -> 0x10181420.
    static_cast<GPE_Raven*>(model)->pickup_.beforeDestroy();
}

void GPE_Raven::methodsRegister() {
    static reflx::Method methods[] = {
        {"ApplyOn_CB", 0, 0, [](ai::Model*, const reflx::MethodParams*) -> i32 { return 1; }},
        {"ApplyOff_CB", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             applyOff(m);
             return 1;
         }},
        {"BeforeDestroy_CB", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             applyOff(m);
             return 1;
         }},
        {"BeforeDestroy_InteractiveTemplate_CB", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             beforeDestroy(m);
             return 0;
         }},
        {"AfterPhysics_CB", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             afterPhysics(m);
             return 0;
         }},
    };
    rabbids::methodsRegister(kClassName, methods);
}

void GPE_Raven::update(f32 dt) {
    // 0x10182BA0: scanner update, death update, then the pickup's point/range/enabled writes.
    ScannerPickable::update(dt);
    deathUpdate(dt);
    pickup_.rangeSet(30);
    pickup_.pointSet(object->posGet() + core::Vec3{0, 0, 0.2f});
    pickup_.enable(dead_);
}

void GPE_Raven::deathUpdate(f32 dt) {
    // 0x10181280.
    if (!dying_) return;
    const auto& ai = *g_AIFunctionTable;
    const bool finished = ai.ACT_CurFinished(action_);
    if (deathAction_ == 0x32 && finished) {
        if (animalType_ != 1) {
            if (!grounded_) {
                fallUpdate(dt);
                if (dead_) pickup_.callbackUpdate(dt);
                return;
            }

            deathAction_ = 0x35;
            ai.ACT_CurSet(action_, 0x35, 0);
        }

        dead_ = true;
    } else if (deathAction_ == 0x33 && finished) {
        deathAction_ = 0x34;
        ai.ACT_CurSet(action_, 0x34, 0);
    } else if (animalType_ != 1 &&
               (deathAction_ == 0x34 || ((deathAction_ == 0x33 || deathAction_ == 0x32) && !finished))) {
        fallUpdate(dt);
    }

    if (dead_) pickup_.callbackUpdate(dt);
}

}  // namespace rabbids
