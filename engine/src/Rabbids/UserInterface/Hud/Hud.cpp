#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudLogs.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/TutorialManager.h"

// Hud (source): what the game manager's HUD does on FIRe's HUD movie besides its logs and name tags (HudLogs.cpp). It
// builds the HUD's parts and runs them each frame (init, start, update, the rebirth message), sends the weapon, fade
// and d-pad events, keeps the cross HUD's four active text slots (activeTextSet, activeTextSend), finds the icon of an
// action's prompt (icon), blanks every movie variable when the game flow returns to the front end (reset), and sends
// the mission manager's recap banners and the resources manager's CCTV log.
// Was: hud.cpp, hud_reset.cpp, hud_recap.cpp, hud_cctv_log.cpp.
// Specified in docs/formats/fire.md 7, docs/gameplay/inventory.md 8, docs/gameplay/flow/death.md (the reset),
// docs/gameplay/loot.md 8 (the CCTV log).

namespace Rabbids {

namespace {
// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84) the HUD reads are taken as clear, there's no
// game flow: bit 6 (the asymmetric multiplayer) and 12 (its keyboard player, the Wii Remote's
// crosshairs)
constexpr bool kGameFlagAsymmetricMultiplayer = false;  // bit 6
constexpr bool kGameFlagKeyboardPlayer = false;         // bit 12

// FIRe's players this file talks to besides the HUD's own (docs/formats/fire.md 2: the movie each one runs)
constexpr u32 kFirePlayerAsymmetricHud = 0;   // HUD_ASYMETRIC
constexpr u32 kFirePlayerDrcApplication = 1;  // HUD_DRC_APPLICATION
constexpr u32 kFirePlayerCommander = 2;       // HUD_COMMANDER
constexpr u32 kFirePlayerOnlineDrc = 5;       // HUD_ONLINE_DRC
constexpr i16 kDisplayGamePad = 2;            // the screen of the last three (the GamePad's)

// The cross HUD's icons that are its four slots (the group of the pad table that holds an action gives them: see icon)
// and the place of each slot's text in slots_ (+0x74, +0x78, +0x7C, +0x80)
constexpr i32 kIconCrossBottom = 5;  // group 0: E's prompt (+0x74)
constexpr i32 kIconCrossRight = 4;   // group 1: Q's prompt (+0x78)
constexpr i32 kIconCrossExtra1 = 1;  // group 2 (+0x7C)
constexpr i32 kIconCrossExtra2 = 2;  // group 3 (+0x80)
constexpr size_t kSlotBottom = 0;
constexpr size_t kSlotRight = 1;
constexpr size_t kSlotExtra1 = 2;
constexpr size_t kSlotExtra2 = 3;
constexpr i32 kIconMessage = 10;         // a message: shown alone, without a button (displayActiveText2Event's)
constexpr i32 kIconKeyboardPlayer = -1;  // the multiplayer's keyboard player (game flags 6 and 12)

// activeTextSend's `visible` when it is not asked to keep the caller's value (docs/formats/fire.md 7)
constexpr i32 kActiveTextVisibleUnchanged = 2;

// The frames of dps_rebirth_message and the hit screen
constexpr i32 kRebirthFrameOn = 2;      // sent when the message is first shown (0x1012FD00)
constexpr i32 kRebirthFrameOff = 0x2D;  // 45: dps_rebirth_message's OFF
constexpr i32 kHitScreenFrame = 2;      // the frame "hitScreen" is made with

// The rebirth log's labels: lines of the menus' bank's text file 7 (the player manager's +0x1000)
constexpr i32 kMenuTextFile = 7;
constexpr i32 kRebirthNameLabel = 0x26;
constexpr i32 kRebirthAgeLabel = 0x27;
constexpr i32 kRebirthJobLabel = 0x28;

// The sizes of the wide buffers formatW fills for an event's number (the size, then the characters kept): L"%d" is
// 8 / 7 (0x10319260), the padded numbers and the points' 0x20 / 0x1F, the survivor's alive time 0x10 / 0xF
constexpr size_t kNumberSize = 8;
constexpr size_t kNumberChars = 7;
constexpr size_t kLongNumberSize = 0x20;
constexpr size_t kLongNumberChars = 0x1F;
constexpr size_t kClockSize = 0x10;
constexpr size_t kClockChars = 0xF;

// The most arguments of an event this file sends (displayDpadInventoryEvent has nine)
constexpr size_t kMaxEventArguments = 10;

// A wide "%d" (0x102FDC20 with L"%d")
std::string number(i32 value) { return std::to_string(value); }

std::string numberWide(i32 value) { return formatW(kNumberSize, kNumberChars, "%d", value); }  // L"%d" 0x10319260

void event(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[kMaxEventArguments] = {};
    u16 count = 0;
    for (const std::string& argument : args) argv[count++] = argument.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, count, argv);
}
}  // namespace

