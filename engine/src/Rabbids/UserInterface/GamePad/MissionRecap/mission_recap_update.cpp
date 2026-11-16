// rabbids::MissionRecap's update (0x1020EF20): the list shown at the carousel's slide, the selection by
// the touch and the stick, the description scrolled by the right stick and its scrollbar.
// docs/gameplay/mission_recap.md.
#include <cmath>

#include "Rabbids/UserInterface/GamePad/MissionRecap/mission_recap.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Flow/Missions/mission_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

// The scroll's place, 0..172
f32 clampScroll(f32 v) { return v < 0.0f ? 0.0f : 172.0f < v ? 172.0f : v; }

}  // namespace

void MissionRecap::update(f32 dt) {
    // 0x1020EF20
    if (!(flags_ & 2u)) {
        if (ready())
            flags_ |= 2u;  // vt+0x80 (its result into +0xD0's 2)
        else
            flags_ &= ~2u;
    }

    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    const bool hidden = !on_ && !(manager_ && manager_->askedIs(type_));  // 0x102ABF60
    Hud* hud = gameHud();
    if (!(flags_ & 2u) || hidden) {
        clear();  // 0x1020E200
        scrollDrag_ = false;
        return;
    }

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (hud && hud->drcPart() && fire)
        if (const HudElement* recap = hud->drcPart()->element(4))  // dps_missionRecap (the part's +0x18)
            fire->movieElementSetPosXY(kPlayer, recap->element(), 0.0f, (1.0f - 1.0f) * 480.0f);  // 0x102AAF80: 1
    PlayerManager* c = controller_;

    // An item's zone released: its mission selected
    for (u32 i = 0; i < zones_.size(); i++)
        if (c && c->zoneReleased(zones_[i]) && selection_ != i) {  // (+0x2A6 free, 0x10288D60, +0x2A3)
            selection_ = i;
            rebuilt_ = true;
        }
    if (!rebuilt_) {
        // The menus' stick (action 0x110 in set 1): up the previous mission, down the next one
        core::Vec3 stick{};
        if (c) c->menuStick(&stick);
        if (selection_ == 0 || stick.y < 0.5f) {
            MissionManager* mm = MissionManager::instance();
            if (stick.y <= -0.5f && -0.5f < lastStickY_ && mm && selection_ < mm->activeCount() - 1u) {
                selection_++;
                rebuilt_ = true;
            }
        } else if (lastStickY_ < 0.5f) {
            selection_--;
            rebuilt_ = true;
        }

        lastStickY_ = stick.y;
    }

    if (rebuilt_) {
        // A new selection: the scrollbar's zone back at its top, the scroll 0, the description at 164
        scrollbar_->placeKnow();  // 0x101253C0
        const f32 x0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;
        const f32 y0 = (((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) / 720.0f;
        const f32 x1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;
        const f32 y1 = (scrollbar_->y() + 46.0f + 45.5f + 120.0f) / 720.0f;

        if (c) c->zoneMove(scrollbarZone_, x0, y0, x1, y1);  // 0x10197DE0
        scroll_ = 0;
        scrollbar_->framePlaySet(1, false);  // (inline 0x10096440)
        scrollFrame_ = 1;
        scrollDrag_ = false;
        description_->placeKnow();
        description_->positionSet(description_->x(), 164.0f);  // vt+4
    }

    description_->placeRead();  // 0x101258C0
    description_->placeKnow();
    contentHeight_ = (description_->height() + description_->y()) - description_->y();
    bool place = true;
    f32 y = descriptionY_;
    if (294.0f < contentHeight_) {
        scrollbar_->visibleSet(true);  // (inline)
        if (c && scrollbarZone_ < 0x80 && c->zonePressed(scrollbarZone_)) {
            scrollDrag_ = true;  // (+0x2A6 free, 0x10288D60, +0x2A1)
        } else if (c && (c->touchFlags() & 0x20) && scrollDrag_) {
            // The scrollbar let go: the scroll at its frame's place
            scrollDrag_ = false;
            scroll_ = f32(f64(u32(scrollFrame_ - 1)) * 1.7373737);
        }

        bool scrolled = false;
        if (!scrollDrag_) {
            // Action 0x107's vector (the right stick), up unless the options invert it (the
            // universe's +0x10D0), 200 a second
            core::Vec3 right{};
            if (c) c->menuStickRight(&right);
            if (0.5f < std::fabs(right.y)) {
                if (!(c && c->options.invertY)) right.y = -right.y;
                scroll_ = clampScroll(right.y * dt * 200.0f + scroll_);
                scrolled = true;
            }
        }

        if (!scrollDrag_ && !scrolled) {
            place = false;
        } else {
            // The drag's move on 720 lines (0x101CF200(…, 2)) over the scroll; the scrollbar's frame
            // (1..100), its zone, and the description's place
            f32 dy = 0;
            if (scrollDrag_ && c) dy = c->touchPosition().y - c->touchStart().y;  // +0x2C6C − +0x3378
            const f32 v = clampScroll(dy * 720.0f + scroll_);
            const f32 f = v * 0.57558143f;
            f32 whole = f32(i32(f));

            if (whole != f && 0.0f <= f) whole = whole + 1.0f;
            const i32 frame = i32(std::lrint(whole)) + 1;  // (FISTP, rounded)
            if (frame == scrollFrame_) {
                place = false;
            } else {
                scrollbar_->placeKnow();
                const f32 zx0 = (((scrollbar_->x() + 2.0f) - 18.0f) + 213.0f) / 1280.0f;
                const f32 zy0 =
                    (f32(f64(u32(i32(std::lrint(whole)))) * 1.7373737) + ((scrollbar_->y() + 46.0f) - 45.5f) + 120.0f) /
                    720.0f;
                const f32 zx1 = (scrollbar_->x() + 2.0f + 18.0f + 213.0f) / 1280.0f;

                if (c) c->zoneMove(scrollbarZone_, zx0, zy0, zx1, 91.0f / 720.0f + zy0);
                scrollbar_->framePlaySet(frame, false);
                scrollFrame_ = frame;
                description_->placeKnow();
                y = v * 0.0058139535f * (264.0f - contentHeight_) + 164.0f;
            }
        }
    } else {
        scrollbar_->visibleSet(false);  // (inline)
        scrollbar_->framePlaySet(1, false);
        description_->placeKnow();
    }

    if (place) description_->positionSet(description_->x(), y);  // vt+4
    listUpdate(dt);           // 0x1020E4B0
    scrollbar_->update(dt);   // vt+0x10
    description_->update(dt);
}

}  // namespace rabbids
