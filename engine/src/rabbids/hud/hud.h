#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "abi/handles.h"
#include "gear/types.h"

// The HUD: what the gamecode shows on FIRe's HUD movie (HUD.feu, FIRe's player 4) for a game
// player (the game manager's +0x508: 0xEC bytes, constructor 0x1012C9F0; no vtable or RTTI, so
// zd_). Its parts here: the cross HUD's four active text slots, which the interactions' prompts
// go to (0x1012E530) and its update sends as displayActiveTextEvent (0x1012EEE0), the crosshairs,
// the hit screen, the ten HUD elements it moves through the interface's movie elements and the loot
// log on the left (hud_loot_log.cpp). docs/formats/fire.md 7, docs/gameplay/inventory.md 8.
namespace rabbids {

class zd_Crosshair;
class zd_HudDrc;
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

    // 0x1012DF20 (the death state's enter): the four slots emptied (+0x74..+0x80), then
    // 0x1012EEE0(0, 1)
    void activeTextClear() {
        slots_ = {};
        activeTextSend(0, true);
    }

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
    zd_Crosshair* crosshair() const {
        return crosshair_ < crosshairs_.size() ? crosshairs_[crosshair_].get() : nullptr;
    }

    u32 crosshairIndex() const { return crosshair_; }
    void crosshairIndexSet(u32 index) { crosshair_ = index; }

    // 0x1012FCB0 / 0x1012FCD0: the hit screen's alpha and visibility, with one (0x1012C690,
    // 0x1012C6B0), which its update sends (0x1012C6D0)
    void hitScreenAlphaSet(f32 a);
    void hitScreenVisibleSet(bool v);

    // 0x1012DAD0 (hud_reset.cpp), from the game flow's front-end return (0x1019F7F0): the movie's variables
    // sent back to their blank values, the logs emptied and the parts deleted
    void reset();

    // 0x1012E070 (hud_loot_log.cpp): the loot log emptied (DisplayLogLootEvent "0", every line's
    // RemoveLogLootEvent and its element deleted); the player's death does it too
    void lootLogClear();

    // 0x1012D4C0 (hud_loot_log.cpp): a line on the loot log: `text`, or with a `type` the item's name
    // (GameManager::itemName); `kind` 8 a level up, 10 replacing the line of kind 10; the older lines
    // one row down, the log shown and its fade restarted. (Nothing with the game flow's +0xF4: [I]
    // clear here)
    void lootAdd(const std::string& text, i32 kind, i32 type, i32 count);

    // Tools: the loot log's lines and its timer and alpha
    struct zd_LootLineInfo {
        i32 id, row, kind;
        f32 ratio;
    };

    std::vector<zd_LootLineInfo> lootLines() const;
    f32 lootTimer() const { return lootTimer_; }
    f32 lootAlpha() const { return lootAlpha_; }

    // 0x1012EFE0: displayWeaponEvent(the byte's "%d")
    void weaponDisplay(u8 shown);

    // 0x10130DB0 with weapon 10, ammo type -1 and reserve 0 (mounted-gun caller 0x1020B970).
    void mountedWeaponDisplay(i32 ammunition, i32 magazineSize, bool overheated);

    // 0x1012EC70: displayFadeEvent(the argument's "%d"): the sleep's enter sends 1, its stop 0
    // (0x100F81A0, 0x100FA230)
    void fadeDisplay(i32 on);

    // 0x1012EB30: displayDpadInventoryEvent with nine arguments: a, f, g, h, i as "%d", then b, c,
    // d, e as "%.2d"
    void dpadInventoryDisplay(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h, i32 i);

    // The survivor's introduction (docs/gameplay/flow/death.md 6). Exec_DisplayRebirthMessage
    // (0x1001B5E0 -> 0x1001F7A0) writes its duration (+0x28) and state (+0x1C: 1 shown, 0 to hide)
    void rebirthMessageSet(bool display, f32 time) {
        rebirthDuration_ = time;
        rebirthState_ = display ? 1 : 0;
    }

