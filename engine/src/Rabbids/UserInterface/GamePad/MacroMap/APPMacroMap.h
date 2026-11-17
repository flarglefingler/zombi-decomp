#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::APPMacroMap (hash 0xFFCCC823, size 0x1500, registration 0x10218430, constructor
// 0x10212E90, vtable 0x10340618; DRC_APPMacromap.obj in _kit_PC_weapons, the DRC manager's
// application 24, of group 1: the carousel's "6"): the GamePad's map of London, on PC the TV's GamePad
// screen (FIRe's player 2, HUD_COMMANDER: dps_macro_map_content and its dps_<area>_* clips). Its 20
// levels (the areas, two each: outside and inside) and 10 links between them, the shelters, the
// sewers' manholes, the current place, the scroll and the drag's inertia, the travel through a
// manhole (the popup, the choice by the stick or a tap, the game manager's shortcut list's state
// loaded), the quick view and the new area's banner on the TV. docs/gameplay/flow/macro_map.md.
namespace Rabbids {

class HudDrc;
class HudElement;
struct MacromapState;

class APPMacroMap final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPMacroMap";

    // The map's counts: the levels (the areas, two each: outside and inside), the links between areas and the regions
    // (one name per area)
    static constexpr i32 kLevels = 20;
    static constexpr i32 kLinks = 10;
    static constexpr i32 kRegions = 10;

    explicit APPMacroMap(const reflx::View& values);

    // 0x10213810: its elements freed
    ~APPMacroMap() override;

    // 0x10218430's methods (vt+0x28; APPMacroMap.cpp)
    static void methodsRegister();

    // --- Its life (APPMacroMap.cpp) ---
    // vt+0x10 (0x10218230): the base's reset (0x101CF890); not ready, the scroll and the content's
    // size 0, not shown, the zone not pressed; every level's visited, current, sewer, shelter and pin
    // flags, the links and the regions cleared; the current place, the zombie's, the objective's and
    // the lost items' none (20); neither the travel nor the quick view; the popup closed, no destination,
    // the quick view's level none, the touch's zone none (0x80); the pending place (+0x1A4, +0x1A8 20)
    // and link (+0x1AC, +0x1B0 10) cleared; the popup's choice and timer 0. The elements stay
    void reset() override;

    // vt+0x1C (0x10217C30): the key guide (vt+0x64), the popup's close flag (+0x8AD) cleared, the
    // readiness kept once (vt+0x80, +0x754); shown (+0x784) while on or asked (0x102ABF60); outside the
    // quick view, on and not asked: the input (0x10216770), or past a second of the travel (+0x8B6,
    // +0x8B8) the shortcut list's item of the destination's map (0x101B32E0): the travel's close
    // (0x102ACCF0), its m_TargetMapByMission's state ("GameManager shortcut list", 0x101B1F40), the save's
    // snapshot (0x101C0020) and the level change to it (0x101A0C00, mode 3); the drag's inertia (+0x1440:
    // the scroll moved by the velocity, which blends to 0 at 4 a second, stopped below 9); shown, the
    // screen (0x10215B00), and in the quick view past m_QuickViewModeDuration done (+0xD0's 1) and the
    // manager's quick view closed (0x102ACCA0)
    void update(f32 dt) override;

    // vt+0x70 (0x10215500): the base's (0x101CF350); the travel's choice (+0x8B6) and the popup cleared.
    // On: the selection the current place (+0x8BC), no move, no stick direction, the manager's elements
    // for it (0x102AF880), no drag samples, no inertia; travelling (+0x8B4): the HUD's GamePad health
    // bar hidden (its +0x14, 0x10098A80(0)), the time (+0x79C), the popup's text, yes and no at frame 1,
    // its content at 2, hidden, the full-screen touch zone (0x10196AF0, +0x7F4) and the sewer buttons'
    // places read (+0x7F8); else in the quick view its start time (+0x144C); the scroll the current
    // place's (or the quick view's level's) position. Off: the manager's travel and quick view asks
    // (+0x6C1, +0x6C2) cleared; travelling: the health bar shown, the zone freed; neither mode
    void activeSet(bool on) override;