Hud::Hud(u32 player, u32 firePlayer) : player_(player), firePlayer_(firePlayer) {}

Hud::~Hud() { partsDelete(); }

void Hud::partsDelete() {
    // 0x1012E190: the hit screen, the HUD elements, the crosshairs and the GamePad's part (its
    // 0x10128F90)
    hitScreen_.reset();
    for (auto& element : elements_) element.reset();
    for (auto& crosshair : crosshairs_) crosshair.reset();
    drcPart_.reset();

    // The survivors' tags: each one removed with its event (the entries stay while they are walked),
    // then the references let go and the list emptied
    for (size_t i = 0; i < tags_.size(); i++) gamerTagRemove(tags_[i].id, true);
    tags_.clear();
}

void Hud::infoLogClear() {
    // 0x1012DF50: the same for the info messages
    event(firePlayer_, "DisplayLogInfoMessageEvent", {number(0)});
    infoTimer_ = -1;
}

void Hud::init() {
    // 0x1012F690
    reset_ = false;
    lootLogClear();
    infoLogClear();
    partsDelete();

    // The six crosshairs, by the index the weapons write (crosshairIndexSet): the first two are the Wii
    // Remote's with game flag 12; the fifth is the empty one, which does nothing
    crosshairs_[0] = std::make_unique<Viseur>(kGameFlagKeyboardPlayer ? "viseur_wiiMote_1" : "viseur0", firePlayer_);
    crosshairs_[1] = std::make_unique<Viseur>(kGameFlagKeyboardPlayer ? "viseur_wiiMote_2" : "viseur1", firePlayer_);
    crosshairs_[2] = std::make_unique<Viseur>("viseur2", firePlayer_);
    crosshairs_[3] = std::make_unique<ViseurDouble>("viseur3", "viseur3Sub", firePlayer_);
    crosshairs_[4] = std::make_unique<Crosshair>(firePlayer_);
    crosshairs_[5] = std::make_unique<Viseur>("viseur2", firePlayer_);

    // +0xD8, the GamePad's part (0x10128A30 with FIRe's player), only with +0xDD
    if (drcHud_) drcPart_ = std::make_unique<HudDrc>(firePlayer_);

    // (i32(...): make_unique takes its arguments by reference, so the bare constant would be stored and read back)
    hitScreen_ = std::make_unique<HudHitScreen>("hitScreen", i32(kHitScreenFrame), firePlayer_);

    // The HUD elements, in the order of the element indexes (kHealthBar...)
    const char* const kElements[kElementCount] = {"dps_healthBar",
                                                  "dps_rebirth_message",
                                                  "dps_logloot_container",
                                                  "dps_logInfoMessage_container",
                                                  "dps_gamertag_message",
                                                  "dps_XP_Bar",
                                                  "dps_levelNr_player",
                                                  "dps_speedUpIcon",
                                                  "dps_battery_power_indicator",
                                                  "dps_ammo_indicator"};

    for (size_t i = 0; i < kElementCount; i++) elements_[i] = std::make_unique<HudElement>(kElements[i], firePlayer_);
    initDone_ = true;
}

