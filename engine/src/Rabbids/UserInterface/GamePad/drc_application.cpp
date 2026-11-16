#include "Rabbids/UserInterface/GamePad/drc_application.h"

#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/viewport_manager.h"
#include "Rabbids/Camera/cam_playable_actor_camera.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

DRCApplication::DRCApplication(const reflx::View& values) {
    m_status = values.i32Field("m_status").value_or(0);
    m_nameID = values.i32Field("m_nameID").value_or(-1);
}

void DRCApplication::reset() {
    // 0x101CF890
    flags_ &= ~2u;
    player_ = nullptr;
    controller_ = nullptr;
}

void DRCApplication::update(f32 dt) {
    // 0x101CF6E0
    if (!(flags_ & 2)) flags_ = (flags_ & ~2u) | (ready() ? 2u : 0u);
    if (!(flags_ & 2) || !on_) return;
    if (flags_ & 8)
        openingPhase(dt);
    else if (flags_ & 0x10)
        shownPhase(dt);
    else if (flags_ & 0x20)
        closingPhase(dt);
    time_ += dt;
}

std::string DRCApplication::name() const {
    // 0x101CED20: m_nameID's entry in the players list's menu bank (+0x1000), file 7
    if (m_nameID == -1) return "Unamed Application";
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 7;
    s.txdRank = m_nameID;
    s.subRank = 0;

    return s.text();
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
            m_status = 0;
            onTime_ = -1;
        } else {
            flags_ = (flags_ & ~0x31u) | 8;
            m_status = 1;
            time_ = 0;  // (+0xB4 0 too)
            openingStart(0);
        }
    }

    if (type_ == 0xB || type_ == 0x13 || type_ == 7 || type_ == 0x12) return;

    // The keyboard input's mouse hold flipped (DAT_1035C184: 0x10001BA0, 0x100044E0(!held)): set
    // by the manager's readiness, an application on lets the mouse go, off holds it again
    if (PlayerManager* pm = PlayerManager::instance()) pm->mouseHeldSet(!pm->mouseHeld());
    if (controller_) controller_->actionSetSet(on ? 3 : 0);
}

bool DRCApplication::ready() {
    // 0x101CF0B0
    PlayerManager* pm = PlayerManager::instance();
    player_ = pm ? pm->slot(0) : nullptr;
    if (!player_) return false;
    controller_ = player_->controller;
    if (!controller_) return false;
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags = (views->flags & ~4u) | 2;
        views->layout();
    }

    flags_ = (flags_ & ~0x30u) | 8;
    sounds_ = manager_ != nullptr;  // (+0x68 = the manager's +0x410)
    return true;
}

void DRCApplication::notice(i32 item) const {
    // 0x101CF150: the game player's camera (the actor's 0x100DF330(4)) and the item at its object
    if (!sounds_ || !manager_ || !player_) return;
    const CAM_PlayableActorCamera* cam = player_->camera();
    manager_->sounds().playItem(item, false, cam ? cam->object : nullptr, 0, false, i64(0xFFFFFFFFu));  // 0x1003A180
}

void DRCApplication::shownPhase(f32 dt) {
    // 0x101CE470 (the time counted here and again by the update)
    if (0.0f < duration_ && duration_ < time_) closingStart(dt);
    time_ += dt;
}

void DRCApplication::closingStart(f32 dt) {
    // 0x101CF070
    if (flags_ & 0x20) return;
    flags_ = (flags_ & ~0x18u) | 0x20;
    m_status = 2;
    closingPhase(dt);
}

void DRCApplication::managerUpdate(f32 dt) {
    // 0x101CF790
    if (const AIManager* m = AIManager::instance()) updates_ = m->updates();
    if (on_) onTime_ += dt;
    if (!on_) return;
    const bool groupOneOff = manager_ && manager_->groupOneOff();          // 0x102AFCB0
    const bool currentGroupOne = manager_ && manager_->currentGroupOne();  // 0x102ABD30
    const bool vip = false;  // (the VIP manager's vt+0x18(0): [I])

    if ((currentGroupOne && onTime_ < 1.0f && !groupOneOff) || type_ == 0xB || type_ == 0x13 || type_ == 7 ||
        type_ == 0x12 || vip) {
        if (player_) player_->drcDisplaySet(false);
    } else if (player_) {
        if (controller_) controller_->actionSetSet(1);
        player_->drcDisplaySet(true);
    }
}

}  // namespace rabbids
