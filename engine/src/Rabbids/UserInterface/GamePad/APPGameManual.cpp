#include "Rabbids/UserInterface/GamePad/APPGameManual.h"

#include <cstdio>
#include <initializer_list>
#include <vector>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"

// APPGameManual (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPGameManual.cpp                (no class of its own)
//   APPGameManual.cpp         (no class of its own)
//   APPGameManual.cpp         (no class of its own)

namespace Rabbids {

// rabbids::APPGameManual: its pages, their acquiring and the profile's part. docs/gameplay/game_manual.md.
namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

i32 addNewGameManualPage(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_AddNewGameManualPage (0x10233AB0 -> 0x10234180): a SCR call's stock (class 0xA423B612)
    // gives the page's value in its first word, with the default key (0x102FE250's DAT_10397C98:
    // [I] 0, as the notebook's); a trigger its NewGameManualPageParam's _PageId (0x10233A30); 0
    // without either
    auto* app = dynamic_cast<APPGameManual*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const reflx::View id = v->structField("_PageId");

    return app->pageAcquire(id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Exec_AddNewGameManualPage", 0, 0, &addNewGameManualPage},
};

constexpr const char* kListNames[APPGameManual::kLists] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                           "m_backpackList", "m_safehouseList"};

}  // namespace

APPGameManual::APPGameManual(const reflx::View& values) : DRCApplication(values) {
    // 0x10233AE0: the lists empty, the entries {−1, 0x80}, the zones none (0x80), the page asked
    // none, the elements on player 1; the reflected fields (0x10235EA0)
    for (size_t l = 0; l < kLists; l++)
        for (size_t i = 0, n = values.arraySize(kListNames[l]); i < n; i++) {
            const reflx::View e = values.element(kListNames[l], i);
            const reflx::View id = e.structField("m_PageId");
            Page page;

            page.pageId = id.i32Field("m_value").value_or(0);
            page.pageKey = id.u32Field("m_enumKey").value_or(0);
            page.titleId = e.i32Field("m_TitleId").value_or(0);
            for (size_t c = 0, m = e.arraySize("m_ContentIdList"); c < m; c++)
                page.contentIds.push_back(i32(e.keyElement("m_ContentIdList", c).value_or(0)));  // (packed u32s)
            page.templateId = e.i32Field("m_Template").value_or(0);
            page.acquired = e.boolField("m_Pageacquired").value_or(false);
            lists_[l].push_back(std::move(page));
        }
    m_distanceToSlide = values.f32Field("m_distanceToSlide").value_or(0);
    m_flipSpeed = values.f32Field("m_flipSpeed").value_or(0);
    m_gotoPageSpeed = values.f32Field("m_gotoPageSpeed").value_or(0);
    summary_ = std::make_unique<HudElement>("dps_notebook_summary", kPlayer);
    for (size_t i = 0; i < entries_.size(); i++) {
        char name[64];
        std::snprintf(name, sizeof name, "dps_notebook_entry_%zu", i + 1);
        entries_[i].element = std::make_unique<HudElement>(name, kPlayer);
    }
}

APPGameManual::~APPGameManual() = default;

void APPGameManual::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

void APPGameManual::reset() {
    // 0x10235E00
    summaryZone_ = 0x80;
    for (Entry& e : entries_) e.zone = 0x80;
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
}

bool APPGameManual::ready() {
    // 0x102343F0 (its 0x102DB5C0, the players list's first active player's actor, is read into a
    // local nothing uses)
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;               // (its +0xDB0)
    Hud* hud = gameHud();                                     // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)
    if (!manager_) return false;
    summary_->elementCreate();  // vt+0x14
    for (Entry& e : entries_) e.element->elementCreate();
    if (Universe* u = Universe::instance()) u->saves().gameManualRestore(this);  // 0x101BE080
    page_ = 0;

    return true;
}

bool APPGameManual::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10234180
    for (auto& list : lists_)
        for (Page& p : list) {
            if (p.pageId != pageId || p.pageKey != pageKey) continue;  // 0x102FE290
            p.acquired = true;
            if (Universe* u = Universe::instance()) u->saves().gameManualCapture(this);  // 0x101BFB40
            return true;
        }

    // Not found: the notice (the game HUD's GamePad part, +0xD8)
    Hud* hud = gameHud();
    if (hud && hud->drcPart()) hud->lootAdd("New Entry in you Game Manual", 7, -1, 1);  // 0x1012D4C0
    return false;
}

