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

// The GamePad's game manual (rabbids::APPGameManual, DRC manager application 32, "MY SURVIVORS GUIDE"): the rules
// and the controls as the pages of a book on FIRe's player 1. This file holds the class's data side (the five lists
// of pages, a page acquired, the profile's part), its screen (the book made at the on, the summary, the page asked,
// the key guide) and its per-frame update (vt+0x1C, 0x102351A0) with the input (0x10235940: the stick and the touch
// open a section and turn the pages).
// Was: app_game_manual.cpp, app_game_manual_screen.cpp, app_game_manual_update.cpp (the header was
// app_game_manual.h).
// Specified by docs/gameplay/game_manual.md.

namespace Rabbids {

// rabbids::APPGameManual: its pages, their acquiring and the profile's part. docs/gameplay/game_manual.md.
namespace {

constexpr u32 kPlayer = 1;  // HUD_DRC_APPLICATION: FIRe's player 1

// The loot log's kind of the notice of an unknown page (0x10234180's call of 0x1012D4C0)
constexpr i32 kLootKindPageNotice = 7;

// The book's sections after the controls' list (the first list isn't the book's): the survival rules, the Prepper
// pad, the backpack and the Safe House
constexpr u32 kSections = 4;

// A page of the movie is the template, the title and up to ten paragraphs (0x10233FF0, 0x10234100)
constexpr size_t kPageArguments = 12;
constexpr size_t kTitleArgument = 1;
constexpr size_t kFirstParagraphArgument = 2;
constexpr size_t kParagraphs = 10;

// setSummaryEntriesEvent's arguments: the four sections' titles, then two empty (0x10234D90)
constexpr size_t kSummaryArguments = 6;

// The application object's text file 0's entries of the sections' titles, in the sections' order (0x10234D90)
// rows: the survival rules, the Prepper pad, the backpack, the Safe House
constexpr i32 kSectionTitleTexts[kSections] = {0x1B, 0x42, 0x4B, 0x6B};

// The page templates of the pages' movie frames (0x10234380): the page's m_Template
enum PageTemplate {
    kTemplateBase,
    kTemplateMappingLeft,
    kTemplateMappingRight,
    kTemplatePostit1,
    kTemplatePostit2,
    kTemplatePostit3,
};

// The touch's flags (the controller's +0x33A8)
constexpr u32 kTouchPressed = 8;
constexpr u32 kTouchHeld = 0x10;
constexpr u32 kTouchReleased = 0x20;

// Actions and keys of the menus' set that the screen reads (0x10235940)
constexpr u32 kBackAction = 0x101;       // the keyboard's R: back to the summary
constexpr u32 kConfirmAction = 0x103;    // the keyboard's E: confirm
constexpr i32 kConfirmSlotFirst = 0x65;  // the keyboard's slots that confirm as well (0x100015C0)
constexpr i32 kConfirmSlotSecond = 0x63;

// The stick's deadzone: past it the stick counts as pushed (0x10235940)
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

// The summary's tab zone (on the window's pixels) and the pages' zones (the window's fractions) (0x102346D0)
constexpr f32 kSummaryTabLeft = 307.0f;
constexpr f32 kSummaryTabTop = 213.0f;
constexpr f32 kSummaryTabRight = 349.0f;
constexpr f32 kSummaryTabBottom = 299.0f;
constexpr f32 kPageZoneTop = 0.229f;
constexpr f32 kPageZoneBottom = 0.966f;
constexpr f32 kLeftPageLeft = 0.072f;
constexpr f32 kPageSplit = 0.5f;  // the left page's right edge and the right page's left
constexpr f32 kRightPageRight = 0.927f;

// The touch's place on the GamePad's window and the screen's size (0x10234F10): the pixels from the centre
// (0x101CF1A0 / 0x101CF200 with 1)
constexpr f32 kScreenWidth = 854.0f;
constexpr f32 kScreenHeight = 480.0f;
constexpr f32 kScreenCentreX = 427.0f;
constexpr f32 kScreenCentreY = 240.0f;

// The key guide's actions of this screen (0x10235030): [I] each named by its use at the site; the glyphs are
// DRCApplication::iconGlyph's (docs/gameplay/inventory.md 9.4, The key guide)
constexpr i32 kGuideBackToSummary = 0x10;  // on the pages: R goes back to the summary
constexpr i32 kGuideTurnBothWays = 0xF;    // before the last spread: the pages turn on and back
constexpr i32 kGuideTurnBackOnly = 0xD;    // on the last spread
constexpr i32 kGuideSummaryUp = 0x11;      // on the summary: the previous section only
constexpr i32 kGuideSummaryDown = 0x12;    // the next section only
constexpr i32 kGuideSummaryBoth = 0x13;    // both
constexpr i32 kGuideOpenSection = 0x19;    // the selected section has pages: E opens it
constexpr i32 kGuideFirstSpread = 0xE;     // the book has pages: [I] the turn to its first spread
constexpr i32 kGuideShared = 1;            // the slot every application shows (DRCApplication::iconsUpdate)
constexpr i32 kGuideGroupOneFirst = 0xB;   // the backpack's carousel keys (group 1), as the base's
constexpr i32 kGuideGroupOneSecond = 0xC;
constexpr i32 kGuideSlotShared = 3;  // the key guide's slots (DRCApplication::icons_)
constexpr i32 kGuideSlotGroupOneFirst = 5;
constexpr i32 kGuideSlotGroupOneSecond = 6;

i32 addNewGameManualPage(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_AddNewGameManualPage (0x10233AB0 -> 0x10234180): a SCR call's stock (class 0xA423B612)
    // gives the page's value in its first word, with the default key (0x102FE250's DAT_10397C98:
    // [I] 0, as the notebook's); a trigger its NewGameManualPageParam's _PageId (0x10233A30); 0
    // without either
    auto* app = dynamic_cast<APPGameManual*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(params); !stock.empty())
        return app->pageAcquire(i32(stockWord(stock, 0)), 0) ? 1 : 0;
    const reflx::View* values = methodParams(params);
    if (!values) return 0;
    const reflx::View pageId = values->structField("_PageId");

