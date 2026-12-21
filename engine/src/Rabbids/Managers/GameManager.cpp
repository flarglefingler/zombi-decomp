#include "Rabbids/Managers/GameManager.h"

#include <algorithm>

#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::GameManager (hash 0xE7087972, registration 0x1028A1F0; the class comment in GameManager.h): the game's
// manager, the AIManager's +0x44. This file holds its construction from the reflected values and its world init
// (0x10289E20, 0x10289080), the cinematic gates the player manager's events allow (0x10288BC0..0x10288DF0), and six
// families of state it keeps for the rest of the gamecode:
//   - the items' names the loot log shows (docs/gameplay/inventory.md 8);
//   - the markers the minimap shows with an icon (docs/gameplay/minimap.md 5);
//   - the prohibited player-zombie zones (docs/gameplay/flow/death.md 4);
//   - the scanner's pickables (docs/gameplay/scanner.md 2);
//   - the shortcuts, the sewer manholes of the macro map (docs/gameplay/flow/macro_map.md 5);
//   - the weapons' handling tables (docs/gameplay/firearms.md 7.1).
// Folded together in wave 4 from several files; each part keeps its own comments, addresses and markers.
// Was: game_manager.cpp (the construction, the world init, the HUD and the cinematic gates),
//      game_manager_items.cpp (the items' names), game_manager_markers.cpp (the markers),
//      game_manager_prohibited_zones.cpp (the prohibited zones), game_manager_scanner.cpp (the scanner's pickables),
//      game_manager_shortcuts.cpp (the shortcuts), game_manager_weapons.cpp (the weapons' handling).