APPGameManual::Saved APPGameManual::capture() const {
    // 0x102345B0 -> 0x10234620: each list's acquired pages (the byte 1), its saved list emptied first
    Saved out;
    for (size_t l = 0; l < kLists; l++)
        for (const Page& p : lists_[l])
            if (p.acquired) out[l].push_back({p.pageId, p.pageKey});

    return out;
}

void APPGameManual::restore(const Saved& saved) {
    // 0x102344D0 -> 0x10234540: each saved page, the pages of its list with that id acquired
    for (size_t l = 0; l < kLists; l++)
        for (const auto& s : saved[l])
            for (Page& p : lists_[l])
                if (p.pageId == s.first && p.pageKey == s.second) p.acquired = true;
}

// rabbids::APPGameManual's screen on FIRe's player 1 (HUD_DRC_APPLICATION, the notebook's movie): the
// book made at the on, its pages, the summary, the page asked and the key guide.
// docs/gameplay/game_manual.md.
namespace {

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string fixed2(f32 v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", f64(v));
    return text;
}

// 0x10234380: a page's template, its frame of the movie
const char* templateName(i32 id) {
    switch (id) {
        case 0:
            return "guidpage_base";
        case 1:
            return "guidpage_mappingleft";
        case 2:
            return "guidpage_mappingright";
        case 3:
            return "guidpage_postit_1";
        case 4:
            return "guidpage_postit_2";
        case 5:
            return "guidpage_postit_3";
        default:
            return "";
    }
}

}  // namespace

void APPGameManual::pageAdd(const std::string& name) {
    // 0x10234100
    pageCount_++;
    std::vector<std::string> args(12);
    args[0] = name;
    event("addGuidebookPagesEvent", args);
}

void APPGameManual::pageAdd(const Page& page) {
    // 0x10233FF0: the application object's (+0x1C) text file 0, sub-entry 0 (0x10010D10)
    pageCount_++;
    std::vector<std::string> args(12);
    args[0] = templateName(page.templateId);
    args[1] = StringStruct::textOf(object, 0, page.titleId, 0);
    for (size_t i = 0; i < 10; i++)
        if (i < page.contentIds.size()) args[2 + i] = StringStruct::textOf(object, 0, page.contentIds[i], 0);
    event("addGuidebookPagesEvent", args);
}

void APPGameManual::sectionAdd(i32 section, const std::vector<Page>& list) {
    // 0x10235120
    Entry& e = entries_[size_t(section)];
    e.firstPage = pageCount_;
    bool any = false;
    for (const Page& p : list)
        if (p.acquired) {
            pageAdd(p);
            any = true;
        }
    if (pageCount_ & 1) pageAdd("guidpage_base");
    if (!any) e.firstPage = -1;
}

void APPGameManual::gotoPage(i32 page, f32 speed) {
    // 0x10235570
    gotoPage_ = page;
    char number[16];
    std::snprintf(number, sizeof number, "%d", page);
    event("gotoPageNotebookEvent", {number, fixed2(speed)});
    if (page != 0 && page != 1) return;
    summarySelection_ = 0;
    for (size_t i = 0; i < entries_.size(); i++)
        if (entries_[i].firstPage != -1) entries_[i].element->framePlaySet(i == 0 ? 2 : 1, false);  // 0x10096440
}

void APPGameManual::summarySend() const {
    // 0x10234D90: the sections' titles, the application object's text file 0
    static constexpr i32 kTitles[4] = {0x1B, 0x42, 0x4B, 0x6B};
    std::vector<std::string> titles(6);
    for (size_t i = 0; i < 4; i++)
        if (entries_[i].firstPage != -1) titles[i] = StringStruct::textOf(object, 0, kTitles[i], 0);
    event("setSummaryEntriesEvent", titles);
}

void APPGameManual::pointerSend() const {
    // 0x10234F10: while the touch is held (+0x33A8's 0x10), its window-normalised position (+0x2C68)
    // on 854 × 480 (0x101CF1A0 / 0x101CF200 with 1), from the centre
    f32 x = 0, y = 0;
    if (controller_ && (controller_->touchFlags() & 0x10)) {
        const Gear::Vec3 p = controller_->touchPosition();
        x = p.x;
        y = p.y;
    }

    event("UpdateNotebookEvent", {fixed2(x * 854.0f - 427.0f), fixed2(y * 480.0f - 240.0f)});
}