    // vt+0x80 (0x10214280): the base's readiness (0x101CF0B0), the game player's actor with an
    // inventory, the HUD's GamePad part (+0x758), the DRC manager (+0x94) with its dps_macro_map; its
    // controller (+0xA0), the content's size (FIRe vt+0x94 on dps_macro_map: +0x774, +0x778), the
    // elements made once (0x101252B0 on player 2, vt+0x14): each level's part, zombie, objective, glow,
    // sewer, sewer button (updated once), shelter, shelter flag and pin, each link's, each region's
    // name, the screen frame, the mask, the black background, the popup, its content, text, yes and
    // no, the back button; the popup closed, its choice and timer 0
    bool ready() override;

    // vt+0x64 (0x102166A0), the key guide: while on, outside the quick view: slot 0 action 2 when
    // travelling with the selection's shortcut discovered and not the current place (else 0), slot 3
    // action 1, slots 5 and 6 actions 11 and 12 but travelling (0), shown; in the quick view hidden
    void iconsUpdate() override;

    // vt+0xA4 (0x10213AF0): travelling (+0x8B4): the manager's update leaves the touch to it
    bool vtA4() const override { return travel_; }

    // --- The scripts' and the game's state (APPMacroMap.cpp) ---
    // 0x102153B0: the current place: the old one's current flag off, the new one (+0x7B0) visited and
    // current, its region (0x10215430) on, and its notice pending (+0x1A4, +0x1A8)
    void currentPlaceSet(i32 level);

    // 0x10213E70: a link below 10 open (+0x6B8 + 8 × link) and its notice pending (+0x1AC, +0x1B0)
    void linkSet(i32 link);

    // 0x10213EE0: a level below 20's manhole (+0x1CC)
    void sewerSet(i32 level);

    // 0x10213F40 / 0x10215A10 (the death's bookkeeping 0x101A03E0, the bed's 0x100F5150): the shelter
    // (20: the current place): a level below 20's flag (+0x1D4) and the shelter (+0x7B4)
    void shelterSet(i32 level);

    // 0x10213FB0: the banner on the TV's HUD (FIRe's player 4, newAreaDisplayEvent): the area's and the
    // sub-area's texts, the m_areaList entries of their values (_textID, 0 without one), the
    // macro map's object's text file 0 ("%ls", 127 characters at most)
    void newAreaShow(i32 area, i32 subArea);

    // Test_IsManholeOpened (0x10215A80) {level}: below 20, with the game manager, its shortcut list's
    // item of the level's map (m_LevelToMapId) discovered (0x101B3520)
    bool manholeOpened(i32 level) const;

    // 0x102159D0 (a shortcut's discovery or lock, 0x101B38D0 / 0x101B3370): the sewer flag (+0x1CC) of
    // each level of that map
    void sewersSet(i32 mapId, bool on);

    // 0x102141B0 (the scanner's 0x4C type, 0x101DAB00 / 0x101DB2B0): the current place's sewer flag
    bool currentPlaceSewer() const;

    // 0x10214990: a level's visited flag (+0x1B4)
    bool visited(i32 level) const { return 0 <= level && level < kLevels && levels_[size_t(level)].visited; }

    // 0x10215960: a level below 20's pin (+0x1E8)
    void pinSet(i32 level, bool on);

    // 0x10214260: the first level with its pin, −1 for none
    i32 firstPin() const;

    // 0x10215940: the objective's place (+0x7BC; none: 20)
    void objectivePlaceSet(i32 level, bool on) { objectivePlace_ = on ? level : kLevels; }

    // 0x10215910(lost) (the quest items' lost mission items, 0x10210D20 / 0x10210870's 0x204): the lost
    // items' place (+0x7C0, the save's missionItemsLevel) the current place, else none (20: the
    // objectives shown each level's by the mission manager, 0x102E6E20)
    void lostItemsMark(bool lost) { lostItemsPlace_ = lost ? currentPlace_ : kLevels; }
    i32 lostItemsPlace() const { return lostItemsPlace_; }

    // 0x10215980: the zombie's place (+0x7B8): none (20), or the current place's
    void zombiePlaceSet(bool none) { zombiePlace_ = none ? kLevels : currentPlace_; }

    // 0x102159B0 (the manager's 0x102AC930): the quick view (+0x8B5) and its level (+0x1454)
    void quickViewSet(bool on, i32 level) {
        quickView_ = on;
        quickViewLevel_ = level;
    }

