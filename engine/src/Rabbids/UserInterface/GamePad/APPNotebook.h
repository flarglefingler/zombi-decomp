#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::APPNotebook (hash 0xDE54F9BA, size 0x200, registration 0x1021CE10, constructor 0x10219060,
// vtable 0x10340B48; DRC_APPNotebook.obj, the DRC manager's application 25 (its +0x310), of group 1:
// one of the backpack's carousel): the GamePad's notebook, the collected documents as the pages of a
// book on FIRe's player 1 (HUD_DRC_APPLICATION: dps_notebook_application). Six lists of pages
// (rabbids::APPNotebook::PageNotebook {m_PageId, m_Pageacquired, m_contentID}): the letters of Dee
// (pages 1..7), the newspapers (14..20), the Queen's letters (21..26), the prophecy notes (27..31), the
// survivor's notes (32) and the various items (none). A page is acquired by a pickup's or a
// sequence's Exec_AddNewNotebookPage {_PageId} (0x1021A070) or, for a letter of Dee (0x260..0x266) and
// a piece of the Queen's letters (0x25A..0x25F), by the inventory's add (0x101F31E0 -> 0x1021A0E0):
// the loot log's notice and the profile's notebook written. Opened, the acquired pages are the book's
// (addNotebookPagesEvent), the summary lists the sections that have some, and a page's text (the
// application object's own text file 0, its m_contentID) shows in a scrolled popup.
// docs/gameplay/notebook.md.
namespace Rabbids {

class HudDrc;
class HudElement;

class APPNotebook final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPNotebook";
    static constexpr u32 kPageEnum = 0x6E001435;  // the pages' data::EnumRef key (0x1021A0E0)

    // rabbids::APPNotebook::PageNotebook (0x5A72E049, registration 0x1021D1C0, 0x10 bytes)
    struct Page {
        i32 pageId = 0;      // +0 m_PageId (a data::EnumRef's value)
        u32 pageKey = 0;     // +4 its m_enumKey
        bool acquired = false;  // +8 m_Pageacquired
        i32 contentId = 0;   // +0xC m_contentID: the application object's text file 0's entry
    };

    enum List { kDee, kNewspapers, kQueen, kProphecy, kSurvivor, kVarious, kLists };

    // 0x10219060 with the reflected lists and speeds (0x1021CE10)
    explicit APPNotebook(const reflx::View& values);
    ~APPNotebook() override;

    // Exec_AddNewNotebookPage (0x10219030 -> 0x1021A070 {_PageId})
    static void methodsRegister();

    // vt+0x10 (0x1021CD70): the seven touch zones' indices none (0x80, not freed), the base's reset,
    // not ready (+0x148)
    void reset() override;

    // vt+0x1C (0x1021B700, APPNotebook.cpp)
    void update(f32 dt) override;

    // vt+0x64 (0x1021B3D0): the key guide
    void iconsUpdate() override;

    // vt+0x70 (0x1021A5C0, APPNotebook.cpp): on, the book made; off, put away
    void activeSet(bool on) override;

    // vt+0x80 (0x1021A2D0): the base's (0x101CF0B0), the game player's actor with an inventory, the
    // HUD's GamePad part (+0x14C) and the DRC manager (+0x94): the summary's, the popup's and the six
    // entries' elements made (vt+0x14), the profile's notebook restored (0x101BE2F0), +0x1B4, +0x1F8
    // and +0x1FC 0
    bool ready() override;

    // vt+0x8C (0x101E3410): the shown phase at once (vt+0x98)
    void openingPhase(f32 dt) override { shownStart(dt); }

    // 0x10219560(page): the page of that id (value and key) acquired in the first five lists
    // (0x102FE290; the various items' list isn't searched), the profile's notebook written
    // (0x101BFC80) and, with the HUD's GamePad part, the loot log's line (0x1012D4C0(text, 7, −1, 1)):
    // a letter of Dee "<the menu bank's file 7 entry 0x1A> <its place + 1>", another the menu bank's
    // file 7 entry 0x1B (newspapers), 0x1C (the Queen's), 0x1D (prophecies) or 0x1E (survivors); true;
    // false for an unknown page
    bool pageAcquire(i32 pageId, u32 pageKey);

    // 0x1021A0E0: the page of a letter of Dee (0x260..0x266: 1..7) or of a piece of the Queen's
    // letters (0x25A..0x25F: 0x15..0x1A), key 0x6E001435; another type 0 (no page)
    static void pageOfItem(i32 type, i32* pageId, u32* pageKey);
    bool letterAcquired(i32 type) const;  // 0x1021A260: only the Dee list, matched by page enum

    // The profile's part (the save manager's +0xE04, rabbids_save::Notebook): each list's acquired
    // pages (0x1021A540 -> 0x1021A4A0) and their restore (0x1021A420 -> 0x1021A3B0: a saved page of
    // the same id acquired)
    std::array<std::vector<std::pair<i32, u32>>, kLists> capture() const;
    void restore(const std::array<std::vector<std::pair<i32, u32>>, kLists>& saved);

