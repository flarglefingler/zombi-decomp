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

// The GamePad's notebook (rabbids::APPNotebook, DRC manager application 25): the collected documents as the pages
// of a book on FIRe's player 1. This file holds the class's data side (the six lists of pages, a page acquired,
// the profile's part), its screen (the book made at the on, the summary, the popup with a page's text, the key
// guide) and its per-frame update (vt+0x1C, 0x1021B700: the stick, the keys and the touch turn the pages, open a
// popup and scroll it).
// Was: app_notebook.cpp, app_notebook_screen.cpp, app_notebook_update.cpp (the header was app_notebook.h).
// Specified by docs/gameplay/notebook.md.

namespace Rabbids {

// rabbids::APPNotebook: its pages, their acquiring and the profile's part. docs/gameplay/notebook.md.
namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION: FIRe's player 1

// The menu bank (the players list's +0x1000) file that holds the notebook's texts (0x1021CAD0)
constexpr i32 kMenuBankFile = 7;

// The loot log's kind of the notice of a page acquired (0x10219560's call of 0x1012D4C0)
constexpr i32 kLootKindPageNotice = 7;

// Texts of the menu bank's file 7 by list: the loot-log line of an acquired page (0x10219560)
// rows: Dee's letters, newspapers, the Queen's letters, prophecy notes, survivors' notes
constexpr i32 kPageNoticeTexts[5] = {0x1A, 0x1B, 0x1C, 0x1D, 0x1E};

// A letter of Dee's line is "<text> <its place + 1>" into 0x20 wide characters, 0x1F at most (0x10219560)
constexpr size_t kDeeNoticeCharacters = 0x1F;

// The pages of the inventory's items (0x1021A0E0): the Queen's letters 0x25A..0x25F are pages 0x15..0x1A and the
// letters of Dee 0x260..0x266 pages 1..7
constexpr i32 kQueenLetterFirstType = 0x25A;
constexpr i32 kQueenLetterLastType = 0x25F;
constexpr i32 kQueenLetterFirstPage = 0x15;
constexpr i32 kDeeLetterFirstType = 0x260;
constexpr i32 kDeeLetterLastType = 0x266;
constexpr i32 kDeeLetterFirstPage = 1;

// The Prepper pad's level (the game player's +0x45C) from which a letter of Dee's page is "dee_<n>b" (0x1021A5C0)
constexpr i32 kDeeSecondVersionLevel = 4;

// The menu bank file 7's entries of the sections' titles on the summary, in the sections' order (0x1021B2F0)
// rows: Dee's letters, newspapers, the Queen's letters, prophecy notes, survivors' notes, various items
constexpr i32 kSectionTitleTexts[6] = {0x12, 0x15, 0x16, 0x13, 0x14, 0x17};

// The touch's flags (the controller's +0x33A8)
constexpr u32 kTouchPressed = 8;
constexpr u32 kTouchHeld = 0x10;
constexpr u32 kTouchReleased = 0x20;

// Actions and keys of the menus' set that the screen reads (0x1021B700)
constexpr u32 kBackAction = 0x101;        // the keyboard's R: back to the summary
constexpr u32 kConfirmAction = 0x103;     // the keyboard's E: confirm and close
constexpr u32 kScrollUpAction = 0x202;    // W
constexpr u32 kScrollDownAction = 0x203;  // S
constexpr i32 kConfirmSlotFirst = 0x65;   // the keyboard's slots that confirm as well (0x100015C0)
constexpr i32 kConfirmSlotSecond = 0x63;

// The stick's deadzone: past it the stick counts as pushed (0x1021B700)
constexpr f32 kStickThreshold = 0.5f;

// The GamePad's elements and sounds
constexpr size_t kDrcHealthElement = 3;  // the HUD's GamePad part's health bar (its +0x14)
constexpr i32 kPageTurnSound = 0x1E;     // the DRC manager's sound item (0x102ABF90)
constexpr i32 kEntryFrameNormal = 1;     // an entry of a section with pages
constexpr i32 kEntryFrameSelected = 2;   // the selected entry

// The carousel's slide of the book's application element (0x102AAF80): the distance of a full slide
constexpr f32 kCarouselSlideDistance = 384.0f;

// The GamePad's screen area in the 1280 x 720 window (0x101CF2A0 / 0x101CF2E0 with 2): the touch zones' pixels
// turn to the window's fractions through its offset
constexpr f32 kWindowWidth = 1280.0f;
constexpr f32 kWindowHeight = 720.0f;
constexpr f32 kScreenOffsetX = 213.0f;
constexpr f32 kScreenOffsetY = 120.0f;

// The summary's tab zone (on the window's pixels) and the pages' zones (the window's fractions) (0x1021A5C0)
constexpr f32 kSummaryTabLeft = 307.0f;
constexpr f32 kSummaryTabTop = 213.0f;
constexpr f32 kSummaryTabRight = 349.0f;
constexpr f32 kSummaryTabBottom = 299.0f;
constexpr f32 kPageZoneTop = 0.229f;
constexpr f32 kPageZoneBottom = 0.966f;
constexpr f32 kLeftPageLeft = 0.072f;
constexpr f32 kPageSplit = 0.5f;  // the left page's right edge and the right page's left
constexpr f32 kRightPageRight = 0.927f;

// The popup's scrollbar: its zone is a rectangle of half size 16 x 44.5 around its element's place + (85, 99)
// (0x1021A5C0, 0x10219DC0); the content's top and window height; the handle's height (0x1021B700)
constexpr f32 kScrollbarCentreX = 85.0f;
constexpr f32 kScrollbarCentreY = 99.0f;
constexpr f32 kScrollbarHalfWidth = 16.0f;
constexpr f32 kScrollbarHalfHeight = 44.5f;
constexpr f32 kScrollbarHandleHeight = 89.0f;
constexpr f32 kPopupContentTop = 205.0f;
constexpr f32 kPopupWindowHeight = 250.0f;

// The popup's scroll, 0..161, and its conversions (0x1021B700): the scrollbar's frames are 1..100 and the
// content's travel is the scroll's fraction of its overflow
constexpr f32 kScrollMax = 161.0f;
constexpr f32 kScrollToFrame = 0.61490685f;              // 99 / 161
constexpr f64 kFrameToScroll = 1.6262627;                // 161 / 99
constexpr f32 kScrollToContentFraction = 0.0062111802f;  // 1 / 161
constexpr f32 kScrollSpeed = 200.0f;                     // a second of the right stick, W or S
constexpr i32 kScrollbarLastFrame = 100;                 // the scrollbar's frames are 1..100

// The touch's place on the book's frame on the GamePad's screen and the book's size (0x1021B550): the place is
// (touch - origin) / scale, then the pixels from the book's centre (0x101CF1A0 / 0x101CF200 with 0)
constexpr f32 kBookFrameOriginX = 0.09953161f;
constexpr f32 kBookFrameScaleX = 0.80093676f;
constexpr f32 kBookFrameOriginY = 0.10000001f;
constexpr f32 kBookFrameScaleY = 0.8000001f;
constexpr f32 kBookWidth = 684.0f;
constexpr f32 kBookHeight = 384.0f;
constexpr f32 kBookCentreX = 342.0f;
constexpr f32 kBookCentreY = 192.0f;

// The popup's text goes to the movie 254 wide characters at a time (_snwprintf_s(buffer, 0xFF, 0xFE, ...))
constexpr size_t kPopupChunkUnits = 0xFE;

// The key guide's actions of this screen (0x1021B3D0): [I] each named by its use at the site; the glyphs are
// DRCApplication::iconGlyph's (docs/gameplay/inventory.md 9.4, The key guide)
constexpr i32 kGuideBackToSummary = 0x10;   // on the pages: R goes back to the summary
constexpr i32 kGuideTurnBothWays = 0xF;     // before the last spread: the pages turn on and back
constexpr i32 kGuideTurnBackOnly = 0xD;     // on the last spread
constexpr i32 kGuideOpenPage = 0x17;        // on a page: E opens its popup
constexpr i32 kGuideClosePopup = 0x18;      // in the popup: E closes it
constexpr i32 kGuideScrollTop = 0x15;       // the scrollbar at its first frame
constexpr i32 kGuideScrollMiddle = 0x16;    // between
constexpr i32 kGuideScrollBottom = 0x14;    // at the last frame (100)
constexpr i32 kGuideSummaryUp = 0x11;       // on the summary: the previous section only
constexpr i32 kGuideSummaryDown = 0x12;     // the next section only
constexpr i32 kGuideSummaryBoth = 0x13;     // both
constexpr i32 kGuideOpenSection = 0x19;     // the selected section has pages: E opens it
constexpr i32 kGuideFirstSpread = 0xE;      // the book has pages: [I] the turn to its first spread
constexpr i32 kGuideShared = 1;             // the action every application shows (DRCApplication::iconsUpdate)
constexpr i32 kGuideGroupOneFirst = 0xB;    // the backpack's carousel keys (group 1), as the base's
constexpr i32 kGuideGroupOneSecond = 0xC;
constexpr i32 kGuideSlotShared = 3;         // the key guide's slots (DRCApplication::icons_)
constexpr i32 kGuideSlotGroupOneFirst = 5;
constexpr i32 kGuideSlotGroupOneSecond = 6;

// The players list's menu bank, file 7 (0x1021CAD0)
std::string menuBankText(i32 rank) {
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = kMenuBankFile;
    text.txdRank = rank;
    text.subRank = 0;

    return text.text();
}

// The first `count` characters of a UTF-8 text (the wide buffers' truncation)
std::string firstCharacters(const std::string& text, size_t count) {
    size_t at = 0;
    for (size_t taken = 0; at < text.size() && taken < count; taken++) {
        at++;
        while (at < text.size() && (u8(text[at]) & 0xC0) == 0x80) at++;
    }

    return text.substr(0, at);
}

i32 addNewNotebookPage(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_AddNewNotebookPage (0x10219030 -> 0x1021A070): a SCR call's stock (class 0xA423B612) gives
    // the page's value in its first word, with the default key (0x102FE250's DAT_10397C98: [I] 0);
    // a trigger its NewNotebookPageParam's _PageId (0x10218FB0); 0 without either
    auto* app = dynamic_cast<APPNotebook*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(params); !stock.empty())
        return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const reflx::View pageId = values->structField("_PageId");

