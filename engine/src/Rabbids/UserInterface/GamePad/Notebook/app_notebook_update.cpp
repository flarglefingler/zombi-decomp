// rabbids::APPNotebook's update (0x1021B700): the summary's entries, the pages turned by the stick, the
// keys and the touch (on PC the mouse), a page's popup opened and closed, its text scrolled by the
// right stick, W / S and the scrollbar, and FIRe's page followed. docs/gameplay/notebook.md.
#include <cmath>
#include <cstdio>

#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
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

// The popup's close and the summary's confirm: action 0x103 (the keyboard's E) through the menus' set
// (0x10007220(0x103, 0)) or the keyboard's slots 0x65 and 0x63 just pressed (0x100015C0)
bool confirmPressed(const PlayerManager* c) {
    return (c && c->menuPressed(0x103)) || slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
}

// The scroll's place, 0..161
f32 clampScroll(f32 v) { return v < 0.0f ? 0.0f : 161.0f < v ? 161.0f : v; }

}  // namespace

void APPNotebook::update(f32 dt) {
    // 0x1021B700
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
                const f32 x0 = (e.element->x() + 213.0f) / 1280.0f;
                const f32 y0 = (e.element->y() + 120.0f) / 720.0f;
                const f32 x1 = (e.element->width() + e.element->x() + 213.0f) / 1280.0f;
                const f32 y1 = (e.element->height() + e.element->y() + 120.0f) / 720.0f;

                e.zone = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
            }

            summarySend();  // 0x1021B2F0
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

        // Action 0x110's vector in the menus' set (the left stick, W / S / D / A over it)
        core::Vec3 stick{};
        if (c) c->menuStick(&stick);
        const u32 touch = c ? c->touchFlags() : 0;  // +0x33A8
        i32 target = page_;

        if (gotoPage_ == -1) {
            f32 speed = m_flipSpeed;
            bool apply = true;
            if (!(touch & 0x20)) {
                if (!(touch & 0x10)) {
                    if (!popup_ && !scrollDrag_) {
                        if (!confirmPressed(c)) {
                            if (stick.x <= -0.5f) {
                                // Left: the left page, else the spread before
                                if (-0.5f < lastStick_.x) {
                                    if (side_ == 0) {
                                        side_ = 1;
                                        target -= 2;
                                    } else if (page_ != 0 && page_ != 1) {
                                        side_ = 0;
                                    }
                                }
                            } else if (stick.x < 0.5f) {
                                if (page_ == 0 || page_ == 1) {
                                    // On the summary: up and down through the sections with pages
                                    const i32 before = summarySelection_;
                                    side_ = 1;
                                    if (-0.5f < stick.y) {
                                        if (0.5f <= stick.y && lastStick_.y < 0.5f && before != 0)
                                            summarySelection_ = summaryPrevious(before);  // 0x1021A230
                                    } else if (-0.5f < lastStick_.y && before < 5) {
                                        summarySelection_ = summaryNext(before);  // 0x1021A1F0
                                    }

                                    if (before != summarySelection_) {
                                        entries_[size_t(before)].element->framePlaySet(1, false);
                                        entries_[size_t(summarySelection_)].element->framePlaySet(2, false);
                                    }
                                }
                            } else if (lastStick_.x < 0.5f && u32(page_ + side_) < u32(pageCount_)) {
                                // Right: the right page, else the next spread
                                if (side_ == 1) {
                                    side_ = 0;
                                    target += 2;
                                } else {
                                    side_ = 1;
                                }
                            }
                        } else if (page_ == 0 || page_ == 1) {
                            // Confirmed on the summary: the selected section's first page
                            target = entries_[size_t(summarySelection_)].firstPage;
                            side_ = 0;
                            speed = m_gotoPageSpeed;
                        } else if (confirmPressed(c)) {
                            // (asked again) Confirmed on a spread: the selected page's popup
                            const i32 index = page_ - 1;
                            if (index < i32(pages_.size()) && pageAt(index)) {
                                if (const Page* p = pageAt(index + side_)) {
                                    popupText(p->contentId);  // 0x10219C30
                                    popupShow(true);           // 0x10219DC0
                                }
                            }
                        }
                    } else {
                        // The popup's close: action 0x103's binding held and changed, or the slots
                        // 0x65 / 0x63
                        const bool close = (c && c->bindingHeld(0x103) && c->bindingChanged(0x103)) ||
                                           slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
                        if (close) {
                            popupShow(false);
                            popup_ = false;
                        }
                    }
                }
            } else {
                // The touch released (on PC the mouse's button)
                bool tail = true;

                if (!popup_) {
                    if (!scrollDrag_) {
                        const f32 d = c->touchLast().x - c->touchStart().x;  // +0x3380 − +0x3374
                        if (std::fabs(d) <= m_distanceToSlide) {
                            // A tap: a summary entry's, or a page's popup
                            bool done = false;
                            if (page_ == 0 || page_ == 1) {
                                for (Entry& e : entries_)
                                    if (e.zone < 0x80 && c->zoneReleased(e.zone)) {  // 0x101D3560
                                        speed = m_gotoPageSpeed;
                                        target = e.firstPage;
                                        side_ = 0;
                                    }
                            } else {
                                if (leftZone_ < 0x80 && c->zoneReleased(leftZone_) && page_ - 1 < i32(pages_.size()))
                                    if (const Page* p = pageAt(page_ - 1)) {
                                        popupText(p->contentId);
                                        popupShow(true);
                                    }
                                if (rightZone_ < 0x80 && c->zoneReleased(rightZone_) && page_ < i32(pages_.size()))
                                    if (const Page* p = pageAt(page_)) {
                                        popupText(p->contentId);
                                        popupShow(true);
                                        done = true;
                                    }
                            }

                            (void)done;
                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        } else if (0.0f < d && flipLeft_) {
                            // A slide to the right, begun on the left page: the spread before
                            side_ = 1;
                            target -= 2;
                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        } else if (d < 0.0f && flipRight_) {
                            // To the left, begun on the right page: the next spread
                            side_ = 0;
                            target += 2;
                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        } else {
                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        }

                        tail = false;
                    }
                }

                if (tail) {
                    if (scrollDrag_) {
                        // The scrollbar let go: the scroll at its frame's place
                        scrollDrag_ = false;
                        scroll_ = f32(f64(u32(scrollFrame_ - 1)) * 1.6262627);
                    }

                    // A short touch closes the popup
                    if (popupTime_ < m_popupTimeToClick) {
                        popupShow(false);
                        popup_ = false;
                    }

                    popupTime_ = 0;
                }
            }

            if (apply && target != page_) {
                if (target < 0)
                    target = 0;
                else if (pageCount_ - 1 < target)
                    target = (pageCount_ - 1) & ~1;
                if (target != page_) gotoPage(target, speed);  // 0x1021CB80
            }
        }

        lastStick_ = stick;
        pointerSend();  // 0x1021B550
        if (gotoPage_ == -1) {
            if (!(touch & 8)) {
                // Action 0x101's binding held and changed (the keyboard's R): back to the summary
                if (c && c->bindingHeld(0x101) && c->bindingChanged(0x101) && !popup_)
                    if (page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
            } else if (!popup_) {
                // A press: on the left page (past the first spread), the right one (before the last
                // page), or the summary's tab
                if (leftZone_ < 0x80 && c->zonePressed(leftZone_) && 1 < page_) {  // 0x101CEFE0
                    flipLeft_ = true;
                    flipRight_ = false;
                }

                if (rightZone_ < 0x80 && c->zonePressed(rightZone_) && page_ < i32(pages_.size())) {
                    flipLeft_ = false;
                    flipRight_ = true;
                }

                if (summaryZone_ < 0x80 && c->zonePressed(summaryZone_))
                    if (page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
            } else if (scrollbarZone_ < 0x80 && c->zonePressed(scrollbarZone_)) {
                scrollDrag_ = true;
            }
        }

        if (touch & 0x10) popupTime_ = popupTime_ + dt;
        bool scrolled = false;
        if (!scrollDrag_) {
            // Action 0x107's vector (the right stick), up unless the options invert it (the byte
            // U+0x10D0 is isInvertedYaxis: the controller page's item 1, 0x101A8CD0), 200 a second
            core::Vec3 right{};
            if (c) c->menuStickRight(&right);
            if (0.5f < std::fabs(right.y)) {
                if (!(c && c->options.invertY)) right.y = -right.y;
                scroll_ = clampScroll(right.y * dt * 200.0f + scroll_);
                scrolled = true;
            }

            // W (0x202) up and S (0x203) down
            if (c && c->bindingHeld(0x202)) {
                scroll_ = clampScroll(scroll_ - dt * 200.0f);
                scrolled = true;
            }

            if (c && c->bindingHeld(0x203)) {
                scroll_ = clampScroll(dt * 200.0f + scroll_);
                scrolled = true;
            }
        }

        if (scrollDrag_ || scrolled) {
            // The scroll with the drag's move (on 720 lines, 0x101CF200(…, 2)), the scrollbar's frame
            // (1..100) and zone, and the text's place
            f32 dy = 0;
            if (scrollDrag_) dy = c->touchPosition().y - c->touchStart().y;
            const f32 v = clampScroll(dy * 720.0f + scroll_);
            const f32 f = v * 0.61490685f;
            f32 whole = f32(i32(f));

            if (whole != f && 0.0f <= f) whole = whole + 1.0f;
            const i32 frame = i32(whole) + 1;  // (FISTP, truncated)
            if (frame != scrollFrame_) {
                scrollbar_->placeKnow();
                const f32 x0 = (((scrollbar_->x() + 85.0f) - 16.0f) + 213.0f) / 1280.0f;
                const f32 y0 =
                    (f32(f64(u32(i32(whole))) * 1.6262627) + ((scrollbar_->y() + 99.0f) - 44.5f) + 120.0f) / 720.0f;
                const f32 x1 = (scrollbar_->x() + 85.0f + 16.0f + 213.0f) / 1280.0f;
                const f32 y1 = 89.0f / 720.0f + y0;

                if (c) c->zoneMove(scrollbarZone_, x0, y0, x1, y1);  // 0x10197DE0
                scrollbar_->framePlaySet(frame, false);
                scrollFrame_ = frame;
                popupContent_->placeKnow();
                popupContent_->positionSet(popupContent_->x(), (250.0f - contentHeight_) * v * 0.0062111802f + 205.0f);
            }
        }

        if (popup_) {
            if (!scrollDrag_ && !scrolled) popupContent_->placeRead();
            popupContent_->placeKnow();
            contentHeight_ = (popupContent_->height() + popupContent_->y()) - popupContent_->y();
            scrollbar_->visibleSet(250.0f < contentHeight_);
        }
    }

    if (command("NotebookPage") == 0)
        for (Entry& e : entries_) e.element->update(dt);  // vt+0x10
    if (side_ != sideSent_) {
        char text[16];
        std::snprintf(text, sizeof text, "%d", side_);
        const char* argv[1] = {text};
        if (fire) fire->eventCall(kPlayer, "selectScrapbookEvent", 1, argv);
        sideSent_ = side_;
    }

    const i32 page = command("NotebookPage");
    if (page != page_) {
        page_ = page;
        if (page == gotoPage_) gotoPage_ = -1;
        if (manager_) manager_->soundPlay(0x1E);  // 0x102ABF90
    }

    summary_->update(dt);
    scrollbar_->update(dt);
    popupContent_->update(dt);
}

}  // namespace rabbids