    // 0x102AC9A0's part: travelling (+0x8B4) from the manhole `object` (+0x8C4, 0x1000B810)
    void travelOpen(OBJ* object);

    // 0x102ACCF0's part (and the close button's, 0x102AD010): the manhole told (0x10215A40: its
    // rabbids::ShortcutLoading's vt+0xF8(0x100002D), while travelling), not travelling, the manhole let go
    void travelClose();

    // 0x10214850: the popup shown (+0x8AC)
    bool popupShown() const { return popup_; }

    // 0x10217C20: the popup closed this frame (+0x8AD)
    bool popupClosed() const { return popupClosed_; }
    bool travel() const { return travel_; }          // +0x8B4
    bool quickView() const { return quickView_; }    // +0x8B5
    bool travelling() const { return travelling_; }  // +0x8B6: the travel chosen
    i32 currentPlace() const { return currentPlace_; }  // +0x7B0
    i32 selection() const { return selection_; }        // +0x8BC (tools)
    i32 destination() const { return destination_; }    // +0x1444 (tools)
    i32 popupChoice() const { return popupChoice_; }    // +0x19C (tools)
    Gear::Vec3 scroll() const { return {scrollX_, scrollY_, 0}; }  // +0x75C, +0x760 (tools)
    i32 shelter() const { return shelter_; }                         // +0x7B4 (tools)
    bool sewer(i32 level) const { return levels_[size_t(level)].sewer; }          // +0x1CC (tools)
    bool shelterFlag(i32 level) const { return levels_[size_t(level)].shelter; }  // +0x1D4 (tools)

    // --- The save (APPMacroMap.cpp) ---
    // 0x10214E90 (the snapshot's 0x101BFD50 -> 0x101BFC00): the levels' visited, shelter, sewer and
    // pin flags (twenty each), the links (ten), the regions' names (ten), the zombie's place, the
    // objective's, the lost items', the shelter and the current place
    void stateRecord(MacromapState& out) const;

    // 0x10214A30 (the player state's load 0x101BE380 -> 0x101BE220): each non-empty level array's
    // twenty flags, the links and names it has; with pins, the places too (the current one none, no
    // level current); then the place and the link set before it (+0x1A4, +0x1AC) again, both cleared
    void stateRestore(const MacromapState& in);

    // A link's open flag (+0x6B8 + 8 × link), false past the ten ([I] the exe's readers take a
    // link below 10 as it is, a negative one reading before the table: none in the data)
    bool linkOpen(i32 link) const { return 0 <= link && link < kLinks && links_[size_t(link)].open; }

private:
    // --- The screen (AppMacroMapScreen.cpp) ---
    // 0x10215B00: the scroll kept (0x10213B00); the manager's dps_macro_map_content at the scroll + (85,
    // 48) (its y outside the travel and the quick view the carousel's 0x102AAF80, 1, × 384 + the scroll's
    // − 384); the screen frame and the black background at (85, 48); each level's part shown when
    // visited, its objective by the lost items' place (+0x7C0: none, the mission manager's 0x102E6E20; else
    // that level), its zombie on the zombie's place (+0x7B8), its glow when current, its sewer
    // when a manhole and visited, its sewer button when also travelling (frame 1 on the current place or
    // without a discovered shortcut; else 2 on the selection at its choice (+0x8BC, without a
    // destination) or the destination, 3 the others), its shelter, its shelter flag on the shelter
    // (+0x7B4), its pin; the elements updated; each link's shown when open, each region's name when one
    // of its levels was visited (0x102141D0); the frame shown; the popup with its content (frame the
    // destination + 2), text, yes and no (frames 2 / 1 by the choice) while shown and travelling; the
    // mask and the black background shown; the back button while travelling
    void screenUpdate(f32 dt);

    // 0x10213B00: the scroll kept within 171 of the content's x and 96 of its y beyond the screen
    // (684 × 384), blended back inside at 10 a second unless dragged (+0x7A0)
    void scrollKeep(f32 dt);

    // 0x10215430: the level's region's name on
    void regionOn(i32 level);

    // 0x102141D0: one of the region's levels visited (0x10214860; region 0 and past 9 always)
    bool regionVisited(i32 region) const;

