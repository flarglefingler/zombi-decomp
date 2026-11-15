// rabbids::PlayableActor's spit screen: the spitter's slime on the view (docs/gameplay/
// zombie_types.md 5.3; the blood screen's pattern, playable_actor_blood.cpp).

#include "rabbids/interfaces.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void PlayableActor::spitScreen() {
    // 0x100E2DF0: with m_SpitterScreen loaded (+0xB44)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* model = spitterScreen_ ? g_ai_EngineInterface->zd_ObjectGet(spitterScreen_) : nullptr;
    if (!model) return;
    if (zd_OBJ* old = ai.SCR_ObjRefResolve(spitScreenFx_)) ai.OBJ_DestroyRequest(old);
    spitScreenFx_ = nullptr;
    zd_OBJ* copy = ai.OBJ_Duplicate(model);
    spitScreenFx_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;  // (0x1000B810)
    if (copy) ai.OBJ_SetViewportVisibility(copy, 0x200020, 0x300070);
}

void PlayableActor::spitScreenUpdate() {
    // 0x100E2EE0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* fx = ai.SCR_ObjRefResolve(spitScreenFx_);
    if (!fx) return;

    // The view object (0x100DF330(4)'s vt+0x54; [I] as the blood's: the player's camera's object)
    const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
    zd_OBJ* view = cam ? cam->object : nullptr;
    if (view && ai.OBJ_HieGetFather(fx) != view) {
        const core::Vec3 sight = view->zd_SightGet();
        const core::Vec3 p = view->zd_PosGet();
        const core::Vec3 at{p.x + sight.x * 0.15f, p.y + sight.y * 0.15f, p.z + sight.z * 0.15f};

        fx->zd_PosSet(&at);  // vt+0x1C
        const core::Vec3 banking = view->zd_BankingGet();
        fx->zd_SightBankingSet(&sight, &banking);  // vt+0x30
        ai.OBJ_HieSetFather(fx, view);
    }

    if (ai.OBJ_IsApply(fx) == 0) {
        ai.OBJ_ControlApplySet(fx, 1);
        if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
    }
}

}  // namespace rabbids
