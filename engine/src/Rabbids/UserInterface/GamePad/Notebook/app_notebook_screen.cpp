// rabbids::APPNotebook's screen on FIRe's player 1 (HUD_DRC_APPLICATION): the book made at the on, its
// pages, the summary, the popup with a page's text, and the key guide. docs/gameplay/notebook.md.
#include <cstdio>
#include <initializer_list>
#include <vector>

#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

void event(const char* name, std::initializer_list<std::string> args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 v) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", v);
    return text;
}

std::string fixed2(f32 v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", f64(v));
    return text;
}

// A UTF-8 text's UTF-16 code units, the wide strings' (a code point past 0xFFFF two)
size_t wideUnits(const std::string& text, size_t from, size_t* to, size_t units) {
    size_t at = from, n = 0;
    while (at < text.size() && n < units) {
        const u8 c = u8(text[at]);
        const size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        const size_t w = len == 4 ? 2 : 1;

        if (n + w > units) break;
        n += w;
        at += len;
    }

    *to = at;
    return n;
}

}  // namespace

void APPNotebook::pageAdd(const std::string& name, const Page* page) {
    // 0x10219B50
    if (name != "start" && name != "end") pages_.push_back(page);
    pageCount_++;
    event("addNotebookPagesEvent", {name});
}

void APPNotebook::popupText(i32 content) {
    // 0x10219C30: the application object's (+0x1C) text, file 0 (0x10010D10, its copy 0x10009CF0)
    event("AddPopupTextContentEvent", {"0", ""});
    const std::string text = StringStruct::textOf(object, 0, content, 0);

    // Sent 254 wide characters at a time (_snwprintf_s(buffer, 0xFF, 0xFE, "%ls", the text + the
    // place))
    for (size_t at = 0; at < text.size();) {
        size_t to = at;
        wideUnits(text, at, &to, 0xFE);
        if (to == at) break;
        event("AddPopupTextContentEvent", {"1", text.substr(at, to - at)});
        at = to;
    }

    popupContent_->placeRead();  // 0x101258C0
}

void APPNotebook::scrollbarZone() {
    PlayerManager* c = controller_;
    if (!c) return;
    if (scrollbarZone_ != 0x80) {
        c->zoneRemove(scrollbarZone_);  // 0x10196BE0
        scrollbarZone_ = 0x80;
    }

    scrollbar_->placeKnow();  // 0x101253C0
    const f32 x0 = (((scrollbar_->x() + 85.0f) - 16.0f) + 213.0f) / 1280.0f;  // 0x101CF2A0(…, 2)
    const f32 y0 = (((scrollbar_->y() + 99.0f) - 44.5f) + 120.0f) / 720.0f;   // 0x101CF2E0(…, 2)
    const f32 x1 = (scrollbar_->x() + 85.0f + 16.0f + 213.0f) / 1280.0f;
    const f32 y1 = (scrollbar_->y() + 99.0f + 44.5f + 120.0f) / 720.0f;

    scrollbarZone_ = c->zoneAdd(x0, y0, x1, y1);  // 0x10196AF0
}

void APPNotebook::popupShow(bool shown) {
    // 0x10219DC0
    popupContent_->visibleSet(shown);  // (inline)
    popupContent_->placeKnow();
    popupContent_->positionSet(popupContent_->x(), 205.0f);  // vt+4
    scrollbar_->framePlaySet(1, false);
    scrollFrame_ = 1;
    popupTime_ = 0;
    popup_ = true;  // (set whether shown or not: the callers clear it)
    scroll_ = 0;
    scrollbarZone();
    event("DisplayPopupNotebookEvent", {number(shown ? 1 : 0)});
}

void APPNotebook::entriesFrame() {
    for (Entry& e : entries_)
        if (e.firstPage != -1) e.element->framePlaySet(1, false);
    Entry& selected = entries_[size_t(summarySelection_)];
    if (selected.firstPage != -1) selected.element->framePlaySet(2, false);
}

void APPNotebook::gotoPage(i32 page, f32 speed) {
    // 0x1021CB80
    gotoPage_ = page;
    event("gotoPageNotebookEvent", {number(page), fixed2(speed)});
    if (page != 0 && page != 1) return;
    summarySelection_ = 0;
    for (i32 i = 0; i < 6; i++)
        if (entries_[size_t(i)].firstPage != -1) {
            summarySelection_ = i;
            break;
        }
    entriesFrame();
}

void APPNotebook::summarySend() const {
    // 0x1021B2F0: the entries' titles in their sections' order
    static constexpr i32 kTitles[6] = {0x12, 0x15, 0x16, 0x13, 0x14, 0x17};
    std::string titles[6];
    const PlayerManager* pm = PlayerManager::instance();

    for (size_t i = 0; i < 6; i++) {
        if (entries_[i].firstPage == -1) continue;
        StringStruct s;  // 0x1021CAD0: the menu bank's file 7
        s.owner = pm ? pm->localizationMenuBank() : 0;
        s.txtRank = 7;
        s.txdRank = kTitles[i];
        s.subRank = 0;
        titles[i] = s.text();
    }

    event("setSummaryEntriesEvent", {titles[0], titles[1], titles[2], titles[3], titles[4], titles[5]});
}

