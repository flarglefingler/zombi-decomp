#include "Rabbids/UserInterface/GamePad/Cctv/app_cctv.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/UserInterface/GamePad/Notebook/app_notebook.h"
#include "Rabbids/Flow/Missions/mission_manager.h"

#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/ressources_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kFirePlayer = 1;  // HUD_DRC_APPLICATION
constexpr u32 kNoZone = 0x80;

// 0x102280B0's rows: map (ward), level (area), and their file-0 text IDs.
constexpr i32 kWardIds[] = {5, 2, 9, 7, 10, 4, 3, 6};
constexpr i32 kAreaLevels[] = {1, 2, 3, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18};
constexpr i32 kAreaPictures[] = {13, 12, 2, 4, 5, 16, 17, 10, 2, 3, 0, 15, 11, 8, 9, 18};

template <size_t N>
void event(const char* name, const std::array<std::string, N>& args) {
    auto* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::array<const char*, N> strings;
    for (size_t i = 0; i < N; ++i) strings[i] = args[i].c_str();
    fire->eventCall(kFirePlayer, name, N, strings.data());
}

i32 apply(ai::Model* instance, const reflx::MethodParams* params) {
    // Exec_CCTV_Apply, 0x10223080 -> 0x10223A90
    if (!instance) return 0;
    if (const auto* values = methodParams(params))
        g_AIFunctionTable->OBJ_ControlApplySet(instance->object, values->boolField("apply").value_or(false) ? 1 : 0);
    if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);

    return 0;
}

i32 unlock(ai::Model* instance, const reflx::MethodParams*) {
    if (auto* app = dynamic_cast<APP_CCTV*>(instance)) app->lettersUnlock();
    return 0;
}

reflx::Method g_methods[] = {
    {"Exec_CCTV_Apply", 0, 0, &apply},
    {"Exec_CCTV_UnlockDeeLetters", 0, 0, &unlock},
};

}  // namespace

APP_CCTV::APP_CCTV(const reflx::View& values)
    : DRCApplication(values),
      clips_{{{"dps_cctv_popup", 1},        {"dps_cctv_picto_all", 1},     {"dps_cctv_picto_ammo", 1},
              {"dps_cctv_picto_omega", 1},  {"dps_cctv_picto_various", 1}, {"dps_cctv_picto_weapon", 1},
              {"dps_cctv_arrow_right", 1},  {"dps_cctv_arrow_left", 1},    {"dps_back_workbench", 1},
              {"dps_cctv_ward_1", 1},       {"dps_cctv_pin_1", 1},         {"dps_cctv_ward_2", 1},
              {"dps_cctv_pin_2", 1},        {"dps_cctv_ward_3", 1},        {"dps_cctv_pin_3", 1},
              {"dps_cctv_popup_back", 1},   {"dps_cctv_popup_pin", 1},     {"dps_cctv_popup_list_1", 1},
              {"dps_cctv_popup_list_2", 1}, {"dps_cctv_popup_list_3", 1},  {"dps_cctv_popup_list_4", 1}}} {
    // 0x102230E0: FIRe elements of the app.
    zones_.fill(kNoZone);
    for (size_t i = 0; i < values.arraySize("m_deeLetters"); ++i) {
        const auto row = values.element("m_deeLetters", i);
        m_deeLetters.push_back({row.i32Field("areaID").value_or(0), row.i32Field("itemType").value_or(0)});
    }
}

void APP_CCTV::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void APP_CCTV::reset() {
    // 0x102280B0
    zonesClear();
    DRCApplication::reset();
    ward_ = row_ = 0;
    rowMoveTimer_ = wardMoveTimer_ = 0;
    popup_ = category_ = -1;
    closeAsked_ = lettersUnlocked_ = false;
    audio_.init(object);
}

bool APP_CCTV::ready() {
    // 0x10223B60 -> 0x101BDF70 -> 0x10228BB0
    if (!DRCApplication::ready()) return false;
    if (const Universe* universe = Universe::instance()) lettersUnlocked_ = universe->saves().deeLettersUnlocked();
    for (auto& clip : clips_) clip.elementCreate();

    return true;
}

