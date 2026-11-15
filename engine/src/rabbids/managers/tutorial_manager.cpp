#include "rabbids/managers/tutorial_manager.h"

#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"

#include <cstdio>
#include <string>

#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/hud/string_format.h"
#include "rabbids/interfaces.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/string_struct.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
TutorialManager* g_instance = nullptr;  // DAT_10396E60

constexpr u32 kHudPlayer = 4;  // the TV's HUD (docs/formats/fire.md 2.3)

// 0x102F1830: DisplayTutoWindowEvent(`visible`'s "%d", the text) to the HUD
void windowEvent(bool visible, const std::string& text) {
    if (g_FIRe_FIRe_Interface) {
        const std::string v = zd_FormatW(8, 7, "%d", visible ? 1 : 0);
        const char* argv[2] = {v.c_str(), text.c_str()};
        g_FIRe_FIRe_Interface->zd_EventCall(kHudPlayer, "DisplayTutoWindowEvent", 2, argv);
    }

    zd_FlowEvent e;  // (tools)
    e.kind = zd_FlowEvent::kNote;
    std::snprintf(e.text, sizeof(e.text), "tutorial %s: %s", visible ? "shown" : "hidden", text.c_str());
    zd_FlowLogAdd(e);
}
}  // namespace

TutorialManager* TutorialManager::instance() { return g_instance; }

TutorialManager::TutorialManager(const reflx::View& values) {
    // 0x102F12A0 and the reflected fields (0x102F1CD0, the list's struct 0x102F1A80)
    g_instance = this;
    for (size_t i = 0, n = values.arraySize("m_tutorialList"); i < n; i++) {
        const reflx::View t = values.element("m_tutorialList", i);
        Tutorial tut;
        tut.id = zd_EnumValue(t, "m_TutorialId");
        tut.enumKey = t.structField("m_TutorialId").u32Field("m_enumKey").value_or(0);
        tut.template_ = t.i32Field("m_template").value_or(0);
        tut.canTrigger = t.u32Field("m_nbCanTrigger").value_or(0);
        tut.oasisId = t.u32Field("m_oasisId").value_or(0);
        tut.triggered = t.u32Field("m_nbTriggered").value_or(0);
        tut.canBeTriggered = t.boolField("m_canBeTriggered").value_or(true);
        tutorials_.push_back(tut);
    }
}

TutorialManager::~TutorialManager() {
    if (g_instance == this) g_instance = nullptr;
}

void TutorialManager::zd_Init() {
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

void TutorialManager::zd_Update(f32 dt) {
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
    for (const Record& r : records) {
        for (Tutorial& t : tutorials_) {
            if (t.id != r.id) continue;
            if (t.template_ == 1) {
                t.triggered = r.triggered;
                t.canBeTriggered = r.triggered == 0;
            } else if (t.template_ == 2) {
                t.triggered = r.triggered;
                t.canBeTriggered = r.triggered < t.canTrigger;
            }

            break;
        }
    }

    restored_ = true;
}

std::vector<TutorialManager::Record> TutorialManager::capture() const {
    // 0x102F1E40: capture the whole list, preserving its order; template 4 is not persisted.
    std::vector<Record> records;
    for (const Tutorial& tutorial : tutorials_) {
        if (tutorial.template_ == 1 || tutorial.template_ == 2)
            records.push_back({tutorial.id, u8(tutorial.triggered), tutorial.enumKey});
    }

    return records;
}

bool TutorialManager::canBeTriggered(i32 id) const {
    // 0x102F1890
    for (const Tutorial& t : tutorials_)
        if (t.id == id) return t.canBeTriggered;
    return false;
}

bool TutorialManager::display(bool visible, i32 id, f32 time) {
    // 0x102F1410
    Tutorial* t = nullptr;
    for (Tutorial& c : tutorials_)
        if (c.id == id) {
            t = &c;
            break;
        }
    if (!t) return false;

    // The text: the manager's object's TXT modifier, file 0, entry m_oasisId, sub-entry 0 (0x100061D0,
    // 0x1004EF70, 0x10010D10)
    auto text = [this, t] { return StringStruct::textOf(object, 0, i32(t->oasisId), 0); };
    if (!visible) {
        windowEvent(false, text());
        duration_ = -1.0f;
        time_ = 0;
        shown_ = nullptr;

        return false;
    }

    shown_ = t;
    if (!t->canBeTriggered) return false;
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

    switch (t->template_) {
        case 1:
            if (t->oasisId != 0xFFFFFFFFu) show();
            t->triggered++;
            t->canBeTriggered = false;
            timed();
            record();

            return true;
        case 2:
        case 4:
            if (t->triggered < t->canTrigger) {
                show();
                t->triggered++;
                if (t->triggered == t->canTrigger) t->canBeTriggered = false;
                timed();
                record();

                return true;
            }

            if (t->template_ == 4) t->canBeTriggered = false;
            break;
        case 3:
            show();
            timed();
            return true;
        default:
            break;
    }

    t->canTrigger = 0;
    return false;
}

void TutorialManager::windowRefresh(bool visible) {
    // 0x102F1980
    if (!shown_) return;
    if (u32(shown_->id) - 10u < 5u) {
        shown_ = nullptr;
        return;
    }

    windowEvent(visible, StringStruct::textOf(object, 0, i32(shown_->oasisId), 0));
}

namespace {
i32 displayTutorial(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_DisplayTutorial (0x102F1200 -> 0x102F16F0) {m_visible, m_tutorialId, m_time}: the display's
    // result
    auto* m = dynamic_cast<TutorialManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 0;

    return m->display(v->boolField("m_visible").value_or(false), zd_EnumValue(*v, "m_tutorialId"),
                      v->f32Field("m_time").value_or(-1.0f))
               ? 1
               : 0;
}

reflx::zd_Method g_methods[] = {
    {"Exec_DisplayTutorial", 0, 0, &displayTutorial},
};
}  // namespace

void TutorialManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
