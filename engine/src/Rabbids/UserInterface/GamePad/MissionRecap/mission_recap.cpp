// rabbids::MissionRecap: its elements, readiness, reset and on. docs/gameplay/mission_recap.md.
#include "Rabbids/UserInterface/GamePad/MissionRecap/mission_recap.h"

#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

}  // namespace

MissionRecap::MissionRecap(const reflx::View& values) : DRCApplication(values) {
    // 0x1020DE90
    soundList_.instances.push_back(0);  // (one slot, 0)
    description_ = std::make_unique<HudElement>("dps_missionRecap_description", kPlayer);
    scrollbar_ = std::make_unique<HudElement>("dps_missionRecap_scrollbar", kPlayer);
}

MissionRecap::~MissionRecap() = default;

void MissionRecap::reset() {
    // 0x1020FAD0
    DRCApplication::reset();  // 0x101CF890
    flags_ &= ~2u;
    field18C_ = 0;
    field130_ = 0;

    // (the counts 0: the items' elements and the zones are left as they are)
    for (auto& item : items_) (void)item.release();
    items_.clear();
    zones_.clear();
    shown_ = 0;
    selection_ = 0;
    rebuilt_ = true;
    remake_ = false;
    lines_ = 0;
    scrollbarZone_ = 0x80;
    scroll_ = 0;
    lastStickY_ = 0;
}

bool MissionRecap::ready() {
    // 0x1020E330
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    Hud* hud = gameHud();                   // (the game manager's +0x44, its +0x508)
    if (!hud) return false;
    flags_ &= ~1u;
    field18C_ = 0;
    shown_ = 0;
    selection_ = 0;
    rebuilt_ = true;
    remake_ = false;
    lines_ = 0;
    scrollDrag_ = false;
    scrollbar_->elementCreate();    // vt+0x14

    description_->elementCreate();
    description_->placeRead();      // 0x101258C0
    description_->placeKnow();      // 0x101253C0
    descriptionY_ = description_->y();
    contentHeight_ = (description_->height() + description_->y()) - description_->y();
    scroll_ = 0;
    lastStickY_ = 0;
    sounds_.init(object);  // 0x10039B30
    soundList_ = SoundInstanceList{{-1}, -1};  // 0x10039B10 (+0x11C)
    if (hud->drcPart()) {
        // 0x1012B220(1)
        const char* argv[3] = {"1", "PRIMARY MISSIONS", ""};
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            fire->eventCall(kPlayer, "switchMissionTypeEvent", 3, argv);
    }

    return true;
}

void MissionRecap::activeSet(bool on) {
    // 0x1020EC30
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* c = controller_;
    if (!on) {
        descriptionY_ = 0;
        if (scrollbarZone_ != 0x80) {
            if (c) c->zoneRemove(scrollbarZone_);  // 0x10196BE0
            scrollbarZone_ = 0x80;
        }

        return;
    }

    remake_ = false;

    // (the DRC manager's +0x6D8 cleared: the tutorials' state's, [I] not mirrored, docs/deviations.md T160)
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    description_->visibleSet(true);  // (inline)
    description_->placeRead();       // 0x101258C0
    scrollbar_->placeRead();
    scrollbar_->placeKnow();         // 0x101253C0
    const f32 x0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;  // 0x101CF2A0(…, 2)
    const f32 y0 = (((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) / 720.0f;  // 0x101CF2E0(…, 2)
    const f32 x1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;
    const f32 y1 = (scrollbar_->y() + 46.0f + 45.5f + 120.0f) / 720.0f;

    if (c) {
        if (scrollbarZone_ != 0x80) c->zoneRemove(scrollbarZone_);
        scrollbarZone_ = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
    }

    scrollFrame_ = 1;
    scrollDrag_ = false;
    descriptionY_ = 164.0f;
    scroll_ = 0;
    scrollbar_->framePlaySet(1, false);  // (inline 0x10096440)
    description_->placeKnow();
    description_->positionSet(description_->x(), 164.0f);  // vt+4
    description_->update(0.0f);                            // vt+0x10
}

}  // namespace rabbids