void APP_CCTV::lettersUnlock() {
    // 0x10223B30 -> 0x101BFAC0 -> 0x10229800
    lettersUnlocked_ = true;
    if (Universe* universe = Universe::instance()) universe->saves().deeLettersUnlock();
}

void APP_CCTV::zonesClear() {
    if (controller_) {
        for (u32 zone : zones_)
            if (zone < kNoZone) controller_->zoneRemove(zone);
    }

    zones_.fill(kNoZone);
}

void APP_CCTV::activeSet(bool on) {
    // 0x10223C00: reset filters/popup, rebuild eligible wards when activated.
    DRCApplication::activeSet(on);
    closeAsked_ = false;
    popup_ = category_ = -1;
    if (!on) {
        zonesClear();
        for (auto& clip : clips_) {
            clip.visibleSet(false);
            clip.update(0);
        }

        return;
    }

    // [I] Saves from builds without APP_CCTV could already have validated the shipped unlock
    // sequence's test (18.1). Recover its skipped write when using the desk after Continue.
    if (!lettersUnlocked_) {
        const Universe* universe = Universe::instance();
        MissionManager* missions = MissionManager::instance();
        if (universe && universe->saves().continued() && missions && missions->objectiveValidated(18, 1))
            lettersUnlock();
    }

    if (manager_) manager_->elementsShow(this);
    if (controller_) {
        // 0x10226230: stage-pixel bounds translated to the DRC application's panel and
        // normalized by 0x101CF2A0 / 0x101CF2E0. The shared back button uses the manager's zone.
        for (Clip id :
             {kAll, kAmmo, kLetters, kVarious, kWeapon, kRight, kLeft, kArea1, kPin1, kArea2, kPin2, kArea3, kPin3}) {
            auto& clip = clips_[id];
            clip.placeKnow();
            if (clip.width() <= 0 || clip.height() <= 0) continue;
            const f32 x = clip.x() + 213, y = clip.y() + 120;
            zones_[id] = controller_->zoneAdd(x / 1280, y / 720, (x + clip.width()) / 1280, (y + clip.height()) / 720);
        }

        zones_[kPopupBack] = controller_->zoneAdd(942.f / 1280, 137.f / 720, 991.f / 1280, 186.f / 720);
        zones_[kPopupPin] = controller_->zoneAdd(883.f / 1280, 149.f / 720, 939.6f / 1280, 205.6f / 720);
    }

    wardsRead();
    screenRefresh();
}

void APP_CCTV::wardsRead() {
    // 0x10227C10: a ward is listed if any of its bound levels have been visited.
    wards_.clear();
    const auto* resources = RessourcesManager::instance();
    const auto* map = manager_ ? manager_->macroMap() : nullptr;
    if (resources && map) {
        for (i32 id : kWardIds) {
            if (std::any_of(resources->bindings().begin(), resources->bindings().end(), [id, map](const auto& binding) {
                    return binding.mapId == id && map->visited(binding.area);
                }))
                wards_.push_back(id);
        }
    }

    if (ward_ >= wards_.size()) ward_ = 0;
    areasRead();
}

void APP_CCTV::areasRead() {
    // 0x10229820 -> 0x102C4390: a ward's areas and their analysed CCTV hubs.
    areas_.clear();
    if (wards_.empty()) return;
    if (const auto* resources = RessourcesManager::instance())
        for (const auto& binding : resources->bindings())
            if (binding.mapId == wards_[ward_]) areas_.push_back({binding.area, binding.scanned});
}

void APP_CCTV::wardMove(i32 step) {
    if (wards_.size() < 2) return;
    ward_ = (i32(ward_) + i32(wards_.size()) + step) % i32(wards_.size());
    row_ = 0;
    areasRead();
    audio_.playItem(11, false, nullptr, 0, false, 0xFFFFFFFFu); // 0x10225110
    screenRefresh();
}