    i32 zd_RebirthState() const { return rebirthState_; }  // tools

    // +0xDD, which the game flow's set-up (0x1019E370) writes from the game player's +0x25
    void zd_DrcHudSet(bool on) { drcHud_ = on; }

    // +0xD8: the GamePad's part (hud_drc.h), which the init makes with +0xDD; null without
    zd_HudDrc* drcPart() const { return drcPart_.get(); }

    // The missions' recap (rabbids/hud/hud_recap.cpp; the mission manager's banners)
    // 0x1012ECC0: displayRecapEvent(a, "1", "MAIN MISSION", b), a and b as "%d"
    void recapDisplay(i32 a, i32 b);

    // 0x1012F530: hideAllRecapEvent(the byte as "%d")
    void recapHideAll(u8 v);

    // The CCTV log (rabbids/hud/hud_cctv_log.cpp; the resources manager's, docs/gameplay/loot.md 8)
    // 0x1012E9A0: displayCCTVLogEvent(shown as "%d", the text)
    void cctvLogShow(bool shown, const std::string& text);

    // 0x1012D9B0 / 0x1012DA40: displayRecapSubEvent (a mission's line) / displayRecapObjectiveEvent (an
    // objective's) with the state's word (1 "on", 2 "off", 3 "validate", 4 "offToutNu") and the line
    void recapSubDisplay(const std::string& text, i32 state);
    void recapObjectiveDisplay(const std::string& text, i32 state);

    // The survivors' name tags (hud_gamertag.cpp; the HUD's tag list, +0x90, 0xC bytes each: the tag's
    // element, its id, a reference to the zombie it belongs to)
    // 0x1012D2F0 (called by the former survivor's zombie, once): gamerTagAdderEvent("gamertag_<id>",
    // `name`, "<text 7/0x31> <score>", `identity` as "%d") to FIRe's player, then a HUD element of the
    // same _fireDPSId kept in the list with `zombie`; the element, which the zombie positions and
    // updates every frame
    zd_HudElement* gamerTagAdd(i32 id, const std::string& name, i32 score, bool identity, zd_OBJRef* zombie);

    // 0x1012FBC0: gamerTagRemoverEvent("gamertag_<id>"), then the first entry of that id with an
    // element: the element deleted. With `partsDelete` (0x1012E190's) the entry stays and the zombie
    // it names (while it exists) forgets its element (+0xEB4); without (the zombie's own teardown,
    // 0x10097E10) the entry is erased
    void gamerTagRemove(i32 id, bool partsDelete);

    // +0x8: the HUD moved to the GamePad's screen (0x1012D0A0(1): never set here); the tags' view is
    // 2 then, else 0 (0x10094640 with 0x1000E540's constant 2)
    bool zd_HudOnDrc() const { return reset_; }

    // Tools: the tag list's size and the id and element of each
    size_t gamerTagCount() const { return tags_.size(); }
    i32 gamerTagId(size_t i) const { return tags_[i].id; }
    const zd_HudElement* gamerTagElement(size_t i) const { return tags_[i].element.get(); }

    // Tools: the slots' texts (5, 4, 1, 2: +0x74, +0x78, +0x7C, +0x80)
    const std::string& slot(size_t i) const { return slots_[i]; }
    u32 player() const { return player_; }  // +0x00: the game player
    u32 firePlayer() const { return firePlayer_; }

private:
    // 0x1012CC90 / 0x1012CE00 (hud_reset.cpp): displayHumanPointEvent / displayZombiePointEvent
    void pointEvent(const char* name, i32 points, i32 level);

    // 0x1012E190: the parts deleted
    void partsDelete();

    // 0x1012DF50: the info log emptied
    void infoLogClear();

