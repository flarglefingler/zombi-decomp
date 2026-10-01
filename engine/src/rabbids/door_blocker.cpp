#include "rabbids/door_blocker.h"

#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

DoorBlocker::DoorBlocker(const reflx::View& values) {
    // 0x1016BDC0 with the reflected fields (0x1016E730)
    Tuning t(values, "rabbids::DoorBlocker");
    enable_ = t.i("m_IsEnable");
    on_ = t.b("m_IsOn");
    lockType_ = t.i("m_LockType");
    useOneTime_ = t.b("m_UseOneTime");
    // m_Visual (rabbids::DoorBlocker::BlockerStruct), stored as a one-element array
    reflx::View visual = values.structField("m_Visual");
    if (!visual.valid() && values.arraySize("m_Visual") > 0) visual = values.element("m_Visual", 0);
    blockerKey_ = visual.keyField("m_Blocker").value_or(0);
}

void DoorBlocker::init() {
    // 0x1016E250 (in part)
    usedOnce_ = false;
    commodeMoved_ = false;
    hackArmed_ = hackDone_ = false;
}

bool DoorBlocker::active() const {
    // 0x1016CFE0
    if (lockType_ == 0) return false;
    if (lockType_ == 5) return enable_ != 0 && !commodeMoved_;
    return enable_ != 0;
}

zd_OBJ* DoorBlocker::blocker() const { return blockerKey_ ? g_ai_EngineInterface->zd_ObjectGet(blockerKey_) : nullptr; }

void DoorBlocker::visualOff() {
    // 0x1016D5A0
    if (zd_OBJ* b = blocker()) {
        g_AIFunctionTable->OBJ_ControlApplySet(b, 0);
        g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
    }
}

void DoorBlocker::onSet(bool on) {
    // 0x1016DE80
    if (on_ != on && on_) usedOnce_ = true;  // switched off (+0x3E5)
    on_ = on;
}

}  // namespace rabbids
