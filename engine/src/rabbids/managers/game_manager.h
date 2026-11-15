#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "abi/ai_model.h"
#include "rabbids/reflx/reflection.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/sound/sound_kit_player.h"

// rabbids::GameManager (hash 0xE7087972, size 0x550, registration 0x1028A1F0, vtable 0x103484A0;
// Mng_Game.obj in the kit world _kit_interne): the game's manager, the AIManager's +0x44. Here
// what the HUD needs: it owns the HUD (+0x508, rabbids/hud/hud.h), which the interactions show their
// prompts on and the game flow updates (docs/formats/fire.md 7); and the weapons' handling tables
// (docs/gameplay/firearms.md 7.1).
namespace rabbids {

class zd_Hud;

// rabbids::s_XP_WeaponModifiers (0x14 bytes): a weapon handling category's speed ratios at a
// handling level (docs/gameplay/firearms.md 7.1). The aim's two are used the other way round from
// their names (0x100DC1F0, docs/known-bugs.md #58).
struct zd_WeaponModifiers {
    f32 reload = 1;     // +0x00 m_speedRatio_Reload
    f32 switchIn = 1;   // +0x04 m_speedRatio_Switch_In
    f32 switchOut = 1;  // +0x08 m_speedRatio_Switch_Out
    f32 aimIn = 1;      // +0x0C m_speedRatio_Aim_In
    f32 aimOut = 1;     // +0x10 m_speedRatio_Aim_Out
};

class GameManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GameManager";

    // [I] Of its reflected fields (17,600 bytes of Mng_Game.reflx: the game's tuning) the weapons'
    // handling tables, the menu's sound bank, the loading cinematics and the shortcuts are read:
    // nothing here uses the others.
    explicit GameManager(const reflx::View& values);
    ~GameManager() override;

    // vt+0x0C (0x10289E20): the attach: the HUD made once (0x1012C9F0(0, 4): player 0's, on FIRe's
    // player 4) and the AIManager's +0x44. [I] As the other managers', the instance's init does it
    // here (docs/deviations.md T24).
    void zd_Init() override;

    // vt+0x4C (0x102898D0 -> 0x10289910), the AIManager's update: the current cinematic's skip (its
    // +0x518 is the player manager's current event here: PlayerManager::cinematicSkipUpdate)
    void update(f32 dt);

    // +0x508
    zd_Hud* hud() const { return hud_.get(); }

    // +0xE0 m_EllipseList (+0xE4 data, +0xE8 count): the loading cinematics of an area change
    // (CineEVT_ELLIPSE.obj), which the game flow's loading screen plays (0x1019D0D0, 0x1019D830)
    const std::vector<u32>& ellipseList() const { return ellipseList_; }

    // +0x3FC m_IngameMenuSoundBank, whose class-22 kit feeds the pause
    // transition at 0x101A0290 / 0x101A0370.
    zd_SoundKitPlayer& ingameMenuSounds() { return ingameMenuSounds_; }

    // What the player manager's current and background ActivatorEvents allow
    // (0x10288BC0..0x10288DF0). The current event's +0xF5 playing gate
    // applies to all these except lockInputs.
    // 0x10288C10: the HUD's gauges (byte +0x2D)
    bool zd_HudGaugesShown() const;

    // 0x10288BC0: the crosshairs (byte +0x2E)
    bool zd_CrosshairShown() const;

    // 0x10288D60: the move stick read for the crosshair (byte +0x28, the +0x518 one's without +0xF5)
    bool zd_StickRead() const;

    // 0x10288CB0 / 0x10288C60 (bytes +0x2A / +0x2C): the views manager's display modes add the
    // second display word's 0x10000 / 0x20000 without them (0x102E0040).
    bool zd_Allows2A() const;
    bool zd_Allows2C() const;

    // DAT_1038D7B4 +0x44: the AIManager's game manager, null without either
    static GameManager* instance();

