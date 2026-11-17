#include "Rabbids/Gameplay/Interactive/InteractiveObjects.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// InteractiveObjects (source): see the parts below.
// The panel, the object and its script methods. Split from the manager (InteractiveObjectsManager.cpp) because
// only the manager was built with -ffp-contract=off (a merged file loses the fused arithmetic of one half).
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   interactive_objects.cpp           (no class of its own)

namespace Rabbids {

InteractiveObjects::Panel::Panel(const reflx::View& v) : text(v, "m_Text") {
    connector = v.i32Field("m_LogicalConnector").value_or(0);
    for (size_t i = 0, n = v.arraySize("m_TriggersNeeded"); i < n; ++i)
        needed.emplace_back(v.element("m_TriggersNeeded", i));
    for (size_t i = 0, n = v.arraySize("m_Triggers"); i < n; ++i) triggers.emplace_back(v.element("m_Triggers", i));
}

void InteractiveObjects::Panel::bind(MDF* owner) {
    for (ai::Trigger& t : needed) t.bind(owner);
    for (ai::Trigger& t : triggers) t.bind(owner);
}

bool InteractiveObjects::Panel::ready() const {
    // 0x1015FB10: only bound tests count. Connector 0 requires all, connector 1 requires any.
    i32 passed = 0;
    for (const ai::Trigger& t : needed)
        if (t.hasMethod() && t.run() != 0) ++passed;
    if (connector == 0) return passed == i32(needed.size());
    if (connector == 1 && !needed.empty()) return passed != 0;

    return needed.empty();
}

void InteractiveObjects::Panel::execute() const {
    // 0x1015FF90, 0x1015F960: execute each bound trigger in the active panel, in data order.
    for (const ai::Trigger& t : triggers)
        if (t.hasMethod()) t.run();
}

InteractiveObjects::InteractiveObjects(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), oneShot_(values.structField("m_Oneshot_Panel")),
      timer_(values.structField("m_Timer_Panel")), on_(values.structField("m_On_Panel")),
      off_(values.structField("m_Off_Panel")) {
    // 0x101603A0's reflected fields; absent instance values come from the shipped .rflxi.
    Tuning t(values, kClassName);
    range_ = t.f("m_Range");
    angle_ = t.f("m_Angle");
    directionAngle_ = t.f("m_Direction");
    position_ = t.v("m_Position");
    allowedAngle_ = t.f("m_AllowedAngle");
    mode_ = t.i("m_Mode");
    button_ = t.i("m_Button");
    animation_ = t.i("m_PlayerInteractionAnimation");

    reachPosition_ = t.b("m_Reach_Position");
    reachOrientation_ = t.b("m_Reach_Orientation");
    waypoint_ = t.key("m_Reach_Waypoint");
    reachTeleport_ = t.b("m_Reach_Teleport");
    speed_ = t.f("m_SpeedAtInteractionPosition");
    press_ = t.i("m_Press");
    duration_ = t.f("m_InteractionDuration");
    delay_ = t.f("m_Timer_Delay");
    initialMode_ = t.i("m_InitialMode");
    noAction_ = t.b("m_DoesntRequireAnAction");
    for (size_t i = 0, n = values.arraySize("m_Timer_DeactivationTriggers"); i < n; ++i)
        timerDeactivate_.emplace_back(values.element("m_Timer_DeactivationTriggers", i));
    enabledSet(true);  // 0x1015F180 sets InteractiveTemplate+0xA1
}

void InteractiveObjects::panelSelect() {
    // 0x10160160: the active panel is copied from the mode's reflected panel on reset.
    toggle_ = mode_ == 2 && initialMode_ == 0;
    active_ = mode_ == 0 ? &oneShot_ : mode_ == 1 ? &timer_ : mode_ == 2 ? (toggle_ ? &on_ : &off_) : nullptr;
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
    for (ai::Trigger& t : timerDeactivate_) t.bind(modifier);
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
    direction_ = rotateCW(object->sightGet(), directionAngle_ * 0.01745329252f, {0, 0, 1});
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
    if (angle_ < 20.0f) angle_ = 20.0f;
    if (angle_ > 360.0f) angle_ = 360.0f;
    if (!selected_ || !active_ || !active_->ready()) return;
    if (available_) {
        promptShow(true);
        return;
    }

    if (mode_ != 1) return;
    if (timerRemaining_ > 0.0f) {
        timerRemaining_ -= dt;
        return;
    }

    timerRemaining_ = delay_;
    available_ = true;
    for (const ai::Trigger& t : timerDeactivate_)
        if (t.hasMethod()) t.run();
}

void InteractiveObjects::select(bool selected, Player* player) {
    // 0x1015FCF0: mode 1 cannot reselect after the timer has been spent.
    if (mode_ == 1 && !available_) return;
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
    return animation_ == 1 ? 0x1000001 : animation_ == 2 ? 0x1000000 : -1;
}

OBJ* InteractiveObjects::reachWaypoint() const {
    // 0x1015FF10: first object of m_Reach_Waypoint's reference list.
    return waypoint_ && g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(waypoint_) : nullptr;
}

void InteractiveObjects::use(Player* player) {
    // 0x1015FF90: the current panel runs before one-shot retirement or toggle-panel swap.
    InteractiveTemplate::use(player);
    if (active_) active_->execute();
    if (mode_ == 0) {
        available_ = false;
        promptShow(false);
        if (const AIManager* am = AIManager::instance())
            if (InteractiveObjectsManager* m = am->interactiveObjects()) m->unregisterTemplate(this, false);
    } else if (mode_ == 1) {
        available_ = false;
        promptShow(false);
    } else if (mode_ == 2) {
        toggle_ = !toggle_;
        active_ = toggle_ ? &on_ : &off_;
        prompt_ = false;
    }
}

bool InteractiveObjects::isOn() const {
    // 0x1015FF60: modes 0/1 report their one-shot availability, toggle mode reports !+0x229.
    return mode_ == 2 ? !toggle_ : (mode_ == 0 || mode_ == 1) ? !available_ : false;
}

void InteractiveObjects::stopInteractions() {
    // 0x1015FD40: retire the panel and take this object out of the manager's candidates.
    available_ = false;
    if (const AIManager* am = AIManager::instance())
        if (InteractiveObjectsManager* m = am->interactiveObjects()) m->unregisterTemplate(this, false);
}

namespace {
i32 stop(ai::Model* model, const reflx::MethodParams*) {
    if (auto* o = dynamic_cast<InteractiveObjects*>(model)) o->stopInteractions();
    return 0;
}

i32 isOn(ai::Model* model, const reflx::MethodParams*) {
    const auto* o = dynamic_cast<const InteractiveObjects*>(model);
    return o && o->isOn() ? 1 : 0;
}

reflx::Method methods[] = {
    {"Exec_StopInteractions", 0, 0, &stop},  // 0x1015F120 -> 0x1015FD40
    {"Test_IsOn", 0, 0, &isOn},              // 0x1015F150 -> 0x10160130 -> +0xF8
};
} // namespace

void InteractiveObjects::methodsRegister() { Rabbids::methodsRegister(kClassName, methods); }

}  // namespace Rabbids
