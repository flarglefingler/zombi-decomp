#include "rabbids/gpe/interactive_template.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/gpe/interactive_objects_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {

InteractiveObjectsManager* manager() {
    const AIManager* m = AIManager::instance();
    return m ? m->interactiveObjects() : nullptr;
}

// FUN_1019A350: the player has an actor that's alive. [I] Health isn't modelled (docs/deviations.md
// T18): an actor is alive.
bool alive(const zd_Player* player) { return player && player->actor; }

}  // namespace

InteractiveTemplate::InteractiveTemplate(const reflx::View& values, const char* className) {
    Tuning t(values, className);
    type_ = t.u("m_InteractiveTemplateType");
    needThirdPerson_ = t.b("m_needToUseThirdPersonView");
    canUseTemp_ = t.b("m_CanUseInteractiveTemp");
    resetAim_ = values.boolField("m_needToResetAimOrientation").value_or(false);
    zd_Camera& c = camera_;
    c.modeDefault = values.i32Field("m_CameraModeDefault").value_or(0);
    c.actionDefault = values.i32Field("m_CameraActionDefault").value_or(0);
    c.pivotDefault = values.boolField("m_CameraPivotDefault").value_or(false);
    c.pivotDefaultOffset = values.vec3Field("m_CameraPivotDefaultOffset").value_or(core::Vec3{});
    c.blendInDefault = values.f32Field("m_CameraBlendInTimeDefault").value_or(0.0f);
    c.blendOutDefault = values.f32Field("m_CameraBlendOutTimeDefault").value_or(0.0f);
    c.collisionDefault = values.boolField("m_CameraCollisionDefault").value_or(true);
    c.mode = values.i32Field("m_CameraMode").value_or(-1);
    c.pivot = values.keyField("m_CameraPivot").value_or(0);
    c.action = values.i32Field("m_CameraAction").value_or(0);
    c.collision = values.boolField("m_CameraCollision").value_or(true);
    c.focale = values.f32Field("m_CameraFocale").value_or(-1.0f);
    c.blendIn = values.f32Field("m_CameraBlendInTime").value_or(0.0f);
    c.blendOut = values.f32Field("m_CameraBlendOutTime").value_or(0.0f);
    c.viewControlled = values.boolField("m_CameraViewControlled").value_or(false);
    for (size_t i = 0, n = values.arraySize("m_CollisionExclusionObject"); i < n; i++)
        exclusionKeys_.push_back(values.keyElement("m_CollisionExclusionObject", i).value_or(0));
}

InteractiveTemplate::~InteractiveTemplate() {
    // 0x10161220
    if (InteractiveObjectsManager* m = manager()) m->unregisterTemplate(this, true);
}

void InteractiveTemplate::zd_Reset() {
    // 0x10161D40
    used_ = false;
    if (registered_)
        if (InteractiveObjectsManager* m = manager()) m->unregisterTemplate(this, true);
    cancelled_ = registered_ = false;
    inUse_ = false;
    user_ = nullptr;
    forced_ = false;
    selected_ = false;  // (u16 +0xAC with +0xAD)
    cooldown_ = false;
    cooldownTime_ = 0;
    // The exclusion objects' handles: those that are there (an object reference resolved, [I]
    // through ai::EngineInterface's stand-in: docs/deviations.md T9), null for the others
    exclusions_.clear();
    for (u32 key : exclusionKeys_) exclusions_.push_back(key ? g_ai_EngineInterface->zd_ObjectGet(key) : nullptr);
    // (BeforeDestroy_InteractiveTemplate_CB is hooked on the AI modifier with id 0xDFFFF: objects
    // aren't destroyed here, not mirrored)
}

void InteractiveTemplate::beforeDestroy() {
    // 0x101613D0
    if (InteractiveObjectsManager* m = manager()) m->unregisterTemplate(this, true);
}

void InteractiveTemplate::zd_Update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10161300); vt+0x4C and +0x50 do nothing.
    // Registered once, on the first update ([I] the original dereferences the manager without a
    // check)
    if (!registered_) {
        if (InteractiveObjectsManager* m = manager()) m->registerTemplate(this);
        registered_ = true;
    }
    input(dt);
}

