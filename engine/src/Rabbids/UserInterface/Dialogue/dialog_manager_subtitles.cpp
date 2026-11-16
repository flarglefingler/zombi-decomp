// rabbids::DialogManager's subtitles (docs/gameplay/flow/dialogues.md 4): each line's shown on the HUD
// at once and kept with its time; the HUD's hidden when the last one's time is over.

#include <algorithm>
#include <cstdio>

#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/UserInterface/Hud/hud_subtitle.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
// 0x102DBCF0(0) and the manager's +0x10C8: player 0
bool player0() {
    PlayerManager* pm = PlayerManager::instance();
    return pm && pm->slot(0);
}

void subtitleLog(i32 a, const char* text) {
    FlowEvent e;  // (tools)
    e.kind = FlowEvent::kDialog;
    e.a = a;
    if (text) std::snprintf(e.text, sizeof(e.text), "%s", text);
    flowLogAdd(e);
}
}  // namespace

void DialogManager::subtitleAdd(const char* text, f32 duration) {
    // 0x10298D60
    if (m_Subtitles_Display && player0()) {
        hudSubtitle(true, text, duration);  // 0x1012ED30(1, ...)
        subtitleLog(3, text);
    }

    const f32 time =
        m_Subtitles_Max_Duration <= duration ? m_Long_Subtitles_Overtime + duration : m_Subtitles_Overtime * duration;
    subtitles_.push_front({text, time});  // 0x10299750
}

void DialogManager::subtitlesExpire() {
    // 0x10298E10: from the front, each one whose time is over erased (0x10299480), the HUD's subtitle
    // hidden when none is left
    for (auto it = subtitles_.begin(); it != subtitles_.end();) {
        if (0.0f < it->time) {
            ++it;
            continue;
        }

        it = subtitles_.erase(it);
        if (subtitles_.empty() && player0()) {
            hudSubtitle(false, "", 0.0f);
            subtitleLog(4, nullptr);
        }
    }
}

void DialogManager::subtitlesCount(f32 dt) {
    // 0x10299000
    for (Subtitle& s : subtitles_) s.time = s.time < 0.0f ? 0.0f : s.time - dt;
}

void DialogManager::cineUpdate(f32 dt) {
    // 0x10298370 (MTH_FloatMin)
    if (!cine_) return;
    if (std::min(cineTimer2_, cineTimer_) <= 0.0f) {
        cineEnd();
        return;
    }

    cineTimer_ = cineTimer_ - std::min(cineTimer_, dt);
}

void DialogManager::cineEnd() {
    // 0x10298CC0
    subtitles_.clear();  // 0x10299270
    if (player0()) hudSubtitle(false, "", 0.0f);
    g_slib_ai->instanceStop(voice_);
    cineTimer_ = cineTimer2_ = -1.0f;
    cine_ = false;
}

}  // namespace rabbids