void Hud::start() {
    // 0x1012CF70
    if (!reset_ && drcHud_ && g_FIRe_FIRe_Interface) {
        // The GamePad's movies on its display (vt+0x4C)
        if (drcMode_) {
            g_FIRe_FIRe_Interface->playerDisplaySet(kFirePlayerAsymmetricHud, kDisplayGamePad);
        } else {
            g_FIRe_FIRe_Interface->playerDisplaySet(kFirePlayerCommander, kDisplayGamePad);
            g_FIRe_FIRe_Interface->playerDisplaySet(kFirePlayerDrcApplication, kDisplayGamePad);
            g_FIRe_FIRe_Interface->playerDisplaySet(kFirePlayerOnlineDrc, kDisplayGamePad);
        }
    }

    if (!initDone_) return;  // [I] (the DLL has no check: init always ran before)
    hitScreen_->elementCreate();
    for (auto& element : elements_) element->elementCreate();

    // The two logs' containers shown unless they are already (vt+0x90)
    for (size_t index : {size_t(kLootLogContainer), size_t(kInfoLogContainer)}) {
        HudElement& container = *elements_[index];
        const bool visible = g_FIRe_FIRe_Interface &&
                             g_FIRe_FIRe_Interface->isMovieElementVisible(container.player(), container.element());

        if (!visible || (container.flags() & HudElement::kFlagVisibilityToSend) ||
            !(container.flags() & HudElement::kFlagVisible)) {
            container.flagsSet(container.flags() | (HudElement::kFlagVisible | HudElement::kFlagVisibilityToSend));
        }
    }

    for (auto& crosshair : crosshairs_) crosshair->elementCreate();

    // The GamePad's part's start (+0xD8, 0x1012C310)
    if (drcPart_) drcPart_->start();
}

void Hud::update(f32 dt) {
    // 0x10130020
    if (!initDone_) return;  // [I] (as above)

    // 0x10130C20: the queue's timer (+0xE0) and the queued item's show when it runs out (the queue,
    // +0xE4 / +0xE8, stays empty here)
    if (0.0f < queueTimer_) {
        queueTimer_ -= dt;
        if (queueTimer_ <= 0.0f) queueTimer_ = 0;
    }

    for (u32 i = 0; i < kCrosshairCount; i++) {
        if (i != crosshair_) crosshairs_[i]->visibleSet(false);  // vt+0x14(0)
        crosshairs_[i]->update(dt);                              // vt+0x20
    }

    // The loot log's lines (+0xA0: vt+0x10 each); (the info log's, +0xB0: none here)
    for (LootLine& line : lootLines_) line.element->update(dt);
    hitScreen_->update();  // 0x1012C6D0
    for (auto& element : elements_) element->update(dt);  // vt+0x10

    // The rebirth message (+0x1C, Exec_DisplayRebirthMessage's): 1 sends it every frame
    // (0x1012FD00(1)) and counts its time (+0x24, 0 on its first frame) until past its duration
    // (+0x28), then 0; 0 sends its frame 45 (dps_rebirth_message's OFF) and goes back to −1, where
    // nothing happens
    if (rebirthState_ == kRebirthShow) {
        rebirthLogSend();
        rebirthTime_ = rebirthTime_ == -1.0f ? 0.0f : rebirthTime_ + dt;
        if (rebirthDuration_ <= rebirthTime_ && rebirthTime_ != rebirthDuration_) rebirthState_ = kRebirthHide;
    } else if (rebirthState_ == kRebirthHide) {
        HudElement& message = *elements_[kRebirthMessage];
        if (message.frame() != kRebirthFrameOff || !(message.flags() & HudElement::kFlagFramePlays)) {
            message.flagsSet(message.flags() | (HudElement::kFlagFramePlays | HudElement::kFlagFrameToSend));
            message.frameSet(kRebirthFrameOff);
        }

        rebirthShown_ = false;
        rebirthState_ = kRebirthIdle;
        rebirthTime_ = -1;
    }

    if (dirty_) activeTextSend(activeTextEmpty() ? 0 : 1, true);
    FireManager* fireManager = FireManager::instance();
    if (fireManager && fireManager->commandGet("ClearCross") != 0 && activeTextEmpty()) {
        slots_ = {};
        activeTextSend(0, true);
    }

    // The loot log's slide and fade (+0xC4 >= 0); (the info log's, +0xC8: not here)
    lootUpdate(dt);

    // The GamePad's part's elements (+0xD8, the campaign's: 0x10130975)
    if (drcPart_) drcPart_->update(dt);
}

