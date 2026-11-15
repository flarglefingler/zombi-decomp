#include "rabbids/gpe/torch_light.h"

#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/tuning.h"

namespace rabbids {
namespace {

zd_OBJ* resolve(zd_OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

GPE_TorchLight::GPE_TorchLight(const reflx::View& values) {
    // 0x10180960: the reflected fields; 0x1017FF00 clears the copies and lit flag.
    const Tuning t(values, kClassName);
    haloTemplate_ = t.key("m_VFXThird_Halo");
    flareTemplate_ = t.key("m_VFXThird_LensFlare");
    offset_ = t.v("m_Fx_offset");
}

void GPE_TorchLight::zd_Init() {
    // 0x101807C0 overrides the reflected templates with these two shipped resources.
    lit_ = false;
    haloTemplate_ = 0x5800ACBA;
    flareTemplate_ = 0x5800ACC5;
    g_ai_EngineInterface->zd_CallbackRemove(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->zd_CallbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void GPE_TorchLight::zd_Update(f32) {
    // 0x10180040 -> 0x101800C0: only the local player's current puppet owns these effects.
    PlayerManager* manager = PlayerManager::instance();
    zd_Player* player = manager ? manager->player(0) : nullptr;
    PlayableActor* actor = player ? player->actor : nullptr;
    Puppet* puppet = actor && actor->puppet() ? actor->puppet()->puppetOfKind(0) : nullptr;
    const auto& ai = *g_AIFunctionTable;

    if (!puppet || ai.OBJ_OwnerGet(object) != puppet->object) return;

    const bool lit = actor->flashLightHighLit();
    zd_OBJ* halo = resolve(halo_);
    zd_OBJ* flare = resolve(flare_);

    if (lit != lit_ && halo && flare) {
        lit_ = lit;
        halo->zd_ControlRenderSet(lit_);
        flare->zd_ControlRenderSet(lit_);
        return;
    }

    zd_OBJ* haloModel = g_ai_EngineInterface->zd_ObjectGet(haloTemplate_);
    zd_OBJ* flareModel = g_ai_EngineInterface->zd_ObjectGet(flareTemplate_);
    if (!halo && !flare && haloModel && flareModel) {
        g_ai_EngineInterface->zd_CallbackRemove(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
        g_ai_EngineInterface->zd_CallbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
        core::Mat4 matrix;
        object->zd_MatrixGetM44(&matrix);
        const core::Vec3 position = matrix.transformPoint(offset_);
        const core::Vec3 sight = object->zd_SightGet() * -1.0f;
        const core::Vec3 bank{matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};

        halo = ai.OBJ_DuplicatePosSet(haloModel, &position);
        halo_ = ai.OBJ_ObjRefGet(halo);
        halo->zd_SightBankingSet(&sight, &bank);
        flare = ai.OBJ_DuplicatePosSet(flareModel, &position);
        flare_ = ai.OBJ_ObjRefGet(flare);
        flare->zd_SightBankingSet(&sight, &bank);
        ai.OBJ_HieSetFather(halo, object);
        ai.OBJ_HieSetFather(flare, object);
        lit_ = lit;
        halo->zd_ControlRenderSet(lit_);
        flare->zd_ControlRenderSet(lit_);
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
    zd_OBJ* halo = resolve(torch.halo_);
    zd_OBJ* flare = resolve(torch.flare_);

    if (halo && flare) {
        halo->zd_ControlRenderSet(false);
        flare->zd_ControlRenderSet(false);
    }
}

void GPE_TorchLight::beforeDestroy(ai::Model* model) {
    // 0x101805A0: independently destroy each remaining copy.
    auto& torch = *static_cast<GPE_TorchLight*>(model);
    if (zd_OBJ* halo = resolve(torch.halo_)) g_AIFunctionTable->OBJ_DestroyRequest(halo);
    if (zd_OBJ* flare = resolve(torch.flare_)) g_AIFunctionTable->OBJ_DestroyRequest(flare);
}

void GPE_TorchLight::methodsRegister() {
    static reflx::zd_Method methods[] = {
        {"ApplyOff_CB", 0, 0,
         [](ai::Model* model, const reflx::zd_MethodParams*) -> i32 {
             applyOff(model);
             return 0;
         }},
        {"RenderOff_CB", 0, 0,
         [](ai::Model*, const reflx::zd_MethodParams*) -> i32 {
             return 0;  // 0x10212D40 -> 0x1005D250
         }},
        {"BeforeDestroy_CB", 0, 0,
         [](ai::Model* model, const reflx::zd_MethodParams*) -> i32 {
             beforeDestroy(model);
             return 0;
         }},
    };
    rabbids::methodsRegister(kClassName, methods);
}

}  // namespace rabbids
