#include "Rabbids/Player/GPE_TorchLight.h"

#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"

// GPE_TorchLight: the halo and the lens flare of the third-person flashlight (class comment in
// GPE_TorchLight.h). The constructor reads the reflected fields, init() replaces the two effect templates
// with the shipped ones and hooks the ApplyOff and BeforeDestroy callbacks, update() makes the two effects
// once and then follows the flashlight's high beam, and methodsRegister() exposes the three callbacks
// (ApplyOff_CB, RenderOff_CB, BeforeDestroy_CB) to the data. docs/player.md, Flashlight.
// Was: GPE_TorchLight.cpp, torch_light.cpp

namespace Rabbids {

namespace {

// The shipped effect templates that init() and update() fall back to (0x101807C0): the object keys of
// the third-person torch's halo and of its lens flare.
constexpr u32 kTorchHaloTemplate = 0x5800ACBA;
constexpr u32 kTorchFlareTemplate = 0x5800ACC5;

OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

GPE_TorchLight::GPE_TorchLight(const reflx::View& values) {
    // 0x10180960: the reflected fields; 0x1017FF00 clears the copies and lit flag.
    const Tuning tuning(values, kClassName);
    haloTemplate_ = tuning.readKey("m_VFXThird_Halo");
    flareTemplate_ = tuning.readKey("m_VFXThird_LensFlare");
    offset_ = tuning.readVec3("m_Fx_offset");
}

void GPE_TorchLight::init() {
    // 0x101807C0 overrides the reflected templates with these two shipped resources.
    lit_ = false;
    haloTemplate_ = kTorchHaloTemplate;
    flareTemplate_ = kTorchFlareTemplate;

    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackApplyOff, modifier, &applyOff);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackApplyOff, modifier, &applyOff);

    g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &beforeDestroy);
}

void GPE_TorchLight::update(f32) {
    // 0x10180040 -> 0x101800C0: only the local player's current puppet owns these effects. Ours (co-op): and the puppet of another
    // machine's player's body (the original has one player: its torch is the one the effects follow)
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = nullptr;
    Puppet* puppet = nullptr;
    const auto& aiTable = *g_AIFunctionTable;
    for (u32 slot = 0; manager && slot < PlayerManager::kSlotCount && !actor; slot++) {
        Player* player = manager->player(slot);
        PlayableActor* candidate = player ? player->actor : nullptr;
        Puppet* main = candidate && candidate->puppet() ? candidate->puppet()->puppetOfKind(0) : nullptr;
        if (main && aiTable.OBJ_OwnerGet(object) == main->object) {
            actor = candidate;
            puppet = main;
        }
    }

    if (!puppet) return;

    // Both effects exist: show them with the flashlight's high beam.
    const bool lit = actor->flashLightHighLit();
    OBJ* halo = resolve(halo_);
    OBJ* flare = resolve(flare_);

    if (lit != lit_ && halo && flare) {
        lit_ = lit;
        halo->controlRenderSet(lit_);
        flare->controlRenderSet(lit_);

        return;
    }

    // Neither effect exists yet: make both from their templates at the torch, facing along its sight.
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

        halo = aiTable.OBJ_DuplicatePosSet(haloModel, &position);
        halo_ = aiTable.OBJ_ObjRefGet(halo);
        halo->sightBankingSet(&sight, &bank);

        flare = aiTable.OBJ_DuplicatePosSet(flareModel, &position);
        flare_ = aiTable.OBJ_ObjRefGet(flare);
        flare->sightBankingSet(&sight, &bank);

        aiTable.OBJ_HieSetFather(halo, object);
        aiTable.OBJ_HieSetFather(flare, object);

        lit_ = lit;
        halo->controlRenderSet(lit_);
        flare->controlRenderSet(lit_);

        actor->torchHaloSet(halo_);    // 0x101806C0: +0xF5C
        actor->torchFlareSet(flare_);  // 0x10180740: +0xF58

        return;
    }

    // Neither template resolves: go back to the shipped ones for the next tick.
    if (!haloModel && !flareModel) {
        haloTemplate_ = kTorchHaloTemplate;
        flareTemplate_ = kTorchFlareTemplate;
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