    // +0x30 m_LifePool and +0x34 m_MapType (reflected: Mng_Game.reflx), which a MapOverwriter's init writes
    // (0x10243F2B: the life pool unless -2, the map type always). The map type is read by
    // rabbids::Section_LD's random lists (0x10246F10: the pair of m_MinMax it picks); the life pool's reader, the
    // revival test (0x100DD740, vt+0x180), isn't reached in the campaign (open-traces OT-0411)
    i32 lifePool() const { return lifePool_; }
    void lifePoolSet(i32 lifePool) { lifePool_ = lifePool; }
    i32 mapType() const { return mapType_; }
    void mapTypeSet(i32 mapType) { mapType_ = mapType; }

    // --- The weapons' handling (game_manager_weapons.cpp; docs/gameplay/firearms.md 7.1) ---
    // 0x10059710: the handling category whose m_ProficiencyItems lists the weapon type (each list
    // from its end, the categories in order), −1 for none (the melee weapons)
    i32 weaponCategory(i32 weaponType) const;

    // 0x10289C40: the handling level of `xp` (the game player's kills) in a category: its
    // m_XP_WeaponsPerLevel curve at xp + 0.5, + 0.5, at least 0, truncated, at most 4; 0 past the
    // categories; the versus level (m_XP_VersusWeaponLevel) with the game flags' bit 6 ([I] the game
    // flags are 0: docs/deviations.md T18)
    u32 weaponLevel(u32 category, i32 xp) const;

    // 0x10289D20: the category's m_XP_WeaponsPerLevel curve's last x (MTH_FloatCurveMaxXGet), truncated
    // then rounded half away from zero, at least 0; 0 past the categories
    i32 weaponMaxXp(u32 category) const;

    // 0x10289D90: the category's modifiers at a level (m_XP_WeaponsModifierPerLevel[category]
    // .m_ModifiersByLevel[level]), null past the categories
    const zd_WeaponModifiers* weaponModifiers(u32 category, i32 level) const;

    // --- The items' names (game_manager_items.cpp; docs/gameplay/inventory.md 8) ---
    // 0x10289010: an item type's name, as the loot log shows it: the scanner application's (the DRC
    // manager's 18, APPAim 0x101DACA0 with its matchups), but 0x1FB while the quest items'
    // application holds it, the menus' text bank's file 1 entry 0x1A. [I] Empty without the scanner
    // application (the DLL dereferences it)
    static std::string itemName(i32 type);

    // --- The prohibited player-zombie zones (game_manager_prohibited_zones.cpp; docs/gameplay/flow/death.md 4) ---
    // +0x4FC (count +0x500): the objects of the rabbids::ProhibitedPlayerZombie instances, which the class's
    // init adds (0x10289200) and its destructor takes out (0x10289830)
    void prohibitedZoneAdd(zd_OBJ* object);
    void prohibitedZoneRemove(zd_OBJ* object);

    // 0x10288EA0: when `position` is in an applied zone of a listed object that applies, it becomes that
    // object's position and the answer is true
    bool prohibitedZoneMove(core::Vec3& position) const;

    // --- The scanner's pickables (game_manager_scanner.cpp; docs/gameplay/scanner.md 2) ---
    // 0x10288A10: an object with a rabbids::ScannerPickable into the list (+0x4E8: data +0x4EC, count
    // +0x4F0) unless it's there already (its first update, 0x101E1350)
    void scannableAdd(zd_OBJ* object);

    // The list (0x100446C0 copies it): the objects' references (OBJ_ObjRefGet), which resolve to
    // null once an object is gone (the DLL keeps handles on them)
    const std::vector<zd_OBJRef*>& scannables() const { return scannables_; }

    // 0x10289BA0 (the player camera's frame end): each scannable that applies, its pickable's
    // marker in the view (ScannerPickable::worldMarker, 0x101DF630)
    void scannableMarkers();

