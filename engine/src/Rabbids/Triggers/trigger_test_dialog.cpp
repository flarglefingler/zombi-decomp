// sharedLib::TriggerTest's dialogue test (docs/gameplay/flow/dialogues.md 5).

#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Triggers/trigger_test.h"

namespace sharedLib {

i32 test::isDialogFinished(ai::Model*, const reflx::MethodParams*) {
    // 0x1002E3A0 -> 0x10030CC0 (its parameters, m_Invert, aren't read): false while a held mission is
    // active and the flow holds the dialogues; else whether the dialogue manager's voice is over
    // (0x10298800). [I] Without the manager true (the DLL calls through its null global)
    using rabbids::DialogManager;
    if (DialogManager::heldMissionsActive() && DialogManager::flowHoldsDialogues()) return 0;
    const DialogManager* m = DialogManager::instance();

    return m && m->voicePlaying() ? 0 : 1;
}

}  // namespace sharedLib
