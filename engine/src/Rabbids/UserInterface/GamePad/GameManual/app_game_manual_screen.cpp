// rabbids::APPGameManual's screen on FIRe's player 1 (HUD_DRC_APPLICATION, the notebook's movie): the
// book made at the on, its pages, the summary, the page asked and the key guide.
// docs/gameplay/game_manual.md.
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "Rabbids/UserInterface/GamePad/GameManual/app_game_manual.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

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
        const core::Vec3 p = controller_->touchPosition();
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

}  // namespace rabbids
