#include "Rabbids/Managers/GameManager.h"

#include <algorithm>

#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/score_manager.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Reflection/Reflection.h"

// GameManager (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   game_manager.cpp                  (no class of its own)
//   game_manager_items.cpp            (no class of its own)
//   game_manager_markers.cpp          (no class of its own)
//   game_manager_prohibited_zones.cpp (no class of its own)
//   game_manager_scanner.cpp          (no class of its own)
//   game_manager_shortcuts.cpp        (no class of its own)
//   game_manager_weapons.cpp          (no class of its own)

namespace Rabbids {

GameManager::GameManager(const reflx::View& values) {
    weaponsRead(values);
    m_IngameMenuSoundBank = values.keyField("m_IngameMenuSoundBank").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_EllipseList"); i < n; i++)
        m_EllipseList.push_back(values.keyElement("m_EllipseList", i).value_or(0));
    shortcutsRead(values);
    m_SkipRTCPromptDuration = values.f32Field("m_SkipRTCPromptDuration").value_or(0.0f);  // +0xDC
    m_LifePool = values.i32Field("m_LifePool").value_or(-1);  // +0x30
    m_MapType = values.i32Field("m_MapType").value_or(0);     // +0x34
}

GameManager::~GameManager() {
    if (AIManager* m = AIManager::instance(); m && m->game() == this) m->gameSet(nullptr);
}

void GameManager::init() {
    // 0x10289E20
    if (!hud_) hud_ = std::make_unique<Hud>(0, 4);
    if (AIManager* m = AIManager::instance()) m->gameSet(this);

    // 0x1028A130: m_IngameMenuSoundBank resolves to the kit-bearing object;
    // its sound helper at +0x470 is reinitialised on every world reset.
    OBJ* bank = m_IngameMenuSoundBank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(m_IngameMenuSoundBank)
                                                              : nullptr;

    ingameMenuSounds_.init(bank);
}

void GameManager::worldInit() {
    // 0x10289080
    // The cinematics' background list emptied (0x10289E70) and the current one (+0x518) dropped
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicReset();

    // 0x101B3320: the save manager's shortcuts (+0xD50) restored (0x101BE6B0 -> 0x101B3430), then the
    // two discovered
    if (const Universe* u = Universe::instance()) shortcutsRestore(u->saves().shortcuts());
    shortcutsCount();
    scannables_.clear();  // (+0x4F0, their handles let go, 0x10042030)
    markers_.clear();     // (+0x4E0)
}

GameManager* GameManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->game() : nullptr;
}

bool GameManager::hudGaugesShown() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesHUD();  // 0x10288C10
}

bool GameManager::crosshairShown() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesCrosshair();  // 0x10288BC0
}

bool GameManager::stickRead() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicLocksInputs();  // 0x10288D60
}

bool GameManager::allows2A() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesPlayers();  // 0x10288CB0
}

bool GameManager::allows2C() const {
    const PlayerManager* pm = PlayerManager::instance();
    return !pm || !pm->cinematicHidesNPCs();  // 0x10288C60
}

Hud* gameHud() {
    const GameManager* g = GameManager::instance();
    return g ? g->hud() : nullptr;
}

void promptToHud(const InteractiveTemplate& t, bool show, const std::string& text) {
    Hud* hud = gameHud();
    i32 icon = -1;
    if (hud && t.user() && t.user()->controller)
        icon = Hud::icon(t.user()->controller->inputType(), t.primaryAction(), 0);
    if (hud) hud->activeTextSet(show, text, icon);
}

void GameManager::managerUpdate(f32) {
    // 0x10289910: the current cinematic's skip (PlayerManager::cinematicSkipUpdate)
    if (PlayerManager* pm = PlayerManager::instance()) pm->cinematicSkipUpdate(m_SkipRTCPromptDuration);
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
    const bool questItemHeld = type == 0x1FB && quest && quest->has(0x1FB);  // 0x10210BE0
    if (type == 0x1FB && questItemHeld) return APPAim::text(1, 0x1A);

    return aim->itemName(type, true);
}

// rabbids::GameManager's markers: the objects the minimap shows with an icon (docs/gameplay/minimap.md 5).
namespace {

OBJ* resolve(OBJRef* r) { return r ? g_AIFunctionTable->SCR_ObjRefResolve(r) : nullptr; }

}  // namespace

void GameManager::markerAdd(const Marker& marker) {
    // 0x102889A0: the references compared, not the objects they resolve to
    for (const Marker& m : markers_)
        if (m.object == marker.object && m.target == marker.target) return;
    markers_.push_back(marker);  // 0x1028A0C0
    minimapLog(6, resolve(marker.object), marker.kind, 1);  // (tools)
}

void GameManager::markerRemove(OBJ* object, OBJ* target) {
    // 0x102893A0
    if (!object) return;
    for (auto it = markers_.begin(); it != markers_.end(); ++it)
        if (resolve(it->object) == object && resolve(it->target) == target) {
            minimapLog(6, object, it->kind, 0);  // (tools)
            markers_.erase(it);  // 0x10287D10
            return;
        }
}

