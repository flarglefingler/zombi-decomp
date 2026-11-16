// rabbids::DRCManager's touch buttons: the readiness's zones (0x102AB000) the applications' screens
// share, on PC the mouse's left button: the close button (the X at the screen's top right) that
// the switch reads for the group-1 applications (0x102AD010's end), and the buttons an application
// asks for (0x102ABEA0: the mashing's give-up). docs/gameplay/inventory.md 9.4, The close button.
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

bool DRCManager::buttonReleased(i32 group, i32 which) const {
    // 0x102ABEA0
    if (current_ < 0 || current_ >= kTypes || entries_[size_t(current_)].group != group) return false;
    if (!controller_ || !(controller_->touchFlags() & 0x20)) return false;
    const u32 zone = which == 1 ? zones_[kZoneButton1] : which == 2 ? zones_[kZoneButton2] : zones_[kZoneClose];

    return controller_->zoneReleased(zone) && controller_->zoneStartInside(zone);  // 0x101D3560, 0x10196CC0
}

void DRCManager::closeButtonInput() {
    // 0x102AD010's end
    if (!currentGroupOne() || !controller_) return;
    if (!(controller_->touchFlags() & 0x20)) return;  // (+0x620's +0x33A8)

    // The zone not free (+0x2A6), the inputs not locked (0x10288D60), released there (+0x2A3; as
    // 0x101D3560 reads them) and pressed there (0x10196CC0)
    if (!controller_->zoneReleased(zones_[kZoneClose])) return;
    if (!controller_->zoneStartInside(zones_[kZoneClose])) return;

    // The macro map current: nothing while its popup is shown or closed this frame (0x10214850,
    // 0x10217C20)
    APPMacroMap* map = macroMap();
    if (current_ == kMacroMap && map && (map->popupShown() || map->popupClosed())) return;
    const i32 type = entries_[size_t(current_)].type;
    close_ = true;  // +0x62A
    if (type == kMacroMap) {
        // Travelling: the travel's ask cleared, none current (when it's the macro map), its travel closed
        // (0x10215A40, +0x8B4, +0x8C4)
        if (map && map->travel()) {
            travelAsked_ = false;
            if (current_ == kMacroMap) current_ = -1;
            map->travelClose();
        }
    } else if (type == kInventory) {
        if (AppInventory* inv = inventory(); inv && inv->looting()) inv->lootEnd();  // 0x101FA320(0)
    }

    if (player_) player_->drcDisplaySet(false);  // 0x1019A8E0(0)
}

}  // namespace rabbids
