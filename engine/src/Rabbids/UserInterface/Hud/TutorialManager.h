#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"

// TutorialManager (header): the tutorial window on the TV's HUD. One class, rabbids::TutorialManager: the list of the
// game's 19 tutorials with how often each was shown and whether it still may be, shown or hidden by the scripts and
// by the GamePad's inventory, kept in the save through `Record`s (capture / restore). The text and the template rules
// are in docs/gameplay/flow/tutorials.md, the saved counts in docs/gameplay/flow/saves.md.

// rabbids::TutorialManager (Mng_Tutorial.obj in _kit_fixe; hash 0x603312C2, size 0x58, registration
// 0x102F1CD0, constructor 0x102F12A0 setting DAT_10396E60, vtable 0x1034FFB8: init vt+0x14 0x102F1770,
// update vt+0x1C 0x102F17E0): the tutorial window on the TV's HUD. The scripts show and hide a
// tutorial by its id (Exec_DisplayTutorial); each of its 19 tutorials (m_tutorialList) is a text of
// the manager's own object (its TXT modifier's file 0, entry m_oasisId) shown as its template allows:
// once, a number of times, always. docs/gameplay/flow/tutorials.md.
namespace Rabbids {

class TutorialManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::TutorialManager";

    // 0x102F12A0 (the global DAT_10396E60) with the reflected fields
    explicit TutorialManager(const reflx::View& values);
    ~TutorialManager() override;

    // DAT_10396E60
    static TutorialManager* instance();

    // 0x102F1CD0's methods (vt+0x28): Exec_DisplayTutorial (0x102F1200 -> 0x102F16F0)
    static void methodsRegister();

    // vt+0x14 (0x102F1770): the window's state cleared and the window hidden
    // (DisplayTutoWindowEvent("0", "")), then the save's tutorials restored (0x101BE730 -> 0x102F18E0)
    void init() override;

    // vt+0x1C (0x102F17E0): once restored (+0x44), a timed tutorial's time (+0x4C) counted to its
    // duration (+0x48), then the window hidden
    void update(f32 dt) override;

    // 0x102F1410: the tutorial of that id shown (`visible`, as its template allows: section 2) or its
    // window hidden; true when it was shown
    bool display(bool visible, i32 id, f32 time);

    // 0x102F1890: the tutorial of that id's m_canBeTriggered (+0x18); false for an id not in the list
    // (the DRC manager's readiness reads it for the GamePad tutorials' ids 10 to 14, 0x102AB000)
    bool canBeTriggered(i32 id) const;

    // 0x102F1980 (the HUD's reset, 0x1012DAD0): the shown tutorial's window sent again, shown or hidden
    // as asked; a tutorial of ids 10 to 14 is just let go (+0x50 cleared, nothing sent), none: nothing
    void windowRefresh(bool visible);

    // 0x102F18E0 (the save manager's 0x101BE730 with its records, SM+0xD80: {id, ..., count}): each
    // recorded tutorial's count and whether it may show again; then +0x44 = 1
    struct Record {
        i32 id = 0;        // the tutorial's m_TutorialId
        u8 triggered = 0;  // how often it was shown (a byte in the save)
        u32 enumKey = 0;   // the id's data::EnumRef key (m_enumKey)
    };

    void restore(const std::vector<Record>& records);
    std::vector<Record> capture() const;  // 0x102F1E40: only templates 1 and 2, count truncated to a byte

private:
    struct Tutorial {
        i32 id = 0;               // +0x00 m_TutorialId (data::EnumRef's m_value)
        u32 enumKey = 0;
        i32 m_template = 0;        // +0x08 m_template: 1 once, 2 m_nbCanTrigger times, 3 always, 4 as 2
        u32 canTrigger = 0;       // +0x0C m_nbCanTrigger
        u32 oasisId = 0;          // +0x10 m_oasisId: the text's entry
        u32 triggered = 0;        // +0x14 m_nbTriggered
        bool canBeTriggered = true;  // +0x18 m_canBeTriggered
    };

    std::vector<Tutorial> m_tutorialList;  // +0x34 m_tutorialList (+0x38 data, +0x3C count)
    bool restored_ = false;            // +0x44
    f32 duration_ = -1.0f;             // +0x48
    f32 time_ = 0;                     // +0x4C
    const Tutorial* shown_ = nullptr;  // +0x50
};

}  // namespace Rabbids
