#include "Rabbids/UserInterface/GamePad/APPNotebook.h"

#include <cstdio>
#include <initializer_list>
#include <vector>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"

// APPNotebook (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPNotebook.cpp                   (no class of its own)
//   APPNotebook.cpp            (no class of its own)
//   APPNotebook.cpp            (no class of its own)

namespace Rabbids {

// rabbids::APPNotebook: its pages, their acquiring and the profile's part. docs/gameplay/notebook.md.
namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION

// The players list's menu bank (+0x1000), file 7 (0x1021CAD0)
std::string menuText7(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = 7;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

// The first `n` characters of a UTF-8 text (the wide buffers' truncation)
std::string firstCharacters(const std::string& text, size_t n) {
    size_t at = 0;
    for (size_t count = 0; at < text.size() && count < n; count++) {
        at++;
        while (at < text.size() && (u8(text[at]) & 0xC0) == 0x80) at++;
    }

    return text.substr(0, at);
}

i32 addNewNotebookPage(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_AddNewNotebookPage (0x10219030 -> 0x1021A070): a SCR call's stock (class 0xA423B612) gives
    // the page's value in its first word, with the default key (0x102FE250's DAT_10397C98: [I] 0);
    // a trigger its NewNotebookPageParam's _PageId (0x10218FB0); 0 without either
    auto* app = dynamic_cast<APPNotebook*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* v = methodParams(p);
    if (!v) return 0;
    const reflx::View id = v->structField("_PageId");

    return app->pageAcquire(id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Exec_AddNewNotebookPage", 0, 0, &addNewNotebookPage},
};

constexpr const char* kListNames[APPNotebook::kLists] = {"m_letterDeeList",     "m_newspapersList",
                                                         "m_queenLettersList",  "m_prophecyNotesList",
                                                         "m_survivorNotesList", "m_variousItemsList"};

}  // namespace

APPNotebook::APPNotebook(const reflx::View& values) : DRCApplication(values) {
    // 0x10219060: the lists empty, the entries {−1, 0x80}, the scrollbar's frame 1, the zones none
    // (0x80), the elements on player 1; the reflected fields (0x1021CE10)
    for (size_t l = 0; l < kLists; l++)
        for (size_t i = 0, n = values.arraySize(kListNames[l]); i < n; i++) {
            const reflx::View e = values.element(kListNames[l], i);
            const reflx::View id = e.structField("m_PageId");
            lists_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0),
                                 e.boolField("m_Pageacquired").value_or(false), e.i32Field("m_contentID").value_or(0)});
        }
    m_distanceToSlide = values.f32Field("m_distanceToSlide").value_or(0);
    m_popupTimeToClick = values.f32Field("m_popupTimeToClick").value_or(0);
    m_flipSpeed = values.f32Field("m_flipSpeed").value_or(0);
    m_gotoPageSpeed = values.f32Field("m_gotoPageSpeed").value_or(0);
    summary_ = std::make_unique<HudElement>("dps_notebook_summary", kPlayer);
    for (size_t i = 0; i < entries_.size(); i++) {
        char name[64];
        std::snprintf(name, sizeof name, "dps_notebook_entry_%zu", i + 1);
        entries_[i].element = std::make_unique<HudElement>(name, kPlayer);
    }

    scrollbar_ = std::make_unique<HudElement>("dps_notebook_popup_scrollbar", kPlayer);
    popupContent_ = std::make_unique<HudElement>("dps_notebook_popup_content", kPlayer);
}

APPNotebook::~APPNotebook() = default;

void APPNotebook::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

void APPNotebook::reset() {
    // 0x1021CD70
    summaryZone_ = 0x80;
    for (Entry& e : entries_) e.zone = 0x80;
    DRCApplication::reset();
    ready_ = false;
}

bool APPNotebook::ready() {
    // 0x1021A2D0
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;
    Hud* hud = gameHud();  // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)
    if (!manager_) return false;
    summary_->elementCreate();  // vt+0x14
    scrollbar_->elementCreate();
    popupContent_->elementCreate();
    for (Entry& e : entries_) e.element->elementCreate();
    if (Universe* u = Universe::instance()) u->saves().notebookRestore(this);  // 0x101BE2F0
    page_ = 0;
    side_ = 0;
    sideSent_ = 0;

    return true;
}