namespace Rabbids {

namespace {

// The HUD the manager makes once (0x10289E20: 0x1012C9F0(0, 4))
constexpr u32 kHudPlayer = 0;      // the HUD is player 0's
constexpr u32 kHudFirePlayer = 4;  // on FIRe's player 4

// The item type 0x1FB that the quest items' application can hold (0x10210BE0, APPQuestItems::has); the loot log then
// shows the menus' text bank's file 1 (kMenuTextFile) entry 0x1A (kQuestItemTextEntry) instead of the scanner's name
// (0x10289010: 0x101DAC80(0x1A), 0x101DB0E0(1, 0x1A))
constexpr i32 kQuestItemType = 0x1FB;
constexpr i32 kMenuTextFile = 1;
constexpr i32 kQuestItemTextEntry = 0x1A;

// The minimap's tools log (minimapLog): the event of a marker added or removed (0x1028A0C0, 0x102893A0), and its flag
constexpr i32 kMarkerLogEvent = 6;
constexpr i32 kMarkerLogRemoved = 0;
constexpr i32 kMarkerLogAdded = 1;

// A marker's kind 9: a CCTV camera pointing at its hub (0x10289280; Marker::kind in GameManager.h)
constexpr i32 kMarkerKindCctvHub = 9;

// The ScannerPickable type whose marker stays when its container is emptied (0x10289120: any other type is retired)
constexpr i32 kPickableTypeKeepsMarker = 0x1D;

// OBJ_MDFGet's modifier kind of an object's zone (ZDE) (0x10288EA0: OBJ_MDFGet(object, 0x13, index))
constexpr i64 kZoneModifierKind = 0x13;

// The player slots (0x102DBCF0 over the four slots, 0x10024280) and the number of discovered shortcuts that counts
// as "the two discovered" (0x101B3320: +0x3F8)
constexpr i32 kPlayerSlots = 4;
constexpr i32 kTwoDiscovered = 2;

// The weapons' handling (0x10289C40, 0x10289D20, 0x10289D90): the last of the six categories (curves and modifier
// sets) and the highest handling level (five levels, 0..4)
constexpr u32 kLastWeaponCategory = 5;
constexpr u32 kHighestWeaponLevel = 4;

}  // namespace

GameManager::GameManager(const reflx::View& values) {
    weaponsRead(values);
    m_IngameMenuSoundBank = values.keyField("m_IngameMenuSoundBank").value_or(0);

    for (size_t i = 0, count = values.arraySize("m_EllipseList"); i < count; i++)
        m_EllipseList.push_back(values.keyElement("m_EllipseList", i).value_or(0));

    shortcutsRead(values);
    m_SkipRTCPromptDuration = values.f32Field("m_SkipRTCPromptDuration").value_or(0.0f);  // +0xDC
    m_LifePool = values.i32Field("m_LifePool").value_or(-1);                              // +0x30
    m_MapType = values.i32Field("m_MapType").value_or(0);                                 // +0x34
}

GameManager::~GameManager() {
    if (AIManager* aiManager = AIManager::instance(); aiManager && aiManager->game() == this)
        aiManager->gameSet(nullptr);
}

void GameManager::init() {
    // 0x10289E20
    if (!hud_) hud_ = std::make_unique<Hud>(kHudPlayer, kHudFirePlayer);
    if (AIManager* aiManager = AIManager::instance()) aiManager->gameSet(this);

    // 0x1028A130: m_IngameMenuSoundBank resolves to the kit-bearing object;
    // its sound helper at +0x470 is reinitialised on every world reset.
    OBJ* bank = m_IngameMenuSoundBank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(m_IngameMenuSoundBank)
                                                              : nullptr;

    ingameMenuSounds_.init(bank);
}

void GameManager::worldInit() {
    // 0x10289080
    // The cinematics' background list emptied (0x10289E70) and the current one (+0x518) dropped
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->cinematicReset();

    // 0x101B3320: the save manager's shortcuts (+0xD50) restored (0x101BE6B0 -> 0x101B3430), then the
    // two discovered
    if (const Universe* universe = Universe::instance()) shortcutsRestore(universe->saves().shortcuts());
    shortcutsCount();

    scannables_.clear();  // (+0x4F0, their handles let go, 0x10042030)
    markers_.clear();     // (+0x4E0)
}

GameManager* GameManager::instance() {
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->game() : nullptr;
}

bool GameManager::hudGaugesShown() const {
    const PlayerManager* playerManager = PlayerManager::instance();
    return !playerManager || !playerManager->cinematicHidesHUD();  // 0x10288C10
}

bool GameManager::crosshairShown() const {
    const PlayerManager* playerManager = PlayerManager::instance();
    return !playerManager || !playerManager->cinematicHidesCrosshair();  // 0x10288BC0
}

bool GameManager::stickRead() const {
    const PlayerManager* playerManager = PlayerManager::instance();
    return !playerManager || !playerManager->cinematicLocksInputs();  // 0x10288D60
}

bool GameManager::allows2A() const {
    const PlayerManager* playerManager = PlayerManager::instance();
    return !playerManager || !playerManager->cinematicHidesPlayers();  // 0x10288CB0
}

bool GameManager::allows2C() const {
    const PlayerManager* playerManager = PlayerManager::instance();
    return !playerManager || !playerManager->cinematicHidesNPCs();  // 0x10288C60
}

Hud* gameHud() {
    const GameManager* gameManager = GameManager::instance();
    return gameManager ? gameManager->hud() : nullptr;
}

void promptToHud(const InteractiveTemplate& interactiveTemplate, bool show, const std::string& text) {
    Hud* hud = gameHud();
    i32 icon = -1;
    if (hud && interactiveTemplate.user() && interactiveTemplate.user()->controller)
        icon = Hud::icon(interactiveTemplate.user()->controller->inputType(), interactiveTemplate.primaryAction(), 0);

    if (hud) hud->activeTextSet(show, text, icon);
}

void GameManager::managerUpdate(f32) {
    // 0x10289910: the current cinematic's skip (PlayerManager::cinematicSkipUpdate)
    if (PlayerManager* playerManager = PlayerManager::instance())
        playerManager->cinematicSkipUpdate(m_SkipRTCPromptDuration);
}

// rabbids::GameManager: the items' names the loot log shows (docs/gameplay/inventory.md 8).
std::string GameManager::itemName(i32 type) {
    // 0x10289010: the DRC manager's application 18 (0x102AABF0(0x12)); 0x1FB asks the quest items'
    // application (0x14, 0x10210BE0) whether it holds one: then 0x101DAC80(0x1A) (0x101DB0E0(1,
    // 0x1A))
    const DRCManager* drc = DRCManager::instance();
    const APPAim* aim = drc ? dynamic_cast<const APPAim*>(drc->application(DRCManager::kAim)) : nullptr;
    if (!aim) return {};

    const APPQuestItems* quest = drc->questItems();
    const bool questItemHeld = type == kQuestItemType && quest && quest->has(kQuestItemType);  // 0x10210BE0
    if (type == kQuestItemType && questItemHeld) return APPAim::text(kMenuTextFile, kQuestItemTextEntry);

    return aim->itemName(type, true);
}

// rabbids::GameManager's markers: the objects the minimap shows with an icon (docs/gameplay/minimap.md 5).
namespace {

OBJ* resolve(OBJRef* reference) { return reference ? g_AIFunctionTable->SCR_ObjRefResolve(reference) : nullptr; }

}  // namespace

void GameManager::markerAdd(const Marker& marker) {
    // 0x102889A0: the references compared, not the objects they resolve to
    for (const Marker& existing : markers_)
        if (existing.object == marker.object && existing.target == marker.target) return;

    markers_.push_back(marker);                                                         // 0x1028A0C0
    minimapLog(kMarkerLogEvent, resolve(marker.object), marker.kind, kMarkerLogAdded);  // (tools)
}

void GameManager::markerRemove(OBJ* object, OBJ* target) {
    // 0x102893A0
    if (!object) return;

    for (auto it = markers_.begin(); it != markers_.end(); ++it) {
        if (resolve(it->object) == object && resolve(it->target) == target) {
            minimapLog(kMarkerLogEvent, object, it->kind, kMarkerLogRemoved);  // (tools)
            markers_.erase(it);                                                // 0x10287D10
            return;
        }
    }
}

void GameManager::markerRemoveTarget(OBJ* hub) {
    // 0x10289280
    if (!hub) return;

    for (auto it = markers_.begin(); it != markers_.end(); ++it) {
        if (it->kind == kMarkerKindCctvHub && resolve(it->target) == hub) {
            minimapLog(kMarkerLogEvent, resolve(it->object), it->kind, kMarkerLogRemoved);  // (tools)
            markers_.erase(it);
            return;
        }
    }
}

void GameManager::markersClean() {
    // 0x10289120
    for (auto it = markers_.begin(); it != markers_.end();) {
        OBJ* object = resolve(it->object);
        if (object) {
            // A container's (its AI_InteractiveObjectCallback, 0x10093150) emptied (vt+0x58: its entries)
            const AI_InteractiveObjectCallback* loot = instanceOf<AI_InteractiveObjectCallback>(object);
            if (!loot || loot->entryCount() != 0) {
                ++it;
                continue;
            }

            if (ScannerPickable* pickable = instanceOf<ScannerPickable>(object)) {  // 0x1001B0F0
                if (pickable->type() == kPickableTypeKeepsMarker) {
                    ++it;
                    continue;
                }

                pickable->retiredSet(true);  // (+0xC3)
            }
        }

        minimapLog(kMarkerLogEvent, object, it->kind, kMarkerLogRemoved);  // (tools)
        it = markers_.erase(it);
    }
}

// rabbids::GameManager's list of the prohibited player-zombie zones (docs/gameplay/flow/death.md 4).
void GameManager::prohibitedZoneAdd(OBJ* object) {
    // 0x10289200: a handle on the object pushed at the end of the list (+0x4FC, count +0x500), whether
    // or not it is there already
    prohibitedZones_.push_back(g_AIFunctionTable->OBJ_ObjRefGet(object));
}

void GameManager::prohibitedZoneRemove(OBJ* object) {
    // 0x10289830: the first handle on that object, taken out (the ones after it close the gap)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const auto it = std::find_if(prohibitedZones_.begin(), prohibitedZones_.end(),
                                 [&](OBJRef* reference) { return ai.SCR_ObjRefResolve(reference) == object; });

