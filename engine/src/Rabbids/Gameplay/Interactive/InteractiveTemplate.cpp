#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"

#include <algorithm>

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

namespace {

InteractiveObjectsManager* manager() {
    const AIManager* m = AIManager::instance();
    return m ? m->interactiveObjects() : nullptr;
}

// FUN_1019A350: the player has an actor that's alive. [I] Health isn't modelled (docs/deviations.md
// T18): an actor is alive.
bool alive(const Player* player) { return player && player->actor; }

}  // namespace

InteractiveTemplate::InteractiveTemplate(const reflx::View& values, const char* className) {
    Tuning t(values, className);
    type_ = t.u("m_InteractiveTemplateType");
    m_needToUseThirdPersonView = t.b("m_needToUseThirdPersonView");
    m_CanUseInteractiveTemp = t.b("m_CanUseInteractiveTemp");
    m_needToResetAimOrientation = values.boolField("m_needToResetAimOrientation").value_or(false);
    Camera& c = camera_;
    c.modeDefault = values.i32Field("m_CameraModeDefault").value_or(0);
    c.actionDefault = values.i32Field("m_CameraActionDefault").value_or(0);
    c.pivotDefault = values.boolField("m_CameraPivotDefault").value_or(false);
    c.pivotDefaultOffset = values.vec3Field("m_CameraPivotDefaultOffset").value_or(Gear::Vec3{});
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
    values.f32x4Field("m_CameraViewControlledLimits", c.viewLimits);
    for (size_t i = 0, n = values.arraySize("m_CollisionExclusionObject"); i < n; i++)
        m_CollisionExclusionObject.push_back(values.keyElement("m_CollisionExclusionObject", i).value_or(0));
}

InteractiveTemplate::~InteractiveTemplate() {
    // 0x10161220
    if (modifier) {
        auto it = holders().find(modifier);
        if (it != holders().end()) {
            auto& v = it->second;
            v.erase(std::remove(v.begin(), v.end(), this), v.end());
            if (v.empty()) holders().erase(it);
        }
    }

    if (InteractiveObjectsManager* m = manager()) m->unregisterTemplate(this, true);
}

void InteractiveTemplate::reset() {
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
    for (u32 key : m_CollisionExclusionObject)
        exclusions_.push_back(key ? g_ai_EngineInterface->objectGet(key) : nullptr);

    // BeforeDestroy_InteractiveTemplate_CB on the AI modifier with id 0xDFFFF (0x1000B280, which finds the
    // class's callback by name: each class's calls vt+0xF4 of the templates it holds, a door's of its
    // callback and every lock's, 0x10152620). Here the templates of a modifier are kept in a list the
    // one callback walks (the owner is the model of the modifier, not the template).
    if (modifier) {
        std::vector<InteractiveTemplate*>& held = holders()[modifier];
        if (std::find(held.begin(), held.end(), this) == held.end()) held.push_back(this);
        g_ai_EngineInterface->callbackRemove(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
        g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
    }
}

std::unordered_map<MDF*, std::vector<InteractiveTemplate*>>& InteractiveTemplate::holders() {
    static std::unordered_map<MDF*, std::vector<InteractiveTemplate*>> map;
    return map;
}

void InteractiveTemplate::callbackBeforeDestroy(ai::Model* owner) {
    // The class's callback (0x10152620 for a door, 0x10183C70 for a workbench, 0x10161150's base): vt+0xF4 of
    // each template its modifier holds
    auto it = holders().find(owner->modifier);
    if (it == holders().end()) return;
    const std::vector<InteractiveTemplate*> held = it->second;
    for (InteractiveTemplate* t : held) t->beforeDestroy();
}

void InteractiveTemplate::beforeDestroy() {
    // 0x101613D0
    if (InteractiveObjectsManager* m = manager()) m->unregisterTemplate(this, true);
}

void InteractiveTemplate::update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10161300); vt+0x4C and +0x50 do nothing.
    // Registered once, on the first update ([I] the original dereferences the manager without a
    // check)
    if (!registered_) {
        if (InteractiveObjectsManager* m = manager()) m->registerTemplate(this);
        registered_ = true;
    }

    input(dt);
}

void InteractiveTemplate::select(bool sel, Player* player) {
    // 0x100F64C0
    if (!used_) user_ = player;
    selected_ = sel;
}

i32 InteractiveTemplate::ignoredCount() const { return i32(exclusions_.size()) + (object ? 1 : 0); }

OBJ* InteractiveTemplate::ignored(i32 i) const { return i < i32(exclusions_.size()) ? exclusions_[size_t(i)] : object; }

void InteractiveTemplate::refresh(Player* player) {
    // 0x10161D10
    if (player && player->actor->currentInteraction() != this) inUse_ = false;
}

bool InteractiveTemplate::canInteract(Player* player) {
    // 0x10161400: the player's actor's puppet of kind 0 (+0xBC vt+0x94(0)) in deep water
    // (0x10273F60), read first
    bool deep = false;
    if (player && player->actor)
        if (Puppet* p = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr)
            deep = p->inDeepWater();
    if (!alive(player)) return false;
    PlayableActor& actor = *player->actor;
    if (actor.currentInteraction() == this) return false;
    if (m_needToUseThirdPersonView && actor.inCrouchArea()) return false;

    return !deep;
}

void InteractiveTemplate::startUse(Player* player) {
    // 0x10161CE0
    player->actor->startInteraction(this);
    user_ = player;
    inUse_ = true;
}

void InteractiveTemplate::startUseFor(Player* player) {
    // FUN_10161CC0
    if (player) startUse(player);
}

void InteractiveTemplate::use(Player* player) {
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
        default:
            return;
    }
}

}  // namespace Rabbids