void Hud::rebirthLogSend() {
    // 0x1012FD00(1)
    PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;  // 0x102DBCF0(0), slot +0x10C8
    if (!player || player->state != 0 || !player->actor) return;  // 0x102DB610(.., 4)

    // The slot's DNA copy (+0x3D0, 0x101BE800's from the save's player state)
    const reflx::View dna = player->dna();
    const i32 seconds = i32(player->playTime);  // cvttsd2si of +0x448
    const std::string time =
        formatW(kClockSize, kClockChars, "%02d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
    StringStruct text;

    text.owner = playerManager->localizationMenuBank();  // +0x1000
    text.txtRank = kMenuTextFile;
    text.subRank = 0;
    auto label = [&](i32 id) {
        text.txdRank = id;
        return text.text();  // 0x10010D10 (L"" without a text)
    };

    event(firePlayer_, "SetRebirthLogEvent",
          {playerManager->survivorName(dna), label(kRebirthNameLabel), PlayerManager::survivorAge(dna),
           label(kRebirthAgeLabel), playerManager->survivorJob(dna), label(kRebirthJobLabel), time});
    if (!rebirthShown_) {
        HudElement& message = *elements_[kRebirthMessage];
        message.visibleSet(true);  // 0x10098A80(1)
        if (message.frame() != kRebirthFrameOn || !(message.flags() & HudElement::kFlagFramePlays)) {
            message.flagsSet(message.flags() | (HudElement::kFlagFramePlays | HudElement::kFlagFrameToSend));
            message.frameSet(kRebirthFrameOn);
        }

        rebirthShown_ = true;
    }
}

void Hud::weaponDisplay(u8 shown) {
    // 0x1012EFE0
    event(firePlayer_, "displayWeaponEvent", {formatW(kNumberSize, kNumberChars, "%d", i32(shown))});
}

void Hud::mountedWeaponDisplay(i32 ammunition, i32 magazineSize, bool overheated) {
    // 0x10130DB0's mounted-gun branch. 0x10130FD0 maps weapon 10 to icon 21;
    // the count goes in the fifth argument, coloured by empty/full/part-filled.
    // (A nested ternary: an if chain over the same three strings compiled to other instructions)
    const char* color = ammunition == 0 ? "#CC0000" : ammunition == magazineSize ? "#99FF00" : "#FFFFFF";
    const std::string count =
        formatW(kLongNumberSize, kLongNumberChars, "<font color=\"%s\">%.2d</font>", color, ammunition);

    event(firePlayer_, "updateWeaponEvent", {"21", "", "0", overheated ? "1" : "0", count, "00"});
}

void Hud::fadeDisplay(i32 on) {
    // 0x1012EC70 (the whole argument, unlike 0x1012EFE0's byte)
    event(firePlayer_, "displayFadeEvent", {formatW(kNumberSize, kNumberChars, "%d", on)});
}

void Hud::dpadInventoryDisplay(i32 shown, i32 count1, i32 count2, i32 count3, i32 count4, i32 icon1, i32 icon2,
                               i32 icon3, i32 icon4) {
    // 0x1012EB30
    event(firePlayer_, "displayDpadInventoryEvent",
          {formatW(kNumberSize, kNumberChars, "%d", shown), formatW(kNumberSize, kNumberChars, "%d", icon1),
           formatW(kNumberSize, kNumberChars, "%d", icon2), formatW(kNumberSize, kNumberChars, "%d", icon3),
           formatW(kNumberSize, kNumberChars, "%d", icon4), formatW(kLongNumberSize, kLongNumberChars, "%.2d", count1),
           formatW(kLongNumberSize, kLongNumberChars, "%.2d", count2),
           formatW(kLongNumberSize, kLongNumberChars, "%.2d", count3),
           formatW(kLongNumberSize, kLongNumberChars, "%.2d", count4)});
}

void Hud::hitScreenAlphaSet(f32 alpha) {
    // 0x1012FCB0
    if (hitScreen_) hitScreen_->alphaSet(alpha);
}

void Hud::hitScreenVisibleSet(bool visible) {
    // 0x1012FCD0
    if (hitScreen_) hitScreen_->visibleSet(visible);
}

namespace {
// The device types the pad tables are by (PlayerManager::padGroup: 0x1012C800 for type 1, 0x1012C770 for 2 and 3,
// 0x1012F490 for 4, 0x1012F4E0 for 5)
constexpr i32 kPadTypeXbox360 = 1;      // the campaign's
constexpr i32 kPadTypeWiiUPaddle = 2;   // 2 and 3 share a table
constexpr i32 kPadTypeWiiUPaddle2 = 3;
constexpr i32 kPadTypeGamePad = 4;      // the Wii U GamePad (the HUD's isDRC)
constexpr i32 kPadTypeWiiUMote = 5;
}  // namespace

bool Hud::isDrc() const {
    PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->slot(firePlayer_ == kFirePlayerTv ? 0 : 1) : nullptr;
    return player ? player->type == kPadTypeGamePad : true;
}

void Hud::activeTextSet(bool show, const std::string& text, i32 icon) {
    // 0x1012E530
    const i32 original = icon;
    if (kGameFlagAsymmetricMultiplayer && kGameFlagKeyboardPlayer) icon = kIconKeyboardPlayer;
    auto slotSet = [&](std::string& slotText) {
        const std::string& want = show ? text : std::string();
        if (slotText != want) {
            dirty_ = true;
            slotText = want;
        }
    };

    switch (icon) {
        case kIconCrossBottom:
            slotSet(slots_[kSlotBottom]);
            return;  // +0x74
        case kIconCrossRight:
            slotSet(slots_[kSlotRight]);
            return;  // +0x78
        case kIconCrossExtra1:
            slotSet(slots_[kSlotExtra1]);
            return;  // +0x7C
        case kIconCrossExtra2:
            slotSet(slots_[kSlotExtra2]);
            return;  // +0x80
        default:
            break;
    }

    if (!activeTextEmpty()) dirty_ = true;
    if (kGameFlagAsymmetricMultiplayer && kGameFlagKeyboardPlayer) icon = original;
    slots_ = {};

    // [I] The extra text, text list 7's line 0x19 for icon 0x1C (the player manager's +0x1000
    // texts, 0x10010D10), isn't fetched: no prompt here has that icon
    event(firePlayer_, "displayActiveText2Event",
          {number(show ? 1 : 0), text, number(icon < 1 ? kIconMessage : icon), number(isDrc() ? 1 : 0), std::string()});
}

void Hud::activeTextSend(i32 visible, bool keep) {
    // 0x1012EEE0
    if (!keep) visible = kActiveTextVisibleUnchanged;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->playerMovieLoaded(firePlayer_) || !fire->movieRunGet(firePlayer_)) return;
    event(firePlayer_, "displayActiveTextEvent",
          {number(visible), number(isDrc() ? 1 : 0), slots_[kSlotBottom], slots_[kSlotRight], slots_[kSlotExtra1],
           slots_[kSlotExtra2]});
    dirty_ = false;
}