    // --- The input (AppMacroMapScreen.cpp) ---
    // 0x10216770: the touch (on PC the mouse): travelling, a press in the zone taps the sewer buttons
    // of discovered shortcuts (within 0.1 of a button: the popup), the popup's yes (the travel chosen:
    // the manhole's vt+0xF8(0x100002E), the SFX manager's fade 0x1028E960) and no; a press starts a drag
    // (the samples +0x12C8, the scroll's start), a release sets the inertia from the last half second's
    // samples, a drag past 10 pixels moves the scroll; outside the travel the stick (0x110) scrolls at
    // 200 a second; the back button's tap (the bottom left) ends the travel (0x102ACCF0); travelling, the
    // stick picks a direction (eight, past 0.7) and the navigation table's first sewer level in it, the
    // scroll moving to it (500 a second, slower within 80), E (0x103) asks the popup for it; the popup's
    // stick picks yes or no (the notice 0xE), E confirms, Escape closes it
    void input(f32 dt);

    // 0x102149B0: the popup closed (frame 8 playing), no destination, popup off and closed this frame,
    // the manager's sound 0x1C
    void popupNo();

    // 0x102149F0: the same keeping the destination
    void popupClose();

    // The travel chosen (0x10216770's yes): the manhole told (vt+0xF8(0x100002E)), travelling from now
    // (+0x8B6, +0x8B8), the SFX manager's fade out over 2 s (0x10024270, 0x1028E960)
    void travelChoose();

    // 0x101CF4D0 for the popup's open: the destination, its frame 2 playing, +0x1448, the time, the
    // manager's sound 0x1D, the choice yes
    void popupOpen(i32 level, f32 now);

    // The travel's touch zone when there is none (0x80, the reset's value too)
    static constexpr u32 kNoZone = 0x80;

    struct Level {
        bool visited = false;                   // +0x1B4 + 0x40 × level
        std::unique_ptr<HudElement> part;       // +0x1B8 dps_<area>_part
        std::unique_ptr<HudElement> zombie;     // +0x1BC dps_<area>_zombie
        std::unique_ptr<HudElement> objective;  // +0x1C0 dps_<area>_objective
        bool current = false;                   // +0x1C4
        std::unique_ptr<HudElement> glow;       // +0x1C8 dps_<area>_glow
        bool sewer = false;                     // +0x1CC
        std::unique_ptr<HudElement> sewerEl;    // +0x1D0 dps_<area>_sewer
        bool shelter = false;                   // +0x1D4
        std::unique_ptr<HudElement> shelterEl;  // +0x1D8 dps_<area>_shelter
        std::unique_ptr<HudElement> flag;       // +0x1DC dps_<area>_shelterflag
        std::unique_ptr<HudElement> pinEl;      // +0x1E4 dps_<area>_pin
        bool pin = false;                       // +0x1E8
        std::unique_ptr<HudElement> button;     // +0x1F0 dps_<area>_sewer_button
    };

    struct Link {
        std::unique_ptr<HudElement> element;  // +0x6B4 + 8 × link
        bool open = false;                    // +0x6B8
    };

    struct Region {
        bool on = false;                   // +0x704 + 8 × region
        std::unique_ptr<HudElement> name;  // +0x708 dps_<area>_name
    };

    struct NewArea {
        i32 subArea = 0;  // m_newSubArea (an EnumRef's value)
        i32 textId = 0;   // _textID
    };

    struct MapLevel {
        i32 mapId = 0;  // m_MapId
        i32 level = 0;  // m_MacroMapLevel
    };

