// InteractiveTemplate.cpp (was interactive_template.cpp): the code of rabbids::InteractiveTemplate (hash 0x75865BC3,
// registration 0x10161ED0, constructor 0x10161180), what the player can interact with: its reset (0x10161D40), its
// registration with the interactive objects' manager on the first update (0x10161300), the player tests (0x10161400)
// and the input that starts a use (0x101614C0). The class is in InteractiveTemplate.h; its derived callback class is
// InteractiveCallback.h.
//
// Was: interactive_template.h / interactive_template.cpp (moved only).
// Spec: docs/player.md (Interactions), docs/gpe/doors.md, docs/gameplay/loot.md.
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"

#include <algorithm>

#include "Rabbids/Coop/CoopLink.h"

#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {

// How long a single-press template takes no input after a use, in seconds (0x101614C0)
constexpr f32 kCooldownSeconds = 2.0f;

// The press modes pressMode() returns (+0x94, the header's list)
constexpr i32 kPressSingle = 0;   // a single press
constexpr i32 kPressHold = 1;     // a hold of holdTime()
constexpr i32 kPressRelease = 2;  // on the release

InteractiveObjectsManager* manager() {
    const AIManager* aiManager = AIManager::instance();

    return aiManager ? aiManager->interactiveObjects() : nullptr;
}

// FUN_1019A350: the player has an actor that's alive. [I] Health isn't modelled (docs/deviations.md
// T18): an actor is alive.
bool alive(const Player* player) { return player && player->actor; }

}  // namespace

InteractiveTemplate::InteractiveTemplate(const reflx::View& values, const char* className) {
    Tuning tuning(values, className);
    type_ = tuning.readUint("m_InteractiveTemplateType");
    m_needToUseThirdPersonView = tuning.readBool("m_needToUseThirdPersonView");
    m_CanUseInteractiveTemp = tuning.readBool("m_CanUseInteractiveTemp");
    m_needToResetAimOrientation = values.boolField("m_needToResetAimOrientation").value_or(false);

    Camera& cameraSettings = camera_;
    cameraSettings.modeDefault = values.i32Field("m_CameraModeDefault").value_or(0);
    cameraSettings.actionDefault = values.i32Field("m_CameraActionDefault").value_or(0);
    cameraSettings.pivotDefault = values.boolField("m_CameraPivotDefault").value_or(false);
    cameraSettings.pivotDefaultOffset = values.vec3Field("m_CameraPivotDefaultOffset").value_or(Gear::Vec3{});
    cameraSettings.blendInDefault = values.f32Field("m_CameraBlendInTimeDefault").value_or(0.0f);
    cameraSettings.blendOutDefault = values.f32Field("m_CameraBlendOutTimeDefault").value_or(0.0f);

    cameraSettings.collisionDefault = values.boolField("m_CameraCollisionDefault").value_or(true);
    cameraSettings.mode = values.i32Field("m_CameraMode").value_or(-1);
    cameraSettings.pivot = values.keyField("m_CameraPivot").value_or(0);
    cameraSettings.action = values.i32Field("m_CameraAction").value_or(0);
    cameraSettings.collision = values.boolField("m_CameraCollision").value_or(true);
    cameraSettings.focale = values.f32Field("m_CameraFocale").value_or(-1.0f);
    cameraSettings.blendIn = values.f32Field("m_CameraBlendInTime").value_or(0.0f);
    cameraSettings.blendOut = values.f32Field("m_CameraBlendOutTime").value_or(0.0f);
    cameraSettings.viewControlled = values.boolField("m_CameraViewControlled").value_or(false);
    values.f32x4Field("m_CameraViewControlledLimits", cameraSettings.viewLimits);

    for (size_t i = 0, n = values.arraySize("m_CollisionExclusionObject"); i < n; i++)
        m_CollisionExclusionObject.push_back(values.keyElement("m_CollisionExclusionObject", i).value_or(0));
}

