// rabbids::GPE_Workbench: the workbench's interaction. docs/gameplay/workbench.md 3.
#include "Rabbids/Gameplay/Interactive/workbench.h"

#include "Rabbids/UserInterface/GamePad/Workbench/APPWorkbench.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

namespace Rabbids {

namespace {

// The generic actions of the bench (the third-person puppet's 0x17B and 0x17D, the first-person's
// 0x17C and 0x17D: HumanThirdActionKit's Workbench_Enter / Workbench_Exit)
constexpr i32 kEnter = 0x100003F, kExit = 0x1000041;

}  // namespace

GPE_Workbench::GPE_Workbench(const reflx::View& values)
    : m_UseWorkbenchCallback(std::make_unique<InteractiveCallback>(values.structField("m_UseWorkbenchCallback"))) {
    // 0x1017EA60: the base (0x102518C0), the callback (0x1015D4B0), +0x2A0 0 and +0x2A1 1
}

void GPE_Workbench::init() {
    // 0x1017E9C0
    on_ = true;
    m_UseWorkbenchCallback->objectSet(object, modifier);  // +0x50 = +0x20, 0x1015E270(+0x1C)
    m_UseWorkbenchCallback->reset();                   // vt+0x10
    m_UseWorkbenchCallback->beginCheckSet([this](Player* player) { return beginCheck(player); });  // +0x1B8
    m_UseWorkbenchCallback->activationSet([this] { activate(); });                                   // +0x1C8
    m_UseWorkbenchCallback->endSet([this](bool aborted) { end(aborted); });                           // +0x1D8
}

void GPE_Workbench::update(f32 dt) {
    // 0x10251910: vt+0x48, vt+0x4C, vt+0x50
    // vt+0x48 (0x1017E8A0): the callback's update (vt+0x48), its prompt shown as the bench is on
    // (vt+0x58 with +0x2A1); while a use waits (+0x2A0 0), the workbench application's close asked
    // (0x102AABF0(0x1A)'s +0x17A): the bench's exit (vt+0xF8). ([I] The DLL reads the application
    // without testing it: none here, nothing)
    m_UseWorkbenchCallback->callbackUpdate(dt);
    m_UseWorkbenchCallback->promptShow(on_);
    if (!ended_) {
        const DRCManager* drc = DRCManager::instance();
        const auto* app =
            drc ? dynamic_cast<const APPWorkbench*>(drc->applicationAt(DRCManager::kWorkbenchApplication)) : nullptr;

        if (app && app->closeAsked()) m_UseWorkbenchCallback->genericActionSet(kExit);
    }

    // vt+0x50 (0x101832C0): the callback's base position the object's (vt+0x18 into cb+0x228) and the
    // callback enabled (cb+0xA1)
    if (object) m_UseWorkbenchCallback->basePositionSet(object->posGet());
    m_UseWorkbenchCallback->enable(true);
}

bool GPE_Workbench::beginCheck(Player*) {
    // 0x1017E910
    m_UseWorkbenchCallback->genericActionSet(kEnter);  // vt+0xF8
    return true;
}

void GPE_Workbench::activate() {
    // 0x1017E960
    ended_ = false;
    DRCManager* drc = DRCManager::instance();
    if (!drc || !drc->applicationAt(DRCManager::kInventory)) return;  // 0x102AABF0(0xC)
    m_UseWorkbenchCallback->genericActionSet(kEnter);
    on_ = false;
    drc->workbenchOpen();  // 0x102ACB50 (then 0x101FFEF0: nothing)
}

void GPE_Workbench::end(bool) {
    // 0x1017E930
    ended_ = true;
    if (DRCManager* drc = DRCManager::instance()) drc->workbenchClose();  // 0x102ACDE0
    on_ = true;
}

}  // namespace Rabbids