bool Hud::activeTextEmpty() const {
    for (const std::string& slotText : slots_)
        if (!slotText.empty()) return false;
    return true;
}

namespace {
// Hud::icon's inputs and outputs. The press mode that asks for a hold's icon
constexpr i32 kPressHold = 1;

// The pad groups, by table (PlayerManager::padGroup). The first four are the face buttons A, B, X and Y of every
// table (their icons are the cross HUD's slots, above); the others differ by table. The Xbox 360 table's names are
// PlayerManagerInput.cpp's XboxGroup; the other tables' are [I], named by the icon their group gives (the DLL's
// 0x1012F200 doesn't name them)
constexpr i32 kGroupButtonA = 0;
constexpr i32 kGroupButtonB = 1;
constexpr i32 kGroupButtonX = 2;
constexpr i32 kGroupButtonY = 3;

constexpr i32 kXboxLeftBumper = 0xD;
constexpr i32 kXboxRightBumper = 0xE;
constexpr i32 kXboxLeftTrigger = 0xF;
constexpr i32 kXboxRightTrigger = 0x10;
constexpr i32 kXboxRightTriggerOrStick = 0x16;

constexpr i32 kPaddleLeftTrigger = 0xB;
constexpr i32 kPaddleRightTrigger = 0xC;
constexpr i32 kPaddleLeftBumper = 0xD;
constexpr i32 kPaddleRightBumper = 0xE;
constexpr i32 kPaddleRightTriggerAlt = 0x16;

constexpr i32 kDrcLeftBumper = 0xB;
constexpr i32 kDrcRightBumper = 0xC;
constexpr i32 kDrcLeftTrigger = 0xD;
constexpr i32 kDrcRightTrigger = 0xE;
constexpr i32 kDrcGroup21 = 0x15;  // [I] its icon 9 is not another table's
constexpr i32 kDrcRightTriggerAlt = 0x18;

constexpr i32 kMoteGroup1 = 1;  // the Wii mote table's groups that have an icon of their own, besides group 0
constexpr i32 kMoteGroup2 = 2;
constexpr i32 kMoteGroup3 = 3;
constexpr i32 kMoteGroup4 = 4;
constexpr i32 kMoteGroup5 = 5;
constexpr i32 kMoteGroup21 = 0x15;

// The icons the groups give besides the four slots (docs/formats/fire.md 7.1: 0xC, 0xD, 6 or 27, 3 or 28 for a hold,
// 9, 22 to 26)
constexpr i32 kIconNone = 0;
constexpr i32 kIconLeftBumper = 0xC;
constexpr i32 kIconRightBumper = 0xD;
constexpr i32 kIconLeftTrigger = 6;
constexpr i32 kIconLeftTriggerHold = 0x1B;
constexpr i32 kIconRightTrigger = 3;
constexpr i32 kIconRightTriggerHold = 0x1C;
constexpr i32 kIconRightTriggerAlt = 7;  // [I] the Xbox table's group 0x16 with press mode 1 (else 3)
constexpr i32 kIconDrcGroup21 = 9;       // [I] the GamePad table's group 0x15
constexpr i32 kIconMoteGroup1 = 0x18;    // [I] the Wii mote table's groups 1 and 0x15
constexpr i32 kIconMoteGroup2 = 0x16;
constexpr i32 kIconMoteGroup3 = 0x17;
constexpr i32 kIconMoteGroup4 = 0x1A;
constexpr i32 kIconMoteGroup5 = 0x19;
}  // namespace

