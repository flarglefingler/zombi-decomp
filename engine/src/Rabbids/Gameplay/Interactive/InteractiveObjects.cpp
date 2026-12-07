#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// InteractiveObjects (source): rabbids::InteractiveObjects (hash 0x66EAC631, registration 0x101603A0, vtable
// 0x10331B60): the object with four reflected panels (one-shot, timer, on, off), its Exec_StopInteractions and
// Test_IsOn script methods. Not built with -ffp-contract=off: the object's direction keeps its fused arithmetic.
// Was: interactive_objects.cpp (the object's source; the manager of InteractiveObjectsManager.cpp was split from it
// because only the manager was built with -ffp-contract=off: merged, the object lost the fused arithmetic).
// Specified in docs/player.md (Interactions) and docs/gpe/doors.md.

namespace Rabbids {

namespace {

// The object's modes (m_Mode, reset 0x10160160)
constexpr i32 kModeOneShot = 0;  // the one-shot panel: used once, then out of the manager
constexpr i32 kModeTimer = 1;    // the timer panel: available again after m_Timer_Delay seconds
constexpr i32 kModeToggle = 2;   // the on / off panels, swapped at each use

// A panel's m_LogicalConnector (0x1015FB10)
constexpr i32 kConnectorAll = 0;  // every needed trigger has to pass
constexpr i32 kConnectorAny = 1;  // one needed trigger is enough

// The m_Angle clamp of update (0x1015F960), degrees
constexpr f32 kMinAngle = 20.0f;
constexpr f32 kMaxAngle = 360.0f;

constexpr f32 kDegreesToRadians = 0.01745329252f;  // directionUpdate's m_Direction (0x1015FE80)

// m_PlayerInteractionAnimation 1 / 2's generic action ids (0x1015FED0).
// [I] untraced: what the two actions are; the ids are the DLL's.
constexpr i32 kGenericActionAnimation1 = 0x1000001;
constexpr i32 kGenericActionAnimation2 = 0x1000000;

}  // namespace

InteractiveObjects::Panel::Panel(const reflx::View& values) : text(values, "m_Text") {
    connector = values.i32Field("m_LogicalConnector").value_or(0);
    for (size_t i = 0, count = values.arraySize("m_TriggersNeeded"); i < count; ++i)
        needed.emplace_back(values.element("m_TriggersNeeded", i));
    for (size_t i = 0, count = values.arraySize("m_Triggers"); i < count; ++i)
        triggers.emplace_back(values.element("m_Triggers", i));
}

void InteractiveObjects::Panel::bind(MDF* owner) {
    for (ai::Trigger& trigger : needed) trigger.bind(owner);
    for (ai::Trigger& trigger : triggers) trigger.bind(owner);
}

bool InteractiveObjects::Panel::ready() const {
    // 0x1015FB10: only bound tests count. Connector 0 requires all, connector 1 requires any.
    i32 passed = 0;
    for (const ai::Trigger& trigger : needed)
        if (trigger.hasMethod() && trigger.run() != 0) ++passed;

    if (connector == kConnectorAll) return passed == i32(needed.size());
    if (connector == kConnectorAny && !needed.empty()) return passed != 0;

    return needed.empty();
}

void InteractiveObjects::Panel::execute() const {
    // 0x1015FF90, 0x1015F960: execute each bound trigger in the active panel, in data order.
    for (const ai::Trigger& trigger : triggers)
        if (trigger.hasMethod()) trigger.run();
}

InteractiveObjects::InteractiveObjects(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), oneShot_(values.structField("m_Oneshot_Panel")),
      timer_(values.structField("m_Timer_Panel")), on_(values.structField("m_On_Panel")),
      off_(values.structField("m_Off_Panel")) {
    // 0x101603A0's reflected fields; absent instance values come from the shipped .rflxi.
    Tuning tuning(values, kClassName);
    range_ = tuning.readFloat("m_Range");
    angle_ = tuning.readFloat("m_Angle");
    directionAngle_ = tuning.readFloat("m_Direction");
    position_ = tuning.readVec3("m_Position");
    allowedAngle_ = tuning.readFloat("m_AllowedAngle");
    mode_ = tuning.readInt("m_Mode");
    button_ = tuning.readInt("m_Button");
    animation_ = tuning.readInt("m_PlayerInteractionAnimation");

    reachPosition_ = tuning.readBool("m_Reach_Position");
    reachOrientation_ = tuning.readBool("m_Reach_Orientation");
    waypoint_ = tuning.readKey("m_Reach_Waypoint");
    reachTeleport_ = tuning.readBool("m_Reach_Teleport");
    speed_ = tuning.readFloat("m_SpeedAtInteractionPosition");
    press_ = tuning.readInt("m_Press");
    duration_ = tuning.readFloat("m_InteractionDuration");
    delay_ = tuning.readFloat("m_Timer_Delay");
    initialMode_ = tuning.readInt("m_InitialMode");
    noAction_ = tuning.readBool("m_DoesntRequireAnAction");
    for (size_t i = 0, count = values.arraySize("m_Timer_DeactivationTriggers"); i < count; ++i)
        timerDeactivate_.emplace_back(values.element("m_Timer_DeactivationTriggers", i));

    enabledSet(true);  // 0x1015F180 sets InteractiveTemplate+0xA1
}

void InteractiveObjects::panelSelect() {
    // 0x10160160: the active panel is copied from the mode's reflected panel on reset.
    toggle_ = mode_ == kModeToggle && initialMode_ == 0;

    if (mode_ == kModeOneShot) {
        active_ = &oneShot_;
    } else if (mode_ == kModeTimer) {
        active_ = &timer_;
    } else if (mode_ == kModeToggle) {
        active_ = toggle_ ? &on_ : &off_;
    } else {
        active_ = nullptr;
    }
}

void InteractiveObjects::reset() {
    // 0x10160160 -> 0x10161D40
    InteractiveTemplate::reset();
    selected_ = prompt_ = false;
    available_ = true;
    timerRemaining_ = delay_;
    panelSelect();
    pointUpdate();
    directionUpdate();
}

void InteractiveObjects::init() {
    // ai::Trigger binds at the instance's load (0x102FEE20); the game's init is the first point
    // where the owning modifier and all referenced objects exist in this runtime.
    oneShot_.bind(modifier);
    timer_.bind(modifier);
    on_.bind(modifier);
    off_.bind(modifier);
    for (ai::Trigger& trigger : timerDeactivate_) trigger.bind(modifier);
}

void InteractiveObjects::pointUpdate() const {
    // 0x1015FDC0: the object's world position is rotated into its local axes, m_Position added,
    // then the sum rotated back. OBJ_VecLocalToGlobal rotates a vector; it does not translate it.
    if (!object) return;

    Gear::Vec3 local;
    const Gear::Vec3 world = object->posGet();
    g_AIFunctionTable->OBJ_VecGlobalToLocal(object, &world, &local);
    local = local + position_;
    g_AIFunctionTable->OBJ_VecLocalToGlobal(object, &local, &point_);
}

void InteractiveObjects::directionUpdate() const {
    // 0x1015FE80 -> MTH_VecRotate (0x10301500), clockwise about world Z.
    if (!object) return;

    direction_ = rotateCW(object->sightGet(), directionAngle_ * kDegreesToRadians, {0, 0, 1});
}

const Gear::Vec3& InteractiveObjects::point() const {
    pointUpdate();
    return point_;
}

const Gear::Vec3& InteractiveObjects::direction() const {
    directionUpdate();
    return direction_;
}

void InteractiveObjects::update(f32 dt) {
    // 0x1015F960: base input, then a selected/ready timer panel counts down and executes.
    InteractiveTemplate::update(dt);
    if (angle_ < kMinAngle) angle_ = kMinAngle;
    if (angle_ > kMaxAngle) angle_ = kMaxAngle;
    if (!selected_ || !active_ || !active_->ready()) return;

    if (available_) {
        promptShow(true);
        return;
    }

    if (mode_ != kModeTimer) return;

    if (timerRemaining_ > 0.0f) {
        timerRemaining_ -= dt;
        return;
    }

    timerRemaining_ = delay_;
    available_ = true;
    for (const ai::Trigger& trigger : timerDeactivate_)
        if (trigger.hasMethod()) trigger.run();
}

void InteractiveObjects::select(bool selected, Player* player) {
    // 0x1015FCF0: mode 1 cannot reselect after the timer has been spent.
    if (mode_ == kModeTimer && !available_) return;

    InteractiveTemplate::select(selected, player);
    selected_ = selected;
    if (modifier) g_AIFunctionTable->MDF_ControlApplySet(modifier, selected ? 1 : 0);
}

void InteractiveObjects::promptShow(bool show) {
    // 0x1015FB80: the active panel's StringStruct is the prompt source.
    if (!active_) return;

    const std::string text = active_->text.text();
    if (text.empty() || !user()) return;
    if (prompt_ == show) return;

    prompt_ = show;
    promptToHud(*this, show, text);
}

i32 InteractiveObjects::genericAction() const {
    // 0x1015FED0: m_PlayerInteractionAnimation 1/2 map to the generic action IDs.
    if (animation_ == 1) return kGenericActionAnimation1;
    if (animation_ == 2) return kGenericActionAnimation2;

    return -1;
}

OBJ* InteractiveObjects::reachWaypoint() const {
    // 0x1015FF10: first object of m_Reach_Waypoint's reference list.
    return waypoint_ && g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(waypoint_) : nullptr;
}

void InteractiveObjects::use(Player* player) {
    // 0x1015FF90: the current panel runs before one-shot retirement or toggle-panel swap.
    // Ours (co-op): a guest's use is the host's, and the host's lift button can wait (Rabbids/Coop/CoopLink.h)
    if (CoopLink::interactiveObjectsUse(*this, player)) return;

    InteractiveTemplate::use(player);
    if (active_) active_->execute();
    modeStep();
    CoopLink::interactiveObjectsUsed(*this);  // (ours, co-op: the step named to the guests)
}

void InteractiveObjects::coopUsedApply() { modeStep(); }

void InteractiveObjects::modeStep() {
    if (mode_ == kModeOneShot) {
        available_ = false;
        promptShow(false);
        if (const AIManager* aiManager = AIManager::instance())
            if (InteractiveObjectsManager* manager = aiManager->interactiveObjects())
                manager->unregisterTemplate(this, false);
    } else if (mode_ == kModeTimer) {
        available_ = false;
        promptShow(false);
    } else if (mode_ == kModeToggle) {
        toggle_ = !toggle_;
        active_ = toggle_ ? &on_ : &off_;
        prompt_ = false;
    }
}

bool InteractiveObjects::isOn() const {
    // 0x1015FF60: modes 0/1 report their one-shot availability, toggle mode reports !+0x229.
    if (mode_ == kModeToggle) return !toggle_;
    if (mode_ == kModeOneShot || mode_ == kModeTimer) return !available_;

    return false;
}

void InteractiveObjects::stopInteractions() {
    // 0x1015FD40: retire the panel and take this object out of the manager's candidates.
    available_ = false;
    if (const AIManager* aiManager = AIManager::instance())
        if (InteractiveObjectsManager* manager = aiManager->interactiveObjects())
            manager->unregisterTemplate(this, false);
}

namespace {

i32 stop(ai::Model* model, const reflx::MethodParams*) {
    if (auto* object = dynamic_cast<InteractiveObjects*>(model)) object->stopInteractions();

    return 0;
}

i32 isOn(ai::Model* model, const reflx::MethodParams*) {
    const auto* object = dynamic_cast<const InteractiveObjects*>(model);

    return object && object->isOn() ? 1 : 0;
}

reflx::Method methods[] = {
    {"Exec_StopInteractions", 0, 0, &stop},  // 0x1015F120 -> 0x1015FD40
    {"Test_IsOn", 0, 0, &isOn},              // 0x1015F150 -> 0x10160130 -> +0xF8
};

}  // namespace

void InteractiveObjects::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

}  // namespace Rabbids
