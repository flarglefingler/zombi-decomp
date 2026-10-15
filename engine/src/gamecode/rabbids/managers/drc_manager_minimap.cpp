// rabbids::DRCManager's minimap entry: its on and off, the elements its activation lays out and its
// camera in the game player's slot 1 (docs/gameplay/inventory.md 9.2, 9.4, docs/gameplay/scanner.md 3).
#include "rabbids/managers/drc_manager.h"

#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

CAM_BaseCamera* DRCManager::minimapCamera() const {
    // 0x1001AE70 on the minimap application's object (+0x1C): its CAM_BaseCamera
    for (const zd_Application& a : applications_) {
        if (a.type != kMiniMap) continue;
        zd_OBJ* o = a.object ? g_ai_EngineInterface->zd_KitObjectGet(a.object) : nullptr;
        return o ? instanceOf<CAM_BaseCamera>(o) : nullptr;
    }
    return nullptr;
}

void DRCManager::minimapActiveSet(bool on) {
    zd_Entry& e = entries_[kMiniMap];
    e.activeSet(on);  // vt+0x70
    if (e.app) return;
    // rabbids::MiniMap's vt+0x70 (0x101EBEF0) after the base's (0x101CF350)
    if (!on) {
        // Off: the camera it took the slot from given back (+0x1E0 with a live reference: 0x1019A7C0(1,
        // it)), the reference released; none saved, its own camera stays in the slot. Its shown flag
        // (+0xC4) cleared and its two touch zones (+0x1E4, +0x3BC) freed; (+0x430: 0x101EB770, [I] the
        // minimap's view, not mirrored)
        if (minimapSaved_ && player_) player_->cameraSet(1, minimapSaved_);
        minimapSaved_ = nullptr;
        minimapShown_ = false;
        return;
    }
    if (!minimapShown_) {
        // Not shown: its two touch zones (0x10196AF0: (0.87, 0.8)-(1, 1) and (0.35, 0)-(0.65, 0.15):
        // [I] not made, the GamePad's), shown, and the elements laid out for it (0x102AF880): every
        // application's element hidden, player 2's +0x674 and player 7's +0x67C shown
        minimapShown_ = true;
        elementsShow(nullptr);
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
            fire->movieElementSetVisible(2, elements_[kAllItems], true);
            fire->movieElementSetVisible(7, elements_[kMinimap], true);
        }
    }
    // The camera in the game player's slot 1 kept (+0x1E0 = a reference to its object, 0x1000B810,
    // when there is one), then the minimap's own camera put there (0x1001AE70, 0x1019A7C0(1, it)):
    // the views manager gives it the GamePad's main view (its context 2), which shows FIRe's GamePad
    // players over the TV while the game player's GamePad screen is on (0x102DFBE0, 0x102DF440)
    if (!player_) return;
    minimapSaved_ = player_->cameras[1];
    if (CAM_BaseCamera* own = minimapCamera()) player_->cameraSet(1, own);
}

void DRCManager::minimapManagerUpdate() {
    // 0x101CF790 on the minimap's instance (+0x188, from the switch's loop over the present entries):
    // on (+0xA4), its type 0xB takes the first branch whatever the group-one and VIP tests, and with
    // its game player (+0x98: the base's on (0x101CF350) took the game player 0 there, the manager's
    // +0x5BC) the GamePad screen off (0x101CF87D: 0x1019A8E0(0)). (Its +0xCC and +0xA8 count only.)
    if (!entries_[kMiniMap].on() || !player_) return;
    player_->drcDisplaySet(false);
}

}  // namespace rabbids