i32 Hud::icon(i32 type, i32 action, i32 press) {
    // 0x1012F200 (its lookups on the player manager, ECX)
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return 0;
    const i32 group = playerManager->padGroup(type, action);

    if (type == kPadTypeGamePad) {
        switch (group) {
            case kGroupButtonA:
                return kIconCrossBottom;
            case kGroupButtonB:
                return kIconCrossRight;
            case kGroupButtonX:
                return kIconCrossExtra1;
            case kGroupButtonY:
                return kIconCrossExtra2;
            case kDrcLeftBumper:
                return kIconLeftBumper;
            case kDrcRightBumper:
                return kIconRightBumper;
            case kDrcLeftTrigger:
                return press == kPressHold ? kIconLeftTriggerHold : kIconLeftTrigger;
            case kDrcRightTrigger:
            case kDrcRightTriggerAlt:
                return press == kPressHold ? kIconRightTriggerHold : kIconRightTrigger;
            case kDrcGroup21:
                return kIconDrcGroup21;
            default:
                return kIconNone;
        }
    }

    if (type == kPadTypeXbox360) {
        switch (group) {
            case kGroupButtonA:
                return kIconCrossBottom;
            case kGroupButtonB:
                return kIconCrossRight;
            case kGroupButtonX:
                return kIconCrossExtra1;
            case kGroupButtonY:
                return kIconCrossExtra2;
            case kXboxLeftBumper:
                return kIconLeftBumper;
            case kXboxRightBumper:
                return kIconRightBumper;
            case kXboxLeftTrigger:
                return press == kPressHold ? kIconLeftTriggerHold : kIconLeftTrigger;
            case kXboxRightTrigger:
                return press == kPressHold ? kIconRightTriggerHold : kIconRightTrigger;
            case kXboxRightTriggerOrStick:
                return press == kPressHold ? kIconRightTriggerAlt : kIconRightTrigger;
            default:
                return kIconNone;
        }
    }

    if (type == kPadTypeWiiUPaddle || type == kPadTypeWiiUPaddle2) {
        switch (group) {
            case kGroupButtonA:
                return kIconCrossBottom;
            case kGroupButtonB:
                return kIconCrossRight;
            case kGroupButtonX:
                return kIconCrossExtra1;
            case kGroupButtonY:
                return kIconCrossExtra2;
            case kPaddleLeftTrigger:
                return press == kPressHold ? kIconLeftTriggerHold : kIconLeftTrigger;
            case kPaddleRightTrigger:
            case kPaddleRightTriggerAlt:
                return press == kPressHold ? kIconRightTriggerHold : kIconRightTrigger;
            case kPaddleLeftBumper:
                return kIconLeftBumper;
            case kPaddleRightBumper:
                return kIconRightBumper;
            default:
                return kIconNone;
        }
    }

    if (type == kPadTypeWiiUMote) {
        switch (group) {
            case kGroupButtonA:
                return kIconCrossBottom;
            case kMoteGroup1:
            case kMoteGroup21:
                return kIconMoteGroup1;
            case kMoteGroup2:
                return kIconMoteGroup2;
            case kMoteGroup3:
                return kIconMoteGroup3;
            case kMoteGroup4:
                return kIconMoteGroup4;
            case kMoteGroup5:
                return kIconMoteGroup5;
            default:
                return kIconNone;
        }
    }

    return kIconNone;
}

