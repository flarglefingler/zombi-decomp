// rabbids::MissionRecap's list: the active missions' items and the selected one's description and
// objectives on FIRe's player 2 (0x1020E200, 0x1020E4B0). docs/gameplay/mission_recap.md.
#include <cstdio>
#include <string>
#include <vector>

#include "rabbids/drc/mission_recap/mission_recap.h"
#include "rabbids/hud/hud.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/hud/string_format.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/missions/mission_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->zd_EventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string itemName(u32 index) { return zd_FormatW(0x104, 0x103, "missionItem_%d", i32(index)); }

std::string number(i32 v) { return zd_FormatW(8, 7, "%d", v); }

// The HUD's GamePad part (the game HUD's +0xD8)
bool drcHud() {
    zd_Hud* hud = zd_GameHud();
    return hud && hud->drcPart();
}

}  // namespace

void MissionRecap::clear() {
    // 0x1020E200
    if (drcHud())
        for (u32 i = 0; i < items_.size(); i++) event("RemoveMissionRecapItemEvent", {itemName(i)});  // 0x1012AF10
    items_.clear();  // (each deleted, vt+0)
    shown_ = 0;
    PlayerManager* c = controller_;
    for (u32& zone : zones_)
        if (zone != 0x80) {
            if (c) c->zoneRemove(zone);  // 0x10196BE0
            zone = 0x80;
        }
    zones_.clear();
    for (u32 i = 0; i < lines_; i++) event("RemoveRecapObjectiveEvent", {number(i32(i))});  // 0x1012AF70
    lines_ = 0;
}

void MissionRecap::listUpdate(f32 dt) {
    // 0x1020E4B0
    if (!drcHud()) return;
    if (remake_) {
        remake_ = false;
        clear();  // 0x1020E200
    }
    MissionManager* mm = MissionManager::instance();  // DAT_1039602C
    const u32 count = mm ? mm->activeCount() : 0;     // 0x102E6A50 (+0xC0)
    PlayerManager* c = controller_;
    auto heightRead = [&] {
        description_->placeRead();  // 0x101258C0
        description_->placeKnow();  // 0x101253C0
        contentHeight_ = (description_->height() + description_->y()) - description_->y();
    };
    if (shown_ < count) {
        // The new active missions' items, each with its touch zone
        for (u32 i = shown_; i < count; i++) {
            const s_mission* m = mm->missionAt(u32(mm->activeIndexAt(i)));  // 0x102E6A20, 0x102E6B80
            std::string name = m ? MissionManager::text(m->oasisRankName) : std::string{};  // 0x102E6C80
            if (name.empty()) name = "(.. missing MISSION NAME)";  // ([I] an empty text taken as none)
            // 0x10129F30: AddMissionRecapItemEvent(name of the item, "1", the mission's name) and its element
            event("AddMissionRecapItemEvent", {itemName(i), "1", name});
            auto item = std::make_unique<zd_HudElement>(itemName(i), kPlayer);
            item->elementCreate();                       // vt+0x14
            item->positionSetRatio(0.0f, 0.0f, 1, true);  // 0x10125570
            item->visibleSet(true);                       // (inline)
            item->alphaSetIfChanged(1.0f);                // (inline)
            item->rotationSet(0.0f);                      // vt+0xC
            items_.push_back(std::move(item));
            rebuilt_ = true;
            const f32 y = f32(f64(i) * 0.112500004 + 0.36805555);
            zones_.push_back(c ? c->zoneAdd(0.0f, y, 0.45f, y + 0.08472222f) : 0x80);  // 0x10196AF0
        }
        heightRead();
    } else if (count < shown_) {
        // Fewer: the first item removed (only it, whichever mission went)
        event("RemoveMissionRecapItemEvent", {itemName(0)});  // 0x1012AF10(0)
        if (!items_.empty()) items_.erase(items_.begin());     // (deleted, 0x1020FA60)
        rebuilt_ = true;
        heightRead();
    }
    shown_ = count;
    u32 lines = 0;
    if (items_.empty()) {
        if (!rebuilt_) {
            rebuilt_ = false;
            return;
        }
        event("updateMissionDescriptionEvent", {"", "", "", "0"});  // 0x1012BDB0
    } else {
        for (u32 i = 0; i < items_.size(); i++) {
            zd_HudElement& item = *items_[i];
            item.positionSet(0.0f, f32(f64(i) * 81.0));  // vt+4
            if (i == selection_ && rebuilt_) {
                event("selectRecapItemEvent", {number(i32(i))});
                const i32 index = mm ? mm->activeIndexAt(selection_) : -1;  // 0x102E6A20
                s_mission* m = mm ? mm->missionAt(u32(index)) : nullptr;       // 0x102E6B80
                // The objectives' lines, last first, each its text and a line feed into the text
                // (begun " ", 0x10009CF0), and its updateRecapObjectiveDescriptionEvent (0x1012BE10)
                std::string text = " ";
                auto line = [&](const std::string& t, bool validated) {
                    text += t;
                    text += "\n";
                    event("updateRecapObjectiveDescriptionEvent", {number(i32(lines)), t, number(validated ? 1 : 0)});
                    lines++;
                    heightRead();
                };
                if (m && !m->hasGenericObjective) {
                    for (i32 j = i32(m->objectives.size()) - 1; j >= 0; j--) {
                        const s_objective& o = m->objectives[size_t(j)];  // 0x102E6E00
                        // Active, or done but for mission 5's second and eighth
                        if (o.active || (o.validated && (index != 5 || (j != 1 && j != 7))))
                            line(MissionManager::text(o.oasisRankText), o.validated);  // 0x102E6D20
                    }
                } else if (m) {
                    // The generic objective's line (the menus' file 2, entry 1), then the done ones
                    const std::string generic = MissionManager::text(1);
                    if (!generic.empty()) line(generic, false);
                    for (i32 j = i32(m->objectives.size()) - 1; j >= 0; j--) {
                        if (index == 5 && (j == 1 || j == 7)) continue;
                        const s_objective& o = m->objectives[size_t(j)];
                        if (o.validated) line(MissionManager::text(o.oasisRankText), true);
                    }
                }
                // 0x102E6C80
                const std::string name = m ? MissionManager::text(m->oasisRankName) : std::string{};
                // 0x102E6A60
                const std::string description = m ? MissionManager::text(m->oasisRankDescription) : std::string{};
                event("updateMissionDescriptionEvent", {name, text, description, "1"});  // 0x1012BDB0
            }
            item.update(dt);  // vt+0x10
        }
    }
    if (rebuilt_) {
        for (u32 j = lines; j < lines_; j++) event("RemoveRecapObjectiveEvent", {number(i32(j))});  // 0x1012AF70
        lines_ = lines;
    }
    rebuilt_ = false;
}

}  // namespace rabbids