InteractiveTemplate::~InteractiveTemplate() {
    // 0x10161220
    if (modifier) {
        auto entry = holders().find(modifier);
        if (entry != holders().end()) {
            auto& templates = entry->second;
            templates.erase(std::remove(templates.begin(), templates.end(), this), templates.end());
            if (templates.empty()) holders().erase(entry);
        }
    }

    if (InteractiveObjectsManager* interactiveManager = manager()) interactiveManager->unregisterTemplate(this, true);
}

void InteractiveTemplate::reset() {
    // 0x10161D40
    used_ = false;
    if (registered_) {
        if (InteractiveObjectsManager* interactiveManager = manager())
            interactiveManager->unregisterTemplate(this, true);
    }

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
    auto entry = holders().find(owner->modifier);
    if (entry == holders().end()) return;

    const std::vector<InteractiveTemplate*> held = entry->second;
    for (InteractiveTemplate* heldTemplate : held) heldTemplate->beforeDestroy();
}

void InteractiveTemplate::beforeDestroy() {
    // 0x101613D0
    if (InteractiveObjectsManager* interactiveManager = manager()) interactiveManager->unregisterTemplate(this, true);
}

void InteractiveTemplate::update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10161300); vt+0x4C and +0x50 do nothing.
    // Registered once, on the first update ([I] the original dereferences the manager without a
    // check)
    if (!registered_) {
        if (InteractiveObjectsManager* interactiveManager = manager()) interactiveManager->registerTemplate(this);
        registered_ = true;
    }

    input(dt);
}

void InteractiveTemplate::select(bool isSelected, Player* player) {
    // 0x100F64C0
    if (!used_) user_ = player;
    selected_ = isSelected;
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
    if (player && player->actor) {
        if (Puppet* puppet = player->actor->puppet() ? player->actor->puppet()->puppetOfKind(0) : nullptr)
            deep = puppet->inDeepWater();
    }

    if (!alive(player) || CoopLink::interactionBlocked(*this)) return false;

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
    if (player && CoopLink::interactionAcquire(*this)) startUse(player);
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
        if (kCooldownSeconds < cooldownTime_) {
            cooldown_ = false;
            cooldownTime_ = 0;
        }
    }

    if (!user_ || cooldown_) return;
    if (!alive(user_)) return;

    const PlayerManager& controller = *user_->controller;
    const i32 primary = primaryAction();
    const i32 secondary = secondaryAction();

    if (useAtOnce()) {
        if (inUse_) return;
        startUseFor(user_);
        usedAtOnce(0);
        return;
    }

    if (primary == -1) return;

    // The binding's edge (just pressed or released) while it's held now (FUN_10006980, the binding's
    // vt+0x20 and vt+0x1C), action enabled in the controller's mode 0 (0x1000A7B0), no screen up.
    // (Action 0x16's aim block isn't these classes': not mirrored.)
    auto pressed = [&](i32 action) { return action >= 0 && controller.pressed(u32(action)); };
    switch (pressMode()) {
        case kPressSingle: {
            bool triggered = pressed(primary);
            if (!triggered && secondary != -1) triggered = pressed(secondary);
            if (!inUse_ && triggered) {
                startUseFor(user_);
                cooldown_ = true;  // 2 s before this template takes input again (kCooldownSeconds)
            }

            return;
        }
        case kPressHold: {  // a hold of holdTime(); [I] the hold bar (0x10161B70) and the third-person view
                            // reset aren't mirrored: no HUD, no third person
            if (!inUse_ && holdArmed_ && controller.held(u32(primary))) {
                holdTime_ = holdTime_ + dt;
                if (holdTime_ < holdTime()) return;
                startUseFor(user_);
                holdTime_ = 0;
                holdArmed_ = false;
            } else {
                holdTime_ = 0;
            }

            forced_ = false;
            if (!holdArmed_ && (controller.pressed(u32(primary)) || controller.released(u32(primary))))
                holdArmed_ = true;
            return;
        }
        case kPressRelease:  // on the release
            if (inUse_) return;
            if (controller.released(u32(primary))) startUseFor(user_);
            return;
        default:
            return;
    }
}

}  // namespace Rabbids
