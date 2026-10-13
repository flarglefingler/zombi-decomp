#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "abi/ai_model.h"
#include "reflx/reflection.h"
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

    // [I] Of its reflected fields (17,600 bytes of Mng_Game.reflx: the game's tuning) only the
    // weapons' handling tables are read: nothing here uses the others.
    explicit GameManager(const reflx::View& values);
    ~GameManager() override;

    // vt+0x0C (0x10289E20): the attach: the HUD made once (0x1012C9F0(0, 4): player 0's, on FIRe's
    // player 4) and the AIManager's +0x44. [I] As the other managers', the instance's init does it
    // here (docs/deviations.md T24).
    void zd_Init() override;

    // vt+0x4C (0x102898D0 -> 0x10289910), the AIManager's update: nothing until its +0x518 is set
    // [I: what sets it isn't traced; nothing here does], which it returns on at once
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

    // --- The weapons' handling (game_manager_weapons.cpp; docs/gameplay/firearms.md 7.1) ---
    // 0x10059710: the handling category whose m_ProficiencyItems lists the weapon type (each list
    // from its end, the categories in order), −1 for none (the melee weapons)
    i32 weaponCategory(i32 weaponType) const;
    // 0x10289C40: the handling level of `xp` (the game player's kills) in a category: its
    // m_XP_WeaponsPerLevel curve at xp + 0.5, + 0.5, at least 0, truncated, at most 4; 0 past the
    // categories; the versus level (m_XP_VersusWeaponLevel) with the game flags' bit 6 ([I] the game
    // flags are 0: docs/deviations.md T18)
    u32 weaponLevel(u32 category, i32 xp) const;
    // 0x10289D90: the category's modifiers at a level (m_XP_WeaponsModifierPerLevel[category]
    // .m_ModifiersByLevel[level]), null past the categories
    const zd_WeaponModifiers* weaponModifiers(u32 category, i32 level) const;

    // --- The items' names (game_manager_items.cpp; docs/gameplay/inventory.md 8) ---
    // 0x10289010: an item type's name, as the loot log shows it: the scanner application's (the DRC
    // manager's 18, APPAim 0x101DACA0 with its matchups), but 0x1FB while the quest items'
    // application holds it, the menus' text bank's file 1 entry 0x1A. [I] Empty without the scanner
    // application (the DLL dereferences it)
    static std::string itemName(i32 type);

    // --- The scanner's pickables (game_manager_scanner.cpp; docs/gameplay/scanner.md 2) ---
    // 0x10288A10: an object with a rabbids::ScannerPickable into the list (+0x4E8: data +0x4EC, count
    // +0x4F0) unless it's there already (its first update, 0x101E1350)
    void scannableAdd(zd_OBJ* object);
    // The list (0x100446C0 copies it): the objects' references (OBJ_ObjRefGet), which resolve to
    // null once an object is gone (the DLL keeps handles on them)
    const std::vector<zd_OBJRef*>& scannables() const { return scannables_; }

private:
    // The fields 0x1028A1F0 registers for the weapons' handling
    void weaponsRead(const reflx::View& values);

    std::unique_ptr<zd_Hud> hud_;  // +0x508
    std::vector<zd_OBJRef*> scannables_;  // +0x4E8
    std::vector<u32> ellipseList_;  // +0xE0 m_EllipseList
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