    // --- The markers (game_manager_markers.cpp; docs/gameplay/minimap.md 5) ---
    // A marker (+0x4D8: data +0x4DC, count +0x4E0; 0x1C bytes, 0x101DEE20): an object the minimap shows
    // with an icon, put there by the scanner (a pickable's mark, 0x101DF010) and a CCTV camera's
    // result (0x101DFB80). The list lives as long as the manager (its reset leaves it, 0x1028A130)
    struct zd_Marker {
        zd_OBJRef* object = nullptr;  // +0x00
        i32 kind = 0;                 // +0x04: the icon's frame (0x101DF190's; 9 a CCTV camera pointing at its hub)
        i32 word8 = -1;               // +0x08 (−1; [I] nothing reads it)
        zd_OBJRef* target = nullptr;  // +0x0C: a CCTV camera's hub
        i32 floor = 0;                // +0x10: a CCTV camera's specific floor (m_Specific_MiniMap_Floor_ID)
        i32 targetFloor = 0;          // +0x14: its hub's
        f32 time = 0;                 // +0x18: the new icon's grow (m_crvNewIconScale), 99 when restored
    };

    // 0x102889A0: the marker in (0x1028A0C0) unless one has its object's and its target's references
    void markerAdd(const zd_Marker& marker);

    // 0x102893A0 (an object's end, a pickup's use, a zombie's death, the scanner's mark): the first marker
    // of the object with that target out, with an object
    void markerRemove(zd_OBJ* object, zd_OBJ* target);

    // 0x10289280 (a CCTV hub's analysis, 0x101DFB80): with a live hub, the first CCTV camera's marker (9)
    // pointing at it out
    void markerRemoveTarget(zd_OBJ* hub);

    // 0x10289120 (the minimap's markers, 0x101E9450, when one was gone): the markers of gone objects
    // out, and those of emptied containers (their AI_InteractiveObjectCallback's entries, vt+0x58, 0)
    // with their pickable retired (+0xC3) unless of type 0x1D
    void markersClean();
    std::vector<zd_Marker>& markers() { return markers_; }

    // --- The shortcuts (game_manager_shortcuts.cpp; docs/gameplay/flow/macro_map.md 5) ---
    // A rabbids::ShortcutItem (0x28 bytes, registration 0x101B3E20) of m_ShortcutMap's m_ShortcutList
    // (+0x3E8, rabbids::ShortcutMap 0x101B4120: data +0x3EC, count +0x3F0): a sewer manhole the macro map
    // travels between
    struct zd_ShortcutItem {
        std::string name;             // +0x00 m_Name
        i32 shortcutId = 0;           // +0x04 m_ShortcutId (a data::EnumRef's value)
        i32 targetMapId = 0;          // +0x0C m_TargetMapId (a data::EnumRef's value)
        bool discovered = false;      // +0x14 m_Discovered
        KeyByMission targetMap;       // +0x18 m_TargetMapByMission: the state the travel loads
    };

    // 0x101B3520: the shortcut item of the map discovered (its first item of that m_TargetMapId)
    bool shortcutDiscovered(i32 mapId) const;

    // 0x101B32E0: the first shortcut item of the map, null without one
    const zd_ShortcutItem* shortcutOfMap(i32 mapId) const;

    // 0x101B38D0 (a manhole's unlock, 0x101B3AB0): the first item of that m_ShortcutId, not yet
    // discovered: the macro map's sewers of its map on (0x102159D0), discovered, the save manager's record
    // (0x101C01B0), each active player's score notice 3 (0x102A80E0: [I] the score's events aren't
    // mirrored), the two discovered (+0x3F8)
    void shortcutDiscover(i32 shortcutId);

    // 0x101B3370 (Exec_ShortcutLoadingLocking): the first item of that m_ShortcutId: the macro map's sewers
    // of its map off, not discovered (and the save manager's record when it was), the two discovered
    void shortcutLock(i32 shortcutId);

    // 0x101B3430 (the save manager's restore, 0x101BE4F0 / 0x101BE6B0): with ids, each item discovered
    // when its m_ShortcutId is among them (none: the items as they are)
    void shortcutsRestore(const std::vector<i32>& ids);

