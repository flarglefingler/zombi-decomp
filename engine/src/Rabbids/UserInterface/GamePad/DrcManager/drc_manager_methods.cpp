// rabbids::DRCManager's script methods and its GamePad tutorials' states (docs/gameplay/flow/
// tutorials.md 3).
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/UserInterface/Hud/TutorialManager.h"
#include "Rabbids/Triggers/Trigger.h"

namespace Rabbids {

void DRCManager::tutorialsUpdate() {
    // 0x102AE110
    const i32 currentType = current_ >= 0 && size_t(current_) < entries_.size() ? entries_[size_t(current_)].type : -1;
    for (size_t slot = 0; slot < tutorials_.size(); slot++) {
        i32& s = tutorials_[slot];
        switch (s) {
            case 2:
                if (currentType != kAim) s = 3;
                break;
            case 3:
                if (currentType == kAim) s = 2;
                break;
            case 4:
                s = 1;
                break;
            case 5:
                // 0x102AAF90: the slot's tutorial (10 + slot, enum 6E000E50), shown on the TV with no
                // time (−1)
                if (TutorialManager* t = TutorialManager::instance()) t->display(true, 10 + i32(slot), -1.0f);
                s = 6;

                break;
            default:
                break;
        }
    }
}

namespace {
i32 displayDrcTutorial(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_DisplayDRCTutorial (0x102A9E50 -> 0x102AA9C0) {m_Type +0, m_visible +4} (0x4671AA86): the
    // GamePad tutorial m_Type's state 2 (m_visible) or 5 (not: the update then shows its tutorial on the
    // TV); 1
    auto* m = dynamic_cast<DRCManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;
    const i32 type = v->i32Field("m_Type").value_or(0);

    // ([I] a type past the five slots: the DLL writes past the array; ignored)
    if (type >= 0 && type < 5) m->tutorialSet(type, v->boolField("m_visible").value_or(false));
    return 1;
}

i32 displayInteractMessageWithDrc(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_DisplayInteractMessageWithDRC (0x102A9E80 -> 0x102AAA30) {m_Type, m_visible}: m_Type 1 with
    // the game player (+0x5BC): the players list's menu bank (+0x1000) file 7, entry 1 shown or hidden
    // as the HUD's GamePad message (0x1012E9F0). [I] Not mirrored: every call of the data has m_Type 0,
    // which does nothing; 1
    auto* m = dynamic_cast<DRCManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_DisplayDRCTutorial", 0, 0, &displayDrcTutorial},
    {"Exec_DisplayInteractMessageWithDRC", 0, 0, &displayInteractMessageWithDrc},
};
}  // namespace

void DRCManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
