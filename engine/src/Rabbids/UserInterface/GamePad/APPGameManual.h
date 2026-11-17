#pragma once

#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::APPGameManual (hash 0xE2D0F83A, size 0x1A8, registration 0x10235EA0, constructor
// 0x10233AE0, vtable 0x10342D48; DRC_APPGameManual.obj, the DRC manager's application 32, of group
// 1: one of the backpack's carousel, "MY SURVIVORS GUIDE"): the GamePad's game manual, the rules
// and the controls as the pages of a book on FIRe's player 1 (HUD_DRC_APPLICATION: the notebook's
// movie, dps_notebook_application, its pages "guidpage_*" through addGuidebookPagesEvent). Five
// lists of pages (rabbids::APPGameManual::PageGameManual {m_PageId, m_TitleId, m_ContentIdList,
// m_Template, m_Pageacquired}): the controls (none in the data), the survival rules, the Prepper
// pad, the backpack and the Safe House, every page acquired in the data. Opened, the four sections
// after the controls are the book's, each page its template, its title and up to ten paragraphs
// (the application object's own text file 0); the summary opens a section. docs/gameplay/game_manual.md.
namespace Rabbids {

class HudDrc;
class HudElement;

class APPGameManual final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPGameManual";

    // rabbids::APPGameManual::PageGameManual (0x91FA8A52, registration 0x102361E0, 0x24 bytes)
    struct Page {
        i32 pageId = 0;               // +0 m_PageId (a data::EnumRef's value)
        u32 pageKey = 0;              // +4 its m_enumKey
        i32 titleId = 0;              // +8 m_TitleId: the application object's text file 0's entry
        std::vector<i32> contentIds;  // +0xC m_ContentIdList: the paragraphs' entries
        i32 templateId = 0;           // +0x1C m_Template: the page's movie frame (0x10234380)
        bool acquired = false;        // +0x20 m_Pageacquired
    };

    enum List { kControl, kSurvivalRules, kPrepperPad, kBackpack, kSafehouse, kLists };
    using Saved = std::array<std::vector<std::pair<i32, u32>>, kLists>;

    // 0x10233AE0 with the reflected lists and speeds (0x10235EA0)
    explicit APPGameManual(const reflx::View& values);
    ~APPGameManual() override;

    // Exec_AddNewGameManualPage (0x10233AB0 -> 0x10234180 {_PageId})
    static void methodsRegister();

    // vt+0x10 (0x10235E00): the six touch zones' indices none (0x80, not freed), the base's reset,
    // not ready (+0x134)
    void reset() override;

    // vt+0x1C (0x102351A0, APPGameManual.cpp)
    void update(f32 dt) override;

    // vt+0x64 (0x10235030): the key guide
    void iconsUpdate() override;

    // vt+0x70 (0x102346D0, APPGameManual.cpp): on, the book made; off, put away
    void activeSet(bool on) override;

    // vt+0x80 (0x102343F0): the base's (0x101CF0B0), the game player's actor with an inventory, the
    // HUD's GamePad part (+0x138) and the DRC manager (+0x94): the summary's and the five entries'
    // elements made (vt+0x14), the profile's game manual restored (0x101BE080), the page (+0x184) 0
    bool ready() override;

    // vt+0x8C (0x101E3410): the shown phase at once (vt+0x98)
    void openingPhase(f32 dt) override { shownStart(dt); }

    // 0x10234180(page): the page of that id (value and key) acquired in the five lists and the
    // profile's game manual written (0x101BFB40), true; for an unknown page, with the HUD's GamePad
    // part, the loot log's "New Entry in you Game Manual" (0x1012D4C0(text, 7, −1, 1)), false (the
    // notice on the wrong branch: docs/known-bugs.md 195)
    bool pageAcquire(i32 pageId, u32 pageKey);

    // The profile's part (the save manager's +0xDB4, rabbids_save::GameManual): each list's acquired
    // pages (0x102345B0 -> 0x10234620) and their restore (0x102344D0 -> 0x10234540: a saved page of
    // the same id acquired)
    Saved capture() const;
    void restore(const Saved& saved);

    const std::array<std::vector<Page>, kLists>& lists() const { return lists_; }  // tools
    i32 page() const { return page_; }                                              // tools

private:
    // APPGameManual.cpp
    // 0x10234100(name): a page of the book without content (addGuidebookPagesEvent(name, "" × 11)),
    // the page count (+0x180) + 1
    void pageAdd(const std::string& name);

    // 0x10233FF0(page): a section's page, addGuidebookPagesEvent(its template's frame, its title,
    // its first ten paragraphs, "" past them), the page count + 1
    void pageAdd(const Page& page);

    // 0x10235120(section, list): the entry's first page (+0x144 + 0xC × section) the book's next,
    // the list's acquired pages, a blank one ("guidpage_base") to make the count even; −1 without
    void sectionAdd(i32 section, const std::vector<Page>& list);

    // 0x10235570(page, speed): the page asked (+0x18C), gotoPageNotebookEvent(page, speed "%.2f");
    // to the summary (0, 1): the selection 0, the first entry's frame 2, the others' 1
    void gotoPage(i32 page, f32 speed);

    // 0x10234D90: setSummaryEntriesEvent with the four sections' titles (the application object's
    // text file 0 entries 0x1B, 0x42, 0x4B, 0x6B), "" for one without pages, then two ""
    void summarySend() const;

    // 0x10234F10: UpdateNotebookEvent with the touch's place (while held, its window-normalised
    // position +0x2C68) on 854 × 480 from the centre, "%.2f"
    void pointerSend() const;

    // APPGameManual.cpp
    // 0x10235940: the stick, the keys and the touch: the selection, a section opened, the pages
    // turned, back to the summary
    void input();

    // The touch's "no zone" index (the touch holds 0x80 zones; a made one is below: 0x10235E00, 0x102346D0)
    static constexpr u32 kNoZone = 0x80;

    std::array<std::vector<Page>, kLists> lists_;  // +0xD8, +0xE8, +0xF8, +0x108, +0x118
    f32 m_distanceToSlide = 0;                     // +0x128 m_distanceToSlide
    f32 m_flipSpeed = 0;                           // +0x12C m_flipSpeed
    f32 m_gotoPageSpeed = 0;                       // +0x130 m_gotoPageSpeed
    bool ready_ = false;                           // +0x134
    HudDrc* hudDrc_ = nullptr;                     // +0x138
    u32 summaryZone_ = kNoZone;                    // +0x13C
    std::unique_ptr<HudElement> summary_;          // +0x140 dps_notebook_summary

    struct Entry {
        i32 firstPage = -1;                   // +0: its section's first page of the book, -1 none
        u32 zone = kNoZone;                   // +4
        std::unique_ptr<HudElement> element;  // +8 dps_notebook_entry_<n>
    };

    std::array<Entry, kLists> entries_;  // +0x144: one for each list
    i32 pageCount_ = 0;                  // +0x180
    i32 page_ = 0;                       // +0x184: FIRe's NotebookPage
    bool flipLeft_ = false;              // +0x188
    bool flipRight_ = false;             // +0x189
    i32 gotoPage_ = -1;                  // +0x18C
    Gear::Vec3 lastStick_{};             // +0x190
    i32 summarySelection_ = 0;           // +0x19C
    u32 leftZone_ = kNoZone;             // +0x1A0
    u32 rightZone_ = kNoZone;            // +0x1A4
};

}  // namespace Rabbids