// The game manager's HUD reset (Hud's 0x1012DAD0): every variable of the HUD's movie sent back to
// its blank value, as the game flow's front-end return does (0x1019F7F0, docs/gameplay/flow/death.md).
namespace {
constexpr u32 kDrcFirePlayer = 8;  // watchYourDRCEvent's player (0x1012DB2B: the call's first argument): HUD_MENU

// The game flow's +0xFC, 7 from its constructor (0x1019B040): the human and zombie point events send it
// (0x1012CC90, 0x1012CE00). [I] Nothing else is known to write it in the campaign: not mirrored as a
// member, taken at its constructor's value (docs/deviations.md T330)
constexpr i32 kFlowPointsValue = 7;

// The highest level the point events send (their level is clamped to 0..5)
constexpr i32 kPointLevelMax = 5;

// The d-pad inventory's blank icon: what the reset (and the controller's blanking) sends for each of the four icons
constexpr i32 kDpadBlankIcon = 5;
}  // namespace

void Hud::pointEvent(const char* name, i32 points, i32 level) {
    // 0x1012CC90 (displayHumanPointEvent) and 0x1012CE00 (displayZombiePointEvent): the points, the level
    // clamped to 0..5, the game flow's +0xFC and the two team names of the scoreboard manager
    // (DAT_1039713C, 0x64B377B9: +0x34 and +0x5C, the pair chosen by its +0x80 and +0x58). [I] The
    // campaign never gives it names (the multiplayer's), so both are empty
    if (level < 0) {
        level = 0;
    } else if (level > kPointLevelMax) {
        level = kPointLevelMax;
    }

    const std::string pointsText = numberWide(points);
    const std::string levelText = formatW(kLongNumberSize, kLongNumberChars, "%d", level);
    const std::string flowText = formatW(kLongNumberSize, kLongNumberChars, "%d", kFlowPointsValue);

    event(firePlayer_, name, {pointsText, levelText, flowText, std::string(), std::string()});

    // With +0xDD and +0xDC both set the same event goes to FIRe's player 0 too
    if (drcHud_ && drcMode_)
        event(kFirePlayerAsymmetricHud, name, {pointsText, levelText, flowText, std::string(), std::string()});
}

void Hud::reset() {
    // 0x1012DAD0: the FIRe player's display back to the game player's; the active text emptied (icon −1)
    // and sent (0x1012E530(0, "", −1), 0x1012EEE0(0, 0)); the GamePad's HUD flags (+0xDC, +0xDD) cleared;
    // the subtitle emptied (0x1012ED30(0, "", 0)); the tutorial window sent again (0x102F1980(1)); then
    // the movie's variables blanked, in this order
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->playerDisplaySet(firePlayer_, i16(player_));  // vt+0x4C
    activeTextSet(false, std::string(), kIconKeyboardPlayer);
    activeTextSend(0, false);
    drcMode_ = false;
    drcHud_ = false;
    hudSubtitle(false, "", 0.0f);
    if (TutorialManager* tutorials = TutorialManager::instance()) tutorials->windowRefresh(true);
    event(kDrcFirePlayer, "watchYourDRCEvent", {numberWide(0), std::string()});
    event(firePlayer_, "updatePlayerStatusEvent", {numberWide(0), numberWide(0), numberWide(0)});
    cctvLogShow(false, std::string());
    recapDisplay(0, 1);
    weaponDisplay(0);
    event(firePlayer_, "displaySkillEvent", {numberWide(0), std::string()});

    // 0x10130A70(0, 0, 0, 0): updateComboEvent (the third and fourth "+%d" of 0x1032E1E4 when not blank)
    event(firePlayer_, "updateComboEvent",
          {numberWide(0), formatW(kLongNumberSize, kLongNumberChars, "+%d", 0), std::string(), std::string(),
           std::string()});
    event(firePlayer_, "updateChronoTextEvent", {numberWide(0), std::string()});
    event(firePlayer_, "displayInfoScoreEvent", {numberWide(0), std::string()});
    pointEvent("displayHumanPointEvent", 0, 0);
    pointEvent("displayZombiePointEvent", 0, 0);
    dpadInventoryDisplay(0, 0, 0, 0, 0, kDpadBlankIcon, kDpadBlankIcon, kDpadBlankIcon, kDpadBlankIcon);
    event(firePlayer_, "displayDeadScreenMultiEvent", {numberWide(0), std::string(), std::string(), std::string()});

    // 0x10130B60(0, "", 1): updateScoreDeathmatchEvent (the scoreboard manager's name last)
    event(firePlayer_, "updateScoreDeathmatchEvent", {numberWide(0), std::string(), numberWide(1), std::string()});

    // updatePowerTimerEvent twice: (0, "1", 1, "1") and (0, "2", 1, "1") (L"1" 0x10318CF8, L"2" 0x10318CFC)
    event(firePlayer_, "updatePowerTimerEvent", {numberWide(0), "1", numberWide(1), "1"});
    event(firePlayer_, "updatePowerTimerEvent", {numberWide(0), "2", numberWide(1), "1"});
    recapHideAll(1);
    lootLogClear();  // 0x1012E070
    infoLogClear();  // 0x1012DF50

    // (+0x08 set: 0x1012D0A0(0), which does nothing with +0xDD clear)
    partsDelete();  // 0x1012E190
}