void APPGameManual::activeSet(bool on) {
    // 0x102346D0
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* c = controller_;
    HudElement* drcHealth = hudDrc_ ? hudDrc_->element(3) : nullptr;  // the part's +0x14
    auto zoneFree = [&](u32& zone) {
        if (zone == 0x80) return;
        if (c) c->zoneRemove(zone);  // 0x10196BE0
        zone = 0x80;
    };

    if (!on) {
        for (Entry& e : entries_)
            if (e.firstPage != -1) e.element->framePlaySet(1, false);
        iconsClear();  // 0x101CE310
        event("displayNotebookEvent", {"0"});
        event("ResetNotebookValueEvent", {});
        if (drcHealth) drcHealth->visibleSet(true);  // (inline)
        zoneFree(summaryZone_);
        zoneFree(leftZone_);
        zoneFree(rightZone_);
        for (Entry& e : entries_) zoneFree(e.zone);

        return;
    }

    pageCount_ = 0;
    flipLeft_ = flipRight_ = false;
    gotoPage_ = -1;
    summarySelection_ = 0;
    if (drcHealth) drcHealth->visibleSet(false);
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    event("displayNotebookEvent", {"1"});
    pageAdd("start");
    pageAdd("guidpage_base");

    // The sections after the controls' (the first list isn't the book's)
    sectionAdd(0, lists_[kSurvivalRules]);
    sectionAdd(1, lists_[kPrepperPad]);
    sectionAdd(2, lists_[kBackpack]);
    sectionAdd(3, lists_[kSafehouse]);
    pageAdd("guidpage_base");
    pageAdd("end");
    event("resetNotebookEvent", {});
    if (c) {
        zoneFree(leftZone_);
        leftZone_ = c->zoneAdd(0.072f, 0.229f, 0.5f, 0.966f);  // 0x10196AF0
        zoneFree(rightZone_);
        rightZone_ = c->zoneAdd(0.5f, 0.229f, 0.927f, 0.966f);
        zoneFree(summaryZone_);

        // 0x101CF2A0 / 0x101CF2E0 (…, 2)
        summaryZone_ = c->zoneAdd(307.0f / 1280.0f, 213.0f / 720.0f, 349.0f / 1280.0f, 299.0f / 720.0f);
    }

    // The menus' stick as the input reads it (action 0x110's vector in set 1)
    lastStick_ = {};
    if (c) c->menuStick(&lastStick_);
    for (size_t i = 0; i < entries_.size(); i++)
        if (entries_[i].firstPage != -1)
            entries_[i].element->framePlaySet(i == 0 ? 2 : 1, false);  // (inline 0x10096440)
    pageCount_ -= 3;  // (the start, the first blank and the end)
}

void APPGameManual::iconsUpdate() {
    // 0x10235030: the key guide while on
    if (!on_) return;
    i32 a0 = 0, a1 = 0, a2 = 0;
    if (page_ == 0) {
        const i32 sel = summarySelection_;
        const bool next = u32(sel) < 4 && entries_[size_t(sel) + 1].firstPage != -1;
        if (sel == 0)
            a0 = next ? 0x12 : 0;
        else
            a0 = next ? 0x13 : 0x11;
        a1 = 2u < u32(pageCount_) ? 0xE : 0;
        if (entries_[size_t(sel)].firstPage != -1) a2 = 0x19;
    } else if (1 < page_) {
        a0 = 0x10;
        a1 = u32(page_) < u32(pageCount_ - 2) ? 0xF : 0xD;
    }

    iconSet(0, a0);
    iconSet(1, a1);
    iconSet(2, a2);
    iconSet(3, 1);
    iconSet(5, 0xB);
    iconSet(6, 0xC);
    iconsShow(true);  // 0x101CF510
}

// rabbids::APPGameManual's update (0x102351A0) and input (0x10235940): the summary's entries, the
// pages turned by the stick and the touch (on PC the mouse), a section opened, back to the summary,
// and FIRe's page followed. docs/gameplay/game_manual.md.
namespace {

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
    Gear::Vec3 stick{};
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

}  // namespace Rabbids
