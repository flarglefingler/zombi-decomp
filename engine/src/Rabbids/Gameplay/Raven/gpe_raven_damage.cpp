#include "Rabbids/Gameplay/Raven/gpe_raven.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/game_manager.h"

namespace rabbids {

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

void GPE_Raven::die(core::Vec3 direction) {
    // 0x10181620: both branches use bone 0xDED10611 (verified in the raw call arguments).
    const auto& ai = *g_AIFunctionTable;
    dying_ = true;
    core::Mat4 bone;
    ai.SKL_GlobalGet(skeleton_, 0xDED10611, &bone);
    deathAction_ = 0x32;
    if (animalType_ != 1) {
        grounded_ = false;
        if (ai.ACT_CurGet(action_) != 0) deathAction_ = 0x33;
    }

    const core::Vec3 position{bone.at(0, 3), bone.at(1, 3), bone.at(2, 3)};
    ai.OBJ_ControlRenderSet(object, 0);
    ai.OBJ_ControlApplySet(object, 0);
    OBJ* corpse = ai.OBJ_DuplicatePosSet(object, &position);
    corpse_ = ai.OBJ_ObjRefGet(corpse);
    ai.OBJ_ControlRenderSet(corpse, 1);
    ai.OBJ_ControlApplySet(corpse, 1);

    // The original instance also keeps the copy's ACT, not its own old ACT.
    action_ = ai.OBJ_MDFGet(corpse, 0xF, 0);
    ai.ACT_CurSet(action_, deathAction_, 0);
    if (core::dot(direction, direction) != 0) direction = core::normalize(direction) * 1.7f;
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

}  // namespace rabbids