    if (it != prohibitedZones_.end()) prohibitedZones_.erase(it);
}

bool GameManager::prohibitedZoneMove(Gear::Vec3& position) const {
    // 0x10288EA0: each listed object that still exists and applies (vt+0x68, OBJ_IsApply), each of its
    // ZDE modifiers in turn (OBJ_MDFGet 0x13, up to the first missing one) that applies and holds the
    // position: the position becomes the object's
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJRef* reference : prohibitedZones_) {
        OBJ* object = reference ? ai.SCR_ObjRefResolve(reference) : nullptr;
        if (!object || ai.OBJ_IsApply(object) == 0) continue;

        for (i64 index = 0; MDF* zone = ai.OBJ_MDFGet(object, kZoneModifierKind, index); index++) {
            if (ai.MDF_IsApply(zone) == 0 || ai.ZDE_OverlapBvPos(zone, &position) == 0) continue;

            position = object->posGet();
            return true;
        }
    }

    return false;
}

// rabbids::GameManager's list of the scanner's pickables (docs/gameplay/scanner.md 2).
void GameManager::scannableAdd(OBJ* object) {
    // 0x10288A10: a handle on a live object, unless one of the list's (+0x4EC, +0x4F0) is on that
    // object already (0x1001E210 for each), pushed (0x10042350)
    if (!object) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJRef* reference : scannables_)
        if (ai.SCR_ObjRefResolve(reference) == object) return;

    scannables_.push_back(ai.OBJ_ObjRefGet(object));
}

