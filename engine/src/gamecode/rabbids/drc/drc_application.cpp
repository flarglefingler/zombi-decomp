#include "rabbids/drc/drc_application.h"

#include "rabbids/managers/ai_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void DRCApplication::zd_Reset() {
    // 0x101CF890
    flags_ &= ~2u;
    player_ = nullptr;
    controller_ = nullptr;
}

void DRCApplication::zd_Update(f32 dt) {
    // 0x101CF6E0
    if (!(flags_ & 2)) flags_ = (flags_ & ~2u) | (ready() ? 2u : 0u);
    if ((flags_ & 2) && on_) time_ += dt;
}

void DRCApplication::activeSet(bool on) {
    // 0x101CF350's mirrored part
    onTime_ = 0;
    if (type_ != 0xC) {
        if (!player_) {
            PlayerManager* pm = PlayerManager::instance();
            player_ = pm ? pm->slot(0) : nullptr;
            if (player_) controller_ = player_->controller;
        }
        on_ = on;
        if (!on) {
            status_ = 0;
            onTime_ = -1;
        } else {
            flags_ = (flags_ & ~0x31u) | 8;
            status_ = 1;
            time_ = 0;
        }
    }
}

bool DRCApplication::ready() {
    // 0x101CF0B0
    PlayerManager* pm = PlayerManager::instance();
    player_ = pm ? pm->slot(0) : nullptr;
    if (!player_) return false;
    controller_ = player_->controller;
    if (!controller_) return false;
    flags_ = (flags_ & ~0x30u) | 8;
    return true;
}

void DRCApplication::managerUpdate(f32 dt) {
    // 0x101CF790
    if (const AIManager* m = AIManager::instance()) updates_ = m->updates();
    if (on_) onTime_ += dt;
}

}  // namespace rabbids
