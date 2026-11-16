// rabbids::APPGameManual's update (0x102351A0) and input (0x10235940): the summary's entries, the
// pages turned by the stick and the touch (on PC the mouse), a section opened, back to the summary,
// and FIRe's page followed. docs/gameplay/game_manual.md.
#include <cmath>

#include "Rabbids/UserInterface/GamePad/GameManual/app_game_manual.h"
#include "Rabbids/UserInterface/Hud/fire_manager.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

// 0x102F33F0 on the FIRe manager (DAT_10397118): what the movie's fscommand2 left
i32 command(const char* name) {
    FireManager* fm = FireManager::instance();
    return fm ? fm->commandGet(name) : 0;
}

// The summary's confirm: action 0x103 (the keyboard's E) through the menus' set (0x10007220(0x103,
// 0)) or the keyboard's slots 0x65 and 0x63 just pressed (0x100015C0)
bool confirmPressed(const PlayerManager* c) {
    return (c && c->menuPressed(0x103)) || slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
}

}  // namespace

void APPGameManual::update(f32 dt) {
    // 0x102351A0
    iconsUpdate();  // vt+0x64
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    PlayerManager* c = controller_;
    if (on_ || (manager_ && manager_->askedIs(type_))) {  // 0x102ABF60
        // The carousel's slide (0x102AAF80: 1): dps_notebook_application (the manager's +0x6B0) at 0
        if (fire && manager_)
            fire->movieElementSetPosXY(kPlayer, manager_->notebookElement(), 0.0f, (1.0f - 1.0f) * 384.0f);
        if (command("NotebookPage") == 0 && command("NotebookIsFlipping") == 0 && gotoPage_ == -1) {
            // On the summary: the entries of the sections with pages shown with their touch zones
            summary_->visibleSet(true);
            for (Entry& e : entries_) {
                if (e.firstPage == -1) {
                    e.element->visibleSet(false);
                    continue;
                }

                e.element->visibleSet(true);
                if (e.zone != 0x80 || !c) continue;
                e.element->placeRead();  // 0x101258C0
                e.element->placeKnow();  // 0x101253C0
                const f32 x0 = (e.element->x() + 213.0f) / 1280.0f;  // 0x101CF2A0(…, 2)
                const f32 y0 = (e.element->y() + 120.0f) / 720.0f;   // 0x101CF2E0(…, 2)
                const f32 x1 = (e.element->width() + e.element->x() + 213.0f) / 1280.0f;
                const f32 y1 = (e.element->height() + e.element->y() + 120.0f) / 720.0f;

                e.zone = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
            }

            summarySend();  // 0x10234D90
        } else {
            summary_->visibleSet(false);
            for (Entry& e : entries_) {
                e.element->visibleSet(false);
                if (e.zone != 0x80) {
                    if (c) c->zoneRemove(e.zone);  // 0x10196BE0
                    e.zone = 0x80;
                }
            }
        }

        input();  // 0x10235940
    }

    if (command("NotebookPage") == 0)
        for (Entry& e : entries_) e.element->update(dt);  // vt+0x10
    const i32 page = command("NotebookPage");
    if (page != page_) {
        page_ = page;
        if (page == gotoPage_) gotoPage_ = -1;
        if (manager_) manager_->soundPlay(0x1E);  // 0x102ABF90
    }

    summary_->update(dt);
}

void APPGameManual::input() {
    // 0x10235940
    PlayerManager* c = controller_;

    // Action 0x110's vector in the menus' set (the left stick, W / S / D / A over it)
    core::Vec3 stick{};
    if (c) c->menuStick(&stick);
    i32 target = page_;
    if (gotoPage_ == -1 && c) {
        f32 speed = m_flipSpeed;
        const u32 touch = c->touchFlags();  // +0x33A8
        if (!(touch & 0x20)) {
            if (!(touch & 0x10)) {
                if (stick.x <= -0.5f) {
                    // Left: the spread before
                    if (-0.5f < lastStick_.x) target -= 2;
                } else if (0.5f <= stick.x) {
                    // Right: the next spread
                    if (lastStick_.x < 0.5f) target += 2;
                } else if (page_ == 0 || page_ == 1) {
                    if (!confirmPressed(c)) {
                        // On the summary: up to the previous section, down to the next one with pages
                        const i32 before = summarySelection_;
                        if (-0.5f < stick.y) {
                            if (0.5f <= stick.y && lastStick_.y < 0.5f && before != 0) summarySelection_ = before - 1;
                        } else if (-0.5f < lastStick_.y && u32(before) < 4 &&
                                   entries_[size_t(before) + 1].firstPage != -1) {
                            summarySelection_ = before + 1;
                        }

                        if (before != summarySelection_) {
                            entries_[size_t(before)].element->framePlaySet(1, false);             // 0x10096440
                            entries_[size_t(summarySelection_)].element->framePlaySet(2, false);
                        }
                    } else {
                        // Confirmed: the selected section's first page
                        target = entries_[size_t(summarySelection_)].firstPage;
                        speed = m_gotoPageSpeed;
                    }
                }
            }
        } else {
            // The touch released (on PC the mouse's button)
            const f32 d = c->touchLast().x - c->touchStart().x;  // +0x3380 − +0x3374

            if (std::fabs(d) <= m_distanceToSlide) {
                // A tap on a summary entry: its section
                if (page_ == 0 || page_ == 1)
                    for (Entry& e : entries_)
                        if (e.zone < 0x80 && c->zoneReleased(e.zone)) {  // 0x101D3560
                            speed = m_gotoPageSpeed;
                            target = e.firstPage;
                        }
            } else if (0.0f < d && flipLeft_) {
                // A slide to the right, begun on the left page: the spread before
                target -= 2;
            } else if (d < 0.0f && flipRight_) {
                // To the left, begun on the right page: the next spread
                target += 2;
            }

            flipLeft_ = flipRight_ = false;
        }

        if (target != page_) {
            if (target < 0)
                target = 0;
            else if (pageCount_ - 1 < target)
                target = (pageCount_ - 1) & ~1;
            if (target != page_) gotoPage(target, speed);  // 0x10235570
        }
    }

    lastStick_ = stick;
    pointerSend();  // 0x10234F10
    if (gotoPage_ != -1 || !c) return;
    bool back = false;
    if (!(c->touchFlags() & 8)) {
        // Action 0x101's binding held and changed (the keyboard's R)
        back = c->bindingHeld(0x101) && c->bindingChanged(0x101);
    } else {
        // A press: on the left page or the right one readies its slide; on the summary's tab, back
        if (leftZone_ < 0x80 && c->zonePressed(leftZone_)) {  // 0x101CEFE0
            flipLeft_ = true;
            flipRight_ = false;
        }

        if (rightZone_ < 0x80 && c->zonePressed(rightZone_)) {
            flipLeft_ = false;
            flipRight_ = true;
        }

        if (0x7F < summaryZone_) return;
        back = c->zonePressed(summaryZone_);
    }

    if (back && page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
}

}  // namespace rabbids