void GameManager::scannableMarkers() {
    // 0x10289BA0: each handle (held while it's used) on a live object that applies (vt+0x68), its
    // rabbids::ScannerPickable (0x1001B0F0: the first AI instance of that class) marking it
    const auto handles = scannables_;
    for (OBJRef* reference : handles) {
        if (!reference) continue;

        OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(reference);
        if (object && object->controlAppliedGet())
            if (ScannerPickable* pickable = instanceOf<ScannerPickable>(object)) pickable->worldMarker();
    }
}

// rabbids::GameManager's shortcuts: m_ShortcutMap's items, the sewer manholes the macro map travels
// between, which a manhole's unlock discovers and the scripts lock (docs/gameplay/flow/macro_map.md 5).
namespace {

// 0x102AAE70 on the AI manager's DRC manager (+0x5C): its application 24 (+0x2F4)
APPMacroMap* macroMap() {
    DRCManager* drc = DRCManager::instance();
    return drc ? drc->macroMap() : nullptr;
}

// 0x101C01B0: with the game manager, the save manager's shortcuts (+0xD50) from its items (0x101B34A0)
void recordToSave(const GameManager& gameManager) {
    if (Universe* universe = Universe::instance()) universe->saves().shortcutsSet(gameManager.shortcutsRecord());
}

}  // namespace

void GameManager::shortcutsRead(const reflx::View& values) {
    // m_ShortcutMap (+0x3E8): rabbids::ShortcutMap {m_ShortcutList}, each a rabbids::ShortcutItem
    // {m_Name +0, m_ShortcutId +4, m_TargetMapId +0xC, m_Discovered +0x14, m_TargetMapByMission +0x18}
    const reflx::View map = values.structField("m_ShortcutMap");
    for (size_t i = 0, count = map.arraySize("m_ShortcutList"); i < count; i++) {
        const reflx::View element = map.element("m_ShortcutList", i);
        ShortcutItem item;
        item.name = element.stringField("m_Name").value_or("");
        item.shortcutId = enumValue(element, "m_ShortcutId");
        item.targetMapId = enumValue(element, "m_TargetMapId");
        item.discovered = element.boolField("m_Discovered").value_or(false);
        item.discoveredAtStart = item.discovered;
        item.targetMap = KeyByMission(element.structField("m_TargetMapByMission"));
        m_ShortcutMap.push_back(std::move(item));
    }
}

bool GameManager::shortcutDiscovered(i32 mapId) const {
    // 0x101B3520: none for map 0
    if (mapId == 0) return false;

    const ShortcutItem* item = shortcutOfMap(mapId);
    return item && item->discovered;
}

