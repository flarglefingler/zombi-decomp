#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/AppMacroMapTables.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// APPMacroMap (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   APPMacroMap.cpp                  (no class of its own)
//   APPMacroMap.cpp          (no class of its own)
//   APPMacroMap.cpp             (no class of its own)
//   APPMacroMap.cpp             (no class of its own)

namespace Rabbids {

// rabbids::APPMacroMap: its tables, the scripts' and the game's state (the places, the links, the sewers,
// the shelters, the pins), the travel's manhole and the new area's banner (docs/gameplay/flow/macro_map.md).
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

// rabbids::APPMacroMap's script methods (registration 0x10218430): the parameters SetPlaceParam
// {level} (0x10212BC0), SetLinkParam {link} (0x10212B40), NewAreaNotificationParam {m_newArea,
// m_newSubArea} (0x10212AF0). Each setter reads the save manager's 0x101BB530 first (its result
// unused). docs/gameplay/flow/macro_map.md.
namespace {
struct Args {
    APPMacroMap* map = nullptr;
    const reflx::View* v = nullptr;
};

Args args(ai::Model* instance, const reflx::MethodParams* p) {
    Args a;
    a.map = dynamic_cast<APPMacroMap*>(instance);
    a.v = a.map ? methodParams(p) : nullptr;
    return a;
}

i32 setCurrentPlace(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_MacroMapSetCurrentPlace (0x10212CE0 -> 0x10213E20): 0x102153B0; 0
    const Args a = args(instance, p);
    if (a.v) a.map->currentPlaceSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setShelter(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_MacroMapSetShelter (0x10212DA0 -> 0x10213F40); 0
    const Args a = args(instance, p);
    if (a.v) a.map->shelterSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setSewer(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_MacroMapSetSewer (0x10212D70 -> 0x10213EE0); 0
    const Args a = args(instance, p);
    if (a.v) a.map->sewerSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setObjective(ai::Model*, const reflx::MethodParams*) {
    // Exec_MacroMapSetObjective (0x10212D40 -> 0x1005D250, the shared "return 0"): nothing
    return 0;
}

i32 setLink(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_MacroMapSetLink (0x10212D10 -> 0x10213E70); 0
    const Args a = args(instance, p);
    if (a.v) a.map->linkSet(a.v->i32Field("link").value_or(0));
    return 0;
}

i32 setNewAreaNotification(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_SetNewAreaNotification (0x10212DD0 -> 0x10213FB0) {m_newArea, m_newSubArea}: the banner; 0
    const Args a = args(instance, p);
    if (a.v) a.map->newAreaShow(enumValue(*a.v, "m_newArea"), enumValue(*a.v, "m_newSubArea"));
    return 0;
}

i32 isManholeOpened(ai::Model* instance, const reflx::MethodParams* p) {
    // Test_IsManholeOpened (0x10212E00 -> 0x10215A80) {level} (from the SCR stock, 0xA423B612: its
    // word 0)
    auto* map = dynamic_cast<APPMacroMap*>(instance);
    if (!map) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return map->manholeOpened(i32(stockWord(stock, 0))) ? 1 : 0;
    const reflx::View* v = methodParams(p);

    return v && map->manholeOpened(v->i32Field("level").value_or(0)) ? 1 : 0;
}

reflx::Method g_methods[] = {
    {"Exec_MacroMapSetCurrentPlace", 0, 0, &setCurrentPlace},
    {"Exec_MacroMapSetShelter", 0, 0, &setShelter},
    {"Exec_MacroMapSetSewer", 0, 0, &setSewer},
    {"Exec_MacroMapSetObjective", 0, 0, &setObjective},
    {"Exec_MacroMapSetLink", 0, 0, &setLink},
    {"Exec_SetNewAreaNotification", 0, 0, &setNewAreaNotification},
    {"Test_IsManholeOpened", 0, 0, &isManholeOpened},
};
}  // namespace

void APPMacroMap::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

// rabbids::APPMacroMap's life: its reset, its on and off, its update (the input, the travel's level
// change, the inertia, the screen, the quick view) and its key guide (docs/gameplay/flow/macro_map.md 3).
namespace {
// The HUD's GamePad part's health bar (its +0x14), which the travel hides
HudElement* healthBar() {
    Hud* hud = gameHud();
    HudDrc* part = hud ? hud->drcPart() : nullptr;
    return part ? part->healthBar() : nullptr;
}
}  // namespace

void APPMacroMap::reset() {
    // 0x10218230
    DRCApplication::reset();  // 0x101CF890
    readyKept_ = false;
    scrollX_ = scrollY_ = 0;
    contentWidth_ = contentHeight_ = 0;
    shown_ = false;
    zonePressed_ = false;
    for (Level& l : levels_) {
        l.visited = false;
        l.current = false;
        l.sewer = false;
        l.shelter = false;
        l.pin = false;
    }

    for (Link& k : links_) k.open = false;
    for (Region& r : regions_) r.on = false;
    currentPlace_ = kLevels;
    zombiePlace_ = kLevels;
    objectivePlace_ = kLevels;
    lostItemsPlace_ = kLevels;
    travel_ = quickView_ = false;  // (+0x8B4, +0x8B5: one word)
    popup_ = false;
    destination_ = -1;
    popupOpened_ = false;
    quickViewLevel_ = kLevels;
    bottomPress_ = false;
    zone_ = 0x80;
    placePending_ = false;
    placeNotice_ = kLevels;
    linkPending_ = false;
    linkNotice_ = kLinks;
    popupChoice_ = 0;
    popupTimer_ = 0;
}

void APPMacroMap::activeSet(bool on) {
    // 0x10215500
    DRCApplication::activeSet(on);  // 0x101CF350
    travelling_ = false;
    popup_ = false;
    if (!on) {
        if (manager_) manager_->macroMapAsksClear();  // (+0x6C1, +0x6C2)
        if (travel_) {
            if (HudElement* bar = healthBar()) bar->visibleSet(true);  // 0x10098A80(1)
            if (zone_ != 0x80) {
                if (controller_) controller_->zoneRemove(zone_);  // 0x10196BE0
                zone_ = 0x80;
            }
        }

        travel_ = quickView_ = false;
        return;
    }

    selection_ = currentPlace_;  // +0x8BC
    moving_ = false;
    stickDir_ = -1;
    flag1450_ = false;
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    sampleCount_ = 0;
    inertia_ = false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!travel_) {
        if (quickView_) quickViewTime_ = ai.TIME_Get();  // +0x144C
    } else {
        if (HudElement* bar = healthBar()) bar->visibleSet(false);
        lastTap_ = ai.TIME_Get();  // +0x79C
        auto frame1 = [](HudElement* e, i32 f) {
            if (e && (e->frame() != f || (e->flags() & 4))) {
                e->frameSet(f);
                e->flagsSet((e->flags() & ~4u) | 8u);
            }
        };

        frame1(text_.get(), 1);
        frame1(yes_.get(), 1);
        frame1(no_.get(), 1);
        frame1(content_.get(), 2);
        frame1(popupEl_.get(), 1);
        if (popupEl_) popupEl_->visibleSet(false);

        // The full screen's touch zone (0x10196AF0(0, 0, 1, 1)), the old one freed first
        if (controller_) {
            if (zone_ != 0x80) controller_->zoneRemove(zone_);
            zone_ = controller_->zoneAdd(0.0f, 0.0f, 1.0f, 1.0f);
        }

        // The sewer buttons' places (0x101253C0: +0x18, +0x1C)
        for (i32 i = 0; i < kLevels; i++) {
            Level& l = levels_[size_t(i)];
            if (!l.button) continue;
            l.button->placeKnow();
            buttonAt_[size_t(i)] = {l.button->x(), l.button->y(), 0};
        }
    }

    // The scroll: the current place's position, or the quick view's level's
    i32 at = currentPlace_;
    if (at != kLevels && 0 <= at) {
        scrollX_ = macro_map::kScrolls[size_t(at)][0];
        scrollY_ = macro_map::kScrolls[size_t(at)][1];
    }

    velocity_ = {};
    sampleCount_ = 0;
    if (at < kLevels) {
        if (quickView_) at = quickViewLevel_;

        // ([I] a negative or past-20 level: the DLL reads past the table; none in the data)
        if (0 <= at && at < kLevels) {
            scrollX_ = macro_map::kScrolls[size_t(at)][0];
            scrollY_ = macro_map::kScrolls[size_t(at)][1];
        }
    }
}

void APPMacroMap::update(f32 dt) {
    // 0x10217C30
    iconsUpdate();  // (vt+0x64)
    popupClosed_ = false;
    if (!readyKept_) {
        readyKept_ = ready();  // (vt+0x80)
        if (!readyKept_) return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drc = manager_;
    const bool asked = drc && drc->askedIs(type_);  // 0x102ABF60

    shown_ = on_ || asked;

    // (Its first frame shown outside the travel: the texts of +0x14F8 and +0x14FC formatted and unused,
    // the constructor's −1: nothing)
    if (!quickView_ && on_ && !asked) {
        if (!travelling_) {
            input(dt);  // 0x10216770
        } else if (1.0f < ai.TIME_Get() - travelTime_) {
            // The destination's map's shortcut item (0x101B32E0 on the game manager's list)
            const i32 map = 0 <= destination_ && destination_ < kLevels ? m_LevelToMapId[size_t(destination_)] : 0;
            const GameManager* gm = GameManager::instance();
            const GameManager::ShortcutItem* item = gm ? gm->shortcutOfMap(map) : nullptr;

            if (item) {
                // (The telemetry counters' notices, TrackingGlobalManager 0x102E10C0(0x18) and 0x102E1280(0x24, …): [I] not mirrored)
                if (drc) drc->macroMapTravelClose();  // 0x102ACCF0
                const u32 state = item->targetMap.key();  // 0x101B1F40 ("GameManager shortcut list")
                if (Universe* u = Universe::instance()) {
                    u->saves().snapshot();                                // 0x101C0020
                    u->gameFlow().levelChange(state, map, 3, true);  // 0x101A0C00
                }
            }
        }

        if (inertia_) {
            // The inertia: the scroll moved by the velocity, which blends to 0 at 4 a second, stopped below 9
            scrollX_ = ai.TIME_GetDT() * velocity_.x + scrollX_;
            scrollY_ = ai.TIME_GetDT() * velocity_.y + scrollY_;
            velocity_.x = ai.MTH_FloatBlend(velocity_.x, 0.0f, ai.TIME_GetDT() * 4.0f);
            velocity_.y = ai.MTH_FloatBlend(velocity_.y, 0.0f, ai.TIME_GetDT() * 4.0f);
            if (ai.MTH_VecNorm(&velocity_) < 9.0f) {
                velocity_.y = 0;
                velocity_.x = 0;
                inertia_ = false;
            }
        }
    }

    if (shown_) {
        screenUpdate(dt);  // 0x10215B00
        if (quickView_ && m_QuickViewModeDuration < ai.TIME_Get() - quickViewTime_) {
            flags_ |= 1;
            quickView_ = false;
            if (drc) drc->macroMapQuickViewClose();  // 0x102ACCA0
        }
    }
}

void APPMacroMap::iconsUpdate() {
    // 0x102166A0
    if (!on_) return;
    if (quickView_) {
        iconsShow(false);  // 0x101CF510(0)
        return;
    }

    const GameManager* gm = GameManager::instance();
    const bool other = gm && 0 <= selection_ && selection_ < kLevels &&
                       gm->shortcutDiscovered(m_LevelToMapId[size_t(selection_)]) && currentPlace_ != selection_;

    iconSet(0, travel_ && other ? 2 : 0);  // 0x101CF4D0
    iconSet(3, 1);
    iconSet(5, travel_ ? 0 : 0xB);
    iconSet(6, travel_ ? 0 : 0xC);
    iconsShow(true);
}

// rabbids::APPMacroMap's part of the save: its state into the player's macromapState and back
// (rabbids_save::MacromapState, docs/gameplay/flow/macro_map.md 6).
void APPMacroMap::stateRecord(MacromapState& out) const {
    // 0x10214E90: each array 20 entries (10 for the links and the names), 1 or 0
    out.visibleLevelParts.assign(size_t(kLevels), 0);
    out.visibleShelter.assign(size_t(kLevels), 0);
    out.visibleSewer.assign(size_t(kLevels), 0);
    out.visiblePins.assign(size_t(kLevels), 0);
    for (size_t i = 0; i < size_t(kLevels); i++) {
        out.visibleLevelParts[i] = levels_[i].visited;  // +0x1B4
        out.visibleShelter[i] = levels_[i].shelter;     // +0x1D4
        out.visibleSewer[i] = levels_[i].sewer;         // +0x1CC
        out.visiblePins[i] = levels_[i].pin;            // +0x1E8
    }

    out.visibleLinks.assign(size_t(kLinks), 0);
    for (size_t i = 0; i < size_t(kLinks); i++) out.visibleLinks[i] = links_[i].open;  // +0x6B8
    out.visibleNames.assign(size_t(kRegions), 0);
    for (size_t i = 0; i < size_t(kRegions); i++) out.visibleNames[i] = regions_[i].on;  // +0x704
    out.zombiePlayerLevel = zombiePlace_;        // +0x7B8
    out.objectiveLevel = objectivePlace_;        // +0x7BC
    out.missionItemsLevel = lostItemsPlace_;  // +0x7C0
    out.currentShelter = shelter_;               // +0x7B4
    out.currentLevel = currentPlace_;            // +0x7B0
}

void APPMacroMap::stateRestore(const MacromapState& in) {
    // 0x10214A30. A level array that isn't empty gives the twenty levels' flags ([I] past a shorter
    // array's end the DLL reads on; the snapshot always writes twenty: taken as 0 here)
    auto flag = [](const std::vector<u32>& a, size_t i) { return i < a.size() && a[i] != 0; };
    if (!in.visibleLevelParts.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].visited = flag(in.visibleLevelParts, i);
    if (!in.visibleShelter.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].shelter = flag(in.visibleShelter, i);
    if (!in.visibleSewer.empty())
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].sewer = flag(in.visibleSewer, i);

    // The links and the names: as many as the array has, ten at most
    for (size_t i = 0; i < in.visibleLinks.size() && i < size_t(kLinks); i++) links_[i].open = in.visibleLinks[i] != 0;
    for (size_t i = 0; i < in.visibleNames.size() && i < size_t(kRegions); i++)
        regions_[i].on = in.visibleNames[i] != 0;
    if (!in.visiblePins.empty()) {
        // With the pins only: the places (the current one none, no level current; the record's
        // currentLevel isn't read)
        for (size_t i = 0; i < size_t(kLevels); i++) levels_[i].pin = flag(in.visiblePins, i);
        zombiePlace_ = in.zombiePlayerLevel;
        objectivePlace_ = in.objectiveLevel;
        lostItemsPlace_ = in.missionItemsLevel;
        shelter_ = in.currentShelter;
        currentPlace_ = kLevels;
        for (Level& l : levels_) l.current = false;
    }

    // A place set before (0x102153B0's pending +0x1A4, +0x1A8): current and visited again, its
    // region (0x10215430); a link opened before (+0x1AC, +0x1B0): open again
    if (placePending_ && placeNotice_ < kLevels) {
        // ([I] a negative place: the DLL writes before the table; none from the scripts' levels)
        if (0 <= placeNotice_) {
            levels_[size_t(placeNotice_)].current = true;
            levels_[size_t(placeNotice_)].visited = true;
        }

        currentPlace_ = placeNotice_;
        regionOn(placeNotice_);
    }

    placePending_ = false;
    placeNotice_ = kLevels;
    if (linkPending_ && u32(linkNotice_) < u32(kLinks)) links_[size_t(linkNotice_)].open = true;
    linkPending_ = false;
    linkNotice_ = kLinks;
}

}  // namespace Rabbids
