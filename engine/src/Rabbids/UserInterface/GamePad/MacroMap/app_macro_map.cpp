// rabbids::APPMacroMap: its tables, the scripts' and the game's state (the places, the links, the sewers,
// the shelters, the pins), the travel's manhole and the new area's banner (docs/gameplay/flow/macro_map.md).
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Flow/key_by_mission.h"
#include "Rabbids/Flow/Loading/shortcut_loading.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/StringStruct.h"

namespace Rabbids {

APPMacroMap::APPMacroMap(const reflx::View& values) : DRCApplication(values) {
    // 0x10212E90 and the reflected fields (0x10218430); the scrolls' and the navigation's tables are
    // the constructor's constants (app_macro_map_tables.h)
    m_QuickViewModeDuration = values.i32Field("m_QuickViewModeDuration").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_MapIdToLevel"); i < n; i++) {
        const reflx::View e = values.element("m_MapIdToLevel", i);
        m_MapIdToLevel.push_back({enumValue(e, "m_MapId"), e.i32Field("m_MacroMapLevel").value_or(0)});
    }

    for (size_t i = 0, n = values.arraySize("m_LevelToMapId"); i < n && i < size_t(kLevels); i++)
        m_LevelToMapId[i] = values.element("m_LevelToMapId", i).i32Field("m_value").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_areaList"); i < n; i++) {
        const reflx::View e = values.element("m_areaList", i);
        m_areaList.push_back({enumValue(e, "m_newSubArea"), i32(e.u32Field("_textID").value_or(0))});
    }
}

APPMacroMap::~APPMacroMap() = default;  // 0x10213810: the elements (unique_ptr)

void APPMacroMap::currentPlaceSet(i32 level) {
    // 0x102153B0
    // ([I] a negative level: the DLL writes before the table (signed tests); not written here)
    if (0 <= currentPlace_ && currentPlace_ < kLevels) levels_[size_t(currentPlace_)].current = false;
    currentPlace_ = level;
    if (0 <= level && level < kLevels) {
        levels_[size_t(level)].visited = true;
        levels_[size_t(level)].current = true;
    }

    regionOn(currentPlace_);  // 0x10215430
    if (currentPlace_ < kLevels) {
        placePending_ = true;
        placeNotice_ = currentPlace_;
    }
}

void APPMacroMap::regionOn(i32 level) {
    // 0x10215430: the level's region's name on (levels 0 | 1, 2 | 3, 4, 5 | 6, 7 | ... | 18, 19)
    if (0 <= level && level < kLevels)
        regions_[size_t(level == 0 ? 0 : level <= 2 ? 1 : level <= 5 ? 2 : (level / 2))].on = true;
}

void APPMacroMap::linkSet(i32 link) {
    // 0x10213E70 (unsigned: a negative link is past the ten)
    if (u32(link) < u32(kLinks)) {
        links_[size_t(link)].open = true;
        linkPending_ = true;
        linkNotice_ = link;
    }
}

void APPMacroMap::sewerSet(i32 level) {
    // 0x10213EE0
    if (u32(level) < u32(kLevels)) levels_[size_t(level)].sewer = true;
}

void APPMacroMap::shelterSet(i32 level) {
    // 0x10213F40 (0x10215A10 the same)
    if (level == kLevels) level = currentPlace_;
    if (level < kLevels) {
        // ([I] a negative level: the DLL writes before the table; ignored)
        if (level >= 0) levels_[size_t(level)].shelter = true;
        shelter_ = level;
    }
}

void APPMacroMap::newAreaShow(i32 area, i32 subArea) {
    // 0x10213FB0: the first m_areaList entry of each value (its _textID, 0 without one)
    auto textId = [this](i32 value) {
        for (const NewArea& a : m_areaList)
            if (a.subArea == value) return a.textId;
        return 0;
    };

    const std::string a = formatW(0x80, 0x7F, "%s", StringStruct::textOf(object, 0, textId(area), 0).c_str());
    const std::string s = formatW(0x80, 0x7F, "%s", StringStruct::textOf(object, 0, textId(subArea), 0).c_str());
    if (g_FIRe_FIRe_Interface) {
        const char* argv[2] = {a.c_str(), s.c_str()};
        g_FIRe_FIRe_Interface->eventCall(4, "newAreaDisplayEvent", 2, argv);
    }
}

bool APPMacroMap::manholeOpened(i32 level) const {
    // 0x10215A80
    if (kLevels - 1 < level) return false;
    const GameManager* gm = GameManager::instance();

    // ([I] a negative level: the DLL reads before the table; none in the data)
    return gm && 0 <= level && gm->shortcutDiscovered(m_LevelToMapId[size_t(level)]);  // 0x101B3520
}

void APPMacroMap::sewersSet(i32 mapId, bool on) {
    // 0x102159D0
    for (i32 i = 0; i < kLevels; i++)
        if (m_LevelToMapId[size_t(i)] == mapId) levels_[size_t(i)].sewer = on;
}

bool APPMacroMap::currentPlaceSewer() const {
    // 0x102141B0 ([I] a negative place: the DLL reads before the table)
    return 0 <= currentPlace_ && currentPlace_ < kLevels && levels_[size_t(currentPlace_)].sewer;
}

void APPMacroMap::pinSet(i32 level, bool on) {
    // 0x10215960
    if (u32(level) < u32(kLevels)) levels_[size_t(level)].pin = on;
}

i32 APPMacroMap::firstPin() const {
    // 0x10214260
    for (i32 i = 0; i < kLevels; i++)
        if (levels_[size_t(i)].pin) return i;
    return -1;
}

bool APPMacroMap::regionVisited(i32 region) const {
    // 0x102141D0: the levels' visited flags (+0x1B4) into a vector, then 0x10214860 by the region: 1
    // levels 1, 2; 2 levels 3..5; 3 levels 6, 7; ... 9 levels 18, 19; another (0) always
    auto v = [this](i32 l) { return levels_[size_t(l)].visited; };

    switch (region) {
        case 1:
            return v(1) || v(2);
        case 2:
            return v(3) || v(5) || v(4);
        case 3:
            return v(6) || v(7);
        case 4:
            return v(9) || v(8);
        case 5:
            return v(11) || v(10);
        case 6:
            return v(12) || v(13);
        case 7:
            return v(14) || v(15);
        case 8:
            return v(16) || v(17);
        case 9:
            return v(18) || v(19);
        default:
            return true;
    }
}

void APPMacroMap::travelOpen(OBJ* o) {
    // 0x102AC9A0's part: travelling, the manhole kept (+0x8C4, 0x1000B810)
    travel_ = true;
    manhole_ = o ? g_AIFunctionTable->OBJ_ObjRefGet(o) : nullptr;
}

void APPMacroMap::travelClose() {
    // 0x10215A40: with the manhole and travelling, its rabbids::ShortcutLoading (0x10212C40) told
    // vt+0xF8(0x100002D)
    OBJ* o = manhole_ ? g_AIFunctionTable->SCR_ObjRefResolve(manhole_) : nullptr;
    if (o && travel_)
        if (ShortcutLoading* s = instanceOf<ShortcutLoading>(o)) s->animToPlaySet(0x100002D);
    travel_ = false;
    manhole_ = nullptr;  // (released)
}

}  // namespace Rabbids