const GameManager::ShortcutItem* GameManager::shortcutOfMap(i32 mapId) const {
    // 0x101B32E0
    if (mapId == 0) return nullptr;

    for (const ShortcutItem& item : m_ShortcutMap)
        if (item.targetMapId == mapId) return &item;

    return nullptr;
}

void GameManager::shortcutDiscover(i32 shortcutId) {
    // 0x101B38D0
    if (shortcutId == 0) return;

    ShortcutItem* item = nullptr;
    for (ShortcutItem& candidate : m_ShortcutMap) {
        if (candidate.shortcutId == shortcutId) {
            item = &candidate;
            break;
        }
    }

    if (!item || item->discovered) return;

    if (APPMacroMap* macroMapApplication = macroMap())
        macroMapApplication->sewersSet(item->targetMapId, true);  // 0x102159D0

    item->discovered = true;
    recordToSave(*this);

    // Each active player (0x102DBCF0 over the four slots, set) gets the score's event 3
    // (0x10024280, 0x102A80E0)
    if (ScoreManager* score = ScoreManager::instance())
        for (i32 slot = 0; slot < kPlayerSlots; slot++)
            if (const PlayerManager* playerManager = PlayerManager::instance();
                playerManager && playerManager->player(u32(slot)))
                score->award(slot, ScoreManager::kManhole);

    shortcutsCount();
}

void GameManager::shortcutLock(i32 shortcutId) {
    // 0x101B3370
    if (shortcutId == 0) return;

    ShortcutItem* item = nullptr;
    for (ShortcutItem& candidate : m_ShortcutMap) {
        if (candidate.shortcutId == shortcutId) {
            item = &candidate;
            break;
        }
    }

    if (!item) return;

    if (APPMacroMap* macroMapApplication = macroMap())
        macroMapApplication->sewersSet(item->targetMapId, false);  // 0x102159D0

    if (item->discovered) {
        item->discovered = false;
        recordToSave(*this);
    }

    shortcutsCount();
}

void GameManager::shortcutsRestore(const std::vector<i32>& ids) {
    // 0x101B3430
    // The manager survives a return to the menu. Empty profiles still need a reset.
    for (ShortcutItem& item : m_ShortcutMap) {
        bool listed = ids.empty() && item.discoveredAtStart;
        for (i32 id : ids) listed = listed || id == item.shortcutId;
        item.discovered = listed;
    }
    shortcutsCount();
}

std::vector<i32> GameManager::shortcutsRecord() const {
    // 0x101B34A0
    std::vector<i32> ids;
    for (const ShortcutItem& item : m_ShortcutMap)
        if (item.discovered) ids.push_back(item.shortcutId);

    return ids;
}

void GameManager::shortcutsCount() {
    // The items counted until two discovered (+0x3F8; 0x101B3320 after its restore)
    i32 discoveredCount = 0;
    for (const ShortcutItem& item : m_ShortcutMap) {
        if (kTwoDiscovered <= discoveredCount) break;

        discoveredCount += item.discovered ? 1 : 0;
    }

    twoDiscovered_ = 1 < discoveredCount;
}

