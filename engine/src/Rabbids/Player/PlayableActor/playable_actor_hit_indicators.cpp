// rabbids::PlayableActor's hit indicators and vomit screen: the part of vt+0x48 (0x100DB340) that
// shows the direction of the last hits on the view (docs/player.md, The hit indicators). Each hit
// (0x100E16D0) adds a mark with two seconds to live (0x100DF6C0); the frame's update (0x100DF7B0)
// ages them, keeps one copy of HIT_DIR.obj (m_HitIndicators_TemplateObject) per mark on the view
// and fades each by its time left through its material animation.

#include <cmath>

#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr size_t kMaxIndicators = 8;        // 0x100DF6C0 drops the oldest while 8 or more are kept
constexpr f32 kScreenScale = 0.025f;        // [0x100DF9AB]: the offset on the view per unit of zoom
constexpr f32 kDistanceFromView = 0.1f;     // along the view's sight
constexpr i64 kMaterialAnimOpacity = 0x10006;  // the SplashRabbids layer's opacity (MATANIM_SetFloat)
}  // namespace

void PlayableActor::hitIndicatorAdd(core::Vec3 where, f32 time) {
    // 0x100DF6C0: while 8 are kept the oldest goes (the rest shift down), then the new one is the last
    while (kMaxIndicators - 1 < hitIndicators_.size()) hitIndicators_.erase(hitIndicators_.begin());
    hitIndicators_.push_back({where, time});
}

#pragma clang fp contract(off)
void PlayableActor::hitIndicatorsUpdate(f32 dt) {
    // 0x100DF7B0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // Every mark ages; the ones that ran out are dropped
    for (size_t i = 0; i < hitIndicators_.size();) {
        hitIndicators_[i].time = hitIndicators_[i].time - dt;
        if (0.0f < hitIndicators_[i].time)
            i++;
        else
            hitIndicators_.erase(hitIndicators_.begin() + i);
    }

    // A copy for each mark that has none (with the template loaded: +0x388, a loaded reference)
    OBJ* model =
        m_HitIndicators_TemplateObject ? g_ai_EngineInterface->objectGet(m_HitIndicators_TemplateObject) : nullptr;
    const CAM_PlayableActorCamera* cam = player_ ? player_->camera() : nullptr;
    OBJ* view = cam ? cam->object : nullptr;  // [I] 0x100DF330(4)'s vt+0x54, as the spit screen's
    while (model && hitIndicatorCopies_.size() < hitIndicators_.size()) {
        OBJ* copy = ai.OBJ_Duplicate(model);
        ai.OBJ_ControlRenderSet(copy, 1);
        MDF* visual = ai.OBJ_MDFGet(copy, 3, 0);
        hitIndicatorCopies_.push_back({copy, ai.MATANIM_CreateInstanceAnim(visual, 0)});

        // Placed on the view at 0.1 m along its sight, offset in its right and up by where the hit
        // came from: the flat direction from the actor to the mark (the actor's sight when it is on
        // the actor), in the actor's axes, scaled by the view's zoom and focal
        const HitIndicator& mark = hitIndicators_[hitIndicatorCopies_.size() - 1];
        const core::Vec3 at = object->posGet();
        core::Vec3 flat{mark.where.x - at.x, mark.where.y - at.y, 0.0f};

        if (ai.MTH_VecNullEpsilon(&flat) == 0) {
            const f32 inverse = 1.0f / std::sqrt(flat.x * flat.x + flat.y * flat.y + flat.z * flat.z);
            flat = {inverse * flat.x, inverse * flat.y, inverse * flat.z};
        } else {
            flat = object->sightGet();  // vt+0x2C
        }

        core::Vec3 local;
        ai.OBJ_VecGlobalToLocal(object, &flat, &local);
        const f32 scale = cam ? cam->zoom * cam->focaleCurrent * kScreenScale : 0.0f;  // +0x34 · +0x28 · 0.025
        local = {scale * local.x, scale * local.y, local.z * scale};
        if (!view) continue;

        const core::Vec3 viewPos = view->posGet();
        const core::Vec3 sight = view->sightGet();  // vt+0x2C
        const core::Vec3 up = view->bankingGet();   // vt+0x34
        const core::Vec3 right = view->xAxisGet();  // vt+0x24
        const core::Vec3 base{viewPos.x + sight.x * kDistanceFromView, viewPos.y + sight.y * kDistanceFromView,
                              viewPos.z + sight.z * kDistanceFromView};
        const core::Vec3 upOffset{up.x * local.y, up.y * local.y, up.z * local.y};
        const core::Vec3 placed{right.x * local.x + base.x + upOffset.x, right.y * local.x + base.y + upOffset.y,
                                right.z * local.x + base.z + upOffset.z};

        copy->posSet(&placed);  // vt+0x1C

        // Its sight against the view's, its up along the offset on the view (vt+0x30)
        const core::Vec3 facing{sight.x * -1.0f, sight.y * -1.0f, sight.z * -1.0f};
        const core::Vec3 along{placed.x - base.x, placed.y - base.y, placed.z - base.z};
        copy->sightBankingSet(&facing, &along);
        ai.OBJ_HieSetFather(copy, view);
    }

    // The copies of marks that are gone: the first one each time
    while (hitIndicators_.size() < hitIndicatorCopies_.size()) {
        OBJ* gone = hitIndicatorCopies_.front().object;
        ai.OBJ_ControlRenderSet(gone, 0);
        ai.OBJ_DestroyRequest(gone);
        hitIndicatorCopies_.erase(hitIndicatorCopies_.begin());
    }

    // Each copy's opacity: its mark's seconds left, at most 1
    for (size_t i = 0; i < hitIndicatorCopies_.size(); i++) {
        const f32 time = hitIndicators_[i].time;
        const f32 opacity = time < 1.0f ? time : 1.0f;
        ai.MATANIM_SetFloat(hitIndicatorCopies_[i].matanim, 0, kMaterialAnimOpacity, opacity);
    }
}
#pragma clang fp contract(on)

void PlayableActor::vomitUpdate(f32 dt) {
    // 0x100DB7F7: the vomit screen's time counted down; with the game manager's HUD, the flag
    // (+0x32C) follows whether any is left
    if (0.0f < vomitTimer_) vomitTimer_ = vomitTimer_ - dt;
    if (gameHud()) vomiting_ = 0.0f < vomitTimer_;
}

}  // namespace rabbids