    return app->pageAcquire(pageId.i32Field("m_value").value_or(0), pageId.u32Field("m_enumKey").value_or(0)) ? 1 : 0;
}

reflx::Method gameManualMethods[] = {
    {"Exec_AddNewGameManualPage", 0, 0, &addNewGameManualPage},
};

constexpr const char* kListNames[APPGameManual::kLists] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                           "m_backpackList", "m_safehouseList"};

}  // namespace

APPGameManual::APPGameManual(const reflx::View& values) : DRCApplication(values) {
    // 0x10233AE0: the lists empty, the entries {-1, 0x80}, the zones none (0x80), the page asked
    // none, the elements on player 1; the reflected fields (0x10235EA0)
    for (size_t list = 0; list < kLists; list++)
        for (size_t i = 0, count = values.arraySize(kListNames[list]); i < count; i++) {
            const reflx::View element = values.element(kListNames[list], i);
            const reflx::View pageId = element.structField("m_PageId");
            Page page;

            page.pageId = pageId.i32Field("m_value").value_or(0);
            page.pageKey = pageId.u32Field("m_enumKey").value_or(0);
            page.titleId = element.i32Field("m_TitleId").value_or(0);
            for (size_t paragraph = 0, paragraphs = element.arraySize("m_ContentIdList"); paragraph < paragraphs;
                 paragraph++)
                // (packed u32s)
                page.contentIds.push_back(i32(element.keyElement("m_ContentIdList", paragraph).value_or(0)));
            page.templateId = element.i32Field("m_Template").value_or(0);
            page.acquired = element.boolField("m_Pageacquired").value_or(false);
            lists_[list].push_back(std::move(page));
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

void APPGameManual::methodsRegister() { Rabbids::methodsRegister(kClassName, gameManualMethods); }

void APPGameManual::reset() {
    // 0x10235E00
    summaryZone_ = kNoZone;
    for (Entry& entry : entries_) entry.zone = kNoZone;
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
}

bool APPGameManual::ready() {
    // 0x102343F0 (its 0x102DB5C0, the players list's first active player's actor, is read into a
    // local nothing uses)
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;            // (its +0xDB0)
    Hud* hud = gameHud();                                       // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)
    if (!manager_) return false;
    summary_->elementCreate();  // vt+0x14
    for (Entry& entry : entries_) entry.element->elementCreate();
    if (Universe* universe = Universe::instance()) universe->saves().gameManualRestore(this);  // 0x101BE080
    page_ = 0;

    return true;
}

bool APPGameManual::pageAcquire(i32 pageId, u32 pageKey) {
    // 0x10234180
    for (auto& list : lists_)
        for (Page& page : list) {
            if (page.pageId != pageId || page.pageKey != pageKey) continue;  // 0x102FE290
            page.acquired = true;
            if (Universe* universe = Universe::instance()) universe->saves().gameManualCapture(this);  // 0x101BFB40
            return true;
        }

    // Not found: the notice (the game HUD's GamePad part, +0xD8)
    Hud* hud = gameHud();
    if (hud && hud->drcPart()) hud->lootAdd("New Entry in you Game Manual", kLootKindPageNotice, -1, 1);  // 0x1012D4C0
    return false;
}

APPGameManual::Saved APPGameManual::capture() const {
    // 0x102345B0 -> 0x10234620: each list's acquired pages (the byte 1), its saved list emptied first
    Saved acquired;
    for (size_t list = 0; list < kLists; list++)
        for (const Page& page : lists_[list])
            if (page.acquired) acquired[list].push_back({page.pageId, page.pageKey});

    return acquired;
}

void APPGameManual::restore(const Saved& saved) {
    // 0x102344D0 -> 0x10234540: each saved page, the pages of its list with that id acquired
    for (size_t list = 0; list < kLists; list++)
        for (const auto& savedPage : saved[list])
            for (Page& page : lists_[list])
                if (page.pageId == savedPage.first && page.pageKey == savedPage.second) page.acquired = true;
}

// rabbids::APPGameManual's screen on FIRe's player 1 (HUD_DRC_APPLICATION, the notebook's movie): the
// book made at the on, its pages, the summary, the page asked and the key guide.
// docs/gameplay/game_manual.md.
namespace {

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string twoDecimals(f32 value) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", f64(value));
    return text;
}

// 0x10234380: a page's template, its frame of the movie
const char* templateName(i32 id) {
    switch (id) {
        case kTemplateBase:
            return "guidpage_base";
        case kTemplateMappingLeft:
            return "guidpage_mappingleft";
        case kTemplateMappingRight:
            return "guidpage_mappingright";
        case kTemplatePostit1:
            return "guidpage_postit_1";
        case kTemplatePostit2:
            return "guidpage_postit_2";
        case kTemplatePostit3:
            return "guidpage_postit_3";
        default:
            return "";
    }
}

}  // namespace

void APPGameManual::pageAdd(const std::string& name) {
    // 0x10234100
    pageCount_++;
    std::vector<std::string> args(kPageArguments);
    args[0] = name;
    event("addGuidebookPagesEvent", args);
}

void APPGameManual::pageAdd(const Page& page) {
    // 0x10233FF0: the application object's (+0x1C) text file 0, sub-entry 0 (0x10010D10)
    pageCount_++;
    std::vector<std::string> args(kPageArguments);
    args[0] = templateName(page.templateId);
    args[kTitleArgument] = StringStruct::textOf(object, 0, page.titleId, 0);
    for (size_t i = 0; i < kParagraphs; i++)
        if (i < page.contentIds.size())
            args[kFirstParagraphArgument + i] = StringStruct::textOf(object, 0, page.contentIds[i], 0);
    event("addGuidebookPagesEvent", args);
}

void APPGameManual::sectionAdd(i32 section, const std::vector<Page>& list) {
    // 0x10235120
    Entry& entry = entries_[size_t(section)];
    entry.firstPage = pageCount_;
    bool any = false;
    for (const Page& page : list)
        if (page.acquired) {
            pageAdd(page);
            any = true;
        }
    if (pageCount_ & 1) pageAdd("guidpage_base");
    if (!any) entry.firstPage = -1;
}

void APPGameManual::gotoPage(i32 page, f32 speed) {
    // 0x10235570
    gotoPage_ = page;
    char pageText[16];
    std::snprintf(pageText, sizeof pageText, "%d", page);
    event("gotoPageNotebookEvent", {pageText, twoDecimals(speed)});
    if (page != 0 && page != 1) return;
    summarySelection_ = 0;
    for (size_t i = 0; i < entries_.size(); i++)
        if (entries_[i].firstPage != -1)
            entries_[i].element->framePlaySet(i == 0 ? kEntryFrameSelected : kEntryFrameNormal, false);  // 0x10096440
}

void APPGameManual::summarySend() const {
    // 0x10234D90: the sections' titles, the application object's text file 0
    std::vector<std::string> titles(kSummaryArguments);
    for (size_t i = 0; i < kSections; i++)
        if (entries_[i].firstPage != -1) titles[i] = StringStruct::textOf(object, 0, kSectionTitleTexts[i], 0);
    event("setSummaryEntriesEvent", titles);
}

void APPGameManual::pointerSend() const {
    // 0x10234F10: while the touch is held (+0x33A8's 0x10), its window-normalised position (+0x2C68)
    // on 854 × 480 (0x101CF1A0 / 0x101CF200 with 1), from the centre
    f32 x = 0, y = 0;
    if (controller_ && (controller_->touchFlags() & kTouchHeld)) {
        const Gear::Vec3 touch = controller_->touchPosition();
        x = touch.x;
        y = touch.y;
    }

    event("UpdateNotebookEvent",
          {twoDecimals(x * kScreenWidth - kScreenCentreX), twoDecimals(y * kScreenHeight - kScreenCentreY)});
}

void APPGameManual::activeSet(bool on) {
    // 0x102346D0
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
        for (Entry& entry : entries_) zoneFree(entry.zone);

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
    if (controller) {
        zoneFree(leftZone_);
        leftZone_ = controller->zoneAdd(kLeftPageLeft, kPageZoneTop, kPageSplit, kPageZoneBottom);  // 0x10196AF0
        zoneFree(rightZone_);
        rightZone_ = controller->zoneAdd(kPageSplit, kPageZoneTop, kRightPageRight, kPageZoneBottom);
        zoneFree(summaryZone_);

        // 0x101CF2A0 / 0x101CF2E0 (…, 2)
        summaryZone_ = controller->zoneAdd(kSummaryTabLeft / kWindowWidth, kSummaryTabTop / kWindowHeight,
                                           kSummaryTabRight / kWindowWidth, kSummaryTabBottom / kWindowHeight);
    }

    // The menus' stick as the input reads it (action 0x110's vector in set 1)
    lastStick_ = {};
    if (controller) controller->menuStick(&lastStick_);
    for (size_t i = 0; i < entries_.size(); i++)
        if (entries_[i].firstPage != -1)
            entries_[i].element->framePlaySet(i == 0 ? kEntryFrameSelected : kEntryFrameNormal,
                                              false);  // (inline 0x10096440)
    pageCount_ -= 3;  // (the start, the first blank and the end)
}

void APPGameManual::iconsUpdate() {
    // 0x10235030: the key guide while on
    if (!on_) return;
    i32 firstIcon = 0, secondIcon = 0, thirdIcon = 0;
    if (page_ == 0) {
        const i32 selection = summarySelection_;
        const bool next = u32(selection) < kSections && entries_[size_t(selection) + 1].firstPage != -1;
        if (selection == 0)
            firstIcon = next ? kGuideSummaryDown : 0;
        else
            firstIcon = next ? kGuideSummaryBoth : kGuideSummaryUp;
        secondIcon = 2u < u32(pageCount_) ? kGuideFirstSpread : 0;
        if (entries_[size_t(selection)].firstPage != -1) thirdIcon = kGuideOpenSection;
    } else if (1 < page_) {
        firstIcon = kGuideBackToSummary;
        secondIcon = u32(page_) < u32(pageCount_ - 2) ? kGuideTurnBothWays : kGuideTurnBackOnly;
    }

    iconSet(0, firstIcon);
    iconSet(1, secondIcon);
    iconSet(2, thirdIcon);
    iconSet(kGuideSlotShared, kGuideShared);
    iconSet(kGuideSlotGroupOneFirst, kGuideGroupOneFirst);
    iconSet(kGuideSlotGroupOneSecond, kGuideGroupOneSecond);
    iconsShow(true);  // 0x101CF510
}

// rabbids::APPGameManual's update (0x102351A0) and input (0x10235940): the summary's entries, the
// pages turned by the stick and the touch (on PC the mouse), a section opened, back to the summary,
// and FIRe's page followed. docs/gameplay/game_manual.md.
namespace {

// 0x102F33F0 on the FIRe manager (DAT_10397118): what the movie's fscommand2 left
i32 command(const char* name) {
    FireManager* fireManager = FireManager::instance();
    return fireManager ? fireManager->commandGet(name) : 0;
}

// The summary's confirm: action 0x103 (the keyboard's E) through the menus' set (0x10007220(0x103,
// 0)) or the keyboard's slots 0x65 and 0x63 just pressed (0x100015C0)
bool confirmPressed(const PlayerManager* controller) {
    return (controller && controller->menuPressed(kConfirmAction)) || slotKeyJustPressed(kConfirmSlotFirst, false) ||
           slotKeyJustPressed(kConfirmSlotSecond, false);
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
                const f32 left = (entry.element->x() + kScreenOffsetX) / kWindowWidth;  // 0x101CF2A0(…, 2)
                const f32 top = (entry.element->y() + kScreenOffsetY) / kWindowHeight;  // 0x101CF2E0(…, 2)
                const f32 right = (entry.element->width() + entry.element->x() + kScreenOffsetX) / kWindowWidth;
                const f32 bottom = (entry.element->height() + entry.element->y() + kScreenOffsetY) / kWindowHeight;

                entry.zone = controller->zoneAdd(left, top, right, bottom);  // 0x10196AF0
            }

            summarySend();  // 0x10234D90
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

        input();  // 0x10235940
    }

    if (command("NotebookPage") == 0)
        for (Entry& entry : entries_) entry.element->update(dt);  // vt+0x10
    const i32 page = command("NotebookPage");
    if (page != page_) {
        page_ = page;
        if (page == gotoPage_) gotoPage_ = -1;
        if (manager_) manager_->soundPlay(kPageTurnSound);  // 0x102ABF90
    }

    summary_->update(dt);
}