// rabbids::GameManager's weapon handling: the categories the weapon types belong to, the handling
// level the game player's kills give in each, and the speed ratios of each level (Mng_Game.reflx's
// m_XP_* tables). docs/gameplay/firearms.md 7.1.
void GameManager::weaponsRead(const reflx::View& values) {
    // 0x1028A1F0's: m_XP_WeaponsPerLevel (+0xFC, six curves), m_XP_WeaponsModifierPerLevel (+0x12C,
    // six rabbids::s_XP_WeaponProficiencyTweaksByLevel of 0x74 bytes: m_ProficiencyItems, then
    // m_ModifiersByLevel, five rabbids::s_XP_WeaponModifiers), m_XP_VersusWeaponLevel (+0x3E4)
    for (size_t category = 0; category < m_XP_WeaponsPerLevel.size(); category++)
        if (std::optional<u32> curveKey = values.keyElement("m_XP_WeaponsPerLevel", category); curveKey && *curveKey)
            m_XP_WeaponsPerLevel[category] = curveGet(*curveKey);

    for (size_t category = 0; category < m_XP_WeaponsModifierPerLevel.size(); category++) {
        const reflx::View tweaksView = values.element("m_XP_WeaponsModifierPerLevel", category);
        WeaponTweaks& tweaks = m_XP_WeaponsModifierPerLevel[category];
        for (size_t i = 0, count = tweaksView.arraySize("m_ProficiencyItems"); i < count; i++)
            if (std::optional<u32> weaponType = tweaksView.keyElement("m_ProficiencyItems", i))
                tweaks.proficiencyItems.push_back(i32(*weaponType));

        for (size_t level = 0; level < tweaks.modifiersByLevel.size(); level++) {
            Tuning tuning(tweaksView.element("m_ModifiersByLevel", level), "rabbids::s_XP_WeaponModifiers");
            WeaponModifiers& modifiers = tweaks.modifiersByLevel[level];
            modifiers.reload = tuning.readFloat("m_speedRatio_Reload");
            modifiers.switchIn = tuning.readFloat("m_speedRatio_Switch_In");
            modifiers.switchOut = tuning.readFloat("m_speedRatio_Switch_Out");
            modifiers.aimIn = tuning.readFloat("m_speedRatio_Aim_In");
            modifiers.aimOut = tuning.readFloat("m_speedRatio_Aim_Out");
        }
    }

    m_XP_VersusWeaponLevel = Tuning(values, kClassName).readUint("m_XP_VersusWeaponLevel");
}

i32 GameManager::weaponCategory(i32 weaponType) const {
    // 0x10059710
    for (size_t category = 0; category < m_XP_WeaponsModifierPerLevel.size(); category++) {
        const std::vector<i32>& items = m_XP_WeaponsModifierPerLevel[category].proficiencyItems;
        for (size_t i = items.size(); i-- > 0;)
            if (items[i] == weaponType) return i32(category);
    }

    return -1;
}

u32 GameManager::weaponLevel(u32 category, i32 xp) const {
    // 0x10289C40 (the game flags' bit 6, (+0x10CC)+0x84: the versus level; [I] taken as 0, T18)
    if (kLastWeaponCategory < category) return 0;

    const f32 killsPlusHalf = f32(u32(xp)) + 0.5f;  // the kills as unsigned
    f32 curveValue = g_AIFunctionTable->MTH_FloatCurve(m_XP_WeaponsPerLevel[category], killsPlusHalf) + 0.5f;
    if (curveValue < 0.0f) curveValue = 0.0f;

    curveValue = f32(i32(curveValue));  // truncated
    const u32 level =
        0.0f < curveValue ? u32(curveValue + 0.5f) : u32(i32(curveValue - 0.5f));  // (the second only for 0: 0)

    return kHighestWeaponLevel < level ? kHighestWeaponLevel : level;
}

i32 GameManager::weaponMaxXp(u32 category) const {
    // 0x10289D20
    if (kLastWeaponCategory < category) return 0;

    const f32 curveMaxX = f32(i32(g_AIFunctionTable->MTH_FloatCurveMaxXGet(m_XP_WeaponsPerLevel[category])));
    if (0.0f < curveMaxX) return 0 < i32(curveMaxX + 0.5f) ? i32(curveMaxX + 0.5f) : 0;

    return 0 < i32(curveMaxX - 0.5f) ? i32(curveMaxX - 0.5f) : 0;
}

const WeaponModifiers* GameManager::weaponModifiers(u32 category, i32 level) const {
    // 0x10289D90: +0x13C + category × 0x74 + level × 0x14 (the DLL doesn't check the level; its
    // callers pass 0x10289C40's, 0..4)
    if (kLastWeaponCategory < category || level < 0 || i32(kHighestWeaponLevel) < level) return nullptr;

    return &m_XP_WeaponsModifierPerLevel[category].modifiersByLevel[size_t(level)];
}

}  // namespace Rabbids