void APP_CCTV::iconsUpdate() {
    // 0x10224480
    const std::array<i32, 5> actions{26, 27, 29, 28, 1};
    std::array<std::string, 13> args;
    for (size_t i = 0; i < actions.size(); ++i) {
        args[2 * i] = iconGlyph(actions[i], false);
        args[2 * i + 1] = iconLabel(actions[i]);
    }

    args[11] = iconGlyph(11, false);
    args[12] = iconGlyph(12, false);
    event("displayCCTVHelpIconsEvent", args);
    iconsShow(false);
}

void APP_CCTV::screenRefresh() {
    // 0x10229820, 0x102278E0 and 0x10227A70: the ward heading and three area entries.
    const auto* map = manager_ ? manager_->macroMap() : nullptr;
    const i32 pin = map ? map->firstPin() : -1;
    const auto areaName = [this](i32 level) {
        const auto* end = std::end(kAreaLevels);
        const auto* found = std::find(std::begin(kAreaLevels), end, level);
        return found == end ? std::string("NoName")
                            : StringStruct::textOf(object, 0, 11 + i32(found - kAreaLevels), -1);
    };

    const std::string wardName =
        wards_.empty()
            ? "No HUB"
            : StringStruct::textOf(
                  object, 0, 1 + i32(std::find(std::begin(kWardIds), std::end(kWardIds), wards_[ward_]) - kWardIds),
                  -1);
    const auto scanned = std::count_if(areas_.begin(), areas_.end(), [](const Area& area) { return area.scanned; });

    event<2>("setCurrentWardEvent", {wardName, std::to_string(scanned) + "/" + std::to_string(areas_.size())});

    const auto* scanner = manager_ ? dynamic_cast<const APPAim*>(manager_->applicationAt(DRCManager::kAim)) : nullptr;
    const auto* notebook = manager_ ? dynamic_cast<const APPNotebook*>(manager_->applicationAt(25)) : nullptr;
    const RessourcesManager* resources = RessourcesManager::instance();

    for (size_t row = 0; row < 3; ++row) {
        const bool exists = row < areas_.size();
        const bool known = exists && areas_[row].scanned;
        const i32 level = exists ? areas_[row].level : -1;
        const std::string rank = std::to_string(row + 1);
        const auto* picture = std::find(std::begin(kAreaLevels), std::end(kAreaLevels), level);
        const i32 pictureId = known && picture != std::end(kAreaLevels) ? kAreaPictures[picture - kAreaLevels] : 1;

        using Item = std::pair<i32, i32>; // type and quantity
        std::array<std::vector<Item>, 4> loot; // guns, ammunition, supplies, various
        i32 letters = 0;
        if (known && resources) {
            // 0x10225F80: entries (rather than units of ammo) count toward each category.
            for (const auto& item : resources->items()) {
                if (item.area != level) continue;
                const size_t kind = 101 <= item.type && item.type < 111   ? 1
                                    : 201 <= item.type && item.type < 215 ? 2
                                                                          : 3;

                loot[kind].emplace_back(item.type, item.qty);
            }

            for (const auto& weapon : resources->weapons()) {
                if (weapon.area != level) continue;
                loot[1 <= weapon.type && weapon.type <= 22 ? 0 : 3].emplace_back(weapon.type, 1);
            }

            if (loot[0].empty() || i32(row) == popup_) {
                // 0x10225E70: include authored weapons the survivor hasn't discovered.
                for (const auto& weapon : resources->placedWeapons())
                    if (weapon.area == level && player_ && !player_->itemIsSeen(weapon.type))
                        loot[0].emplace_back(weapon.type, 1);
            }

            if (lettersUnlocked_ && notebook) {
                const auto& pages = notebook->lists()[APPNotebook::kDee];
                for (const auto& letter : m_deeLetters) {
                    if (letter.level != level) continue;
                    i32 pageId = 0;
                    u32 pageKey = 0;
                    APPNotebook::pageOfItem(letter.item, &pageId, &pageKey);
                    if (std::none_of(pages.begin(), pages.end(), [&](const auto& page) {
                            return page.pageId == pageId && page.pageKey == pageKey && page.acquired;
                        }))
                        ++letters;
                }
            }
        }

        const bool summary = category_ == -1;
        event<12>("displayAreaEntryEvent",
                  {"1", rank, known ? areaName(level) : "???", exists ? "1" : "0",
                   std::to_string(summary ? loot[0].size() : 0), std::to_string(summary ? loot[1].size() : 0),
                   std::to_string(summary ? loot[2].size() : 0), std::to_string(summary ? loot[3].size() : 0),
                   std::to_string(summary ? letters : 0), std::to_string(pictureId), "4", "Close"});
        std::array<std::string, 7> list{rank, "0", "0", "", "", "", ""};
        const auto text = [this](i32 id) { return StringStruct::textOf(object, 0, id, -1); };
        if (!summary && known) {
            if (category_ == 4) {
                list[1] = "5";
                list[2] = std::to_string(letters);
                list[3] = letters ? text(0x1D) : "0 " + text(10);
            } else {
                // 0x10229820: the filter's own list (local_cc[filter]): 0 the guns, 1 the ammunition,
                // 2 the supplies (the various, loot[3], are only counted in the summary)
                const auto& entries = loot[size_t(category_)];
                list[1] = std::to_string(category_ + 2);
                list[2] = std::to_string(entries.size());
                if (entries.empty()) list[3] = "0 " + text(10);
                for (size_t i = 0; i < std::min<size_t>(3, entries.size()) && scanner; ++i) {
                    list[3 + i] = scanner->itemName(entries[i].first, true);
                    if (category_ == 1) list[3 + i] += " x" + std::to_string(entries[i].second);
                }

                if (entries.size() > 3) list[6] = text(0x1B);
            }
        }

        event("displayWardLootListEvent", list);
        if (i32(row) == popup_) {
            event<3>("setCCTVPopupEvent", {wardName, areaName(level), text(letters ? 0x1D : 0x1C)});
            for (size_t kind = 0; kind < loot.size(); ++kind) {
                const std::string id = std::to_string(kind + 1);
                event<1>("CCTVPopupItemRemover", {id});
                if (!scanner) continue;
                for (const auto& [type, count] : loot[kind]) {
                    std::string name = scanner->itemName(type, true);
                    if (kind == 1) name += " x" + std::to_string(count);
                    event<2>("CCTVPopupItemAdder", {id, name});
                }
            }
        }

        auto& pinClip = clips_[kPin1 + row * 2];
        pinClip.visibleSet(known);
        pinClip.framePlaySet(level == pin ? 1 : 2, false);
        clips_[kArea1 + row * 2].visibleSet(exists);
        clips_[kArea1 + row * 2].framePlaySet(row == row_ ? 2 : 1, false);
    }

    clips_[kAll].visibleSet(true);
    clips_[kAmmo].visibleSet(true);
    clips_[kVarious].visibleSet(true);
    clips_[kWeapon].visibleSet(true);
    clips_[kLetters].visibleSet(lettersUnlocked_);

    // 0x10227FC0: each picto's frame, 1 lit for its filter else 2 (+0x294 all -1, +0x298 ammunition 1,
    // +0x29C Letters of Dee 4, +0x2A0 supplies 2, +0x2A4 guns 0)
    for (const auto& [clip, id] : {std::pair{kAll, -1}, {kWeapon, 0}, {kAmmo, 1}, {kVarious, 2}, {kLetters, 4}})
        clips_[clip].framePlaySet(category_ == id ? 1 : 2, false);
    clips_[kLeft].visibleSet(wards_.size() > 1);
    clips_[kRight].visibleSet(wards_.size() > 1);
    clips_[kPopup].visibleSet(popup_ >= 0);
    clips_[kPopupPin].visibleSet(popup_ >= 0);
    if (popup_ >= 0) clips_[kPopupPin].framePlaySet(areas_[size_t(popup_)].level == pin ? 1 : 2, false);
    for (size_t kind = 0; kind < 4; ++kind) clips_[kPopupGuns + kind].visibleSet(popup_ >= 0);
    for (auto& clip : clips_) clip.update(0);
}

