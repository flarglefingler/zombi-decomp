#include "Rabbids/Gameplay/GPE_Raven.h"

#include <array>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// GPE_Raven (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   gpe_raven.cpp                            (no class of its own)
//   gpe_raven_damage.cpp              (no class of its own)
//   gpe_raven_fall.cpp                  (no class of its own)
//   gpe_raven_pickup.cpp              (no class of its own)

namespace Rabbids {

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
    Rabbids::methodsRegister(kClassName, methods);
}

void GPE_Raven::update(f32 dt) {
    // 0x10182BA0: scanner update, death update, then the pickup's point/range/enabled writes.
    ScannerPickable::update(dt);
    deathUpdate(dt);
    pickup_.rangeSet(30);
    pickup_.pointSet(object->posGet() + Gear::Vec3{0, 0, 0.2f});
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

void GPE_Raven::paf(ai::Model* model, const DamageInfo& hit) {
    // 0x101819C0: every paf kills a live animal; no damage/type threshold.
    auto* raven = static_cast<GPE_Raven*>(model);
    if (raven->dying_) return;
    const auto& ai = *g_AIFunctionTable;
    u32 key = raven->animalType_ == 1 ? raven->ratImpact_ : raven->ravenImpact_;
    if (!key) key = raven->animalType_ == 1 ? 0x5800BAAB : 0x06D103AA;
    OBJ* effect = ai.OBJ_DuplicatePosSet(g_ai_EngineInterface->objectGet(key), &hit.pos);
    ai.OBJ_ControlApplySet(effect, 1);
    ai.OBJ_ControlRenderSet(effect, 1);
    raven->die(hit.dir);
}

void GPE_Raven::die(Gear::Vec3 direction) {
    // 0x10181620: both branches use bone 0xDED10611 (verified in the raw call arguments).
    const auto& ai = *g_AIFunctionTable;
    dying_ = true;
    Gear::Mat4 bone;
    ai.SKL_GlobalGet(skeleton_, 0xDED10611, &bone);
    deathAction_ = 0x32;
    if (animalType_ != 1) {
        grounded_ = false;
        if (ai.ACT_CurGet(action_) != 0) deathAction_ = 0x33;
    }

    const Gear::Vec3 position{bone.at(0, 3), bone.at(1, 3), bone.at(2, 3)};
    ai.OBJ_ControlRenderSet(object, 0);
    ai.OBJ_ControlApplySet(object, 0);
    OBJ* corpse = ai.OBJ_DuplicatePosSet(object, &position);
    corpse_ = ai.OBJ_ObjRefGet(corpse);
    ai.OBJ_ControlRenderSet(corpse, 1);
    ai.OBJ_ControlApplySet(corpse, 1);

    // The original instance also keeps the copy's ACT, not its own old ACT.
    action_ = ai.OBJ_MDFGet(corpse, 0xF, 0);
    ai.ACT_CurSet(action_, deathAction_, 0);
    if (Gear::dot(direction, direction) != 0) direction = Gear::normalize(direction) * 1.7f;
    if (GPE_Raven* copy = instanceOf<GPE_Raven>(corpse)) {
        copy->velocity_ = direction;
        copy->dying_ = true;
        copy->speed_ = 2;
        copy->deathAction_ = deathAction_;
        corpse->posSet(&position);
        copy->sonar_.unregister();
    }

    if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
    const ScannerPickable* source = instanceOf<ScannerPickable>(object);
    const bool known = source && source->scanKnown();
    if (ScannerPickable* scanner = instanceOf<ScannerPickable>(corpse)) {
        scanner->typeSet(kDestructibleAlt);
        if (known) {
            scanner->stateSet(kAnalysed, true);
            scanner->markAdd(0xC, nullptr, nullptr, 0, 0);
        }
    }
}

void GPE_Raven::fallUpdate(f32 dt) {
    // 0x10181B60: one motion ray and five downward ground rays, all in context 2.
    const Gear::Vec3 position = object->posGet();
    speed_ += (terminalSpeed_ - speed_) * dt;
    Gear::Vec3 delta = (object->sightGet() * 0.08f + velocity_ - Gear::Vec3{0, 0, 1}) * (dt * speed_);
    if (bounced_) delta = rotateCW(delta, 3.1415927f, {0, 0, 1});
    if ((std::fabs(velocity_.x) > 1e-7f || std::fabs(velocity_.y) > 1e-7f || std::fabs(velocity_.z) > 1e-7f) &&
        Gear::dot(velocity_, velocity_) > 0.001f)
        velocity_ = velocity_ - velocity_ * 0.25f;
    else
        velocity_ = {};

    auto& physics = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result;
    };

    std::array<Query, 6> queries{};
    const Gear::Vec3 offsets[] = {{0, 0, 0.1f}, {0.1f, 0, 0.1f}, {0, 0.1f, 0.1f}, {-0.1f, 0, 0.1f}, {0, -0.1f, 0.1f}};
    for (size_t i = 0; i < queries.size(); ++i) {
        Query& query = queries[i];
        query.ray = physics.rayNew();
        query.params = physics.queryParamsNew();
        const Gear::Vec3 origin = i == 0 ? position - delta * 0.2f : position + offsets[i - 1];
        const Gear::Vec3 rayDelta = i == 0 ? delta * 1.7f : Gear::Vec3{0, 0, -0.5f};
        query.ray->set(&origin, &rayDelta);
        query.params->queryMaskSet(0x801, 0);
        query.ray->commit();
        query.params->commit();
        query.result = physics.castRayWorld(2, physics.worldGet(0), query.ray, 1, query.params);
    }

    physics.queriesRun(2);
    const auto hitAt = [&](size_t i) -> const physics::CastHit* {
        const auto* result = queries[i].result;
        return result && result->countGet() ? result->hitGet(0) : nullptr;
    };
    const auto groundFind = [&] {
        for (size_t i = 1; i < queries.size(); ++i) {
            if (const auto* hit = hitAt(i); hit && !grounded_) {
                grounded_ = true;
                groundPosition_ = hit->position;
                groundNormal_ = hit->normal;
            }
        }
    };

    const auto land = [&] {
        object->posSet(&groundPosition_);
        const Gear::Vec3 sight = object->sightGet();
        object->bankingSightSet(&groundNormal_, &sight);
        deathAction_ = 0x35;
        g_AIFunctionTable->ACT_CurSet(action_, deathAction_, 0);
        dead_ = true;
    };

    if (const auto* hit = hitAt(0)) {
        const u32 material = hit->materialGet();
        if (material == 0x14 || material == 0x12 || material == 0x13) {
            if (AIManager* manager = AIManager::instance(); manager && manager->sound())
                manager->sound()->animalWater(object);
        }

        groundPosition_ = hit->position;
        groundNormal_ = hit->normal;
        groundFind();
        if (grounded_) {
            land();
        } else {
            if (!bounced_) delta = rotateCW(delta, 3.1415927f, {0, 0, 1});
            const Gear::Vec3 next = position + delta;
            object->posSet(&next);
            bounced_ = true;
        }
    } else {
        if (deathAction_ == 0x34 || (deathAction_ == 0x32 && fallTime_ >= 0.09f)) {
            groundFind();
            if (grounded_) land();
        }

        if (!grounded_) {
            const Gear::Vec3 next = position + delta;
            object->posSet(&next);
        }
    }

    fallTime_ += dt;
    for (Query& query : queries) {
        if (query.result) physics.resultRelease(query.result);
        physics.queryParamsRelease(query.params);
        physics.rayRelease(query.ray);
    }
}

