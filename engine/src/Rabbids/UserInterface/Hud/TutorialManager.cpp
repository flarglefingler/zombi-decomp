// TutorialManager (source): the tutorial window on the TV's HUD (rabbids::TutorialManager, Mng_Tutorial.obj).
// The scripts show or hide a tutorial by its id (Exec_DisplayTutorial); the manager shows the tutorial's text through
// the HUD's DisplayTutoWindowEvent as the tutorial's template allows (once, a number of times, always), counts how
// often it was shown, hides it again after its time, and hands its counts to the save and takes them back
// (capture / restore: docs/gameplay/flow/saves.md). Specified by docs/gameplay/flow/tutorials.md.

#include "Rabbids/UserInterface/Hud/TutorialManager.h"

#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"

#include <cstdio>
#include <string>

#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

namespace {
TutorialManager* g_instance = nullptr;  // DAT_10396E60

constexpr u32 kHudPlayer = 4;  // the TV's HUD (docs/formats/fire.md 2.3)

// The window event's flag is the text "0" or "1" (0x102F1830): [I] L"%d" in a wide buffer of 8 characters, 7 at most
// (the sizes the HUD's other "%d" events use too)
constexpr size_t kFlagTextBufferSize = 8;
constexpr size_t kFlagTextMaxLength = 7;

// A tutorial's template (m_template, +0x08; docs/gameplay/flow/tutorials.md)
constexpr i32 kTemplateOnce = 1;           // shown once, then it can't be triggered again (kept in the save)
constexpr i32 kTemplateCountedTimes = 2;   // shown m_nbCanTrigger times (kept in the save)
constexpr i32 kTemplateAlways = 3;         // shown each time, never counted out
constexpr i32 kTemplateCountedNoSave = 4;  // as 2, not kept in the save, and off once it has used its times

constexpr u32 kNoText = 0xFFFFFFFFu;  // m_oasisId of -1: the tutorial has no text, only its count is kept

// The GamePad's tutorials (the DRC manager's slots 0 to 4, 0x102AAF90): ids 10 to 14, shown on the TV. Their window
// is never sent again by the HUD's reset (windowRefresh)
constexpr u32 kFirstGamePadTutorial = 10;
constexpr u32 kGamePadTutorialCount = 5;

// 0x102F1830: DisplayTutoWindowEvent(`visible`'s "%d", the text) to the HUD
void windowEvent(bool visible, const std::string& text) {
    if (g_FIRe_FIRe_Interface) {
        const std::string flag = formatW(kFlagTextBufferSize, kFlagTextMaxLength, "%d", visible ? 1 : 0);
        const char* arguments[2] = {flag.c_str(), text.c_str()};
        g_FIRe_FIRe_Interface->eventCall(kHudPlayer, "DisplayTutoWindowEvent", 2, arguments);
    }

    FlowEvent event;  // (tools)
    event.kind = FlowEvent::kNote;
    std::snprintf(event.text, sizeof(event.text), "tutorial %s: %s", visible ? "shown" : "hidden", text.c_str());
    flowLogAdd(event);
}
}  // namespace

TutorialManager* TutorialManager::instance() { return g_instance; }

TutorialManager::TutorialManager(const reflx::View& values) {
    // 0x102F12A0 and the reflected fields (0x102F1CD0, the list's struct 0x102F1A80)
    g_instance = this;
    for (size_t i = 0, n = values.arraySize("m_tutorialList"); i < n; i++) {
        const reflx::View row = values.element("m_tutorialList", i);
        Tutorial tutorial;
        tutorial.id = enumValue(row, "m_TutorialId");
        tutorial.enumKey = row.structField("m_TutorialId").u32Field("m_enumKey").value_or(0);
        tutorial.m_template = row.i32Field("m_template").value_or(0);
        tutorial.canTrigger = row.u32Field("m_nbCanTrigger").value_or(0);
        tutorial.oasisId = row.u32Field("m_oasisId").value_or(0);
        tutorial.triggered = row.u32Field("m_nbTriggered").value_or(0);
        tutorial.canBeTriggered = row.boolField("m_canBeTriggered").value_or(true);
        m_tutorialList.push_back(tutorial);
    }
}

TutorialManager::~TutorialManager() {
    if (g_instance == this) g_instance = nullptr;
}

void TutorialManager::init() {
    // 0x102F1770
    restored_ = false;
    duration_ = -1.0f;
    time_ = 0;
    shown_ = nullptr;
    windowEvent(false, "");

    // 0x101BE730 -> 0x102F18E0: restore before any tutorial is offered.
    if (Universe* universe = Universe::instance())
        universe->saves().tutorialsRestore();
    else
        restore({});
}