void APP_CCTV::pictoFrames(i32 (&out)[5]) const {
    for (size_t i = 0; i < 5; ++i) out[i] = clips_[std::array{kAll, kWeapon, kAmmo, kVarious, kLetters}[i]].frame();
}

void APP_CCTV::popupSet(i32 row) {
    // 0x10229040 / 0x10227E30
    popup_ = row;
    audio_.playItem(row < 0 ? 13 : 12, false, nullptr, 0, false, 0xFFFFFFFFu);
    if (row >= 0) {
        clips_[kPopup].framePlaySet(2, true);

        // 0x10229040 resets the popup's four list positions before sending its contents.
        constexpr f32 kListY[] = {163.2f, 212, 260, 308};
        for (size_t i = 0; i < 4; ++i) clips_[kPopupGuns + i].positionSet(235.4f, kListY[i]);
    }

    screenRefresh();
}

void APP_CCTV::popupListsAnimate() {
    // 0x1022A330, from 0x10225110 when no press ended the popup or pinned: each of the four lists
    // (+0x2D4..+0x2E0, the flags +0x1C4..+0x1C7) whose width, read again from FIRe, passes its limit
    // (442.4; 85 more for the second list) moves 1.6 a frame and turns back at the ends of its range.
    // The 85 and 48 are the DRC layout's centring ((854 - 684) / 2, (480 - 384) / 2) the position
    // call adds to every move; the position it sets is the one the next frame reads (0x10125500 marks
    // the place set and nothing clears it), so the offset adds up: the original's, kept. Whether a
    // shipped popup list is ever wider than its limit isn't measured (docs/deviations.md T286)
    constexpr f32 kOffsetX = (854.0f - 684.0f) * 0.5f, kOffsetY = (480.0f - 384.0f) * 0.5f;
    constexpr f32 kStep = 1.6f, kLimit = 442.4f, kRight = kOffsetX + 154.4f, kLeft = 150.4f;

    for (size_t i = 0; i < 4; ++i) {
        HudElement& list = clips_[kPopupGuns + i];
        list.sizeForget();  // 0x10125420
        f32 width = 0, height = 0;
        list.sizeGet(&width, &height);  // 0x101254E0
        const f32 limit = i == 1 ? kOffsetX + kLimit : kLimit;
        if (!(limit < width)) continue;
        list.placeKnow();
        const f32 y = list.y();
        list.placeKnow();
        const f32 x = listBack_[i] ? list.x() + kStep : list.x() - kStep;
        list.positionSet(x + kOffsetX, y + kOffsetY);  // vt+4
        list.placeKnow();
        if (list.x() > kRight) {
            listBack_[i] = false;
        } else {
            list.placeKnow();
            if (kLeft - (width - kLimit) + kOffsetX > list.x()) listBack_[i] = true;
        }
    }
}