void APPNotebook::pointerSend() const {
    // 0x1021B550: while the touch is held (+0x33A8's 0x10), its place on the GamePad's screen
    // (0x10196D20) over the book's frame, on 684 × 384 (0x101CF1A0 / 0x101CF200 with 0), from its centre
    f32 x = 0, y = 0;
    if (controller_ && (controller_->touchFlags() & 0x10)) {
        const core::Vec3 p = controller_->touchScreen();
        x = (p.x - 0.09953161f) / 0.80093676f;
        y = (p.y - 0.10000001f) / 0.8000001f;
    }

    event("UpdateNotebookEvent", {fixed2(x * 684.0f - 342.0f), fixed2(y * 384.0f - 192.0f)});
}

void APPNotebook::activeSet(bool on) {
    // 0x1021A5C0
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
        scrollbar_->framePlaySet(1, false);
        scrollFrame_ = 1;
        zoneFree(scrollbarZone_);
        popupShow(false);  // 0x10219DC0(0)

        return;
    }

    pageCount_ = 0;
    flipLeft_ = flipRight_ = false;
    popup_ = false;
    scrollDrag_ = false;
    gotoPage_ = -1;
    summarySelection_ = 0;
    if (drcHealth) drcHealth->visibleSet(false);
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    event("displayNotebookEvent", {"1"});
    pages_.clear();
    pageAdd("start", nullptr);
    pageAdd("", nullptr);

    // Each section from the book's next page: its acquired pages (a letter of Dee by the pad's level,
    // the game player's +0x45C: "dee_<n>" below 4, else "dee_<n>b", each with its illustration
    // "dee_<n>illu"), a blank page to make the count even; −1 without any
    static constexpr const char* kNames[kLists] = {"dee_%d",      "news_%d",     "queen_%d",
                                                   "prophecy_%d", "survivor_%d", "various_%d"};
    for (size_t l = 0; l < kLists; l++) {
        entries_[l].firstPage = pageCount_;
        i32 count = 0;
        for (size_t i = 0; i < lists_[l].size(); i++) {
            const Page& p = lists_[l][i];
            if (!p.acquired) continue;
            char name[64];
            if (l == kDee) {
                PlayerManager* pm = PlayerManager::instance();
                const Player* gp = pm ? pm->player(0) : nullptr;  // 0x102DBCF0(0)
                const i32 level = gp ? gp->drcLevel : 0;  // 0x1019A070

                std::snprintf(name, sizeof name, level < 4 ? "dee_%zu" : "dee_%zub", i);
                pageAdd(name, &p);
                std::snprintf(name, sizeof name, "dee_%zuillu", i);
                pageAdd(name, nullptr);
            } else {
                std::snprintf(name, sizeof name, kNames[l], i32(i));
                pageAdd(name, &p);
            }

            count++;
        }

        if (pageCount_ & 1) pageAdd("", nullptr);
        if (count == 0) entries_[l].firstPage = -1;
    }

    pageAdd("", nullptr);
    pageAdd("end", nullptr);
    event("resetNotebookEvent", {});
    summarySelection_ = 0;
    for (i32 i = 0; i < 6; i++)
        if (entries_[size_t(i)].firstPage != -1) {
            summarySelection_ = i;
            break;
        }
    if (c) {
        zoneFree(summaryZone_);
        summaryZone_ = c->zoneAdd(307.0f / 1280.0f, 213.0f / 720.0f, 349.0f / 1280.0f, 299.0f / 720.0f);  // 0x10196AF0
        zoneFree(leftZone_);
        leftZone_ = c->zoneAdd(0.072f, 0.229f, 0.5f, 0.966f);
        zoneFree(rightZone_);
        rightZone_ = c->zoneAdd(0.5f, 0.229f, 0.927f, 0.966f);
    }

    scrollbar_->framePlaySet(1, false);
    scrollFrame_ = 1;
    scrollbarZone();
    for (Entry& e : entries_) e.zone = 0x80;  // (not freed)

    // The menus' stick as the update reads it (action 0x110's vector in set 1)
    lastStick_ = {};
    if (c) c->menuStick(&lastStick_);
    entriesFrame();
    pageCount_ -= 3;  // (the start, the first blank and the end)
}

void APPNotebook::iconsUpdate() {
    // 0x1021B3D0: the key guide while on
    if (!on_) return;
    i32 a0 = 0, a1 = 0, a2 = 0;

    if (page_ != 0) {
        if (1 < page_) {
            if (!popup_ && !scrollDrag_) {
                const i32 index = (page_ - 1) + side_;
                a1 = u32(page_) < u32(pageCount_ - 2) ? 0xF : 0xD;
                a0 = 0x10;
                if (pageAt(index)) a2 = 0x17;
            } else {
                a2 = 0x18;
                const i32 f = scrollbar_->frame();
                a0 = f == 1 ? 0x15 : f != 100 ? 0x16 : 0x14;
            }
        }
    } else {
        const i32 sel = summarySelection_;
        i32 next = sel, previous = sel;
        for (i32 i = sel + 1; i < 6; i++)
            if (entries_[size_t(i)].firstPage != -1) {
                next = i;
                break;
            }
        for (i32 i = sel - 1; i >= 0; i--)
            if (entries_[size_t(i)].firstPage != -1) {
                previous = i;
                break;
            }
        if (next == sel)
            a0 = previous != sel ? 0x11 : 0;
        else if (previous == sel)
            a0 = 0x12;
        else
            a0 = 0x13;
        if (entries_[size_t(sel)].firstPage != -1) a2 = 0x19;
        a1 = 2u < u32(pageCount_) ? 0xE : 0;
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
