#include "Rabbids/UserInterface/GamePad/DoorPicking/app_door_picking.h"

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/hud_drc.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {
namespace {
// DAT_1035A15C: the three pins' angle ranges, also used by the PC draw.
constexpr f32 ranges[] = {0.4886921942f, 1.0471975803f, 1.5707963705f};
}  // namespace

AppDoorPicking::AppDoorPicking(const reflx::View& values) : DRCApplication(values) {
    backgroundKey_ = values.keyField("m_background").value_or(0);
    displayReticule_ = values.boolField("m_displayReticule").value_or(false);
    for (size_t t = 0; t < values.arraySize("m_templates"); ++t) {
        const reflx::View tpl = values.element("m_templates", t);
        std::vector<Sequence> sequences;
        for (size_t s = 0; s < tpl.arraySize("m_sequences"); ++s) {
            const reflx::View v = tpl.element("m_sequences", s);
            sequences.push_back(
                {v.f32Field("m_resultAmplitude").value_or(0), v.f32Field("m_resultMaximumSpeed").value_or(0),
                 v.f32Field("m_feedbackStrength").value_or(0), v.f32Field("m_fixedGoalValue").value_or(0),
                 v.i32Field("m_feedbackType").value_or(0), v.boolField("m_isFixedGoal").value_or(false)});
        }

        templates_.push_back(std::move(sequences));
    }
}

void AppDoorPicking::reset() {
    DRCApplication::reset();
    display(false);
    angle_ = 0;
    unlockLevel_ = -1;  // 0x10208730: +0x234
}

void AppDoorPicking::display(bool on) {
    if (auto* fire = g_FIRe_FIRe_Interface) {
        const char* args[] = {on ? "1" : "0", "10", "", "10", "", "10", "", "10", ""};
        fire->eventCall(1, "displayLockPickEvent", on ? 9 : 1, args);
    }

    if (on) {
        iconSet(1, 30);
        iconSet(3, 1);
    }

    iconsShow(on);
}

bool AppDoorPicking::ready() {
    if (!DRCApplication::ready()) return false;
    if (fieldC0_ < 0 || size_t(fieldC0_) >= templates_.size()) return false;
    const auto& sequences = templates_[size_t(fieldC0_)];

    // [I] T277: reject malformed templates rather than overrun the PC's nine-argument stack.
    if (sequences.empty() || sequences.size() > 3) return false;
    success_ = false;
    flags_ &= ~1u;
    m_status = 3;
    moving_ = false;
    goals_.clear();
    for (const Sequence& s : sequences) {
        f32 goal = s.fixedGoal;
        if (!s.fixed) {
            const f32 range = ranges[goals_.size()];
            goal = ((range - f32(goals_.size()) * 0.5f) - -range) * 7.629453e-06f * f32(g_zd_Random.step()) - range;
            for (const Goal& prior : goals_)
                if (prior.centre - 0.25f < goal) goal += 0.5f;
        }

        goals_.push_back({goal, goal - s.amplitude, goal + s.amplitude});
    }

    pin_ = 0;
    holdTime_ = 0;
    display(true);
    sounds_.init(object);
    feedbackPlaying_ = false;
    if (OBJ* background = g_ai_EngineInterface->levelObjectGet(backgroundKey_))
        g_AIFunctionTable->OBJ_SetViewportVisibility(background, 0x100010, 0x300070);
    if (auto* flow = GameFlow::instance()) {
        savedPlayers_ = flow->firePlayers();
        if (!displayReticule_) flow->firePlayersSet(0xA7);
    }

    return true;
}

void AppDoorPicking::restoreDisplay() {
    if (!displayReticule_) {
        if (auto* flow = GameFlow::instance()) flow->firePlayersSet(savedPlayers_);
    } else if (auto* hud = gameHud(); hud && hud->drcPart()) {
        hud->drcPart()->element(3)->visibleSet(true);
        hud->drcPart()->element(5)->visibleSet(false);
    }
}

void AppDoorPicking::activeSet(bool on) {
    DRCApplication::activeSet(on);
    if (manager_) {
        manager_->eventSet(on ? 0x20000 : 0x40000);
        if (on) {
            manager_->elementsShow(this);
            manager_->applicationInputClear();
        } else {
            manager_->callElementsShow(true, true);
        }
    }

    if (OBJ* background = g_ai_EngineInterface->levelObjectGet(backgroundKey_))
        g_AIFunctionTable->OBJ_ControlRenderSet(background, !on);
    if (on && displayReticule_) {
        if (auto* hud = gameHud(); hud && hud->drcPart()) {
            hud->drcPart()->element(3)->visibleSet(false);
            hud->drcPart()->element(5)->visibleSet(true);
        }
    }

    if (!on) {
        restoreDisplay();
        display(false);
    }

    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    flags_ &= ~2u;
    shake_ = 0;
}

void AppDoorPicking::sound(i32 item) { sounds_.playItem(item, false, object, 0, false, i64(0xFFFFFFFFu)); }

void AppDoorPicking::closingPhase(f32) {
    m_status = 2;
    if (resultPointer_) *resultPointer_ = success_;
    flags_ |= 1;
    display(false);
    soundListStop(feedbackSound_);
    feedbackPlaying_ = false;
    restoreDisplay();
    if (manager_) manager_->currentClear(17);
}

void AppDoorPicking::update(f32 dt) {
    if (!on_) {
        m_status = 0;
        return;
    }

    if (!(flags_ & 2)) {
        if (!ready()) return;
        flags_ |= 2;
    }

    displayUpdate();
    inputUpdate(dt);
    if (!done()) pinUpdate(dt);
}

}  // namespace rabbids
