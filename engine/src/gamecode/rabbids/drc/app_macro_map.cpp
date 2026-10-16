#include "rabbids/drc/app_macro_map.h"

#include "rabbids/flow/key_by_mission.h"
#include "rabbids/hud/string_format.h"
#include "rabbids/interfaces.h"
#include "rabbids/string_struct.h"

namespace rabbids {

APPMacroMap::APPMacroMap(const reflx::View& values) : DRCApplication(values) {
    // 0x10212E90 and the reflected fields (0x10218430). (The screen's fields, the positions: [I])
    quickViewModeDuration_ = values.f32Field("m_QuickViewModeDuration").value_or(0.0f);
    for (size_t i = 0, n = values.arraySize("m_MapIdToLevel"); i < n; i++) {
        const reflx::View e = values.element("m_MapIdToLevel", i);
        mapIdToLevel_.push_back({zd_EnumValue(e, "m_MapId"), e.i32Field("m_MacroMapLevel").value_or(0)});
    }
    for (size_t i = 0, n = values.arraySize("m_LevelToMapId"); i < n && i < size_t(kLevels); i++)
        levelToMapId_[i] = values.element("m_LevelToMapId", i).i32Field("m_value").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_areaList"); i < n; i++) {
        const reflx::View e = values.element("m_areaList", i);
        areas_.push_back({zd_EnumValue(e, "m_newSubArea"), i32(e.u32Field("_textID").value_or(0))});
    }
}

void APPMacroMap::zd_Reset() {
    // 0x10218230
    DRCApplication::zd_Reset();
    levels_ = {};
    links_ = {};
    regions_ = {};
    currentPlace_ = kLevels;
    lostItemsPlace_ = kLevels;  // +0x7C0
    placePending_ = false;
    placeNotice_ = kLevels;
    linkPending_ = false;
    linkNotice_ = kLinks;
}

void APPMacroMap::currentPlaceSet(i32 level) {
    // 0x102153B0
    // ([I] a negative level: the DLL writes before the table (signed tests); not written here)
    if (0 <= currentPlace_ && currentPlace_ < kLevels) levels_[size_t(currentPlace_)].current = false;
    currentPlace_ = level;
    if (0 <= level && level < kLevels) {
        levels_[size_t(level)].visited = true;
        levels_[size_t(level)].current = true;
    }
    // 0x10215430: the level's region (levels 0 | 1, 2 | 3, 4, 5 | 6, 7 | ... | 18, 19)
    if (0 <= level && level < kLevels) regions_[size_t(level == 0 ? 0 : level <= 2 ? 1 : level <= 5 ? 2 : (level / 2))] = true;
    if (currentPlace_ < kLevels) {
        placePending_ = true;
        placeNotice_ = currentPlace_;
    }
}

void APPMacroMap::linkSet(i32 link) {
    // 0x10213E70 (unsigned: a negative link is past the ten)
    if (u32(link) < u32(kLinks)) {
        links_[size_t(link)] = true;
        linkPending_ = true;
        linkNotice_ = link;
    }
}

void APPMacroMap::sewerSet(i32 level) {
    // 0x10213EE0
    if (u32(level) < u32(kLevels)) levels_[size_t(level)].sewer = true;
}

void APPMacroMap::shelterSet(i32 level) {
    // 0x10213F40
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
        for (const NewArea& a : areas_)
            if (a.subArea == value) return a.textId;
        return 0;
    };
    const std::string a = zd_FormatW(0x80, 0x7F, "%s", StringStruct::textOf(object, 0, textId(area), 0).c_str());
    const std::string s = zd_FormatW(0x80, 0x7F, "%s", StringStruct::textOf(object, 0, textId(subArea), 0).c_str());
    if (g_FIRe_FIRe_Interface) {
        const char* argv[2] = {a.c_str(), s.c_str()};
        g_FIRe_FIRe_Interface->zd_EventCall(4, "newAreaDisplayEvent", 2, argv);
    }
}

bool APPMacroMap::manholeOpened(i32 level) const {
    // 0x10215A80
    if (kLevels - 1 < level) return false;
    (void)levelToMapId_;
    return false;
}

}  // namespace rabbids