bool APPNotebook::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10219560
    static constexpr i32 kTexts[5] = {0x1A, 0x1B, 0x1C, 0x1D, 0x1E};
    for (size_t l = 0; l < kVarious; l++)
        for (size_t i = 0; i < lists_[l].size(); i++) {
            Page& p = lists_[l][i];
            if (p.pageId != pageId || p.pageKey != pageKey) continue;  // 0x102FE290
            p.acquired = true;
            if (Universe* u = Universe::instance()) u->saves().notebookCapture(this);  // 0x101BFC80
            Hud* hud = gameHud();
            if (!hud || !hud->drcPart()) return true;
            std::string text = menuText7(kTexts[l]);
            if (l == kDee) {
                // "%ls %d" into 0x20 characters, 0x1F at most
                char number[16];
                std::snprintf(number, sizeof number, " %zu", i + 1);
                text = firstCharacters(text + number, 0x1F);
            }

            hud->lootAdd(text, 7, -1, 1);  // 0x1012D4C0
            return true;
        }
    return false;
}

void APPNotebook::pageOfItem(i32 type, i32* pageId, u32* pageKey) {
    // 0x1021A0E0
    *pageKey = kPageEnum;  // (written before the switch)
    *pageId = 0;
    if (0x25A <= type && type <= 0x25F)
        *pageId = type - 0x25A + 0x15;
    else if (0x260 <= type && type <= 0x266)
        *pageId = type - 0x260 + 1;
}

bool APPNotebook::letterAcquired(i32 type) const {
    // 0x1021A260: resolve the inventory type to a page, then search m_letterDeeList only.
    i32 id = 0;
    u32 key = 0;
    pageOfItem(type, &id, &key);
    for (const Page& page : lists_[kDee])
        if (page.pageId == id && page.pageKey == key) return page.acquired;

    return false;
}

std::array<std::vector<std::pair<i32, u32>>, APPNotebook::kLists> APPNotebook::capture() const {
    // 0x1021A540 -> 0x1021A4A0: each list's acquired pages (the byte 1), its saved list emptied first
    std::array<std::vector<std::pair<i32, u32>>, kLists> out;
    for (size_t l = 0; l < kLists; l++)
        for (const Page& p : lists_[l])
            if (p.acquired) out[l].push_back({p.pageId, p.pageKey});

    return out;
}

void APPNotebook::restore(const std::array<std::vector<std::pair<i32, u32>>, kLists>& saved) {
    // 0x1021A420 -> 0x1021A3B0: each saved page, the pages of its list with that id acquired
    for (size_t l = 0; l < kLists; l++)
        for (const auto& s : saved[l])
            for (Page& p : lists_[l])
                if (p.pageId == s.first && p.pageKey == s.second) p.acquired = true;
}

const APPNotebook::Page* APPNotebook::pageAt(i32 index) const {
    return index >= 0 && size_t(index) < pages_.size() ? pages_[size_t(index)] : nullptr;
}

i32 APPNotebook::summaryNext(i32 fallback) const {
    // 0x1021A1F0
    for (i32 i = summarySelection_ + 1; i < 6; i++)
        if (entries_[size_t(i)].firstPage != -1) return i;
    return fallback;
}

i32 APPNotebook::summaryPrevious(i32 fallback) const {
    // 0x1021A230
    for (i32 i = summarySelection_ - 1; i >= 0; i--)
        if (entries_[size_t(i)].firstPage != -1) return i;
    return fallback;
}

// rabbids::APPNotebook's screen on FIRe's player 1 (HUD_DRC_APPLICATION): the book made at the on, its
// pages, the summary, the popup with a page's text, and the key guide. docs/gameplay/notebook.md.
namespace {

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
        const Gear::Vec3 p = controller_->touchScreen();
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

// rabbids::APPNotebook's update (0x1021B700): the summary's entries, the pages turned by the stick, the
// keys and the touch (on PC the mouse), a page's popup opened and closed, its text scrolled by the
// right stick, W / S and the scrollbar, and FIRe's page followed. docs/gameplay/notebook.md.
namespace {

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
        Gear::Vec3 stick{};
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
                                    popupShow(true);  // 0x10219DC0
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
            Gear::Vec3 right{};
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

}  // namespace Rabbids
