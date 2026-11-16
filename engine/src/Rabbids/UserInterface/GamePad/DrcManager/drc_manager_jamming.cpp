// rabbids::DRCManager's jamming: a jammer near the player jams the Prepper pad's minimap and scanner
// (docs/gameplay/minimap.md 4.10).
#include <cmath>

#include "Rabbids/UserInterface/GamePad/drc_application.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

void DRCManager::jam(OBJ* source, i32 mask) {
    // 0x102AC2E0: the mask (+0x670: 1 the minimap, 2 the scanner) set when it's 3 or none was, else 3 when
    // it differs; the closest source kept (+0x664, +0x668: its distance to the game player's actor)
    if (mask == 0) return;
    if (mask == 3 || jamMask_ == 0)
        jamMask_ = u32(mask);
    else if (u32(mask) != jamMask_)
        jamMask_ = 3;
    if (!source || !player_ || !player_->actor) return;  // ([I] the DLL reads the game player's actor without a test)
    const core::Vec3 s = source->posGet();
    const core::Vec3 p = player_->actor->object->posGet();
    const bool kept = jamSource_ && g_AIFunctionTable->SCR_ObjRefResolve(jamSource_);
    const f32 d = std::sqrt((p.y - s.y) * (p.y - s.y) + (p.x - s.x) * (p.x - s.x) + (p.z - s.z) * (p.z - s.z));

    if (kept && jamDistance_ <= d) return;
    jamDistance_ = d;
    jamSource_ = g_AIFunctionTable->OBJ_ObjRefGet(source);  // 0x1000B810
}

void DRCManager::jammingUpdate() {
    // 0x102AE7A0
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const bool wasJamming = jamSound_;
    jammed_ = jamSound_ = false;
    if (fire) fire->movieElementSetVisible(2, elements_[kJam], false);  // dps_jam

    // Jammed: the minimap on with the mask's 1, or the scanner (0x102AAB80(0x12)) on with its 2; the jam's
    // sound with either bit
    const auto* scanner = dynamic_cast<const DRCApplication*>(application(kAim));
    const bool scannerOn = scanner && scanner->on();
    if (jamMask_ != 0) {
        const DRCApplication* minimap = applicationAt(kMiniMap);
        if ((minimap && minimap->on() && (jamMask_ & 1)) || (scannerOn && (jamMask_ & 2))) jammed_ = true;
        if ((jamMask_ & 1) || (jamMask_ & 2)) jamSound_ = true;
    }

    // Its sound: 0x23 (the tracked list) at its start, the tracked one stopped and 0x24 at its end
    if (jamSound_ && !wasJamming) {
        sounds_.playItem(0x23, true, nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180
    } else if (!jamSound_ && wasJamming) {
        sounds_.trackedStop();  // 0x1003A4B0
        sounds_.playItem(0x24, true, nullptr, 0, false, i64(0xFFFFFFFFu));
    }

    // The source's distance as the parameter 0xB0 on the own list (0x10039E60(.., 1): the untracked list,
    // not the jam's: docs/known-bugs.md #182)
    if (jamSound_) sounds_.listParamSet(true, 0xB0, jamDistance_);

    // dps_jam (player 2) at (0, 0) and shown while jammed
    if (fire && fire->isMovieElementValid(2, elements_[kJam])) {
        if (jammed_) fire->movieElementSetPosXY(2, elements_[kJam], 0.0f, 0.0f);  // vt+0x64
        fire->movieElementSetVisible(2, elements_[kJam], jammed_);
    }

    jamMask_ = 0;
    jamSource_ = nullptr;
}

}  // namespace rabbids
