#include "Rabbids/Gameplay/Hazards/ai_paffable.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

AI_Paffable::AI_Paffable(const reflx::View& values, const char* className) : Entity(values, className) {
    const reflx::View base = values.base(kClassName);
    const Tuning t(base, className);
    playerOnly_ = t.b("m_paffableOnlyByPJ");
    impact_ = t.b("m_Impact");
    execFrequency_ = t.f("f_exec_frequency");
    mass_ = t.f("m_Mass");
    trigger_ = ai::Trigger(base.structField("trig_exec"));
    for (size_t i = 0; i < base.arraySize("trig_exec_add"); ++i)
        extraTriggers_.emplace_back(base.element("trig_exec_add", i));
}

AI_Paffable::~AI_Paffable() {
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
}

void AI_Paffable::reset() {
    // 0x10134930: register the hit on the object's rank-zero modifier.
    Entity::reset();
    if (pafTarget_) pafListenerRemove(pafTarget_, this, &onPaf);
    pafTarget_ = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
    if (pafTarget_) pafListenerAdd(pafTarget_, this, &onPaf);  // [I, T284] typed hit callback

    // [I, T284] The host has no registry ancestry query here.
    kinematic_ = false;
    for (i64 i = 0; MDF* m = g_AIFunctionTable->OBJ_MDFGet(object, 0x45, i); ++i) {
        const char* name = g_ai_EngineInterface->modelClassNameGet(m);
        if (name && reflx::hashName(name) == 0xA5AC4071u) {  // rabbids::GPE_Kinematic
            kinematic_ = true;
            break;
        }
    }

    banking_ = initialBanking_ = object->bankingGet();
    sight_ = initialSight_ = object->sightGet();
    initialPosition_ = object->posGet();
}

void AI_Paffable::init() {
    Entity::init();
    trigger_.bind(modifier);
    for (auto& trigger : extraTriggers_) trigger.bind(modifier);
}

void AI_Paffable::onPaf(ai::Model* instance, const DamageInfo& paf) {
    static_cast<AI_Paffable*>(instance)->receive(paf);
}

void AI_Paffable::receive(const DamageInfo& paf) {
    // 0x10134580
    if (playerOnly_) {
        const Entity* sender = paf.sender.get();
        if (!sender) return;
        const i32 type = sender->type();
        if (type != 0x15 && type != 0x1B && type != 0x1C && type != 0x1D) return;
    }

    if (execTimer_ <= 0.0f) {
        execTimer_ = execFrequency_;
        trigger_.run();
        for (const auto& trigger : extraTriggers_) trigger.run();
    }

    constexpr f32 epsilon = 0.0001f;
    if (impact_ && (std::abs(paf.dir.x) > epsilon || std::abs(paf.dir.y) > epsilon || std::abs(paf.dir.z) > epsilon)) {
        const Gear::Vec3 direction = Gear::normalize(paf.dir);
        const Gear::Vec3 x = object->xAxisGet();
        auto perturb = [] { return g_zd_RandomTable.next() * 0.2f - 0.1f; };

        banking_ = banking_ + direction * 0.1f;
        offset_ = offset_ + direction * perturb();
        sight_ = sight_ + x * perturb();
        offset_ = offset_ + x * perturb();
        offset_.z += g_zd_RandomTable.next() * 0.1f;
        impactTime_ = 1.0f;
    }

    paffed_ = paffedThisFrame_ = true;
    onHit(paf);
}

void AI_Paffable::update1(f32 dt) {
    // 0x10134290
    entityUpdate(dt);
    if (paffed_) {
        paffed_ = paffedThisFrame_;
        paffedThisFrame_ = false;
    }

    if (execTimer_ >= 0.0f) execTimer_ -= dt;
    if (!impact_ || impactTime_ <= 0.0f || kinematic_) return;

    const f32 speed = mass_ * dt;
    banking_ = vecSlerp(banking_, initialBanking_, speed, true);
    sight_ = vecSlerp(sight_, initialSight_, speed, true);
    g_AIFunctionTable->OBJ_BankingSet(object, &banking_, &sight_);
    offset_ = offset_ * (1.0f - std::clamp(speed * 2.0f, 0.0f, 1.0f));
    const Gear::Vec3 from = object->posGet();
    const Gear::Vec3 to = from + (initialPosition_ + offset_ - from) * std::clamp(speed, 0.0f, 1.0f);
    object->posSet(&to);

    impactTime_ -= dt;
    if (impactTime_ <= 0.0f) {
        g_AIFunctionTable->OBJ_BankingSet(object, &initialBanking_, &initialSight_);
        object->posSet(&initialPosition_);
    }
}

void AI_Paffable::methodsRegister() {
    static reflx::Method methods[] = {
        {"Test_PaffableOnPaf", 0, 0,
         [](ai::Model* m, const reflx::MethodParams*) -> i32 {
             return static_cast<AI_Paffable*>(m)->paffed_;  // 0x10134190 -> 0x10134900
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

}  // namespace Rabbids