    const std::array<std::vector<Page>, kLists>& lists() const { return lists_; }  // tools
    i32 page() const { return page_; }                                              // tools
    bool popupShown() const { return popup_; }                                      // tools

private:
    // APPNotebook.cpp
    // 0x10219B50(name, page): a page of the book (addNotebookPagesEvent(name)); unless "start" or
    // "end" also the pages' list (+0x1A4); the page count (+0x1B0) + 1
    void pageAdd(const std::string& name, const Page* page);

    // 0x10219C30(content): the popup's text emptied (AddPopupTextContentEvent("0", "")), then the
    // application object's text file 0's entry `content` sent 254 characters at a time
    // (AddPopupTextContentEvent("1", …)), the content's place read
    void popupText(i32 content);

    // 0x10219DC0(shown): the popup's content shown or hidden, at y 205, the scrollbar at frame 1 (+0x1EC),
    // shown (+0x1BA), its time (+0x1F0) and scroll (+0x1F4) 0, the scrollbar's zone made again,
    // DisplayPopupNotebookEvent("0"/"1")
    void popupShow(bool shown);

    // 0x1021CB80(page, speed): the page to go to (+0x1BC), gotoPageNotebookEvent(page, speed "%.2f");
    // to the summary (0, 1): the selection the first section with pages and the entries' frames
    void gotoPage(i32 page, f32 speed);

    // 0x1021B2F0: setSummaryEntriesEvent with the sections' titles (the menu bank's file 7 entries 0x12,
    // 0x15, 0x16, 0x13, 0x14, 0x17), "" for one without pages
    void summarySend() const;

    // 0x1021B550: UpdateNotebookEvent with the touch's place on the page (while held), "%.2f"
    void pointerSend() const;

    // The six entries' frames: 1 for each section with pages, 2 the selected one (0x1021A5C0's and
    // 0x1021CB80's inline 0x10096440 calls)
    void entriesFrame();

    // 0x1021A1F0 / 0x1021A230: the next / the previous section with pages from the selection, else
    // `fallback`
    i32 summaryNext(i32 fallback) const;
    i32 summaryPrevious(i32 fallback) const;

    // The scrollbar's zone at its element's place (0x1021A5C0's and 0x10219DC0's): x ± 16, y ± 44.5
    // around (85, 99) from it, on the 1280 × 720 window
    void scrollbarZone();

    // A page of the pages' list (+0x1A4), null past its end
    const Page* pageAt(i32 index) const;

    // The touch's "no zone" index (the touch holds 0x80 zones; a made one is below: 0x1021CD70, 0x1021A5C0)
    static constexpr u32 kNoZone = 0x80;

    std::array<std::vector<Page>, kLists> lists_;  // +0xD8, +0xE8, +0xF8, +0x108, +0x118, +0x128
    f32 m_distanceToSlide = 0;                     // +0x138 m_distanceToSlide
    f32 m_popupTimeToClick = 0;                    // +0x13C m_popupTimeToClick
    f32 m_flipSpeed = 0;                           // +0x140 m_flipSpeed
    f32 m_gotoPageSpeed = 0;                       // +0x144 m_gotoPageSpeed
    bool ready_ = false;                           // +0x148
    HudDrc* hudDrc_ = nullptr;                     // +0x14C
    u32 summaryZone_ = kNoZone;                    // +0x150
    std::unique_ptr<HudElement> summary_;          // +0x154 dps_notebook_summary

    struct Entry {
        i32 firstPage = -1;                   // +0: its section's first page of the book, -1 none
        u32 zone = kNoZone;                   // +4
        std::unique_ptr<HudElement> element;  // +8 dps_notebook_entry_<n>
    };

    std::array<Entry, kLists> entries_;         // +0x158: one for each list
    std::vector<const Page*> pages_;            // +0x1A4: the book's pages (null for the blank ones)
    i32 pageCount_ = 0;                         // +0x1B0
    i32 page_ = 0;                              // +0x1B4: FIRe's NotebookPage
    bool flipLeft_ = false;                     // +0x1B8
    bool flipRight_ = false;                    // +0x1B9
    bool popup_ = false;                        // +0x1BA
    i32 gotoPage_ = -1;                         // +0x1BC
    Gear::Vec3 lastStick_{};                    // +0x1C0
    i32 summarySelection_ = 0;                  // +0x1CC
    u32 leftZone_ = kNoZone;                    // +0x1D0
    u32 rightZone_ = kNoZone;                   // +0x1D4
    std::unique_ptr<HudElement> scrollbar_;     // +0x1D8 dps_notebook_popup_scrollbar
    std::unique_ptr<HudElement> popupContent_;  // +0x1DC dps_notebook_popup_content
    u32 scrollbarZone_ = kNoZone;               // +0x1E0
    bool scrollDrag_ = false;                   // +0x1E4
    f32 contentHeight_ = 0;                     // +0x1E8
    i32 scrollFrame_ = 1;                       // +0x1EC
    f32 popupTime_ = 0;                         // +0x1F0
    f32 scroll_ = 0;                            // +0x1F4: 0..161
    i32 side_ = 0;                              // +0x1F8: the selected page, 0 left, 1 right
    i32 sideSent_ = 0;                          // +0x1FC
};

}  // namespace Rabbids
