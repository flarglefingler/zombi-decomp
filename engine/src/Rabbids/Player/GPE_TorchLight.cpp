#include "Rabbids/Player/GPE_TorchLight.h"

#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Tuning.h"

// GPE_TorchLight (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   GPE_TorchLight.cpp                    (no class of its own)

namespace Rabbids {

namespace {

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

GPE_TorchLight::GPE_TorchLight(const reflx::View& values) {
    // 0x10180960: the reflected fields; 0x1017FF00 clears the copies and lit flag.
    const Tuning t(values, kClassName);
    haloTemplate_ = t.key("m_VFXThird_Halo");
    flareTemplate_ = t.key("m_VFXThird_LensFlare");
    offset_ = t.v("m_Fx_offset");
}

void GPE_TorchLight::init() {
    // 0x101807C0 overrides the reflected templates with these two shipped resources.
    lit_ = false;
    haloTemplate_ = 0x5800ACBA;
    flareTemplate_ = 0x5800ACC5;
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void GPE_TorchLight::update(f32) {
    // 0x10180040 -> 0x101800C0: only the local player's current puppet owns these effects.
    PlayerManager* manager = PlayerManager::instance();
    Player* player = manager ? manager->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    Puppet* puppet = actor && actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr;
    const auto& ai = *g_AIFunctionTable;

    if (!puppet || ai.OBJ_OwnerGet(object) != puppet->object) return;

    const bool lit = actor->flashLightHighLit();
    OBJ* halo = resolve(halo_);
    OBJ* flare = resolve(flare_);

    if (lit != lit_ && halo && flare) {
        lit_ = lit;
        halo->controlRenderSet(lit_);
        flare->controlRenderSet(lit_);
        return;
    }

    OBJ* haloModel = g_ai_EngineInterface->objectGet(haloTemplate_);
    OBJ* flareModel = g_ai_EngineInterface->objectGet(flareTemplate_);
    if (!halo && !flare && haloModel && flareModel) {
        g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
        g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
        Gear::Mat4 matrix;
        object->matrixGetM44(&matrix);
        const Gear::Vec3 position = matrix.transformPoint(offset_);
        const Gear::Vec3 sight = object->sightGet() * -1.0f;
        const Gear::Vec3 bank{matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};

        halo = ai.OBJ_DuplicatePosSet(haloModel, &position);
        halo_ = ai.OBJ_ObjRefGet(halo);
        halo->sightBankingSet(&sight, &bank);
        flare = ai.OBJ_DuplicatePosSet(flareModel, &position);
        flare_ = ai.OBJ_ObjRefGet(flare);
        flare->sightBankingSet(&sight, &bank);
        ai.OBJ_HieSetFather(halo, object);
        ai.OBJ_HieSetFather(flare, object);
        lit_ = lit;
        halo->controlRenderSet(lit_);
        flare->controlRenderSet(lit_);
        actor->torchHaloSet(halo_);   // 0x101806C0: +0xF5C
        actor->torchFlareSet(flare_); // 0x10180740: +0xF58

        return;
    }

    if (!haloModel && !flareModel) {
        haloTemplate_ = 0x5800ACBA;
        flareTemplate_ = 0x5800ACC5;
    }
}

void GPE_TorchLight::applyOff(ai::Model* model) {
    // 0x10180530: both must still exist to hide either.
    auto& torch = *static_cast<GPE_TorchLight*>(model);
    OBJ* halo = resolve(torch.halo_);
    OBJ* flare = resolve(torch.flare_);

    if (halo && flare) {
        halo->controlRenderSet(false);
        flare->controlRenderSet(false);
    }
}

void GPE_TorchLight::beforeDestroy(ai::Model* model) {
    // 0x101805A0: independently destroy each remaining copy.
    auto& torch = *static_cast<GPE_TorchLight*>(model);
    if (OBJ* halo = resolve(torch.halo_)) g_AIFunctionTable->OBJ_DestroyRequest(halo);
    if (OBJ* flare = resolve(torch.flare_)) g_AIFunctionTable->OBJ_DestroyRequest(flare);
}

void GPE_TorchLight::methodsRegister() {
    static reflx::Method methods[] = {
        {"ApplyOff_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             applyOff(model);
             return 0;
         }},
        {"RenderOff_CB", 0, 0,
         [](ai::Model*, const reflx::MethodParams*) -> i32 {
             return 0;  // 0x10212D40 -> 0x1005D250
         }},
        {"BeforeDestroy_CB", 0, 0,
         [](ai::Model* model, const reflx::MethodParams*) -> i32 {
             beforeDestroy(model);
             return 0;
         }},
    };
    Rabbids::methodsRegister(kClassName, methods);
}

}  // namespace Rabbids
