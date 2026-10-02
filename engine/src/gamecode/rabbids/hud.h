#pragma once

#include <array>
#include <memory>
#include <string>

#include "core/types.h"

// The HUD: what the gamecode shows on FIRe's HUD movie (HUD.feu, FIRe's player 4) for a game
// player (the game manager's +0x508: 0xEC bytes, constructor 0x1012C9F0; no vtable or RTTI, so
// zd_). Its parts here: the cross HUD's four active text slots, which the interactions' prompts
// go to (0x1012E530) and its update sends as displayActiveTextEvent (0x1012EEE0), the crosshairs,
// the hit screen and the ten HUD elements it moves through the interface's movie elements.
// docs/formats/fire.md 7.
namespace rabbids {

class zd_Crosshair;
class zd_HudElement;
class zd_HudHitScreen;

class zd_Hud {
public:
    // 0x1012C9F0: the game player and FIRe's player it shows on (0 and 4 for the game manager's,
    // 0x10289E20), the slots empty, nothing made yet
    zd_Hud(u32 player, u32 firePlayer);
    // [I] Its destructor isn't located: its parts as 0x1012E190 deletes them
    ~zd_Hud();

    // 0x1012F690, from the game flow's set-up (0x1019E370): the logs emptied (0x1012E070,
    // 0x1012DF50: DisplayLogLootEvent and DisplayLogInfoMessageEvent "0"), the old parts deleted
    // (0x1012E190), the crosshairs, the hit screen and the HUD elements made
    void init();
    // 0x1012CF70, from the in-game state's enter (0x1019F280): their movie elements made, the two
    // logs' containers to be shown
    void start();
    // 0x10130020, from the in-game state's update (0x1019EFF0): every crosshair but the current one
    // hidden and each updated, the hit screen and the HUD elements updated, the active text sent
    // when it changed, and emptied when the movie's ClearCross came (the FireManager's, 0x102F33F0)
    // with every slot empty already
    void update(f32 dt);

    // 0x1012E530: the active text for an icon. Icons 1, 2, 4 and 5 are the cross HUD's slots
    // (+0x7C, +0x80, +0x78, +0x74): the text goes in (an empty one to hide), a change marking it to
    // send (+0x84); any other icon empties the four and sends displayActiveText2Event(show, text,
    // icon < 1 ? 10 : icon, isDRC, the extra text) at once (icon −1 for the multiplayer's keyboard
    // player, game flags 6 and 12)
    void activeTextSet(bool show, const std::string& text, i32 icon);
    // 0x1012EEE0: displayActiveTextEvent(visible, isDRC, slot 5, slot 4, slot 1, slot 2) when the
    // player's movie is loaded and running (vt+0x38, vt+0x34), then not to send; `visible` 2
    // without `keep`
    void activeTextSend(i32 visible, bool keep);
    // 0x1012F9B0: every slot empty
    bool activeTextEmpty() const;

    // 0x1012F200: the icon of an action for a device type and press mode, by the group of the
    // type's pad table that holds the action (rabbids::PlayerManager::padGroup); 0 for none
    static i32 icon(i32 type, i32 action, i32 press);

    // The HUD elements (+0x4C...+0x70) in init's order, which the gamecode reaches by their
    // offsets: the health bar (+0x4C), the rebirth message (+0x50), the torch's battery gauge
    // (+0x6C) and the ammunition's (+0x70); null before init
    enum : size_t { kHealthBar = 0, kRebirthMessage = 1, kBatteryIndicator = 8, kAmmoIndicator = 9 };
    zd_HudElement* element(size_t i) const { return elements_[i].get(); }
    // The current crosshair (+0x30 + +0xC × 4), which the weapons and the player's aim drive, and
    // the index the weapons write (+0xC: m_Crosshair_Id when aiming, 0 otherwise); null before init
    zd_Crosshair* crosshair() const { return crosshair_ < crosshairs_.size() ? crosshairs_[crosshair_].get() : nullptr; }
    u32 crosshairIndex() const { return crosshair_; }
    void crosshairIndexSet(u32 index) { crosshair_ = index; }
    // 0x1012FCB0 / 0x1012FCD0: the hit screen's alpha and visibility, with one (0x1012C690,
    // 0x1012C6B0), which its update sends (0x1012C6D0)
    void hitScreenAlphaSet(f32 a);
    void hitScreenVisibleSet(bool v);
    // 0x1012E070: the loot log emptied (DisplayLogLootEvent "0"); the player's death does it too
    void lootLogClear();
    // 0x1012EFE0: displayWeaponEvent(the byte's "%d")
    void weaponDisplay(u8 shown);
    // 0x1012EB30: displayDpadInventoryEvent with nine arguments: a, f, g, h, i as "%d", then b, c,
    // d, e as "%.2d"
    void dpadInventoryDisplay(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h, i32 i);

    // Tools: the slots' texts (5, 4, 1, 2: +0x74, +0x78, +0x7C, +0x80)
    const std::string& slot(size_t i) const { return slots_[i]; }
    u32 player() const { return player_; }  // +0x00: the game player
    u32 firePlayer() const { return firePlayer_; }

private:
    // 0x1012E190: the parts deleted
    void partsDelete();
    // 0x1012DF50: the info log emptied
    void infoLogClear();
    // The isDRC argument (0x1012E530, 0x1012EEE0): the game player's device type is 4 (the
    // GamePad), or true without the player
    bool isDrc() const;

    u32 player_ = 0;          // +0x00
    u32 firePlayer_ = 4;      // +0x04
    bool reset_ = false;      // +0x08
    u32 crosshair_ = 0;       // +0x0C: the current crosshair
    bool initDone_ = false;   // +0x10
    i32 rebirthState_ = -1;   // +0x1C
    f32 rebirthTime_ = -1;    // +0x24 (+0x28, its duration: 3)
    std::array<std::unique_ptr<zd_Crosshair>, 6> crosshairs_;  // +0x30...+0x44
    std::unique_ptr<zd_HudHitScreen> hitScreen_;              // +0x48
    // +0x4C...+0x70: dps_healthBar, dps_rebirth_message, dps_logloot_container,
    // dps_logInfoMessage_container, dps_gamertag_message, dps_XP_Bar, dps_levelNr_player,
    // dps_speedUpIcon, dps_battery_power_indicator, dps_ammo_indicator
    std::array<std::unique_ptr<zd_HudElement>, 10> elements_;
    // +0x74, +0x78, +0x7C, +0x80: the slots of icons 5, 4, 1, 2. The DLL keeps the texts'
    // pointers (the templates' strings) and compares them as strings; here, copies
    std::array<std::string, 4> slots_;
    // +0x84: to send. [I] The constructor leaves it as the allocator gives it: taken as clear
    bool dirty_ = false;
    f32 lootTimer_ = -1;      // +0xC4 (the loot log's lines: none are added here)
    f32 infoTimer_ = -1;      // +0xC8 (the info log's)
    // +0xDC, +0xDD: [I] the GamePad's HUD, set from the game players (0x1019E370: their +0x25) and a
    // mode (0x1010F980): taken as clear, so the GamePad's part (+0xD8, 0x10128A30) isn't made
    bool drcMode_ = false;    // +0xDC
    bool drcHud_ = false;     // +0xDD
    f32 queueTimer_ = 0;      // +0xE0
};

}  // namespace rabbids