    // 0x10130020's loot part (hud_loot_log.cpp): while the timer runs (+0xC4 >= 0), each line below
    // row 4 slides 0.1 of a row a frame toward its row (y (row + ratio) × 50, its frame round((row +
    // ratio) × 0.25 × 45)), a line at row 4 removed; after 8 s the container fades 0.02 a frame, then
    // the log is emptied
    void lootUpdate(f32 dt);

    // The isDRC argument (0x1012E530, 0x1012EEE0): the game player's device type is 4 (the
    // GamePad), or true without the player
    bool isDrc() const;

    u32 player_ = 0;          // +0x00
    u32 firePlayer_ = 4;      // +0x04
    bool reset_ = false;      // +0x08
    u32 crosshair_ = 0;       // +0x0C: the current crosshair
    bool initDone_ = false;   // +0x10

    // 0x1012FD00(1), from the update while the state (+0x1C) is 1: with a local player's actor
    // (0x102DB610), SetRebirthLogEvent to FIRe's player (+4) with the slot's survivor (its DNA,
    // +0x3D0): the name (0x102DA810), the menus' bank's text 7/0x26, the age (0x102DA650), text
    // 7/0x27, the job (0x102DA720), text 7/0x28 and the slot's alive time (+0x448, whole seconds as
    // L"%02d:%02d:%02d"); the first time (+0x20), dps_rebirth_message shown (0x10098A80(1)) and
    // sent to its frame 2 (flags | 0xC)
    void rebirthLogSend();
    i32 rebirthState_ = -1;   // +0x1C
    bool rebirthShown_ = false;   // +0x20
    f32 rebirthTime_ = -1;    // +0x24: the time shown, -1 before the first frame
    f32 rebirthDuration_ = 3.0f;  // +0x28 (the constructor's 3.0)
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

    // +0xA0 / +0xA4: the loot log's lines, 0x14 bytes each {element, row, id, ratio, kind}
    struct LootLine {
        std::unique_ptr<zd_HudElement> element;  // +0 (0x101252B0's, "logLootLine_<id>")
        i32 row = 0;                             // +4
        i32 id = 0;                              // +8
        f32 ratio = 0;                           // +0xC: the slide toward the row, 0 to 1
        i32 kind = 0;                            // +0x10
    };

    std::vector<LootLine> lootLines_;

    // +0x90 / +0x94: the survivors' name tags {element, id, the zombie's reference}
    struct GamerTag {
        std::unique_ptr<zd_HudElement> element;  // +0 (0x101252B0's, "gamertag_<id>")
        i32 id = 0;                              // +4
        zd_OBJRef* zombie = nullptr;             // +8 (0x10006150 of its object)
    };

    std::vector<GamerTag> tags_;
    i32 lootNextId_ = 0;      // +0xBC: the next line's id (back to 0 past 100)
    f32 lootTimer_ = -1;      // +0xC4: the time since the last line, −1 none
    bool lootShown_ = false;  // +0xCC: DisplayLogLootEvent("1") sent
    bool lootFirst_ = false;  // +0xCE: DisplayLogLootEvent("2") to send (at y 34, which no line reaches)
    f32 lootAlpha_ = 0;       // +0xD0: the container's alpha
    f32 infoTimer_ = -1;      // +0xC8 (the info log's)

    // +0xD8: the GamePad's part (0x10128A30), made by the init with +0xDD (docs/gameplay/inventory.md
    // 9.1); +0xDC, +0xDD: the GamePad's HUD: +0xDD set from the game players by the game flow's
    // set-up (0x1019E370: their +0x25, 1 for the single player), +0xDC a mode (0x1010F980, [I] taken
    // as clear)
    std::unique_ptr<zd_HudDrc> drcPart_;
    bool drcMode_ = false;    // +0xDC
    bool drcHud_ = false;     // +0xDD
    f32 queueTimer_ = 0;      // +0xE0
};

}  // namespace rabbids
