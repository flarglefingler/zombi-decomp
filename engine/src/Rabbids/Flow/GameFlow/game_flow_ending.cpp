// The campaign's last step: the two M17 ending cinematics' stop lists run Exec_SaveAndGoToMainMenu
// (sharedLib::TriggerExec 0x1001BBB0 -> 0x10022080).
#include "Rabbids/Flow/GameFlow/game_flow.h"

#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"

namespace rabbids {

void GameFlow::saveAndGoToMainMenu() {
    // 0x10022080. Only when no life has ended (GF+0x14): rule 4's death in the post-credits M17 already
    // took the snapshot, marked the profile over and asked for the save (0x101A03E0: the snapshot, then
    // 0x101BFB60(1) without rule bit 0, then bit 2's 0x101BE7D0), and the death video's stop list comes here.
    if (!lifeEnded_) {
        SaveManager& saves = Universe::instance()->saves();
        saves.snapshot();            // 0x101C0020
        saves.gameOverMark();        // 0x101BFB60(0): the profile's gameover flag, no death counted
        saves.requestProfileSave();  // 0x101BE7D0: the counter at +0xEC8, serviced by the save manager
        // Then, for the local players that have an actor (0x102DB660), the online statistics
        // (0x1019A960(1) unless the profile is Easy, 0x1019A780(1): its body, 0x1000FC80, is a bare
        // return). 0x1019A960 only acts while the UbiServices session is connected (DAT_10396E44 +0x34
        // == 1), which this host doesn't provide: T128.
    }

    quitToMenu();  // 0x101A0760: event 0x14, so state 0x1E loads the front end
}

}  // namespace rabbids
