#include "rabbids/managers/drc_manager.h"

#include <cmath>
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {
void DRCManager::jam(zd_OBJ* source, i32 type) {
    // 0x102AC2E0: accumulate types (1 map, 2 scanner, 3 both), keep the nearest source.
    if (!type) return;
    if (type == 3 || !jamMode_) jamMode_ = type;
    else if (type != jamMode_) jamMode_ = 3;
    if (!source || !player_ || !player_->actor) return;
    const auto a = player_->actor->object->zd_PosGet(), b = source->zd_PosGet();
    const f32 dx = a.x-b.x, dy = a.y-b.y, dz = a.z-b.z;
    const f32 d = std::sqrt(dy*dy + dx*dx + dz*dz);
    if (jamSource_ && g_AIFunctionTable->SCR_ObjRefResolve(jamSource_) && jamDistance_ <= d) return;
    jamDistance_ = d;
    jamSource_ = g_AIFunctionTable->OBJ_ObjRefGet(source);
}
void DRCManager::jammingUpdate() {
    // 0x102AE7A0: visible interference, entry/exit sounds and parameter 0xB0, then
    // clear this frame's requests. Mines read the request word +0x670, not +0x660.
    const bool wasJammed = jamAny_;
    jamActive_ = jamAny_ = false;
    auto* fire = g_FIRe_FIRe_Interface;
    if (fire) fire->movieElementSetVisible(2, elements_[kJam], false);
    if (jamMode_) {
        jamActive_ = (entries_[11].on() && (jamMode_ & 1)) || (entries_[kAim].on() && (jamMode_ & 2));
        jamAny_ = (jamMode_ & 3) != 0;
    }
    if (jamAny_ && !wasJammed) sounds_.playItem(0x23, true, nullptr, 0, false, -1);
    else if (!jamAny_ && wasJammed) {
        sounds_.trackedStop();
        sounds_.playItem(0x24, true, nullptr, 0, false, -1);
    }
    if (jamAny_) sounds_.listParamSet(true, 0xB0, jamDistance_);
    if (fire && fire->isMovieElementValid(2, elements_[kJam])) {
        if (jamActive_) fire->movieElementGotoFrame(2, elements_[kJam], 0, false);
        fire->movieElementSetVisible(2, elements_[kJam], jamActive_);
    }
    jamMode_ = 0;
    jamSource_ = nullptr;
}
}