void TutorialManager::update(f32 dt) {
    // 0x102F17E0
    if (!restored_ || duration_ == -1.0f) return;
    time_ = dt + time_;
    if (duration_ <= time_) {
        duration_ = -1.0f;
        windowEvent(false, "");
    }
}

void TutorialManager::restore(const std::vector<Record>& records) {
    // 0x102F18E0. ([I] A record without its tutorial: the DLL reads through a null pointer; skipped)
    for (const Record& record : records) {
        for (Tutorial& tutorial : m_tutorialList) {
            if (tutorial.id != record.id) continue;
            if (tutorial.m_template == kTemplateOnce) {
                tutorial.triggered = record.triggered;
                tutorial.canBeTriggered = record.triggered == 0;
            } else if (tutorial.m_template == kTemplateCountedTimes) {
                tutorial.triggered = record.triggered;
                tutorial.canBeTriggered = record.triggered < tutorial.canTrigger;
            }

            break;
        }
    }

    restored_ = true;
}

std::vector<TutorialManager::Record> TutorialManager::capture() const {
    // 0x102F1E40: capture the whole list, preserving its order; template 4 is not persisted.
    std::vector<Record> records;
    for (const Tutorial& tutorial : m_tutorialList) {
        if (tutorial.m_template == kTemplateOnce || tutorial.m_template == kTemplateCountedTimes)
            records.push_back({tutorial.id, u8(tutorial.triggered), tutorial.enumKey});
    }

    return records;
}

bool TutorialManager::canBeTriggered(i32 id) const {
    // 0x102F1890
    for (const Tutorial& tutorial : m_tutorialList)
        if (tutorial.id == id) return tutorial.canBeTriggered;
    return false;
}

bool TutorialManager::display(bool visible, i32 id, f32 time) {
    // 0x102F1410
    Tutorial* tutorial = nullptr;
    for (Tutorial& candidate : m_tutorialList)
        if (candidate.id == id) {
            tutorial = &candidate;
            break;
        }
    if (!tutorial) return false;

    // The text: the manager's object's TXT modifier, file 0, entry m_oasisId, sub-entry 0 (0x100061D0,
    // 0x1004EF70, 0x10010D10)
    auto text = [this, tutorial] { return StringStruct::textOf(object, 0, i32(tutorial->oasisId), 0); };
    if (!visible) {
        windowEvent(false, text());
        duration_ = -1.0f;
        time_ = 0;
        shown_ = nullptr;

        return false;
    }

    shown_ = tutorial;
    if (!tutorial->canBeTriggered) return false;
    auto show = [&] {
        windowEvent(true, text());  // 0x102F1830
    };

    auto timed = [&] {
        if (time != -1.0f) {
            duration_ = time;
            time_ = 0;
        }
    };

    auto record = [] {
        if (Universe* universe = Universe::instance()) universe->saves().tutorialsCapture();
    };

    switch (tutorial->m_template) {
        case kTemplateOnce:
            if (tutorial->oasisId != kNoText) show();
            tutorial->triggered++;
            tutorial->canBeTriggered = false;
            timed();
            record();

            return true;
        case kTemplateCountedTimes:
        case kTemplateCountedNoSave:
            if (tutorial->triggered < tutorial->canTrigger) {
                show();
                tutorial->triggered++;
                if (tutorial->triggered == tutorial->canTrigger) tutorial->canBeTriggered = false;
                timed();
                record();

                return true;
            }

            if (tutorial->m_template == kTemplateCountedNoSave) tutorial->canBeTriggered = false;
            break;
        case kTemplateAlways:
            show();
            timed();
            return true;
        default:
            break;
    }

    tutorial->canTrigger = 0;
    return false;
}

void TutorialManager::windowRefresh(bool visible) {
    // 0x102F1980
    if (!shown_) return;
    if (u32(shown_->id) - kFirstGamePadTutorial < kGamePadTutorialCount) {
        shown_ = nullptr;
        return;
    }

    windowEvent(visible, StringStruct::textOf(object, 0, i32(shown_->oasisId), 0));
}

namespace {
i32 displayTutorial(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_DisplayTutorial (0x102F1200 -> 0x102F16F0) {m_visible, m_tutorialId, m_time}: the display's
    // result
    auto* manager = dynamic_cast<TutorialManager*>(instance);
    const reflx::View* values = methodParams(params);
    if (!manager || !values) return 0;

    return manager->display(values->boolField("m_visible").value_or(false), enumValue(*values, "m_tutorialId"),
                            values->f32Field("m_time").value_or(-1.0f))
               ? 1
               : 0;
}

reflx::Method tutorialMethods[] = {
    {"Exec_DisplayTutorial", 0, 0, &displayTutorial},
};
}  // namespace

void TutorialManager::methodsRegister() { Rabbids::methodsRegister(kClassName, tutorialMethods); }

}  // namespace Rabbids