void GameManager::markerRemoveTarget(OBJ* hub) {
    // 0x10289280
    if (!hub) return;
    for (auto it = markers_.begin(); it != markers_.end(); ++it)
        if (it->kind == 9 && resolve(it->target) == hub) {
            minimapLog(6, resolve(it->object), it->kind, 0);  // (tools)
            markers_.erase(it);
            return;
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

            if (ScannerPickable* p = instanceOf<ScannerPickable>(object)) {  // 0x1001B0F0
                if (p->type() == 0x1D) {
                    ++it;
                    continue;
                }

                p->retiredSet(true);  // (+0xC3)
            }
        }

        minimapLog(6, object, it->kind, 0);  // (tools)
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
                                 [&](OBJRef* r) { return ai.SCR_ObjRefResolve(r) == object; });

    if (it != prohibitedZones_.end()) prohibitedZones_.erase(it);
}

bool GameManager::prohibitedZoneMove(Gear::Vec3& position) const {
    // 0x10288EA0: each listed object that still exists and applies (vt+0x68, OBJ_IsApply), each of its
    // ZDE modifiers in turn (OBJ_MDFGet 0x13, up to the first missing one) that applies and holds the
    // position: the position becomes the object's
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (OBJRef* ref : prohibitedZones_) {
        OBJ* object = ref ? ai.SCR_ObjRefResolve(ref) : nullptr;
        if (!object || ai.OBJ_IsApply(object) == 0) continue;
        for (i64 k = 0; MDF* zone = ai.OBJ_MDFGet(object, 0x13, k); k++) {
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
    for (OBJRef* r : scannables_)
        if (ai.SCR_ObjRefResolve(r) == object) return;
    scannables_.push_back(ai.OBJ_ObjRefGet(object));
}

void GameManager::scannableMarkers() {
    // 0x10289BA0: each handle (held while it's used) on a live object that applies (vt+0x68), its
    // rabbids::ScannerPickable (0x1001B0F0: the first AI instance of that class) marking it
    const auto handles = scannables_;
    for (OBJRef* r : handles) {
        if (!r) continue;
        OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(r);
        if (o && o->controlAppliedGet())
            if (ScannerPickable* p = instanceOf<ScannerPickable>(o)) p->worldMarker();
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
void recordToSave(const GameManager& gm) {
    if (Universe* u = Universe::instance()) u->saves().shortcutsSet(gm.shortcutsRecord());
}

}  // namespace

void GameManager::shortcutsRead(const reflx::View& values) {
    // m_ShortcutMap (+0x3E8): rabbids::ShortcutMap {m_ShortcutList}, each a rabbids::ShortcutItem
    // {m_Name +0, m_ShortcutId +4, m_TargetMapId +0xC, m_Discovered +0x14, m_TargetMapByMission +0x18}
    const reflx::View map = values.structField("m_ShortcutMap");
    for (size_t i = 0, n = map.arraySize("m_ShortcutList"); i < n; i++) {
        const reflx::View e = map.element("m_ShortcutList", i);
        ShortcutItem item;
        item.name = e.stringField("m_Name").value_or("");
        item.shortcutId = enumValue(e, "m_ShortcutId");
        item.targetMapId = enumValue(e, "m_TargetMapId");
        item.discovered = e.boolField("m_Discovered").value_or(false);
        item.targetMap = KeyByMission(e.structField("m_TargetMapByMission"));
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
    for (ShortcutItem& i : m_ShortcutMap)
        if (i.shortcutId == shortcutId) {
            item = &i;
            break;
        }
    if (!item || item->discovered) return;
    if (APPMacroMap* map = macroMap()) map->sewersSet(item->targetMapId, true);  // 0x102159D0
    item->discovered = true;
    recordToSave(*this);

    // Each active player (0x102DBCF0 over the four slots, set) gets the score's event 3
    // (0x10024280, 0x102A80E0)
    if (ScoreManager* score = ScoreManager::instance())
        for (i32 i = 0; i < 4; i++)
            if (const PlayerManager* pm = PlayerManager::instance(); pm && pm->player(u32(i)))
                score->award(i, ScoreManager::kManhole);
    shortcutsCount();
}

void GameManager::shortcutLock(i32 shortcutId) {
    // 0x101B3370
    if (shortcutId == 0) return;
    ShortcutItem* item = nullptr;
    for (ShortcutItem& i : m_ShortcutMap)
        if (i.shortcutId == shortcutId) {
            item = &i;
            break;
        }
    if (!item) return;
    if (APPMacroMap* map = macroMap()) map->sewersSet(item->targetMapId, false);  // 0x102159D0
    if (item->discovered) {
        item->discovered = false;
        recordToSave(*this);
    }

    shortcutsCount();
}

void GameManager::shortcutsRestore(const std::vector<i32>& ids) {
    // 0x101B3430
    if (ids.empty()) return;
    for (ShortcutItem& item : m_ShortcutMap) {
        bool in = false;
        for (i32 id : ids) in = in || id == item.shortcutId;
        item.discovered = in;
    }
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
    i32 n = 0;
    for (const ShortcutItem& item : m_ShortcutMap) {
        if (2 <= n) break;
        n += item.discovered ? 1 : 0;
    }

    twoDiscovered_ = 1 < n;
}

// rabbids::GameManager's weapon handling: the categories the weapon types belong to, the handling
// level the game player's kills give in each, and the speed ratios of each level (Mng_Game.reflx's
// m_XP_* tables). docs/gameplay/firearms.md 7.1.
void GameManager::weaponsRead(const reflx::View& values) {
    // 0x1028A1F0's: m_XP_WeaponsPerLevel (+0xFC, six curves), m_XP_WeaponsModifierPerLevel (+0x12C,
    // six rabbids::s_XP_WeaponProficiencyTweaksByLevel of 0x74 bytes: m_ProficiencyItems, then
    // m_ModifiersByLevel, five rabbids::s_XP_WeaponModifiers), m_XP_VersusWeaponLevel (+0x3E4)
    for (size_t c = 0; c < m_XP_WeaponsPerLevel.size(); c++)
        if (std::optional<u32> k = values.keyElement("m_XP_WeaponsPerLevel", c); k && *k)
            m_XP_WeaponsPerLevel[c] = curveGet(*k);
    for (size_t c = 0; c < m_XP_WeaponsModifierPerLevel.size(); c++) {
        const reflx::View e = values.element("m_XP_WeaponsModifierPerLevel", c);
        WeaponTweaks& w = m_XP_WeaponsModifierPerLevel[c];
        for (size_t i = 0, n = e.arraySize("m_ProficiencyItems"); i < n; i++)
            if (std::optional<u32> v = e.keyElement("m_ProficiencyItems", i)) w.proficiencyItems.push_back(i32(*v));
        for (size_t l = 0; l < w.modifiersByLevel.size(); l++) {
            Tuning t(e.element("m_ModifiersByLevel", l), "rabbids::s_XP_WeaponModifiers");
            WeaponModifiers& m = w.modifiersByLevel[l];
            m.reload = t.f("m_speedRatio_Reload");
            m.switchIn = t.f("m_speedRatio_Switch_In");
            m.switchOut = t.f("m_speedRatio_Switch_Out");
            m.aimIn = t.f("m_speedRatio_Aim_In");
            m.aimOut = t.f("m_speedRatio_Aim_Out");
        }
    }

    m_XP_VersusWeaponLevel = Tuning(values, kClassName).u("m_XP_VersusWeaponLevel");
}

i32 GameManager::weaponCategory(i32 weaponType) const {
    // 0x10059710
    for (size_t c = 0; c < m_XP_WeaponsModifierPerLevel.size(); c++) {
        const std::vector<i32>& items = m_XP_WeaponsModifierPerLevel[c].proficiencyItems;
        for (size_t i = items.size(); i-- > 0;)
            if (items[i] == weaponType) return i32(c);
    }

    return -1;
}

u32 GameManager::weaponLevel(u32 category, i32 xp) const {
    // 0x10289C40 (the game flags' bit 6, (+0x10CC)+0x84: the versus level; [I] taken as 0, T18)
    if (5 < category) return 0;
    const f32 x = f32(u32(xp)) + 0.5f;  // the kills as unsigned
    f32 f = g_AIFunctionTable->MTH_FloatCurve(m_XP_WeaponsPerLevel[category], x) + 0.5f;
    if (f < 0.0f) f = 0.0f;
    f = f32(i32(f));  // truncated
    const u32 level = 0.0f < f ? u32(f + 0.5f) : u32(i32(f - 0.5f));  // (the second only for 0: 0)

    return 4 < level ? 4 : level;
}

i32 GameManager::weaponMaxXp(u32 category) const {
    // 0x10289D20
    if (5 < category) return 0;
    const f32 f = f32(i32(g_AIFunctionTable->MTH_FloatCurveMaxXGet(m_XP_WeaponsPerLevel[category])));
    if (0.0f < f) return 0 < i32(f + 0.5f) ? i32(f + 0.5f) : 0;

    return 0 < i32(f - 0.5f) ? i32(f - 0.5f) : 0;
}

const WeaponModifiers* GameManager::weaponModifiers(u32 category, i32 level) const {
    // 0x10289D90: +0x13C + category × 0x74 + level × 0x14 (the DLL doesn't check the level; its
    // callers pass 0x10289C40's, 0..4)
    if (5 < category || level < 0 || 4 < level) return nullptr;
    return &m_XP_WeaponsModifierPerLevel[category].modifiersByLevel[size_t(level)];
}

}  // namespace Rabbids