bool GPE_Raven::pickup() {
    // 0x10181440: rat 212, pigeon 213, raven 211. The callback's user owns the inventory.
    if (pickedUp_) return false;
    pickedUp_ = true;
    Player* user = pickup_.user();
    Inventory* inventory = user && user->actor ? user->actor->inventory() : nullptr;
    if (!inventory) return false;
    const i32 item = animalType_ == 1 ? 212 : animalType_ == 2 ? 213 : 211;
    if (inventory->fits(item, 1)) {
        pickup_.promptShow(false);
        pickup_.enable(false);
        g_AIFunctionTable->OBJ_ControlRenderSet(object, 0);

        // 0x100DC1E0 -> 0x1024A1C0, the campaign path. The game-flags bit-6 versus path
        // calls 0x100E1B10 instead; versus remains outside the PC campaign (T18).
        inventory->add(item, 1, 1, true);
        if (GameManager* game = GameManager::instance()) game->markerRemove(object, nullptr);
        if (ScannerPickable* scanner = instanceOf<ScannerPickable>(object)) scanner->retiredSet(true);

        return true;
    }

    pickedUp_ = false;
    StringStruct full;
    full.owner = 0xA6D027CE;
    full.txdRank = 0x24;
    pickup_.timedTextShow(full, 1.5f);

    return false;
}

}  // namespace Rabbids
