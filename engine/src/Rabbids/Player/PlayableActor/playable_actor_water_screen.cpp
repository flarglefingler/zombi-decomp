// rabbids::PlayableActor's water screen: the water on the lens when the view goes under the water or
// under a water curtain (docs/gameplay/water.md 4; the spit screen's pattern,
// playable_actor_spit_screen.cpp), and 0x100E5300's end, the third-person puppet's water curtain.

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Player/HumanPuppetThird/human_puppet_third.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void PlayableActor::waterScreenStart(bool immediate) {
    // 0x100E5130: with m_Water_OnScreen loaded (+0xB4C): without a copy, one made (OBJ_Duplicate)
    // and kept (+0xF78) from the clock's start (+0xF7C 0), in the viewports 0x200020 / 0x300070;
    // with one, its clock brought back into its full part (the fade out's place mapped onto the
    // fade in, the hold's to the fade in's end); `immediate`, the clock at the fade in's end
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_Water_OnScreen ? g_ai_EngineInterface->objectGet(m_Water_OnScreen) : nullptr;
    if (!model) return;
    if (!ai.SCR_ObjRefResolve(waterScreenFx_)) {
        waterScreenTime_ = 0.0f;
        OBJ* copy = ai.OBJ_Duplicate(model);
        waterScreenFx_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;  // (0x1000B810)
        if (copy) ai.OBJ_SetViewportVisibility(copy, 0x200020, 0x300070);
    } else {
        const f32 t = waterScreenTime_;
        if (m_Water_FadeInTime < t) {
            const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
            if (held < t) {
                if (t <= m_Water_FadeOutTime + held)
                    waterScreenTime_ = (1.0f - (t - held) / m_Water_FadeOutTime) * m_Water_FadeInTime;
            } else {
                waterScreenTime_ = m_Water_FadeInTime;
            }
        }
    }

    if (immediate) waterScreenTime_ = m_Water_FadeInTime;
}

bool PlayableActor::waterScreenOn() const { return g_AIFunctionTable->SCR_ObjRefResolve(waterScreenFx_) != nullptr; }

void PlayableActor::waterScreenStop(bool now) {
    // 0x100E5270: with a copy: `now`, destroyed and let go; else its clock at least at the hold's
    // end (the fade out then plays)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* fx = ai.SCR_ObjRefResolve(waterScreenFx_);
    if (!fx) return;
    if (now) {
        ai.OBJ_DestroyRequest(fx);
        waterScreenFx_ = nullptr;
        return;
    }

    const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
    if (waterScreenTime_ <= held) waterScreenTime_ = held;
}

void PlayableActor::waterScreenUpdate(f32 dt) {
    // 0x100E5300 (vt+0x50's)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (OBJ* fx = ai.SCR_ObjRefResolve(waterScreenFx_)) {
        // The copy fathered to the view object (0x100DF330(4)'s vt+0x54; [I] as the spit screen's:
        // the player's camera's object), 0.15 m along its sight, turned as it (vt+0x1C, vt+0x30);
        // applied and rendered
        const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
        OBJ* view = cam ? cam->object : nullptr;
        if (view && ai.OBJ_HieGetFather(fx) != view) {
            const core::Vec3 sight = view->sightGet();
            const core::Vec3 p = view->posGet();
            const core::Vec3 at{p.x + sight.x * 0.15f, p.y + sight.y * 0.15f, p.z + sight.z * 0.15f};

            fx->posSet(&at);
            const core::Vec3 banking = view->bankingGet();
            fx->sightBankingSet(&sight, &banking);
            ai.OBJ_HieSetFather(fx, view);
        }

        if (ai.OBJ_IsApply(fx) == 0) {
            ai.OBJ_ControlApplySet(fx, 1);
            if (ai.OBJ_IsRender(fx) == 0) ai.OBJ_ControlRenderSet(fx, 1);
        }

        // Its clock (+0xF7C) on: the opacity from 0 to 1 over the fade in (+0xB54), 1 held
        // (+0xB58), down to 0 over the fade out (+0xB5C); past it the copy destroyed and let go, and
        // nothing more this update (the curtain's part below skipped)
        const f32 t = waterScreenTime_ + dt;
        waterScreenTime_ = t;
        f32 alpha;
        if (m_Water_FadeInTime < t) {
            const f32 held = m_Water_DurationTime + m_Water_FadeInTime;
            if (held < t) {
                if (m_Water_FadeOutTime + held < t) {
                    ai.OBJ_DestroyRequest(fx);
                    waterScreenFx_ = nullptr;
                    return;
                }

                alpha = 1.0f - (t - held) / m_Water_FadeOutTime;
            } else {
                alpha = 1.0f;
            }
        } else {
            alpha = t / m_Water_FadeInTime;
        }

        // On each sub-material of its visual (class 3), each level of the material animation
        // instance: the opacity (MATANIM_SetFloat 0x10006)
        if (MDF* vis = ai.OBJ_MDFGet(fx, 3, 0)) {
            const i64 n = ai.MAT_SubCountGet(ai.VIS_MaterialGet(vis));
            for (i64 i = 0; i < n; i++) {
                const i64 inst = ai.MATANIM_CreateInstanceAnim(vis, i);
                if (inst == 0) continue;
                const i64 levels = ai.MATANIM_GetInt(inst, 0, 0x10000002);
                for (i64 l = 0; l < levels; l++) ai.MATANIM_SetFloat(inst, l, 0x10006, alpha);
            }
        }
    }

    waterCurtainUpdate();
}

void PlayableActor::waterCurtainUpdate() {
    // 0x100E5300's end: the third-person puppet (the puppet's vt+0x94(2)) whose water curtain
    // item (FX item 2, +0x664) differs from the actor's +0x310: started (0x1007E9E0(2)) or
    // stopped (0x1007EAB0(2))
    HumanPuppet* p = puppet();
    auto* third = p ? dynamic_cast<HumanPuppetThird*>(p->puppetOfKind(2)) : nullptr;
    if (!third || underWaterCurtain() == third->fxItemRunning(2)) return;
    if (underWaterCurtain())
        third->fxItemStart(2);
    else
        third->fxItemStop(2);
}

}  // namespace rabbids