void InteractiveTemplate::select(bool sel, zd_Player* player) {
    // 0x100F64C0
    if (!used_) user_ = player;
    selected_ = sel;
}

i32 InteractiveTemplate::ignoredCount() const { return i32(exclusions_.size()) + (object ? 1 : 0); }

zd_OBJ* InteractiveTemplate::ignored(i32 i) const {
    return i < i32(exclusions_.size()) ? exclusions_[size_t(i)] : object;
}

void InteractiveTemplate::refresh(zd_Player* player) {
    // 0x10161D10
    if (player && player->actor->currentInteraction() != this) inUse_ = false;
}

bool InteractiveTemplate::canInteract(zd_Player* player) {
    // 0x10161400: the player's actor's puppet of kind 0 (+0xBC vt+0x94(0)) in deep water
    // (0x10273F60), read first
    bool deep = false;
    if (player && player->actor)
        if (Puppet* p = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr)
            deep = p->zd_InDeepWater();
    if (!alive(player)) return false;
    PlayableActor& actor = *player->actor;
    if (actor.currentInteraction() == this) return false;
    if (needThirdPerson_ && actor.inCrouchArea()) return false;
    return !deep;
}

void InteractiveTemplate::startUse(zd_Player* player) {
    // 0x10161CE0
    player->actor->startInteraction(this);
    user_ = player;
    inUse_ = true;
}

void InteractiveTemplate::startUseFor(zd_Player* player) {
    // FUN_10161CC0
    if (player) startUse(player);
}

void InteractiveTemplate::use(zd_Player* player) {
    // 0x10106070
    if (used_) return;
    user_ = player;
    used_ = true;
}

void InteractiveTemplate::endUse(bool) {
    // 0x10106090
    inUse_ = false;
    user_ = nullptr;
    used_ = false;
}

void InteractiveTemplate::input(f32 dt) {
    // 0x101614C0
    if (cooldown_) {
        cooldownTime_ = dt + cooldownTime_;
        if (2.0f < cooldownTime_) {
            cooldown_ = false;
            cooldownTime_ = 0;
        }
    }
    if (!user_ || cooldown_) return;
    if (!alive(user_)) return;
    const PlayerManager& ctrl = *user_->controller;
    const i32 a = primaryAction(), b = secondaryAction();
    if (useAtOnce()) {
        if (inUse_) return;
        startUseFor(user_);
        usedAtOnce(0);
        return;
    }
    if (a == -1) return;
    // The binding's edge (just pressed or released) while it's held now (FUN_10006980, the binding's
    // vt+0x20 and vt+0x1C), action enabled in the controller's mode 0 (0x1000A7B0), no screen up.
    // (Action 0x16's aim block isn't these classes': not mirrored.)
    auto pressed = [&](i32 action) { return action >= 0 && ctrl.pressed(u32(action)); };
    switch (pressMode()) {
        case 0: {  // a single press
            bool p = pressed(a);
            if (!p && b != -1) p = pressed(b);
            if (!inUse_ && p) {
                startUseFor(user_);
                cooldown_ = true;  // 2 s before this template takes input again
            }
            return;
        }
        case 1: {  // a hold of holdTime(); [I] the hold bar (0x10161B70) and the third-person view
                   // reset aren't mirrored: no HUD, no third person
            if (!inUse_ && holdArmed_ && ctrl.held(u32(a))) {
                holdTime_ = holdTime_ + dt;
                if (holdTime_ < holdTime()) return;
                startUseFor(user_);
                holdTime_ = 0;
                holdArmed_ = false;
            } else {
                holdTime_ = 0;
            }
            forced_ = false;
            if (!holdArmed_ && (ctrl.pressed(u32(a)) || ctrl.released(u32(a)))) holdArmed_ = true;
            return;
        }
        case 2:  // on the release
            if (inUse_) return;
            if (ctrl.released(u32(a))) startUseFor(user_);
            return;
        default: return;
    }
}

}  // namespace rabbids