    i32 m_QuickViewModeDuration = 0;            // +0xD8 m_QuickViewModeDuration
    std::vector<MapLevel> m_MapIdToLevel;       // +0xDC m_MapIdToLevel
    std::array<i32, kLevels> m_LevelToMapId{};  // +0xEC m_LevelToMapId (EnumRefs' values)
    std::vector<NewArea> m_areaList;            // +0x18C m_areaList (+0x190, count +0x194)
    i32 popupChoice_ = 0;                       // +0x19C: 0 yes, 1 no
    f32 popupTimer_ = 0;                        // +0x1A0: the popup's stick, blended to 50
    bool placePending_ = false;                 // +0x1A4
    i32 placeNotice_ = kLevels;                 // +0x1A8
    bool linkPending_ = false;                  // +0x1AC
    i32 linkNotice_ = kLinks;                   // +0x1B0
    std::array<Level, kLevels> levels_;
    std::array<Link, kLinks> links_;
    std::array<Region, kRegions> regions_;
    bool readyKept_ = false;                      // +0x754
    HudDrc* hudDrc_ = nullptr;                    // +0x758: the HUD's GamePad part
    f32 scrollX_ = 0, scrollY_ = 0;               // +0x75C, +0x760
    f32 dragFromX_ = 0, dragFromY_ = 0;           // +0x764, +0x768: the scroll at the press
    f32 contentWidth_ = 0, contentHeight_ = 0;    // +0x774, +0x778: dps_macro_map's size
    bool moving_ = false;                         // +0x77C: the scroll moving to the selection
    i32 stickDir_ = -1;                           // +0x780
    bool shown_ = false;                          // +0x784: on or asked
    bool bottomPress_ = false;                    // +0x785: a press at the screen's bottom centre
    bool zonePressed_ = false;                    // +0x786
    bool pressed_ = false;                        // +0x787: the touch pressed this frame
    Gear::Vec3 pressAt_{};                        // +0x78C: the press's place (× 854, × 480)
    f32 pressTime_ = 0;                           // +0x798
    f32 lastTap_ = 0;                             // +0x79C
    bool dragging_ = false;                       // +0x7A0
    f32 dragX_ = 0, dragY_ = 0;                   // +0x7A4, +0x7A8: the touch's place (× 854, × 480)
    i32 currentPlace_ = kLevels;                  // +0x7B0
    i32 shelter_ = 0;                             // +0x7B4 ([I] 0: neither the constructor nor the reset sets it)
    i32 zombiePlace_ = kLevels;                   // +0x7B8
    i32 objectivePlace_ = kLevels;                // +0x7BC
    i32 lostItemsPlace_ = kLevels;                // +0x7C0: the lost mission items' (0x10215910)
    std::unique_ptr<HudElement> frame_;           // +0x7E8 dps_macromap_screenframe
    std::unique_ptr<HudElement> mask_;            // +0x7EC dps_macromap_mask
    std::unique_ptr<HudElement> black_;           // +0x7F0 dps_macromap_blackbackground
    u32 zone_ = kNoZone;                          // +0x7F4: the travel's touch zone (0x80 none)
    std::array<Gear::Vec3, kLevels> buttonAt_{};  // +0x7F8 + 8 × level: the sewer buttons' places
    std::unique_ptr<HudElement> popupEl_;         // +0x898 dps_macromap_popup
    std::unique_ptr<HudElement> content_;         // +0x89C dps_macromap_popup_content
    std::unique_ptr<HudElement> text_;            // +0x8A0 dps_macromap_text
    std::unique_ptr<HudElement> yes_;             // +0x8A4 dps_macromap_popup_yes
    std::unique_ptr<HudElement> no_;              // +0x8A8 dps_macromap_popup_no
    bool popup_ = false;                          // +0x8AC
    bool popupClosed_ = false;                    // +0x8AD
    std::unique_ptr<HudElement> back_;            // +0x8B0 dps_macro_map_back_button
    bool travel_ = false;                         // +0x8B4: from a manhole (0x102AC9A0)
    bool quickView_ = false;                      // +0x8B5
    bool travelling_ = false;                     // +0x8B6: the travel chosen
    f32 travelTime_ = 0;                          // +0x8B8
    i32 selection_ = 0;                           // +0x8BC: the travel's selected level
    f32 selectTimer_ = 0;                         // +0x8C0: the stick's, blended to 50
    OBJRef* manhole_ = nullptr;                   // +0x8C4

    // +0x12C8 (30 × (x, y)), +0x13B8 (30 times), +0x1430: the drag's samples
    std::array<Gear::Vec3, 30> samples_{};
    std::array<f32, 30> sampleTimes_{};
    i32 sampleCount_ = 0;
    Gear::Vec3 velocity_{};         // +0x1434: the inertia's
    bool inertia_ = false;          // +0x1440
    i32 destination_ = -1;          // +0x1444
    bool popupOpened_ = false;      // +0x1448 ([I] nothing reads it)
    f32 quickViewTime_ = 0;         // +0x144C
    bool flag1450_ = false;         // +0x1450 ([I] nothing reads it)
    i32 quickViewLevel_ = kLevels;  // +0x1454
};

}  // namespace Rabbids