    // 0x101B34A0 (the save manager's snapshot 0x101C0020 and record 0x101C01B0): the discovered items'
    // m_ShortcutId
    std::vector<i32> shortcutsRecord() const;

    // +0x3F8 (ShortcutMap +0x10): at least two items discovered, set at each change (0x101B3320 at the
    // world's init, 0x101B38D0, 0x101B3370); the unlock's scanner mark asks it (0x101B3AB0)
    bool shortcutsTwoDiscovered() const { return twoDiscovered_; }
    const std::vector<zd_ShortcutItem>& shortcuts() const { return shortcuts_; }

    // vt+0x48 (0x10289080), from the AI manager's init at every world's reinit (0x10284DB0): the
    // scannables' list (+0x4E8) and the markers (+0x4D8) emptied, the shortcuts restored from the save
    // manager (0x101B3320 -> 0x101BE6B0 -> 0x101B3430) and the two discovered set. [I] Its list at +0x0
    // (0x10289E70), +0x518, +0x540, +0x548 and +0x4C0's vector aren't mirrored (nothing here reads them)
    void worldInit();

private:
    // 0x101B3320's and the changes' end: two discovered items or more (+0x3F8)
    void shortcutsCount();

    // m_ShortcutMap's read (0x1028A1F0 registers it at +0x3E8)
    void shortcutsRead(const reflx::View& values);

    // The fields 0x1028A1F0 registers for the weapons' handling
    void weaponsRead(const reflx::View& values);

    i32 lifePool_ = -1;  // +0x30 m_LifePool
    i32 mapType_ = 0;   // +0x34 m_MapType
    std::unique_ptr<zd_Hud> hud_;  // +0x508
    std::vector<zd_OBJRef*> scannables_;  // +0x4E8
    std::vector<zd_OBJRef*> prohibitedZones_;  // +0x4FC
    std::vector<zd_Marker> markers_;      // +0x4D8
    std::vector<zd_ShortcutItem> shortcuts_;  // +0x3E8 m_ShortcutMap's m_ShortcutList
    bool twoDiscovered_ = false;              // +0x3F8
    std::vector<u32> ellipseList_;  // +0xE0 m_EllipseList
    f32 skipPromptDuration_ = 0;    // +0xDC m_SkipRTCPromptDuration: how long the skip button waits for its key
    u32 ingameMenuSoundBank_ = 0;    // +0x3FC m_IngameMenuSoundBank
    zd_SoundKitPlayer ingameMenuSounds_; // +0x470 (host representation)

    // rabbids::s_XP_WeaponProficiencyTweaksByLevel (0x74 bytes)
    struct WeaponTweaks {
        std::vector<i32> proficiencyItems;                // +0x00 m_ProficiencyItems: the weapon types
        std::array<zd_WeaponModifiers, 5> modifiersByLevel;  // +0x10 m_ModifiersByLevel
    };

    std::array<zd_MTH_tt_Curve*, 6> xpWeaponsPerLevel_{};  // +0xFC m_XP_WeaponsPerLevel
    std::array<WeaponTweaks, 6> xpWeaponsModifierPerLevel_;  // +0x12C m_XP_WeaponsModifierPerLevel
    u32 xpVersusWeaponLevel_ = 0;                          // +0x3E4 m_XP_VersusWeaponLevel
};

// 0x100241F0: the game manager's HUD (DAT_1038D7B4 +0x44 -> +0x508), null without the managers
zd_Hud* zd_GameHud();

// What a template's prompt (its vt+0x58) does with the HUD, the shared part of 0x101799D0,
// 0x1016AB40 and 0x1017B6E0: the icon of its action (vt+0x98(0)) for the user's device type (its
// controller's +0x2C54) with press mode 0, −1 without a HUD (0x1012F200), then the text into the
// HUD's active text (0x1012E530) [I: the DLL's call has a null HUD then, here nothing]
class InteractiveTemplate;
void zd_PromptToHud(const InteractiveTemplate& t, bool show, const std::string& text);

}  // namespace rabbids