void APP_CCTV::pinToggle(i32 level) {
    // 0x10224550 / 0x10225110 -> 0x10228FE0: replace or remove the pin, with a quick
    // view only for a newly placed pin. APPMacroMap already captures visible pins in the profile.
    auto* map = manager_ ? manager_->macroMap() : nullptr;
    if (!map) return;
    const i32 previous = map->firstPin();
    if (previous != -1) map->pinSet(previous, false);
    if (level != previous) {
        manager_->macroMapQuickView(level);
        map->pinSet(level, true);
    }

    screenRefresh();
}

bool APP_CCTV::pressed(Clip clip) const { return zones_[clip] < kNoZone && controller_->zonePressed(zones_[clip]); }

void APP_CCTV::update(f32 dt) {
    // 0x10225110, with the close request from 0x10225B80.
    DRCApplication::update(dt);
    if (!on() || !controller_ || closeAsked_) return;
    iconsUpdate();
    const bool back = controller_->menuPressed(0x119) || g_AIFunctionTable->IO_KeyboardKeyJustPressed(0x1B) != 0 ||
                      (manager_ && manager_->buttonReleased(0, 2));
    if (popup_ >= 0) {
        if (back || pressed(kPopupBack))
            popupSet(-1);
        else if (pressed(kPopupPin) || controller_->menuPressed(0x101))
            pinToggle(areas_[size_t(popup_)].level);
        else
            popupListsAnimate();  // 0x10225B6E

        return;
    }

    if (back) {
        m_status = 2;
        closeAsked_ = true;
        return;
    }

    if (pressed(kLeft))
        wardMove(-1);
    else if (pressed(kRight))
        wardMove(1);

    // 0x10224550: W/S and A/D enter through the menu stick (0x110) on PC.
    const auto& ai = *g_AIFunctionTable;
    rowMoveTimer_ = ai.MTH_FloatBlend(rowMoveTimer_, 50.0f, dt * 3.0f);
    wardMoveTimer_ = ai.MTH_FloatBlend(wardMoveTimer_, 50.0f, dt * 3.0f);
    core::Vec3 stick;
    if (controller_->menuStick(&stick) && core::dot(stick, stick) > 0.64f) {
        if (wardMoveTimer_ > 40 && std::abs(stick.x) > 0.7f && wards_.size() > 1) {
            wardMove(stick.x > 0 ? 1 : -1);
            wardMoveTimer_ = 0;
        }

        if (rowMoveTimer_ > 20 && std::abs(stick.y) > 0.7f && !areas_.empty()) {
            const auto row = size_t(std::clamp(i32(row_) + (stick.y > 0 ? -1 : 1), 0, i32(areas_.size() - 1)));
            if (row != row_) {
                row_ = row;
                rowMoveTimer_ = 0;
                audio_.playItem(11, false, nullptr, 0, false, 0xFFFFFFFFu);
                screenRefresh();
            }
        }
    }

    if (row_ < areas_.size() && areas_[row_].scanned) {
        if (controller_->menuPressed(0x101)) {
            pinToggle(areas_[row_].level);
            return;
        }

        if (controller_->menuPressed(0x103)) {
            popupSet(i32(row_));
            return;
        }
    }

    // 0x10224550: C (0x11B) steps the filter to the one before, else V (0x11C) to the one after, clamped
    // (no wrap) to the summary at the start and to the supplies, or the Letters of Dee once unlocked
    // (+0x1C9), at the end; the filters run -1, 0, 1, 2, 4 (the pictos left to right: all, guns,
    // ammunition, supplies, Letters of Dee), the previous of 4 being 2 and the next of 2 being 4 (3 isn't
    // a filter). The pictos' zones (0x10225110: +0x178 -1, +0x17C 1, +0x180 4, +0x184 2, +0x188 0, built
    // from the clips +0x294, +0x298, +0x29C, +0x2A0, +0x2A4 by 0x10226230) pick theirs.
    constexpr std::pair<Clip, i32> kFilters[] = {{kAll, -1}, {kWeapon, 0}, {kAmmo, 1}, {kVarious, 2}, {kLetters, 4}};
    i32 filter = category_;
    const size_t count = std::size(kFilters) - (lettersUnlocked_ ? 0 : 1);
    const size_t at = size_t(std::find_if(std::begin(kFilters), std::end(kFilters),
                                          [this](const auto& f) { return f.second == category_; }) -
                             std::begin(kFilters));

    if (controller_->menuPressed(0x11B)) {
        if (at > 0) filter = kFilters[at - 1].second;
    } else if (controller_->menuPressed(0x11C)) {
        if (at + 1 < count) filter = kFilters[at + 1].second;
    }

    for (size_t i = 0; i < count; ++i)
        if (pressed(kFilters[i].first)) filter = kFilters[i].second;
    if (filter != category_) {
        category_ = filter;
        audio_.playItem(10, false, nullptr, 0, false, 0xFFFFFFFFu);
        screenRefresh();
        return;
    }

    constexpr Clip kAreaButtons[] = {kArea1, kArea2, kArea3};
    constexpr Clip kPinButtons[] = {kPin1, kPin2, kPin3};
    for (size_t row = 0; row < std::min<size_t>(3, areas_.size()); ++row) {
        if (!areas_[row].scanned) continue;
        if (pressed(kPinButtons[row])) {
            pinToggle(areas_[row].level);
            return;
        }

        if (pressed(kAreaButtons[row])) {
            popupSet(i32(row));
            return;
        }
    }
}

}  // namespace rabbids