void APPGameManual::input() {
    // 0x10235940
    PlayerManager* controller = controller_;

    // Action 0x110's vector in the menus' set (the left stick, W / S / D / A over it)
    Gear::Vec3 stick{};
    if (controller) controller->menuStick(&stick);
    i32 target = page_;

    if (gotoPage_ == -1 && controller) {
        f32 speed = m_flipSpeed;
        const u32 touch = controller->touchFlags();  // +0x33A8
        if (!(touch & kTouchReleased)) {
            if (!(touch & kTouchHeld)) {
                if (stick.x <= -kStickThreshold) {
                    // Left: the spread before
                    if (-kStickThreshold < lastStick_.x) target -= 2;
                } else if (kStickThreshold <= stick.x) {
                    // Right: the next spread
                    if (lastStick_.x < kStickThreshold) target += 2;
                } else if (page_ == 0 || page_ == 1) {
                    if (!confirmPressed(controller)) {
                        // On the summary: up to the previous section, down to the next one with pages
                        const i32 before = summarySelection_;
                        if (-kStickThreshold < stick.y) {
                            if (kStickThreshold <= stick.y && lastStick_.y < kStickThreshold && before != 0)
                                summarySelection_ = before - 1;
                        } else if (-kStickThreshold < lastStick_.y && u32(before) < kSections &&
                                   entries_[size_t(before) + 1].firstPage != -1) {
                            summarySelection_ = before + 1;
                        }

                        if (before != summarySelection_) {
                            entries_[size_t(before)].element->framePlaySet(kEntryFrameNormal, false);  // 0x10096440
                            entries_[size_t(summarySelection_)].element->framePlaySet(kEntryFrameSelected, false);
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
            const f32 slide = controller->touchLast().x - controller->touchStart().x;  // +0x3380 - +0x3374

            if (std::fabs(slide) <= m_distanceToSlide) {
                // A tap on a summary entry: its section
                if (page_ == 0 || page_ == 1)
                    for (Entry& entry : entries_)
                        if (entry.zone < kNoZone && controller->zoneReleased(entry.zone)) {  // 0x101D3560
                            speed = m_gotoPageSpeed;
                            target = entry.firstPage;
                        }
            } else if (0.0f < slide && flipLeft_) {
                // A slide to the right, begun on the left page: the spread before
                target -= 2;
            } else if (slide < 0.0f && flipRight_) {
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
    if (gotoPage_ != -1 || !controller) return;
    bool back = false;
    if (!(controller->touchFlags() & kTouchPressed)) {
        // Action 0x101's binding held and changed (the keyboard's R)
        back = controller->bindingHeld(kBackAction) && controller->bindingChanged(kBackAction);
    } else {
        // A press: on the left page or the right one readies its slide; on the summary's tab, back
        if (leftZone_ < kNoZone && controller->zonePressed(leftZone_)) {  // 0x101CEFE0
            flipLeft_ = true;
            flipRight_ = false;
        }

        if (rightZone_ < kNoZone && controller->zonePressed(rightZone_)) {
            flipLeft_ = false;
            flipRight_ = true;
        }

        if (kNoZone <= summaryZone_) return;
        back = controller->zonePressed(summaryZone_);
    }

    if (back && page_ != 0 && page_ != 1) gotoPage(0, m_gotoPageSpeed);
}

}  // namespace Rabbids