// The HUD's missions recap (Hud's 0x1012D9B0, 0x1012DA40, 0x1012ECC0, 0x1012F530): the mission
// manager's banners to the HUD movie (FIRe vt+0xC on the HUD's FIRe player, +4).
namespace {
// The most arguments of a recap event (displayRecapEvent has four)
constexpr size_t kMaxRecapArguments = 4;

void recapEvent(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[kMaxRecapArguments] = {};
    u16 count = 0;
    for (const std::string& argument : args) argv[count++] = argument.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, count, argv);
}

// The state's word (0x102FDC20 of it into a 0x104 buffer): the states the mission manager's banners are in
constexpr i32 kStateOn = 1;
constexpr i32 kStateOff = 2;
constexpr i32 kStateValidate = 3;
constexpr i32 kStateOffToutNu = 4;

const char* stateWord(i32 state) {
    switch (state) {
        case kStateOn:
            return "on";
        case kStateOff:
            return "off";
        case kStateValidate:
            return "validate";
        case kStateOffToutNu:
            return "offToutNu";
        default:
            return "";  // ([I] the original sends its buffer unwritten)
    }
}
}  // namespace

void Hud::recapDisplay(i32 shown, i32 resetFlag) {
    // 0x1012ECC0 (L"%d" 0x10319260, L"1" 0x10318CF8)
    recapEvent(firePlayer_, "displayRecapEvent",
               {formatW(kNumberSize, kNumberChars, "%d", shown), "1", "MAIN MISSION",
                formatW(kNumberSize, kNumberChars, "%d", resetFlag)});
}

void Hud::recapHideAll(u8 hide) {
    // 0x1012F530
    recapEvent(firePlayer_, "hideAllRecapEvent", {formatW(kNumberSize, kNumberChars, "%d", i32(hide))});
}

void Hud::recapSubDisplay(const std::string& text, i32 state) {
    // 0x1012D9B0
    recapEvent(firePlayer_, "displayRecapSubEvent", {stateWord(state), text});
}

void Hud::recapObjectiveDisplay(const std::string& text, i32 state) {
    // 0x1012DA40
    recapEvent(firePlayer_, "displayRecapObjectiveEvent", {stateWord(state), text});
}

// The HUD's CCTV log (Hud's 0x1012E9A0): the resources manager's notice that the areas'
// resources were dealt again (docs/gameplay/loot.md 8), to the HUD movie (FIRe vt+0xC on the HUD's
// FIRe player, +4).
void Hud::cctvLogShow(bool shown, const std::string& text) {
    // 0x1012E9A0: displayCCTVLogEvent(L"%d" 0x10319260 of shown, the text)
    constexpr u16 kCctvLogArguments = 2;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string flag = formatW(kNumberSize, kNumberChars, "%d", i32(shown));
    const char* argv[kCctvLogArguments] = {flag.c_str(), text.c_str()};
    g_FIRe_FIRe_Interface->eventCall(firePlayer_, "displayCCTVLogEvent", kCctvLogArguments, argv);
}

}  // namespace Rabbids