    return app->pageAcquire(pageId.i32Field("m_value").value_or(0), pageId.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method notebookMethods[] = {
    {"Exec_AddNewNotebookPage", 0, 0, &addNewNotebookPage},
};

constexpr const char* kListNames[APPNotebook::kLists] = {"m_letterDeeList",     "m_newspapersList",
                                                         "m_queenLettersList",  "m_prophecyNotesList",
                                                         "m_survivorNotesList", "m_variousItemsList"};

}  // namespace

APPNotebook::APPNotebook(const reflx::View& values) : DRCApplication(values) {
    // 0x10219060: the lists empty, the entries {-1, 0x80}, the scrollbar's frame 1, the zones none
    // (0x80), the elements on player 1; the reflected fields (0x1021CE10)
    for (size_t list = 0; list < kLists; list++)
        for (size_t i = 0, count = values.arraySize(kListNames[list]); i < count; i++) {
            const reflx::View element = values.element(kListNames[list], i);
            const reflx::View pageId = element.structField("m_PageId");
            lists_[list].push_back({pageId.i32Field("m_value").value_or(0), pageId.u32Field("m_enumKey").value_or(0),
                                    element.boolField("m_Pageacquired").value_or(false),
                                    element.i32Field("m_contentID").value_or(0)});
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

void APPNotebook::methodsRegister() { Rabbids::methodsRegister(kClassName, notebookMethods); }

void APPNotebook::reset() {
    // 0x1021CD70
    summaryZone_ = kNoZone;
    for (Entry& entry : entries_) entry.zone = kNoZone;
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
    for (Entry& entry : entries_) entry.element->elementCreate();
    if (Universe* universe = Universe::instance()) universe->saves().notebookRestore(this);  // 0x101BE2F0
    page_ = 0;
    side_ = 0;
    sideSent_ = 0;

    return true;
}

bool APPNotebook::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10219560
    for (size_t list = 0; list < kVarious; list++)
        for (size_t i = 0; i < lists_[list].size(); i++) {
            Page& page = lists_[list][i];
            if (page.pageId != pageId || page.pageKey != pageKey) continue;  // 0x102FE290
            page.acquired = true;
            if (Universe* universe = Universe::instance()) universe->saves().notebookCapture(this);  // 0x101BFC80
            Hud* hud = gameHud();
            if (!hud || !hud->drcPart()) return true;
            std::string text = menuBankText(kPageNoticeTexts[list]);
            if (list == kDee) {
                // "%ls %d" into 0x20 characters, 0x1F at most
                char number[16];
                std::snprintf(number, sizeof number, " %zu", i + 1);
                text = firstCharacters(text + number, kDeeNoticeCharacters);
            }

            hud->lootAdd(text, kLootKindPageNotice, -1, 1);  // 0x1012D4C0
            return true;
        }
    return false;
}

void APPNotebook::pageOfItem(i32 type, i32* pageId, u32* pageKey) {
    // 0x1021A0E0
    *pageKey = kPageEnum;  // (written before the switch)
    *pageId = 0;
    if (kQueenLetterFirstType <= type && type <= kQueenLetterLastType)
        *pageId = type - kQueenLetterFirstType + kQueenLetterFirstPage;
    else if (kDeeLetterFirstType <= type && type <= kDeeLetterLastType)
        *pageId = type - kDeeLetterFirstType + kDeeLetterFirstPage;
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
    std::array<std::vector<std::pair<i32, u32>>, kLists> acquired;
    for (size_t list = 0; list < kLists; list++)
        for (const Page& page : lists_[list])
            if (page.acquired) acquired[list].push_back({page.pageId, page.pageKey});

    return acquired;
}

void APPNotebook::restore(const std::array<std::vector<std::pair<i32, u32>>, kLists>& saved) {
    // 0x1021A420 -> 0x1021A3B0: each saved page, the pages of its list with that id acquired
    for (size_t list = 0; list < kLists; list++)
        for (const auto& savedPage : saved[list])
            for (Page& page : lists_[list])
                if (page.pageId == savedPage.first && page.pageKey == savedPage.second) page.acquired = true;
}

const APPNotebook::Page* APPNotebook::pageAt(i32 index) const {
    return index >= 0 && size_t(index) < pages_.size() ? pages_[size_t(index)] : nullptr;
}

i32 APPNotebook::summaryNext(i32 fallback) const {
    // 0x1021A1F0
    for (i32 i = summarySelection_ + 1; i < i32(kLists); i++)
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
    for (const std::string& arg : args) argv.push_back(arg.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string integerText(i32 value) {
    char text[16];
    std::snprintf(text, sizeof text, "%d", value);
    return text;
}

std::string twoDecimals(f32 value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", f64(value));
    return text;
}

// A UTF-8 text's UTF-16 code units, the wide strings' (a code point past 0xFFFF two)
size_t wideUnits(const std::string& text, size_t from, size_t* to, size_t units) {
    size_t at = from, taken = 0;
    while (at < text.size() && taken < units) {
        const u8 lead = u8(text[at]);
        const size_t length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        const size_t width = length == 4 ? 2 : 1;

        if (taken + width > units) break;
        taken += width;
        at += length;
    }

    *to = at;
    return taken;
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
        wideUnits(text, at, &to, kPopupChunkUnits);
        if (to == at) break;
        event("AddPopupTextContentEvent", {"1", text.substr(at, to - at)});
        at = to;
    }

    popupContent_->placeRead();  // 0x101258C0
}

void APPNotebook::scrollbarZone() {
    PlayerManager* controller = controller_;
    if (!controller) return;
    if (scrollbarZone_ != kNoZone) {
        controller->zoneRemove(scrollbarZone_);  // 0x10196BE0
        scrollbarZone_ = kNoZone;
    }

    scrollbar_->placeKnow();  // 0x101253C0
    const f32 left = (((scrollbar_->x() + kScrollbarCentreX) - kScrollbarHalfWidth) + kScreenOffsetX) / kWindowWidth;
    const f32 top = (((scrollbar_->y() + kScrollbarCentreY) - kScrollbarHalfHeight) + kScreenOffsetY) / kWindowHeight;
    const f32 right = (scrollbar_->x() + kScrollbarCentreX + kScrollbarHalfWidth + kScreenOffsetX) / kWindowWidth;
    const f32 bottom = (scrollbar_->y() + kScrollbarCentreY + kScrollbarHalfHeight + kScreenOffsetY) / kWindowHeight;

    scrollbarZone_ = controller->zoneAdd(left, top, right, bottom);  // 0x10196AF0
}

void APPNotebook::popupShow(bool shown) {
    // 0x10219DC0
    popupContent_->visibleSet(shown);  // (inline)
    popupContent_->placeKnow();
    popupContent_->positionSet(popupContent_->x(), kPopupContentTop);  // vt+4
    scrollbar_->framePlaySet(1, false);
    scrollFrame_ = 1;
    popupTime_ = 0;
    popup_ = true;  // (set whether shown or not: the callers clear it)
    scroll_ = 0;
    scrollbarZone();
    event("DisplayPopupNotebookEvent", {integerText(shown ? 1 : 0)});
}

void APPNotebook::entriesFrame() {
    for (Entry& entry : entries_)
        if (entry.firstPage != -1) entry.element->framePlaySet(kEntryFrameNormal, false);
    Entry& selected = entries_[size_t(summarySelection_)];
    if (selected.firstPage != -1) selected.element->framePlaySet(kEntryFrameSelected, false);
}

void APPNotebook::gotoPage(i32 page, f32 speed) {
    // 0x1021CB80
    gotoPage_ = page;
    event("gotoPageNotebookEvent", {integerText(page), twoDecimals(speed)});
    if (page != 0 && page != 1) return;
    summarySelection_ = 0;
    for (i32 i = 0; i < i32(kLists); i++)
        if (entries_[size_t(i)].firstPage != -1) {
            summarySelection_ = i;
            break;
        }

    entriesFrame();
}

void APPNotebook::summarySend() const {
    // 0x1021B2F0: the entries' titles in their sections' order
    std::string titles[kLists];
    const PlayerManager* playerManager = PlayerManager::instance();

    for (size_t i = 0; i < kLists; i++) {
        if (entries_[i].firstPage == -1) continue;
        StringStruct text;  // 0x1021CAD0: the menu bank's file 7
        text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
        text.txtRank = kMenuBankFile;
        text.txdRank = kSectionTitleTexts[i];
        text.subRank = 0;
        titles[i] = text.text();
    }

    event("setSummaryEntriesEvent", {titles[0], titles[1], titles[2], titles[3], titles[4], titles[5]});
}

void APPNotebook::pointerSend() const {
    // 0x1021B550: while the touch is held (+0x33A8's 0x10), its place on the GamePad's screen
    // (0x10196D20) over the book's frame, on 684 × 384 (0x101CF1A0 / 0x101CF200 with 0), from its centre
    f32 x = 0, y = 0;
    if (controller_ && (controller_->touchFlags() & kTouchHeld)) {
        const Gear::Vec3 touch = controller_->touchScreen();
        x = (touch.x - kBookFrameOriginX) / kBookFrameScaleX;
        y = (touch.y - kBookFrameOriginY) / kBookFrameScaleY;
    }

    event("UpdateNotebookEvent",
          {twoDecimals(x * kBookWidth - kBookCentreX), twoDecimals(y * kBookHeight - kBookCentreY)});
}

void APPNotebook::activeSet(bool on) {
    // 0x1021A5C0
    DRCApplication::activeSet(on);  // 0x101CF350
    PlayerManager* controller = controller_;
    HudElement* drcHealth = hudDrc_ ? hudDrc_->element(kDrcHealthElement) : nullptr;  // the part's +0x14
    auto zoneFree = [&](u32& zone) {
        if (zone == kNoZone) return;
        if (controller) controller->zoneRemove(zone);  // 0x10196BE0
        zone = kNoZone;
    };

    if (!on) {
        for (Entry& entry : entries_)
            if (entry.firstPage != -1) entry.element->framePlaySet(kEntryFrameNormal, false);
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
    // "dee_<n>illu"), a blank page to make the count even; -1 without any
    static constexpr const char* kPageNameFormats[kLists] = {"dee_%d",      "news_%d",     "queen_%d",
                                                             "prophecy_%d", "survivor_%d", "various_%d"};
    for (size_t list = 0; list < kLists; list++) {
        entries_[list].firstPage = pageCount_;
        i32 acquiredCount = 0;
        for (size_t i = 0; i < lists_[list].size(); i++) {
            const Page& page = lists_[list][i];
            if (!page.acquired) continue;
            char name[64];
            if (list == kDee) {
                PlayerManager* playerManager = PlayerManager::instance();
                const Player* gamePlayer = playerManager ? playerManager->player(0) : nullptr;  // 0x102DBCF0(0)
                const i32 level = gamePlayer ? gamePlayer->drcLevel : 0;                        // 0x1019A070

                std::snprintf(name, sizeof name, level < kDeeSecondVersionLevel ? "dee_%zu" : "dee_%zub", i);
                pageAdd(name, &page);
                std::snprintf(name, sizeof name, "dee_%zuillu", i);
                pageAdd(name, nullptr);
            } else {
                std::snprintf(name, sizeof name, kPageNameFormats[list], i32(i));
                pageAdd(name, &page);
            }

            acquiredCount++;
        }

        if (pageCount_ & 1) pageAdd("", nullptr);
        if (acquiredCount == 0) entries_[list].firstPage = -1;
    }

    pageAdd("", nullptr);
    pageAdd("end", nullptr);
    event("resetNotebookEvent", {});
    summarySelection_ = 0;
    for (i32 i = 0; i < i32(kLists); i++)
        if (entries_[size_t(i)].firstPage != -1) {
            summarySelection_ = i;
            break;
        }

    if (controller) {
        zoneFree(summaryZone_);
        summaryZone_ =
            controller->zoneAdd(kSummaryTabLeft / kWindowWidth, kSummaryTabTop / kWindowHeight,
                                kSummaryTabRight / kWindowWidth, kSummaryTabBottom / kWindowHeight);  // 0x10196AF0
        zoneFree(leftZone_);
        leftZone_ = controller->zoneAdd(kLeftPageLeft, kPageZoneTop, kPageSplit, kPageZoneBottom);
        zoneFree(rightZone_);
        rightZone_ = controller->zoneAdd(kPageSplit, kPageZoneTop, kRightPageRight, kPageZoneBottom);
    }

    scrollbar_->framePlaySet(1, false);
    scrollFrame_ = 1;
    scrollbarZone();
    for (Entry& entry : entries_) entry.zone = kNoZone;  // (not freed)

    // The menus' stick as the update reads it (action 0x110's vector in set 1)
    lastStick_ = {};
    if (controller) controller->menuStick(&lastStick_);
    entriesFrame();
    pageCount_ -= 3;  // (the start, the first blank and the end)
}

void APPNotebook::iconsUpdate() {
    // 0x1021B3D0: the key guide while on
    if (!on_) return;
    i32 firstIcon = 0, secondIcon = 0, thirdIcon = 0;

    if (page_ != 0) {
        if (1 < page_) {
            if (!popup_ && !scrollDrag_) {
                const i32 index = (page_ - 1) + side_;
                secondIcon = u32(page_) < u32(pageCount_ - 2) ? kGuideTurnBothWays : kGuideTurnBackOnly;
                firstIcon = kGuideBackToSummary;
                if (pageAt(index)) thirdIcon = kGuideOpenPage;
            } else {
                thirdIcon = kGuideClosePopup;
                const i32 frame = scrollbar_->frame();
                firstIcon = frame == 1                     ? kGuideScrollTop
                            : frame != kScrollbarLastFrame ? kGuideScrollMiddle
                                                           : kGuideScrollBottom;
            }
        }
    } else {
        const i32 selection = summarySelection_;
        const i32 next = summaryNext(selection);          // 0x1021A1F0
        const i32 previous = summaryPrevious(selection);  // 0x1021A230

        if (next == selection)
            firstIcon = previous != selection ? kGuideSummaryUp : 0;
        else if (previous == selection)
            firstIcon = kGuideSummaryDown;
        else
            firstIcon = kGuideSummaryBoth;
        if (entries_[size_t(selection)].firstPage != -1) thirdIcon = kGuideOpenSection;
        secondIcon = 2u < u32(pageCount_) ? kGuideFirstSpread : 0;
    }

    iconSet(0, firstIcon);
    iconSet(1, secondIcon);
    iconSet(2, thirdIcon);
    iconSet(kGuideSlotShared, kGuideShared);
    iconSet(kGuideSlotGroupOneFirst, kGuideGroupOneFirst);
    iconSet(kGuideSlotGroupOneSecond, kGuideGroupOneSecond);
    iconsShow(true);  // 0x101CF510
}

// rabbids::APPNotebook's update (0x1021B700): the summary's entries, the pages turned by the stick, the
// keys and the touch (on PC the mouse), a page's popup opened and closed, its text scrolled by the
// right stick, W / S and the scrollbar, and FIRe's page followed. docs/gameplay/notebook.md.
namespace {

// 0x102F33F0 on the FIRe manager (DAT_10397118): what the movie's fscommand2 left
i32 command(const char* name) {
    FireManager* fireManager = FireManager::instance();
    return fireManager ? fireManager->commandGet(name) : 0;
}

// The popup's close and the summary's confirm: action 0x103 (the keyboard's E) through the menus' set
// (0x10007220(0x103, 0)) or the keyboard's slots 0x65 and 0x63 just pressed (0x100015C0)
bool confirmPressed(const PlayerManager* controller) {
    return (controller && controller->menuPressed(kConfirmAction)) || slotKeyJustPressed(kConfirmSlotFirst, false) ||
           slotKeyJustPressed(kConfirmSlotSecond, false);
}

// The scroll's place, 0..161
f32 clampScroll(f32 scroll) { return scroll < 0.0f ? 0.0f : kScrollMax < scroll ? kScrollMax : scroll; }

}  // namespace

// The function stays whole: cut into steps (even forced inline) the compiler changed the compare instructions of the
// original (a short-circuit null test of the entries loop became another branch). Its dead flags are left out: the
// original keeps one that the right page's popup sets and nothing reads, and a constant true one.
void APPNotebook::update(f32 dt) {
    // 0x1021B700
    iconsUpdate();  // vt+0x64
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    PlayerManager* controller = controller_;
    if (on_ || (manager_ && manager_->askedIs(type_))) {  // 0x102ABF60
        // The carousel's slide (0x102AAF80: 1): dps_notebook_application (the manager's +0x6B0) at 0
        if (fire && manager_)
            fire->movieElementSetPosXY(kPlayer, manager_->notebookElement(), 0.0f,
                                       (1.0f - 1.0f) * kCarouselSlideDistance);
        if (command("NotebookPage") == 0 && command("NotebookIsFlipping") == 0 && gotoPage_ == -1) {
            // On the summary: the entries of the sections with pages shown with their touch zones
            summary_->visibleSet(true);
            for (Entry& entry : entries_) {
                if (entry.firstPage == -1) {
                    entry.element->visibleSet(false);
                    continue;
                }

                entry.element->visibleSet(true);
                if (entry.zone != kNoZone || !controller) continue;
                entry.element->placeRead();  // 0x101258C0
                entry.element->placeKnow();  // 0x101253C0
                const f32 left = (entry.element->x() + kScreenOffsetX) / kWindowWidth;
                const f32 top = (entry.element->y() + kScreenOffsetY) / kWindowHeight;
                const f32 right = (entry.element->width() + entry.element->x() + kScreenOffsetX) / kWindowWidth;
                const f32 bottom = (entry.element->height() + entry.element->y() + kScreenOffsetY) / kWindowHeight;

                entry.zone = controller->zoneAdd(left, top, right, bottom);  // 0x10196AF0
            }

            summarySend();  // 0x1021B2F0
        } else {
            summary_->visibleSet(false);
            for (Entry& entry : entries_) {
                entry.element->visibleSet(false);
                if (entry.zone != kNoZone) {
                    if (controller) controller->zoneRemove(entry.zone);  // 0x10196BE0
                    entry.zone = kNoZone;
                }
            }
        }

        // Action 0x110's vector in the menus' set (the left stick, W / S / D / A over it)
        Gear::Vec3 stick{};
        if (controller) controller->menuStick(&stick);
        const u32 touch = controller ? controller->touchFlags() : 0;  // +0x33A8
        i32 target = page_;

        if (gotoPage_ == -1) {
            f32 speed = m_flipSpeed;
            if (!(touch & kTouchReleased)) {
                if (!(touch & kTouchHeld)) {
                    if (!popup_ && !scrollDrag_) {
                        if (!confirmPressed(controller)) {
                            if (stick.x <= -kStickThreshold) {
                                // Left: the left page, else the spread before
                                if (-kStickThreshold < lastStick_.x) {
                                    if (side_ == 0) {
                                        side_ = 1;
                                        target -= 2;
                                    } else if (page_ != 0 && page_ != 1) {
                                        side_ = 0;
                                    }
                                }
                            } else if (stick.x < kStickThreshold) {
                                if (page_ == 0 || page_ == 1) {
                                    // On the summary: up and down through the sections with pages
                                    const i32 before = summarySelection_;
                                    side_ = 1;
                                    if (-kStickThreshold < stick.y) {
                                        if (kStickThreshold <= stick.y && lastStick_.y < kStickThreshold && before != 0)
                                            summarySelection_ = summaryPrevious(before);  // 0x1021A230
                                    } else if (-kStickThreshold < lastStick_.y && before < i32(kLists) - 1) {
                                        summarySelection_ = summaryNext(before);  // 0x1021A1F0
                                    }

                                    if (before != summarySelection_) {
                                        entries_[size_t(before)].element->framePlaySet(kEntryFrameNormal, false);
                                        entries_[size_t(summarySelection_)].element->framePlaySet(kEntryFrameSelected,
                                                                                                  false);
                                    }
                                }
                            } else if (lastStick_.x < kStickThreshold && u32(page_ + side_) < u32(pageCount_)) {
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
                        } else if (confirmPressed(controller)) {
                            // (asked again) Confirmed on a spread: the selected page's popup
                            const i32 index = page_ - 1;
                            if (index < i32(pages_.size()) && pageAt(index)) {
                                if (const Page* page = pageAt(index + side_)) {
                                    popupText(page->contentId);  // 0x10219C30
                                    popupShow(true);             // 0x10219DC0
                                }
                            }
                        }
                    } else {
                        // The popup's close: action 0x103's binding held and changed, or the slots
                        // 0x65 / 0x63
                        const bool close = (controller && controller->bindingHeld(kConfirmAction) &&
                                            controller->bindingChanged(kConfirmAction)) ||
                                           slotKeyJustPressed(kConfirmSlotFirst, false) ||
                                           slotKeyJustPressed(kConfirmSlotSecond, false);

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
                        const f32 slide = controller->touchLast().x - controller->touchStart().x;  // +0x3380 - +0x3374
                        if (std::fabs(slide) <= m_distanceToSlide) {
                            // A tap: a summary entry's, or a page's popup
                            if (page_ == 0 || page_ == 1) {
                                for (Entry& entry : entries_)
                                    if (entry.zone < kNoZone && controller->zoneReleased(entry.zone)) {  // 0x101D3560
                                        speed = m_gotoPageSpeed;
                                        target = entry.firstPage;
                                        side_ = 0;
                                    }
                            } else {
                                if (leftZone_ < kNoZone && controller->zoneReleased(leftZone_) &&
                                    page_ - 1 < i32(pages_.size()))
                                    if (const Page* page = pageAt(page_ - 1)) {
                                        popupText(page->contentId);
                                        popupShow(true);
                                    }
                                if (rightZone_ < kNoZone && controller->zoneReleased(rightZone_) &&
                                    page_ < i32(pages_.size()))
                                    if (const Page* page = pageAt(page_)) {
                                        popupText(page->contentId);
                                        popupShow(true);
                                    }
                            }

                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        } else if (0.0f < slide && flipLeft_) {
                            // A slide to the right, begun on the left page: the spread before
                            side_ = 1;
                            target -= 2;
                            flipLeft_ = flipRight_ = false;
                            popupTime_ = 0;
                        } else if (slide < 0.0f && flipRight_) {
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
                        scroll_ = f32(f64(u32(scrollFrame_ - 1)) * kFrameToScroll);
                    }

                    // A short touch closes the popup
                    if (popupTime_ < m_popupTimeToClick) {
                        popupShow(false);
                        popup_ = false;
                    }

                    popupTime_ = 0;
                }
            }

            if (target != page_) {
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
            if (!(touch & kTouchPressed)) {
                // Action 0x101's binding held and changed (the keyboard's R): back to the summary
                if (controller && controller->bindingHeld(kBackAction) && controller->bindingChanged(kBackAction) &&
                    !popup_)
                    if (page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
            } else if (!popup_) {
                // A press: on the left page (past the first spread), the right one (before the last
                // page), or the summary's tab
                if (leftZone_ < kNoZone && controller->zonePressed(leftZone_) && 1 < page_) {  // 0x101CEFE0
                    flipLeft_ = true;
                    flipRight_ = false;
                }

                if (rightZone_ < kNoZone && controller->zonePressed(rightZone_) && page_ < i32(pages_.size())) {
                    flipLeft_ = false;
                    flipRight_ = true;
                }

                if (summaryZone_ < kNoZone && controller->zonePressed(summaryZone_))
                    if (page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
            } else if (scrollbarZone_ < kNoZone && controller->zonePressed(scrollbarZone_)) {
                scrollDrag_ = true;
            }
        }

        if (touch & kTouchHeld) popupTime_ = popupTime_ + dt;
        bool scrolled = false;
        if (!scrollDrag_) {
            // Action 0x107's vector (the right stick), up unless the options invert it (the byte
            // U+0x10D0 is isInvertedYaxis: the controller page's item 1, 0x101A8CD0), 200 a second
            Gear::Vec3 rightStick{};
            if (controller) controller->menuStickRight(&rightStick);
            if (kStickThreshold < std::fabs(rightStick.y)) {
                if (!(controller && controller->options.invertY)) rightStick.y = -rightStick.y;
                scroll_ = clampScroll(rightStick.y * dt * kScrollSpeed + scroll_);
                scrolled = true;
            }

            // W (0x202) up and S (0x203) down
            if (controller && controller->bindingHeld(kScrollUpAction)) {
                scroll_ = clampScroll(scroll_ - dt * kScrollSpeed);
                scrolled = true;
            }

            if (controller && controller->bindingHeld(kScrollDownAction)) {
                scroll_ = clampScroll(dt * kScrollSpeed + scroll_);
                scrolled = true;
            }
        }

        if (scrollDrag_ || scrolled) {
            // The scroll with the drag's move (on 720 lines, 0x101CF200(…, 2)), the scrollbar's frame
            // (1..100) and zone, and the text's place
            f32 dragY = 0;
            if (scrollDrag_) dragY = controller->touchPosition().y - controller->touchStart().y;
            const f32 position = clampScroll(dragY * kWindowHeight + scroll_);
            const f32 framePosition = position * kScrollToFrame;
            f32 whole = f32(i32(framePosition));

            if (whole != framePosition && 0.0f <= framePosition) whole = whole + 1.0f;
            const i32 frame = i32(whole) + 1;  // (FISTP, truncated)
            if (frame != scrollFrame_) {
                scrollbar_->placeKnow();
                const f32 left =
                    (((scrollbar_->x() + kScrollbarCentreX) - kScrollbarHalfWidth) + kScreenOffsetX) / kWindowWidth;
                const f32 top = (f32(f64(u32(i32(whole))) * kFrameToScroll) +
                                 ((scrollbar_->y() + kScrollbarCentreY) - kScrollbarHalfHeight) + kScreenOffsetY) /
                                kWindowHeight;
                const f32 right =
                    (scrollbar_->x() + kScrollbarCentreX + kScrollbarHalfWidth + kScreenOffsetX) / kWindowWidth;
                const f32 bottom = kScrollbarHandleHeight / kWindowHeight + top;

                if (controller) controller->zoneMove(scrollbarZone_, left, top, right, bottom);  // 0x10197DE0
                scrollbar_->framePlaySet(frame, false);
                scrollFrame_ = frame;
                popupContent_->placeKnow();
                popupContent_->positionSet(popupContent_->x(),
                                           (kPopupWindowHeight - contentHeight_) * position * kScrollToContentFraction +
                                               kPopupContentTop);
            }
        }

        if (popup_) {
            if (!scrollDrag_ && !scrolled) popupContent_->placeRead();
            popupContent_->placeKnow();
            contentHeight_ = (popupContent_->height() + popupContent_->y()) - popupContent_->y();
            scrollbar_->visibleSet(kPopupWindowHeight < contentHeight_);
        }
    }

    if (command("NotebookPage") == 0)
        for (Entry& entry : entries_) entry.element->update(dt);  // vt+0x10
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
        if (manager_) manager_->soundPlay(kPageTurnSound);  // 0x102ABF90
    }

    summary_->update(dt);
    scrollbar_->update(dt);
    popupContent_->update(dt);
}

}  // namespace Rabbids
