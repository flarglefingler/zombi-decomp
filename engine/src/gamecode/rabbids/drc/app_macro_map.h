#pragma once

#include <array>
#include <vector>

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPMacroMap (hash 0xFFCCC823, size 0x1500, registration 0x10218430, constructor
// 0x10212E90, vtable 0x10340618; DRC_APPMacromap.obj in _kit_PC_weapons, the DRC manager's
// application 24): the GamePad's map of London, its 20 levels (the areas, two each: outside and
// inside) and 10 links between them, the shelters, the sewers' manholes, the current place, and the
// new area's banner on the TV. What's mirrored: the reflected tables, the scripts' state (the reset
// 0x10218230 and the methods) and the banner; the screen (its elements dps_macromap_*, the
// positions, the shortcuts' travel through the game manager's shortcut list, the quick view
// m_QuickViewModeDuration) isn't (docs/deviations.md T89). docs/gameplay/flow/macro_map.md.
namespace rabbids {

class APPMacroMap final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPMacroMap";
    static constexpr i32 kLevels = 20, kLinks = 10;

    explicit APPMacroMap(const reflx::View& values);
    // 0x10218430's methods (vt+0x28; app_macro_map_methods.cpp)
    static void methodsRegister();

    // vt+0x10 (0x10218230): the base's reset (0x101CF890); every level's flags, the links and the
    // regions cleared; the current place, +0x7B8, +0x7BC, +0x7C0 none (20); the pending place (+0x1A4,
    // +0x1A8 20) and link (+0x1AC, +0x1B0 10) cleared; (the screen's fields: [I] not mirrored)
    void zd_Reset() override;

    // 0x102153B0: the current place: the old one's current flag off, the new one (+0x7B0) visited and
    // current, its region (0x10215430) on, and its notice pending (+0x1A4, +0x1A8)
    void currentPlaceSet(i32 level);
    // 0x10213E70: a link below 10 open (+0x6B8 + 8 × link) and its notice pending (+0x1AC, +0x1B0)
    void linkSet(i32 link);
    // 0x10213EE0: a level below 20's manhole (+0x1CC)
    void sewerSet(i32 level);
    // 0x10213F40: the shelter (20: the current place): a level below 20's flag (+0x1D4) and the
    // shelter (+0x7B4)
    void shelterSet(i32 level);
    // 0x10213FB0: the banner on the TV's HUD (FIRe's player 4, newAreaDisplayEvent): the area's and the
    // sub-area's texts, the m_areaList entries of their values (_textID, 0 without one), the
    // macro map's object's text file 0 ("%ls", 127 characters at most)
    void newAreaShow(i32 area, i32 subArea);
    // Test_IsManholeOpened (0x10215A80) {level}: below 20, with the game manager, its shortcut of the
    // level's map (m_LevelToMapId; 0x101B3520 on the game manager's shortcut list: the entry of that
    // map opened, +0x14). [I] The shortcut list isn't mirrored: false
    bool manholeOpened(i32 level) const;

    i32 currentPlace() const { return currentPlace_; }  // +0x7B0
    // A link's open flag (+0x6B8 + 8 × link), false past the ten ([I] the exe's readers take a
    // link below 10 as it is, a negative one reading before the table: none in the data)
    bool linkOpen(i32 link) const { return 0 <= link && link < kLinks && links_[size_t(link)]; }
    // 0x10215910(lost): the lost mission items' place (+0x7C0) the current place, else none (20)
    void lostItemsMark(bool lost) { lostItemsPlace_ = lost ? currentPlace_ : kLevels; }
    i32 lostItemsPlace() const { return lostItemsPlace_; }
    // 0x10214990: a level visited (+0x1B4 + 0x40 × level, 1); [I] past the 20 levels the DLL reads on: false
    bool visited(i32 level) const { return level >= 0 && level < kLevels && levels_[size_t(level)].visited; }

private:
    struct Level {
        bool visited = false;  // +0x1B4 + 0x40 × level
        bool current = false;  // +0x1C4
        bool sewer = false;    // +0x1CC
        bool shelter = false;  // +0x1D4
    };
    struct NewArea {
        i32 subArea = 0;  // m_newSubArea (an EnumRef's value)
        i32 textId = 0;   // _textID
    };
    struct MapLevel {
        i32 mapId = 0;  // m_MapId
        i32 level = 0;  // m_MacroMapLevel
    };

    f32 quickViewModeDuration_ = 0;           // +0xD8 m_QuickViewModeDuration
    std::vector<MapLevel> mapIdToLevel_;      // +0xDC m_MapIdToLevel
    std::array<i32, kLevels> levelToMapId_{}; // +0xEC m_LevelToMapId (EnumRefs' values)
    std::vector<NewArea> areas_;              // +0x18C m_areaList (+0x190, count +0x194)
    bool placePending_ = false;               // +0x1A4
    i32 placeNotice_ = kLevels;               // +0x1A8
    bool linkPending_ = false;                // +0x1AC
    i32 linkNotice_ = kLinks;                 // +0x1B0
    std::array<Level, kLevels> levels_{};
    std::array<bool, kLinks> links_{};        // +0x6B8 + 8 × link
    std::array<bool, 10> regions_{};          // +0x704 + 8 × region
    i32 currentPlace_ = kLevels;              // +0x7B0
    i32 shelter_ = 0;                         // +0x7B4 ([I] 0: neither the constructor nor the reset sets it)
    i32 lostItemsPlace_ = kLevels;            // +0x7C0: the lost mission items' (0x10215910)
};

}  // namespace rabbids
