// MainMenuOptions.cpp: the main menu's options screens (member functions of MainMenu).
// rabbids' PC menus: the options list (menu state 0xC) and its pages (0xD..0x15), with the options
// block they edit (universe +0x10D0, the save's rabbids_save::Options: SaveManager's option fields).
// Each page is a few functions the menu's state machine calls (enter, show, value show, update, exit): the controller
// (0xD), the controls layout (0xE), the keyboard and mouse (0xF), the key remap (0x10), the display (0x11), the
// sound (0x12), the language (0x13), the credits (0x14) and the Uplay rewards (0x15). The top of the file holds what
// they share: the cues, events, text ranks and option ranges, the language table and the 20 remappable rows.
// Was: main_menu_options.cpp.
// Specified by docs/gameplay/flow/front_end.md, section 4, and docs/deviations.md: T115 (the host's display
// settings) and T128 (no UbiServices: the rewards stay locked).

#include <algorithm>
#include <array>

#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"

#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

namespace Rabbids {

namespace {
// --- The machine's events and the menu's cues ---

// The machine's page transition (seconds before the queued event is posted)
constexpr f32 kPageTransitionSeconds = 0.7f;

// The event every page posts to leave for the page it came from (the pause, the top menu, the options list)
constexpr i32 kEventPageBack = 7;

// The options list's events, one per row (0x101ACEE4's table); the keyboard page's REMAP CONTROLS posts the remap's
constexpr i32 kEventToController = 0xF;
constexpr i32 kEventToControls = 0x10;
constexpr i32 kEventToKeyboardMouse = 0x11;
constexpr i32 kEventToRemap = 0x12;
constexpr i32 kEventToDisplay = 0x13;
constexpr i32 kEventToSound = 0x14;
constexpr i32 kEventToLanguage = 0x15;
constexpr i32 kEventToCredits = 0x16;
constexpr i32 kEventToRewards = 0x17;

// The outgame camera's transition the options list's Back asks for outside a session (0x101ACD40)
constexpr i32 kOutgameBackTransition = 7;

// The menu cues (menuSound's items, 0x100099F0)
constexpr i32 kMenuCueMove = 0;         // the selection moved
constexpr i32 kMenuCueConfirm = 2;      // a confirm, a resume, an applied key
constexpr i32 kMenuCueBack = 3;         // Back, a reset to the defaults, a refused key
constexpr i32 kMenuCueAdjust = 4;       // a value adjusted, a row scrolled, a key awaited
constexpr i32 kMenuCueOutgameBack = 6;  // the outgame camera's transition 7 (0x101ACD40)

// The two movies the menu's events go to: FIRe's player 8 is the HUD_MENU movie, 7 its HUD_MENU_COMMANDER
constexpr u32 kPlayerMenu = 8;
constexpr u32 kPlayerCommander = 7;

// menuInputRead's mask of every input device (keyboard, controller, pads, mouse; 0x10009A60)
constexpr u32 kInputAll = 0xFFFF;

// The sound global (SND_InstanceParamSet 0x96 + 19) that the options' entry sets to 0 (0x101AAA30). [I] Its meaning
// (the menu music's state) is not traced; the start screen's music sets it too (MainMenu.h, musicSet)
constexpr i64 kMenuMusicGlobal = 0xA9;

// --- The game flow ---

// GF+0x84, the game flow's flags: bit 0 a game is running (the pause's options), bit 4 the pause flag
constexpr u32 kFlowInSession = 1u;
constexpr u32 kFlowPaused = 0x10u;

// --- The lists' rows ---

// A list shows eight rows at once; the long lists scroll by a row and keep the selection in view
constexpr i32 kVisibleRows = 8;
constexpr i32 kLastVisibleRow = 7;

// The footer button styles (MenuList::button): none, the DEFAULT button (style 2) and the BACK button (style 4)
constexpr i32 kFooterNone = 0;
constexpr i32 kFooterDefault = 2;
constexpr i32 kFooterBack = 4;

// The value strip of a two-choice row: its slider position and count (menuScrollbarShow). Its colour is the literal
// "0xffffff" at each call: a named character array for it compiles to other code (tucheck)
constexpr i32 kStripPosition = 1;
constexpr i32 kStripChoices = 2;

// Each row's action, the index the page's update and value show switch on. The options list's rows (the order of
// the events in optionsUpdate)
enum OptionsRow : i32 {
    kOptionsRowController = 0,
    kOptionsRowControls = 1,
    kOptionsRowKeyboardMouse = 2,
    kOptionsRowDisplay = 3,
    kOptionsRowSound = 4,
    kOptionsRowRewards = 5,
    kOptionsRowLanguage = 6,
    kOptionsRowCredits = 7,
};

enum ControllerRow : i32 {
    kControllerRowHandedness = 0,
    kControllerRowInvertY = 1,
    kControllerRowPadSensitivity = 2,
    kControllerRowVibration = 3,
    kControllerRowAimingAssist = 4,
    kControllerRowIcons = 5,
};

enum KeyboardMouseRow : i32 {
    kMouseRowInvert = 0,
    kMouseRowSensitivity = 1,
    kMouseRowRemap = 2,
};

// The display page's rows; the antialiasing row (5) is handled but its list row isn't shown (as in the DLL)
enum DisplayRow : i32 {
    kDisplayRowCrosshair = 0,
    kDisplayRowFov = 1,
    kDisplayRowBrightness = 2,
    kDisplayRowResolution = 3,
    kDisplayRowFullscreen = 4,
    kDisplayRowAntialiasing = 5,
    kDisplayRowVSync = 6,
    kDisplayRowSubtitles = 7,
};

enum SoundRow : i32 {
    kSoundRowOutput = 0,
    kSoundRowVolume = 1,
};

enum LanguageRow : i32 {
    kLanguageRowVoices = 0,
    kLanguageRowMenus = 1,
};

enum RewardRow : i32 {
    kRewardRowLogo = 0,
    kRewardRowBatSticker = 1,
};

// --- The menu bank's text ranks (menuText, 0x10006230) ---

// The footer and the yes / no values every page shares
constexpr i32 kTextOk = 99;
constexpr i32 kTextBack = 0x52;
constexpr i32 kTextOptionOn = 0x53;
constexpr i32 kTextOptionOff = 0x54;
constexpr i32 kTextDefault = 0x9E;

// The notice after a change of the display or the languages: "will not take effect until the next time you run
// the game" (docs/gameplay/flow/front_end.md 4)
constexpr i32 kTextDisplayNotice = 0xFB;

// The options list's rows and their descriptions
constexpr i32 kTextControllerOptions = 0x3A;
constexpr i32 kInfoControllerOptions = 0x3B;
constexpr i32 kTextControls = 0x135;
constexpr i32 kInfoControls = 0x136;
constexpr i32 kTextKeyboardMouseOptions = 0xB3;
constexpr i32 kInfoKeyboardMouseOptions = 0xB4;
constexpr i32 kTextDisplayOptions = 0xF4;
constexpr i32 kInfoDisplayOptions = 0xFD;
constexpr i32 kTextSoundOptions = 0xF5;
constexpr i32 kInfoSoundOptions = 0xFE;
constexpr i32 kTextLanguageOptions = 0x3E;
constexpr i32 kInfoLanguageOptions = 0x3F;
constexpr i32 kTextUplayRewards = 0x6D;
constexpr i32 kInfoUplayRewards = 0x6E;
constexpr i32 kTextCredits = 0x40;
constexpr i32 kInfoCredits = 0x41;

// The controller page's rows. [I] The labels are named by the option the row edits (the texts themselves are in the
// game's text bank, not read here)
constexpr i32 kTextHandedness = 0x2D;
constexpr i32 kInfoHandedness = 0x2E;
constexpr i32 kTextRightHanded = 0x2F;  // the value shown while the pad is not left-handed
constexpr i32 kTextLeftHanded = 0x30;
constexpr i32 kTextInvertY = 0x31;
constexpr i32 kInfoInvertY = 0x32;
constexpr i32 kTextPadSensitivity = 0x33;
constexpr i32 kInfoPadSensitivity = 0x34;
constexpr i32 kTextVibration = 0x114;
constexpr i32 kInfoVibration = 0x36;
constexpr i32 kTextAimingAssist = 0x37;
constexpr i32 kInfoAimingAssist = 0x38;
constexpr i32 kTextControllerIcons = 0xFF;
constexpr i32 kInfoControllerIcons = 0x100;
constexpr i32 kTextIconsXbox = 0x101;   // 0x10336138: XB, PS
constexpr i32 kTextIconsPlaystation = 0x102;

// The controls layout's description, and the texts of its five rows that the code builds one by one
constexpr i32 kInfoControlsLayout = 0x13A;
constexpr i32 kLayoutTextMove = 0x39;
constexpr i32 kLayoutTextScope = 0x4D;
constexpr i32 kLayoutTextFire = 0x44;
constexpr i32 kLayoutTextPause = 0x4A;
constexpr i32 kLayoutTextInventory = 0x3C;

// The keyboard and mouse page's rows, and the remap page's description and its awaited-key text
constexpr i32 kTextInvertMouse = 0xC7;
constexpr i32 kInfoInvertMouse = 0xC8;
constexpr i32 kTextMouseSensitivity = 0xC5;
constexpr i32 kInfoMouseSensitivity = 0xC6;
constexpr i32 kTextRemapControls = 0xC1;
constexpr i32 kInfoRemapControls = 0xC2;
constexpr i32 kInfoRemap = 0xC3;
constexpr i32 kTextPressAnyKey = 0xC4;  // "PRESS ANY KEY TO SET"

// The display page's rows
constexpr i32 kTextCrosshair = 0x43;
constexpr i32 kInfoCrosshair = 0x44;
constexpr i32 kTextFov = 0xB7;
constexpr i32 kInfoFov = 0xB8;
constexpr i32 kTextBrightness = 0x45;
constexpr i32 kInfoBrightness = 0x46;
constexpr i32 kTextResolution = 0xBB;
constexpr i32 kInfoResolution = 0xBC;
constexpr i32 kTextFullscreen = 0xF9;
constexpr i32 kInfoFullscreen = 0xFA;
constexpr i32 kTextVSync = 0xBD;
constexpr i32 kInfoVSync = 0xBE;
constexpr i32 kTextSubtitles = 0x47;
constexpr i32 kInfoSubtitles = 0x48;

// The sound page's rows and its output values (0x1033612C: STEREO, MONO)
constexpr i32 kTextSoundOutput = 0x49;
constexpr i32 kInfoSoundOutput = 0x4A;
constexpr i32 kTextVolume = 0xF6;
constexpr i32 kInfoVolume = 0xFC;
constexpr i32 kTextStereo = 0x7F;
constexpr i32 kTextMono = 0x80;

// The language page's rows
constexpr i32 kTextVoices = 0x4E;
constexpr i32 kInfoVoices = 0x4F;
constexpr i32 kTextMenusSubtitles = 0x50;
constexpr i32 kInfoMenusSubtitles = 0x51;

// The Uplay rewards' two rows, the "LOCKED" tag and the description both share
constexpr i32 kTextRewardLogo = 100;         // ZOMBI Logo
constexpr i32 kTextRewardBatSticker = 0x68;  // Cricket bat sticker
constexpr i32 kTextLocked = 0x120;
constexpr i32 kInfoReward = 0x121;

// --- The options' defaults, steps and ranges (0x1018E490 and the update's clamps) ---

// The categories optionsReset restores (0x1018E490's, as the pages ask them)
constexpr i32 kResetController = 0;
constexpr i32 kResetKeyboardMouse = 1;
constexpr i32 kResetDisplay = 2;
constexpr i32 kResetSound = 3;

// Every value adjusted by the arrows moves by a step of 5 (the percentages, the FOV, the brightness, the volume)
constexpr i32 kOptionStep = 5;

// The sliders' ends, and the defaults the pages read an unset option with
constexpr i32 kPercentMin = 0;
constexpr i32 kPercentMax = 100;
constexpr i32 kPadSensitivityDefault = 50;
constexpr i32 kMouseSensitivityDefault = 50;
constexpr i32 kMouseSensitivityMin = 5;  // the mouse never goes under 5
constexpr i32 kFovDefault = 60;
constexpr i32 kFovMin = 40;              // the menu offers 40..60
constexpr i32 kFovMax = 60;
constexpr i32 kFovShownOffset = 50;      // the page shows the FOV minus 50 as its percentage
constexpr i32 kBrightnessDefault = 60;   // 0x1018E860
constexpr i32 kVolumeDefault = 100;
constexpr i32 kResolutionWidthDefault = 1280;
constexpr i32 kResolutionHeightDefault = 720;

// --- The languages ---

// The credits movie's text-language flag (0x101A9960: the running text language 0x1A or 7 is flagged). [I] Which
// languages these two are is not traced (their rows in kLanguages: 26 and 7)
constexpr i32 kCreditsFlaggedLanguageA = 0x1A;
constexpr i32 kCreditsFlaggedLanguageB = 7;

// The credits' music: the level object that holds the kit (0x101AB600), the modifier class of a sound kit that
// OBJ_MDFGet asks for ([I] named by use; the same one MainMenu.cpp asks for) and the kit's item that plays
constexpr u32 kCreditsMusicObject = 0x8B0108E4;
constexpr i64 kSoundKitModifier = 0x16;
constexpr i64 kCreditsMusicItem = 2;

// The credits' countdown before event 7, once the movie told it finished (taken from the input timer each update)
constexpr f32 kCreditsEndCountdown = 500.0f;

// --- The remap page's keys ---

// The keys' slots (the key table of PlayerManagerInput.cpp): 0 is Esc; the left and right mouse buttons are fixed
constexpr i32 kKeySlotEscape = 0;
constexpr i32 kKeySlotNone = -1;
constexpr i32 kKeySlotMouseLeft = 103;
constexpr i32 kKeySlotMouseRight = 105;

// No remap row waits for a key
constexpr i32 kNoRowAwaited = -1;

// Action ids that PlayerManagerState.h doesn't name (docs/player.md, the pad table: its gameplay actions and the
// menus' 0x1xx twins). [I] The names come from that table
constexpr i32 kActionLook = 0x11;           // 17: the right stick's look
constexpr i32 kActionScan = 0x12;           // 18: the pad Y's scan
constexpr i32 kActionHolster1 = 0x0B;  // 11..14: the four holsters (the pad's left, right, left twice, right twice)
constexpr i32 kActionHolster2 = 0x0C;
constexpr i32 kActionHolster3 = 0x0D;
constexpr i32 kActionHolster4 = 0x0E;
constexpr i32 kMenuActionPadX = 0x101;  // the menus' twins of the pad's buttons: X (reload / drop)
constexpr i32 kMenuActionPadA = 0x103;  // A (use)
constexpr i32 kMenuActionPadRB = 0x104;  // RB (the U-turn's group)
constexpr i32 kMenuActionPadLB = 0x105;  // LB (the scanner's group)
constexpr i32 kMenuActionPadY = 0x106;  // Y (scan)
constexpr i32 kMenuActionHolster1 = 0x115;  // the pad's left, right, left twice and right twice
constexpr i32 kMenuActionHolster2 = 0x116;
constexpr i32 kMenuActionHolster3 = 0x117;
constexpr i32 kMenuActionHolster4 = 0x118;
constexpr i32 kMenuActionPadB = 0x119;  // B (the secondary interact)

// The controls layout's rows that the code builds one by one (displayControlsLayoutEvent's row numbers); the rest
// come from the table in controlsEnter
constexpr i32 kLayoutRowMove = 1;
constexpr i32 kLayoutRowScope = 0x14;
constexpr i32 kLayoutRowFire = 0x15;
constexpr i32 kLayoutRowPause = 0x16;
constexpr i32 kLayoutRowInventory = 0x17;

// The text file of the layout's descriptions (StringStruct::textOf's first rank). [I] named by use
constexpr i32 kLayoutTextFile = 7;

bool inSession() {
    Universe* universe = Universe::instance();
    return universe && (universe->gameFlow().flags() & kFlowInSession);
}

SaveManager* saves() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
}

// 0x103598A0: 0x101B0B20's nine {LyN language ID, menu rank, audio available} records, in the
// order the PC menu cycles through them
constexpr u32 kLanguageCount = 9;

constexpr size_t kLanguageIdColumn = 0;
constexpr size_t kLanguageRankColumn = 1;
constexpr size_t kLanguageAudioColumn = 2;

constexpr std::array<std::array<i32, 3>, kLanguageCount> kLanguages{{{0, 0x5A, 1},
                                                                     {2, 0x59, 1},
                                                                     {3, 0x5F, 1},
                                                                     {5, 0x5D, 1},
                                                                     {4, 0x5E, 1},
                                                                     {26, 0x60, 1},
                                                                     {6, 0x5C, 0},
                                                                     {11, 0x87, 0},
                                                                     {7, 0x5B, 0}}};

// 0x101B0B20(step, text): the language record of the current text (+0x1100) or audio (+0x1104)
// language, moved by `step` with a wrap, the audio counting only the records with their voices
const std::array<i32, 3>& language(i32 step, bool text) {
    const SaveManager* save = saves();
    const i32 id = save ? save->optionInt(text ? "languageText" : "languageAudio", 0) : 0;
    u32 position = 0;

    for (u32 i = 0; i < kLanguages.size(); ++i)
        if (kLanguages[i][kLanguageIdColumn] == id) {
            position = i;
            break;
        }
    while (step != 0) {
        const i32 direction = step > 0 ? 1 : -1;
        position = (position + kLanguageCount + u32(direction)) % kLanguageCount;
        if (text || kLanguages[position][kLanguageAudioColumn]) step -= direction;
    }

    return kLanguages[position];
}

// DLL 0x10359710: each remappable row's four actions (one editable key slot) and its menu rank
struct RemapRow {
    std::array<i32, 4> actions;
    i32 rank;
};

constexpr u32 kRemapRowCount = 20;

// {the row's actions (the key's action, then its pad twins; -1 none), the row's menu rank}
constexpr std::array<RemapRow, kRemapRowCount> kRemapRows{{
    {{{action::Forward, -1, -1, -1}}, 0xD7},
    {{{action::Back, -1, -1, -1}}, 0xD4},
    {{{action::Left, -1, -1, -1}}, 0xD5},
    {{{action::Right, -1, -1, -1}}, 0xD6},
    {{{action::Run, -1, -1, -1}}, 0xDA},
    {{{action::InteractPrimary, kMenuActionPadA, -1, -1}}, 0xD1},
    {{{action::InteractSecondary, kMenuActionPadB, -1, -1}}, 0xD3},
    {{{action::Reload, kMenuActionPadX, -1, -1}}, 0xD9},
    {{{kActionScan, kMenuActionPadY, -1, -1}}, 0xD2},
    {{{action::Torch, -1, -1, -1}}, 0xDD},
    {{{action::Inventory, -1, -1, -1}}, 0xCC},
    {{{action::NextWeapon, -1, -1, -1}}, 0xCB},
    {{{action::PreviousWeapon, -1, -1, -1}}, 0xCA},
    {{{kActionHolster1, kMenuActionHolster1, -1, -1}}, 0xCD},
    {{{kActionHolster2, kMenuActionHolster2, -1, -1}}, 0xCE},
    {{{kActionHolster3, kMenuActionHolster3, -1, -1}}, 0xCF},
    {{{kActionHolster4, kMenuActionHolster4, -1, -1}}, 0xD0},
    {{{action::Scanner, -1, -1, -1}}, 0xDB},
    {{{action::UTurn, -1, -1, -1}}, 0xDE},
    {{{action::Scope, -1, -1, -1}}, 0x107},
}};

// 0x101B0950(slot) for the row: refused for the two hard-coded slots and a slot another of the 20
// rows holds; else every action of the row bound to it (0x10001640) and the bindings kept
bool remapAssign(i32 row, i32 slot) {
    PlayerManager* playerManager = PlayerManager::instance();
    SaveManager* save = saves();
    if (!playerManager || !save || row < 0 || row >= i32(kRemapRows.size())) return false;
    if (slot == kKeySlotMouseLeft || slot == kKeySlotMouseRight) return false;
    for (size_t i = 0; i < kRemapRows.size(); ++i)
        if (i32(i) != row && playerManager->keySlot(kRemapRows[i].actions[0]) == slot) return false;
    for (i32 action : kRemapRows[size_t(row)].actions)
        if (action >= 0) playerManager->keyRemap(action, slot);
    save->keyBindingsSet(playerManager->keyBindingsSave());
    save->changed();

    return true;
}

bool increase(i32 code) { return code == kMenuRight || code == kMenuStickRight || code == kMenuClickValue; }
bool adjusting(i32 code) {
    return code == kMenuRight || code == kMenuLeft || code == kMenuStickRight || code == kMenuStickLeft ||
           code == kMenuClickValue || code == kMenuClickLabel;
}

bool moving(i32 code) { return code == kMenuDown || code == kMenuUp || code == kMenuStickDown || code == kMenuStickUp; }

void stripHide() { menuScrollbarShow(-1, 0, 0, "", "0xffffff"); }  // 0x10008740(-1, 0, 0, "", ...)

// The display page's adjustment of the row `action` (0x101A9BF0's switch on the update's arrows): `up` steps a value
// up, else down
void displayAdjust(SaveManager& save, i32 action, bool up) {
    switch (action) {
        case kDisplayRowCrosshair:
            save.optionBoolSet("noCrosshair", !save.optionBool("noCrosshair", false));
            break;
        case kDisplayRowFov:  // 0x1018E8E0
            save.optionIntSet("FOV", std::clamp(save.optionInt("FOV", kFovDefault) + (up ? kOptionStep : -kOptionStep),
                                                kFovMin, kFovMax));
            break;
        case kDisplayRowBrightness:  // 0x1018E860
            save.optionIntSet("brightness", std::clamp(save.optionInt("brightness", kBrightnessDefault) +
                                                           (up ? kOptionStep : -kOptionStep),
                                                       kPercentMin, kPercentMax));
            break;
        case kDisplayRowResolution:
            // The adapter's modes (vt+0x34): the current one's neighbour, the first when it isn't listed
            if (g_lynutils_DisplayInterface) {
                const auto modes = g_lynutils_DisplayInterface->displayModesGet();
                if (!modes.empty()) {
                    i32 next = 0;
                    for (size_t i = 0; i < modes.size(); ++i)
                        if (i32(modes[i].first) == save.optionInt("resolutionW", kResolutionWidthDefault) &&
                            i32(modes[i].second) == save.optionInt("resolutionH", kResolutionHeightDefault)) {
                            next = i32(i) + (up ? 1 : -1);
                            break;
                        }
                    const size_t mode = size_t((next + i32(modes.size())) % i32(modes.size()));
                    save.optionIntSet("resolutionW", i32(modes[mode].first));  // 0x1018E980
                    save.optionIntSet("resolutionH", i32(modes[mode].second));
                }
            }

            break;
        case kDisplayRowFullscreen:
            save.optionBoolSet("fullscreen", !save.optionBool("fullscreen", true));
            break;
        case kDisplayRowAntialiasing:  // 0x1018E2A0
            save.optionBoolSet("antialiasing", !save.optionBool("antialiasing", false));
            break;
        case kDisplayRowVSync:  // 0x1018E2B0
            save.optionBoolSet("VSync", !save.optionBool("VSync", false));
            break;
        case kDisplayRowSubtitles:
            save.optionBoolSet("noSubtitles", !save.optionBool("noSubtitles", true));
            break;
        default:
            break;
    }
}
}  // namespace

// --- The options root (0xB) and list (0xC) ---

void MainMenu::optionsRootEnter() {
    // 0x101AAA30: the options snapshot (+0, 0x68 bytes of universe +0x10D0) made once; parameter
    // 0xA9 at 0
    if (SaveManager* save = saves()) optionsSnapshot_ = save->optionsSnapshot();
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, kMenuMusicGlobal, 0.0f);
}

void MainMenu::optionsEnter() {
    // 0x101ACF10: the list's saved selection, the timer
    selection_ = optionsSelection_;
    timer_ = 0;
    optionsShow();
}

void MainMenu::optionsShow() {
    // 0x101ACC50: the eight categories, CREDITS only outside a session (GF+0x84 bit 0 clear: not in
    // the pause's options)
    MenuList list;
    list.add(kTextControllerOptions, kOptionsRowController, kInfoControllerOptions);  // CONTROLLER OPTIONS
    list.add(kTextControls, kOptionsRowControls, kInfoControls);  // CONTROLS
    list.add(kTextKeyboardMouseOptions, kOptionsRowKeyboardMouse,
             kInfoKeyboardMouseOptions);  // KEYBOARD / MOUSE OPTIONS
    list.add(kTextDisplayOptions, kOptionsRowDisplay, kInfoDisplayOptions);  // DISPLAY OPTIONS
    list.add(kTextSoundOptions, kOptionsRowSound, kInfoSoundOptions);  // SOUND OPTIONS
    list.add(kTextLanguageOptions, kOptionsRowLanguage, kInfoLanguageOptions);  // LANGUAGE OPTIONS
    list.add(kTextUplayRewards, kOptionsRowRewards, kInfoUplayRewards);  // UPLAY REWARDS
    if (!inSession()) list.add(kTextCredits, kOptionsRowCredits, kInfoCredits);  // CREDITS
    list.show(selection_, 0, false, true);
}

void MainMenu::optionsUpdate() {
    // 0x101ACD40
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, kInputAll);
    switch (code) {
        case kMenuStart:
            if (inSession()) {
                menuSound(kMenuCueConfirm);
                resume();
                return;
            }

            [[fallthrough]];
        case kMenuConfirm: {
            menuSound(kMenuCueConfirm);
            optionsSelection_ = selection_;

            // The action's event (0x101ACEE4's table), by the row's action
            static constexpr i32 kEvents[] = {kEventToController, kEventToControls, kEventToKeyboardMouse,
                                              kEventToDisplay,    kEventToSound,    kEventToRewards,
                                              kEventToLanguage,   kEventToCredits};
            const i32 action = menuListAction(selection_);

            if (action < 0 || action > kOptionsRowCredits) return;
            transitionQueue(kEvents[action], kPageTransitionSeconds, selection_);

            return;
        }
        case kMenuBack:
            transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
            menuSound(kMenuCueBack);
            optionsSelection_ = 0;

            // Outside a session the outgame camera's transition 7 and cue 6
            if (!inSession())
                if (OutgameManager* outgame = OutgameManager::instance())
                    if (outgame->transition(kOutgameBackTransition)) menuSound(kMenuCueOutgameBack);

            return;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(kMenuCueMove);
            optionsShow();
            return;
        default:
            return;
    }
}

// --- What the pages share ---

void MainMenu::pageReset() {
    // The pages' entries: the selection, +0xA0 and the timer cleared, the options snapshot taken
    // again (0x1A dwords of universe +0x10D0), the online rewards' flags (0x102DC9D0: none here)
    selection_ = 0;
    timer_ = 0;
    if (SaveManager* save = saves()) optionsSnapshot_ = save->optionsSnapshot();
}

void MainMenu::optionsSave() {
    // 0x101AAAB0: the global saved (0x101BCDE0) when the options differ from the snapshot
    // (0x1018E1A0); else the save record's options taken back (0x101BE0A0: nothing changed here)
    SaveManager* save = saves();
    if (save && save->optionsSnapshot() != optionsSnapshot_) save->changed();
}

void MainMenu::pageBack() {
    // A page's Back: cue 3, the save, the empty value strip, event 7 after the transition
    menuSound(kMenuCueBack);
    optionsSave();
    stripHide();
    transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
}

void MainMenu::pageResume() {
    // Pad Start in session: the save, cue 2, the resume (0x101AD5F0)
    optionsSave();
    menuSound(kMenuCueConfirm);
    resume();
}

void MainMenu::optionsReset(i32 category) {
    // 0x1018E490's categories as the pages ask them (0 the controller, 1 the keyboard and mouse, 2 the
    // display, 3 the sound)
    SaveManager* save = saves();
    if (!save) return;
    switch (category) {
        case kResetController:  // +0..+3, +0x38 = 50, +8
            for (const char* name : {"isInvertedYaxis", "isLeftHanded", "noVibration", "noAimingAssist"})
                save->optionBoolSet(name, false);
            save->optionIntSet("padSensitivity", kPadSensitivityDefault);
            save->optionIntSet("PCControllerIconsHelp", 0);

            break;
        case kResetKeyboardMouse:  // +0x10 = 50 (and +0x14, its 1.5 · 1.235^.. factor), +0xC
            save->optionIntSet("mouseSensitivity", kMouseSensitivityDefault);
            save->optionBoolSet("invertMouse", false);
            break;
        case kResetDisplay:
            // +4 0, the brightness 60 (0x1018E860), +0x1C / +0x1D 0 (a u16), +0x18 60, +0x28 1, +5 1,
            // 1280x720 then the display's first mode (lynutils::DisplayInterface vt+0x34), if any
            save->optionBoolSet("noCrosshair", false);
            save->optionIntSet("brightness", kBrightnessDefault);
            save->optionBoolSet("antialiasing", false);
            save->optionBoolSet("VSync", false);
            save->optionIntSet("FOV", kFovDefault);
            save->optionBoolSet("fullscreen", true);
            save->optionBoolSet("noSubtitles", true);
            save->optionIntSet("resolutionW", kResolutionWidthDefault);
            save->optionIntSet("resolutionH", kResolutionHeightDefault);
            if (g_lynutils_DisplayInterface) {
                const auto modes = g_lynutils_DisplayInterface->displayModesGet();
                if (!modes.empty()) {
                    save->optionIntSet("resolutionW", i32(modes.front().first));
                    save->optionIntSet("resolutionH", i32(modes.front().second));
                }
            }

            break;
        case kResetSound:
            // The output (+0x40) 0 (slib::ai vt+0x28(0)), the volume (+0x2C) 100 (vt+0x2C(0)), +7 1; (the
            // output test's restart, +0x44 / +0x48: not mirrored)
            save->optionIntSet("soundOutput", 0);
            save->optionIntSet("volume", kVolumeDefault);
            save->optionBoolSet("PS4PrepperOnController", true);

            break;
        default:
            return;
    }

    save->optionsApply();
}

// --- The controller page (0xD) ---

void MainMenu::controllerEnter() {
    // 0x101A8F90
    pageReset();
    controllerShow();
    controllerValueShow();
}

void MainMenu::controllerShow() {
    // 0x101A8BC0: the footer BACK and DEFAULT (style 2, rank 0x9E)
    MenuList list;
    list.add(kTextHandedness, kControllerRowHandedness, kInfoHandedness);
    list.add(kTextInvertY, kControllerRowInvertY, kInfoInvertY);
    list.add(kTextPadSensitivity, kControllerRowPadSensitivity, kInfoPadSensitivity);
    list.add(kTextVibration, kControllerRowVibration, kInfoVibration);
    list.add(kTextAimingAssist, kControllerRowAimingAssist, kInfoAimingAssist);
    list.add(kTextControllerIcons, kControllerRowIcons, kInfoControllerIcons);
    list.button(0, kFooterBack, kTextBack);
    list.button(1, kFooterDefault, kTextDefault);
    list.show(selection_, 0, false, true);
}

void MainMenu::controllerValueShow() {
    // 0x101A9030
    const SaveManager* save = saves();
    if (!save) return;

    switch (menuListAction(selection_)) {
        case kControllerRowHandedness:
            menuChoiceShow(selection_, !save->optionBool("isLeftHanded", false), kTextRightHanded, kTextLeftHanded);
            break;
        case kControllerRowInvertY:
            menuChoiceShow(selection_, save->optionBool("isInvertedYaxis", false), kTextOptionOn, kTextOptionOff);
            break;
        case kControllerRowPadSensitivity:
            menuPercentShow(selection_, save->optionInt("padSensitivity", kPadSensitivityDefault));
            break;
        case kControllerRowVibration:
            menuChoiceShow(selection_, !save->optionBool("noVibration", false), kTextOptionOn, kTextOptionOff);
            break;
        case kControllerRowAimingAssist:
            menuChoiceShow(selection_, !save->optionBool("noAimingAssist", false), kTextOptionOn, kTextOptionOff);
            break;
        case kControllerRowIcons:  // 0x10336138: XB, PS
            menuScrollbarShow(
                selection_, kStripPosition, kStripChoices,
                menuText(save->optionInt("PCControllerIconsHelp", 0) ? kTextIconsPlaystation : kTextIconsXbox),
                "0xffffff");

            break;
        default:
            break;
    }
}

void MainMenu::controllerUpdate() {
    // 0x101A8CD0 (a confirm does nothing on this page)
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    SaveManager* save = saves();
    if (code == kMenuStart) {
        if (inSession()) pageResume();
        return;
    }

    if (code == kMenuBack) {
        pageBack();
        return;
    }

    if (moving(code)) {
        menuSound(kMenuCueMove);
        controllerValueShow();
        controllerShow();
        return;
    }

    if (code == kMenuDelete) {
        menuSound(kMenuCueBack);
        optionsReset(kResetController);
        controllerValueShow();
        return;
    }

    if (!adjusting(code) || !save) return;
    menuSound(kMenuCueAdjust);
    switch (menuListAction(selection_)) {
        case kControllerRowHandedness:
            save->optionBoolSet("isLeftHanded", !save->optionBool("isLeftHanded", false));
            break;
        case kControllerRowInvertY:
            save->optionBoolSet("isInvertedYaxis", !save->optionBool("isInvertedYaxis", false));
            break;
        case kControllerRowPadSensitivity:
            save->optionIntSet("padSensitivity", std::clamp(save->optionInt("padSensitivity", kPadSensitivityDefault) +
                                                                (increase(code) ? kOptionStep : -kOptionStep),
                                                            kPercentMin, kPercentMax));
            break;
        case kControllerRowVibration:
            save->optionBoolSet("noVibration", !save->optionBool("noVibration", false));
            break;
        case kControllerRowAimingAssist:
            save->optionBoolSet("noAimingAssist", !save->optionBool("noAimingAssist", false));
            break;
        case kControllerRowIcons:  // toggles between 0 and 1
            save->optionIntSet("PCControllerIconsHelp", (save->optionInt("PCControllerIconsHelp", 0) - 1) & 1);
            break;
        default:
            break;
    }

    save->optionsApply();
    controllerValueShow();
}

// --- The controls layout (0xE) ---

void MainMenu::controlsEnter() {
    // 0x101A94C0 -> 0x101A9140: one empty row with the description 0x13A, the footer BACK, no
    // highlight; then the 24 rows of the layout (displayControlsLayoutEvent)
    selection_ = 0;
    timer_ = 0;
    MenuList list;
    list.addDescribed(0, kInfoControlsLayout);  // 0x10006290
    list.button(0, kFooterBack, kTextBack);
    list.button(1, kFooterNone, 0);
    list.button(2, kFooterNone, 0);
    list.show(selection_, 0, false, false);
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;
    const u32 menuBank = playerManager->localizationMenuBank();
    OBJ* owner = menuBank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(menuBank) : nullptr;

    // The second string: the game flow's pause flag (GF+0x84 bit 4)
    Universe* universe = Universe::instance();
    const char* pausedFlag = universe && (universe->gameFlow().flags() & kFlowPaused) ? "1" : "0";

    // One layout row: its number, its action's id (as text) and its keys' names, the description's rank. [I] The last
    // three strings describe a second key on the rows that have a combination (Scope and Fire: "8", "7" and the
    // Aim key's name; "7" is the Aim action's id); the first one's meaning is not traced
    const auto row = [&](i32 rowNumber, const std::string& action, const std::string& keys, i32 rank,
                         const std::string& comboMark = {}, const std::string& comboAction = {},
                         const std::string& comboKeys = {}) {
        const std::string rowText = std::to_string(rowNumber),
                          description = StringStruct::textOf(owner, kLayoutTextFile, rank, 0);
        menuEvent(kPlayerMenu, "displayControlsLayoutEvent",
                  {"1", pausedFlag, rowText.c_str(), action.c_str(), keys.c_str(), description.c_str(),
                   comboMark.c_str(), comboAction.c_str(), comboKeys.c_str()});
    };

    // 0x101A9660 (its own text, action "0"), 0x101A9770 (an action's key), 0x101A94F0 (two)
    const std::string move = std::string(playerManager->keyName(action::Run)) + "+" +
                             playerManager->keyName(action::Left) + "+" + playerManager->keyName(action::Right) + "+" +
                             playerManager->keyName(action::Forward) + "+" + playerManager->keyName(action::Back);

    row(kLayoutRowMove, "0", move, kLayoutTextMove);

    // {the row's action, its row number, its description's rank} (the table keeps the name kRows: another name for
    // this local compiles to a different object, tucheck)
    constexpr std::array<std::array<i32, 3>, 18> kRows{{{kActionLook, 2, 0x46},
                                                        {action::Torch, 3, 0x3B},
                                                        {kMenuActionPadRB, 4, 0x4B},
                                                        {kMenuActionPadLB, 5, 0x4C},
                                                        {action::Scanner, 6, 0x38},
                                                        {action::UTurn, 7, 0x45},
                                                        {action::Aim, 8, 0x37},
                                                        {action::Push, 9, 0x43},
                                                        {action::InteractPrimary, 10, 0x47},
                                                        {action::InteractSecondary, 0xB, 0x48},
                                                        {action::Reload, 0xC, 0x49},
                                                        {kActionScan, 0xD, 0x4E},
                                                        {action::NextWeapon, 0xE, 0x3D},
                                                        {action::PreviousWeapon, 0xF, 0x42},
                                                        {kActionHolster1, 0x10, 0x3E},
                                                        {kActionHolster2, 0x11, 0x3F},
                                                        {kActionHolster3, 0x12, 0x40},
                                                        {kActionHolster4, 0x13, 0x41}}};

    for (const auto& layout : kRows)
        row(layout[1], std::to_string(layout[0]), playerManager->keyName(layout[0]), layout[2]);
    row(kLayoutRowScope, "5", playerManager->keyName(action::Scope), kLayoutTextScope, "8", "7",
        playerManager->keyName(action::Aim));
    row(kLayoutRowFire, "6", playerManager->keyName(action::Fire), kLayoutTextFire, "8", "7",
        playerManager->keyName(action::Aim));
    row(kLayoutRowPause, "0", "Esc", kLayoutTextPause);
    row(kLayoutRowInventory, "25", playerManager->keyName(action::Inventory), kLayoutTextInventory);
}

void MainMenu::controlsExit() {
    // 0x101A9010 (also the controller page's exit)
    stripHide();
}

void MainMenu::controlsUpdate() {
    // 0x101A93E0: Back hides the layout, cue 3, the strip, event 7 after the transition
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    if (code != kMenuBack) return;
    menuEvent(kPlayerMenu, "displayControlsLayoutEvent", {"0", "0", "0", "0", "0", "", "", "", ""});
    menuSound(kMenuCueBack);
    stripHide();
    transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
}

// --- The keyboard and mouse page (0xF) ---

void MainMenu::keyboardMouseEnter() {
    // 0x101AB010: the list shown twice (its footer reads the shown list's action)
    pageReset();
    keyboardMouseShow();
    keyboardMouseShow();
    keyboardMouseValueShow();
}

void MainMenu::keyboardMouseShow() {
    // 0x101AAC80: on the first two rows the footer BACK, DEFAULT and none
    MenuList list;
    list.add(kTextInvertMouse, kMouseRowInvert, kInfoInvertMouse);
    list.add(kTextMouseSensitivity, kMouseRowSensitivity, kInfoMouseSensitivity);
    list.add(kTextRemapControls, kMouseRowRemap, kInfoRemapControls);
    const i32 action = menuListAction(selection_);
    if (action == kMouseRowInvert || action == kMouseRowSensitivity) {
        list.button(0, kFooterBack, kTextBack);
        list.button(1, kFooterDefault, kTextDefault);
        list.button(2, kFooterNone, 0);
    }

    list.show(selection_, 0, false, true);
}

void MainMenu::keyboardMouseValueShow() {
    // 0x101AB090
    const SaveManager* save = saves();
    if (!save) return;
    switch (menuListAction(selection_)) {
        case kMouseRowInvert:
            menuChoiceShow(selection_, save->optionBool("invertMouse", false), kTextOptionOn, kTextOptionOff);
            break;
        case kMouseRowSensitivity:
            menuPercentShow(selection_, save->optionInt("mouseSensitivity", kMouseSensitivityDefault));
            break;
        case kMouseRowRemap:
            menuEvent(kPlayerMenu, "displaySoloMultiScrollbarEvent", {"0"});
            menuEvent(kPlayerCommander, "displaySoloMultiScrollbarDRCEvent", {"0"});
            break;
        default:
            break;
    }
}

void MainMenu::keyboardMouseUpdate() {
    // 0x101AAD60
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    const i32 action = menuListAction(selection_);
    SaveManager* save = saves();

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                pageResume();
                return;
            }

            [[fallthrough]];
        case kMenuConfirm:
            if (action == kMouseRowRemap) {  // REMAP CONTROLS: event 0x12
                menuSound(kMenuCueConfirm);
                transitionQueue(kEventToRemap, kPageTransitionSeconds, selection_);
            }

            return;
        case kMenuBack:
            pageBack();
            return;
        case kMenuDelete:
            menuSound(kMenuCueBack);
            optionsReset(kResetKeyboardMouse);
            keyboardMouseValueShow();
            return;
        default:
            break;
    }

    if (moving(code)) {
        menuSound(kMenuCueMove);
        keyboardMouseValueShow();
        keyboardMouseShow();
        return;
    }

    if (!adjusting(code) || !save) return;
    menuSound(kMenuCueAdjust);
    if (action == kMouseRowInvert) {
        save->optionBoolSet("invertMouse", !save->optionBool("invertMouse", false));
    } else if (action == kMouseRowSensitivity) {
        save->optionIntSet("mouseSensitivity",
                           std::clamp(save->optionInt("mouseSensitivity", kMouseSensitivityDefault) +
                                          (increase(code) ? kOptionStep : -kOptionStep),
                                      kMouseSensitivityMin, kPercentMax));
    } else if (action == kMouseRowRemap && (code == kMenuClickValue || code == kMenuClickLabel)) {
        menuSound(kMenuCueConfirm);
        transitionQueue(kEventToRemap, kPageTransitionSeconds, selection_);
    }

    save->optionsApply();
    keyboardMouseValueShow();
}

// --- The remap page (0x10) ---

void MainMenu::remapEnter() {
    // 0x101A8B60: shown twice (its footer reads the shown list's action)
    selection_ = 0;
    timer_ = 0;
    remapShow();
    remapShow();
}

void MainMenu::remapExit() {
    // 0x101A8BA0: the keys' names to the movies (0x10001E90), the first row shown back to 0
    if (const PlayerManager* playerManager = PlayerManager::instance()) playerManager->keyMappingSend();
    scroll_ = 0;
}

void MainMenu::remapShow() {
    // 0x101A8600: the description 0xC3, each row's label and its key's name ("-" unbound; the
    // awaited row's "PRESS ANY KEY TO SET", 0xC4); the footer DEFAULT while the selected row isn't
    // on its default key, BACK alone while a key is awaited; the rows from +0x244 with their keys
    // (displayKeymappingEvent)
    const PlayerManager* playerManager = PlayerManager::instance();
    MenuList list;
    list.describe(kInfoRemap);
    for (size_t i = 0; i < kRemapRows.size(); ++i) {
        const i32 action = kRemapRows[i].actions[0];
        std::string key;
        if (remapAwait_ == i32(i))
            key = menuText(kTextPressAnyKey);
        else if (const i32 slot = playerManager ? playerManager->keySlot(action) : kKeySlotNone; slot < 0)
            key = "-";
        else
            key = playerManager->keySlotName(slot);
        list.addKey(menuText(kRemapRows[i].rank), action, key);
    }

    if (remapAwait_ == kNoRowAwaited) {
        const i32 action = menuListAction(selection_);
        if (playerManager && playerManager->keySlot(action) != playerManager->keyDefaultSlot(action))
            list.button(2, kFooterDefault, kTextDefault);
        else
            list.button(2, kFooterNone, 0);
    } else {
        list.button(0, kFooterBack, kTextBack);
        list.button(1, kFooterNone, 0);
        list.button(2, kFooterNone, 0);
    }

    list.show(selection_, scroll_, true, true);
}

bool MainMenu::scrollBy(i32 step) {
    // 0x101AFA80: +0x244 moved and clamped to [0, count - 8]; true when it changed
    const i32 before = scroll_;
    scroll_ = std::max(std::min(scroll_ + step, i32(menuListCount()) - kVisibleRows), 0);
    return scroll_ != before;
}

void MainMenu::remapUpdate() {
    // 0x101A8850
    if (remapAwait_ == kNoRowAwaited) {
        const i32 before = selection_;
        const i32 code = menuInputRead(&selection_, kRemapRowCount, &timer_, false, kInputAll);
        switch (code) {
            case kMenuConfirm:
                remapAwait_ = selection_;
                timer_ = 0;
                menuSound(kMenuCueAdjust);
                remapShow();

                return;
            case kMenuStart:
                if (inSession()) pageResume();
                return;
            case kMenuBack:
                pageBack();
                return;
            case kMenuDown:
            case kMenuStickDown:
                menuSound(kMenuCueAdjust);
                if (selection_ != before) {
                    if (selection_ - scroll_ > kLastVisibleRow) scrollBy(1);
                    remapShow();
                }

                return;
            case kMenuUp:
            case kMenuStickUp:
                menuSound(kMenuCueAdjust);
                if (selection_ != before) {
                    if (selection_ - scroll_ < 0) scrollBy(-1);
                    remapShow();
                }

                return;
            case kMenuScrollUp:
                if (scrollBy(-1)) {
                    selection_ = scroll_;
                    remapShow();
                    menuSound(kMenuCueAdjust);
                }

                return;
            case kMenuScrollDown:
                if (scrollBy(1)) {
                    selection_ = scroll_ + kLastVisibleRow;
                    remapShow();
                    menuSound(kMenuCueAdjust);
                }

                return;
            case kMenuDelete: {
                // The row's default key (0x100014C0)
                const PlayerManager* playerManager = PlayerManager::instance();
                const i32 slot = playerManager
                                     ? playerManager->keyDefaultSlot(kRemapRows[size_t(selection_)].actions[0])
                                     : kKeySlotNone;

                if (remapAssign(selection_, slot)) {
                    menuSound(kMenuCueConfirm);
                    remapShow();
                } else {
                    menuSound(kMenuCueBack);
                }

                return;
            }
            default:
                return;
        }
    }

    // A key awaited: back cancels; the first key or button pressed (0x100013D0) is bound
    i32 none = 0;
    if (menuInputRead(&none, 1, &timer_, false, kInputAll) == kMenuBack) {
        remapAwait_ = kNoRowAwaited;
        remapShow();
        return;
    }

    const PlayerManager* playerManager = PlayerManager::instance();
    const i32 slot = playerManager ? playerManager->keySlotJustPressed() : kKeySlotNone;
    if (slot == kKeySlotNone || slot == kKeySlotEscape) return;
    if (remapAssign(remapAwait_, slot)) {
        remapAwait_ = kNoRowAwaited;
        menuSound(kMenuCueConfirm);
        remapShow();
    } else {
        menuSound(kMenuCueBack);
    }
}

// --- The display page (0x11) ---

void MainMenu::displayEnter() {
    // 0x101AA1E0
    pageReset();
    displayShow();
    displayValueShow();
}

void MainMenu::displayExit() {
    // 0x101AA260: the strip, the lists hidden (0x10009920), the brightness picture, the first row
    stripHide();
    menuListsHide();
    menuGammaShow(false);
    scroll_ = 0;
}

void MainMenu::displayShow() {
    // 0x101A9B00
    MenuList list;
    list.button(0, kFooterBack, kTextBack);
    list.button(1, kFooterDefault, kTextDefault);
    list.add(kTextCrosshair, kDisplayRowCrosshair, kInfoCrosshair);  // CROSSHAIR DISPLAY
    list.add(kTextFov, kDisplayRowFov, kInfoFov);  // FOV
    list.add(kTextBrightness, kDisplayRowBrightness, kInfoBrightness);  // BRIGHTNESS
    list.add(kTextResolution, kDisplayRowResolution, kInfoResolution);  // RESOLUTION
    list.add(kTextFullscreen, kDisplayRowFullscreen, kInfoFullscreen);  // FULLSCREEN
    list.add(kTextVSync, kDisplayRowVSync, kInfoVSync);  // VSYNC
    list.add(kTextSubtitles, kDisplayRowSubtitles, kInfoSubtitles);  // SUBTITLES DISPLAY
    list.show(selection_, 0, false, true);
}

void MainMenu::displayValueShow() {
    // 0x101AA2A0 ([I] its clamp of the resolution to vt+0x38 / +0x3C's: T115)
    const SaveManager* save = saves();
    if (!save) return;
    switch (menuListAction(selection_)) {
        case kDisplayRowCrosshair:
            menuChoiceShow(selection_, !save->optionBool("noCrosshair", false), kTextOptionOn, kTextOptionOff);
            break;
        case kDisplayRowFov:
            menuPercentShow(selection_, save->optionInt("FOV", kFovDefault) - kFovShownOffset);
            break;
        case kDisplayRowBrightness:
            menuPercentShow(selection_, save->optionInt("brightness", kBrightnessDefault));
            break;
        case kDisplayRowResolution:
            menuScrollbarShow(selection_, kStripPosition, kStripChoices,
                              std::to_string(save->optionInt("resolutionW", kResolutionWidthDefault)) + "x" +
                                  std::to_string(save->optionInt("resolutionH", kResolutionHeightDefault)),
                              "0xffffff");

            break;
        case kDisplayRowFullscreen:
            menuChoiceShow(selection_, save->optionBool("fullscreen", true), kTextOptionOn, kTextOptionOff);
            break;
        case kDisplayRowAntialiasing:
            menuChoiceShow(selection_, save->optionBool("antialiasing", false), kTextOptionOn, kTextOptionOff);
            break;
        case kDisplayRowVSync:
            menuChoiceShow(selection_, save->optionBool("VSync", false), kTextOptionOn, kTextOptionOff);
            break;
        case kDisplayRowSubtitles:
            menuChoiceShow(selection_, !save->optionBool("noSubtitles", true), kTextOptionOn, kTextOptionOff);
            break;
        default:
            break;
    }
}

void MainMenu::displayUpdate() {
    // 0x101A9BF0
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    const i32 action = menuListAction(selection_);
    SaveManager* save = saves();

    if (popup_) {
        // The display-change notice: a confirm, back or a click closes it and leaves the page
        if (code != kMenuConfirm && code != kMenuBack && code != kMenuClickValue && code != kMenuClickLabel) return;
        menuPopupHide(false);
        popupShown_ = false;
        menuSound(kMenuCueBack);
        transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
        popup_ = false;

        // [I] The host applies the chosen presentation now (docs/deviations.md T115); the PC's takes
        // effect at the next launch, as the notice says
        if (save && g_lynutils_DisplayInterface)
            g_lynutils_DisplayInterface->presentationSet(u32(save->optionInt("resolutionW", kResolutionWidthDefault)),
                                                         u32(save->optionInt("resolutionH", kResolutionHeightDefault)),
                                                         save->optionBool("fullscreen", true),
                                                         save->optionBool("VSync", false));

        return;
    }

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                menuGammaShow(false);
                pageResume();
            }

            return;
        case kMenuBack: {
            menuSound(kMenuCueBack);
            menuGammaShow(false);
            optionsSave();
            stripHide();

            // The display the game runs with (universe +0x1124 / +0x1128 / +0x112C / +0x1123, the save's
            // command-line block at the launch) against the options: the same, back; else the notice
            // (0xFB) with its OK (99)
            const SaveManager::Running& running = save ? save->running() : SaveManager::Running{};
            if (save && running.width == save->optionInt("resolutionW", kResolutionWidthDefault) &&
                running.height == save->optionInt("resolutionH", kResolutionHeightDefault) &&
                running.fullscreen == save->optionBool("fullscreen", true) &&
                running.vsync == save->optionBool("VSync", false)) {
                transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
            } else {
                menuPopupShow(menuText(kTextDisplayNotice), menuText(kTextOk), "", 0, false);
                popupShown_ = true;
                popup_ = true;
            }

            // (the subtitles' change told to UbiServices: T128)
            return;
        }
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(kMenuCueMove);
            menuGammaShow(action == kDisplayRowBrightness);
            displayValueShow();
            displayShow();

            return;
        case kMenuScrollUp:
            if (scrollBy(-1)) {
                selection_ = scroll_;
                displayShow();
                menuSound(kMenuCueAdjust);
            }

            return;
        case kMenuScrollDown:
            if (scrollBy(1)) {
                selection_ = scroll_ + kLastVisibleRow;
                displayShow();
                menuSound(kMenuCueAdjust);
            }

            return;
        case kMenuDelete:
            menuSound(kMenuCueBack);
            optionsReset(kResetDisplay);
            displayValueShow();
            return;
        default:
            break;
    }

    if (!adjusting(code) || !save) return;
    const bool up = increase(code);
    menuSound(kMenuCueAdjust);
    displayAdjust(*save, action, up);

    save->optionsApply();
    displayValueShow();
}

// --- The sound page (0x12) ---

void MainMenu::soundEnter() {
    // 0x101AE7D0
    pageReset();
    soundShow();
    soundValueShow();
}

void MainMenu::soundExit() {
    // 0x101AE850
    stripHide();
    scroll_ = 0;
}

void MainMenu::soundShow() {
    // 0x101AE4B0
    MenuList list;
    list.button(0, kFooterBack, kTextBack);
    list.button(1, kFooterDefault, kTextDefault);
    list.add(kTextSoundOutput, kSoundRowOutput, kInfoSoundOutput);  // SOUND OUTPUT
    list.add(kTextVolume, kSoundRowVolume, kInfoVolume);  // VOLUME
    list.show(selection_, 0, false, true);
}

void MainMenu::soundValueShow() {
    // 0x101AE880 (0x1033612C: STEREO 0x7F, MONO 0x80)
    const SaveManager* save = saves();
    if (!save) return;
    switch (menuListAction(selection_)) {
        case kSoundRowOutput:
            menuScrollbarShow(selection_, kStripPosition, kStripChoices,
                              menuText(save->optionInt("soundOutput", 0) ? kTextMono : kTextStereo), "0xffffff");
            break;
        case kSoundRowVolume:
            menuPercentShow(selection_, save->optionInt("volume", kVolumeDefault));
            break;
        default:
            break;
    }
}

void MainMenu::soundUpdate() {
    // 0x101AE530
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    const i32 action = menuListAction(selection_);
    SaveManager* save = saves();

    switch (code) {
        case kMenuStart:
            if (inSession()) {
                menuGammaShow(false);
                pageResume();
            }

            return;
        case kMenuBack:
            menuSound(kMenuCueBack);
            menuGammaShow(false);
            optionsSave();
            stripHide();
            transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);

            return;
        case kMenuScrollUp:
            if (scrollBy(-1)) {
                selection_ = scroll_;
                soundShow();
                menuSound(kMenuCueAdjust);
            }

            return;
        case kMenuScrollDown:
            if (scrollBy(1)) {
                selection_ = scroll_ + kLastVisibleRow;
                soundShow();
                menuSound(kMenuCueAdjust);
            }

            return;
        case kMenuDelete:
            menuSound(kMenuCueBack);
            optionsReset(kResetSound);
            soundValueShow();
            return;
        default:
            break;
    }

    if (moving(code)) {
        menuSound(kMenuCueMove);
        soundValueShow();
        soundShow();
        return;
    }

    if (!adjusting(code) || !save) return;
    menuSound(kMenuCueAdjust);
    if (action == kSoundRowOutput)
        save->optionIntSet("soundOutput", (save->optionInt("soundOutput", 0) - 1) & 1);  // 0x1018E9A0 (toggles 0 and 1)
    else if (action == kSoundRowVolume)
        save->optionIntSet("volume", std::clamp(save->optionInt("volume", kVolumeDefault) +
                                                    (increase(code) ? kOptionStep : -kOptionStep),
                                                kPercentMin, kPercentMax));  // 0x1018EAE0
    save->optionsApply();
    soundValueShow();
}

// --- The language page (0x13) ---

void MainMenu::languageEnter() {
    // 0x101AB4E0
    pageReset();
    languageShow();
    languageValueShow();
}

void MainMenu::languageShow() {
    // 0x101AB140: the footer BACK alone
    MenuList list;
    list.button(0, kFooterBack, kTextBack);
    list.button(1, kFooterNone, 0);
    list.button(2, kFooterNone, 0);
    list.add(kTextMenusSubtitles, kLanguageRowMenus, kInfoMenusSubtitles);  // MENUS & SUBTITLES
    list.add(kTextVoices, kLanguageRowVoices, kInfoVoices);  // VOICES
    list.show(selection_, 0, false, true);
}

void MainMenu::languageValueShow() {
    // 0x101AB5A0
    const i32 action = menuListAction(selection_);
    if (action == kLanguageRowVoices || action == kLanguageRowMenus)
        menuScrollbarShow(selection_, kStripPosition, kStripChoices,
                          menuText(language(0, action == kLanguageRowMenus)[kLanguageRankColumn]), "0xffffff");
}

void MainMenu::languageUpdate() {
    // 0x101AB1D0
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    SaveManager* save = saves();
    if (popup_) {
        if (code != kMenuConfirm && code != kMenuBack) return;
        menuPopupHide(false);
        popupShown_ = false;
        menuSound(kMenuCueBack);
        transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
        popup_ = false;

        return;
    }

    if (code == kMenuBack) {
        // The languages against those the game runs with (+0x1130 / +0x1134): changed, the notice
        menuSound(kMenuCueBack);
        const bool changed = save && (save->running().languageText != save->optionInt("languageText", 0) ||
                                      save->running().languageAudio != save->optionInt("languageAudio", 0));
        optionsSave();

        // (a change told to UbiServices: T128)
        stripHide();
        if (!changed) {
            transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);
            return;
        }

        menuPopupShow(menuText(kTextDisplayNotice), menuText(kTextOk), "", 0, false);
        popupShown_ = true;
        popup_ = true;
        return;
    }

    if (moving(code)) {
        menuSound(kMenuCueMove);
    } else if (adjusting(code)) {
        const i32 action = menuListAction(selection_);
        menuSound(kMenuCueAdjust);
        if ((action == kLanguageRowVoices || action == kLanguageRowMenus) && save) {
            const bool text = action == kLanguageRowMenus;
            const bool back = code == kMenuLeft || code == kMenuStickLeft || code == kMenuClickLabel;
            save->optionIntSet(text ? "languageText" : "languageAudio",
                               language(back ? -1 : 1, text)[kLanguageIdColumn]);
            save->optionsApply();
        }
    } else {
        return;
    }

    languageValueShow();
    languageShow();
}

// --- The credits (0x14) ---

void MainMenu::creditsEnter() {
    // 0x101A9960: the movies' credits (the running text language 0x1A or 7 flagged), the credits
    // music (0x101AB600(1): the menu music off, the kit's item 2 on)
    selection_ = 0;
    timer_ = 0;
    const SaveManager* save = saves();
    const i32 textLanguage = save ? save->running().languageText : 0;
    const char* flag = textLanguage == kCreditsFlaggedLanguageA || textLanguage == kCreditsFlaggedLanguageB ? "1" : "0";

    creditsEnding_ = false;
    creditsTime_ = 0;
    creditsFinished_ = 0;
    menuEvent(kPlayerCommander, "displayCreditsEvent", {"1", flag, "0"});
    const std::string title = menuText(kTextBack);

    // [I] The strings after the title ("4" and "7500") are not traced
    menuEvent(kPlayerMenu, "displayCreditsEvent", {"1", "4", title.c_str(), flag, "7500"});
    creditsMusicSet(true);
}

void MainMenu::creditsExit() {
    // 0x101A9AA0
    menuListsHide();
    menuEvent(kPlayerMenu, "displayCreditsEvent", {"0"});
    menuEvent(kPlayerCommander, "displayCreditsEvent", {"0"});
    creditsMusicSet(false);
}

void MainMenu::creditsMusicSet(bool on) {
    // 0x101AB600: the menu music off (its instance, +0xA4, is the credits' after an on); on: the
    // kit's item 2 played unless the instance plays; off: item 2's instances that follow the object
    // stopped (SND_Stop), the menu music on again
    musicSet(false);
    if (!g_AIFunctionTable || !g_ai_EngineInterface) return;
    OBJ* source = g_ai_EngineInterface->levelObjectGet(kCreditsMusicObject);
    MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, kSoundKitModifier, 0) : nullptr;
    if (!kit) return;
    if (on) {
        if (musicInstance_ != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(musicInstance_)) return;
        musicInstance_ = g_AIFunctionTable->SND_Play(kit, kCreditsMusicItem, source, 0);
        return;
    }

    g_AIFunctionTable->SND_Stop(kit, kCreditsMusicItem, source, 0);
    musicSet(true);
}

void MainMenu::creditsUpdate() {
    // 0x101A98A0: Back (cue 3, event 7 at once); the movie's "CreditsFinished" (the FIRe manager's
    // 0x102F33F0) counted, the first one starting a 500 countdown that the input timer is taken from
    // each update, then event 7
    if (menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll) == kMenuBack) {
        menuSound(kMenuCueBack);
        machine_.post(kEventPageBack);
    }

    if (FireManager* fire = FireManager::instance())
        if (fire->commandGet("CreditsFinished") != 0) ++creditsFinished_;
    if (creditsFinished_ == 1) {
        creditsEnding_ = true;
        creditsFinished_ = 0;
        timer_ = 0;
        creditsTime_ = kCreditsEndCountdown;
    }

    if (!creditsEnding_) return;
    if (creditsTime_ > 0.0f)
        creditsTime_ -= timer_;
    else
        machine_.post(kEventPageBack);
}

// --- The Uplay rewards (0x15) ---

void MainMenu::rewardsEnter() {
    // 0x101AF670
    pageReset();
    rewardsShow();
}

void MainMenu::rewardsShow() {
    // 0x101AF340 -> 0x101B0850: each reward's row, locked ([I] no UbiServices, T128: vt+0x30 false):
    // "LABEL (LOCKED)" in capitals with the description 0x121; the footer's DEFAULT only on an
    // unlocked one; then its value (0x101AF6E0: none while locked)
    MenuList list;
    const auto row = [&](i32 action, i32 rank) {
        std::string label = menuText(rank) + " (" + menuText(kTextLocked) + ")";
        std::transform(label.begin(), label.end(), label.begin(),
                       [](unsigned char letter) { return char(std::toupper(letter)); });
        list.addText(label, action, menuText(kInfoReward));  // 0x10006380
    };

    row(kRewardRowLogo, kTextRewardLogo);
    row(kRewardRowBatSticker, kTextRewardBatSticker);
    list.button(1, kFooterNone, 0);
    list.show(selection_, 0, false, true);
    stripHide();
}

void MainMenu::rewardsUpdate() {
    // 0x101AF3F0 (the locked rewards' confirm and clicks open UbiServices' overlay: none here)
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, true, kInputAll);
    if (code == kMenuStart) {
        if (inSession()) pageResume();
        return;
    }

    if (code == kMenuBack) {
        menuSound(kMenuCueBack);
        optionsSave();
        stripHide();
        transitionQueue(kEventPageBack, kPageTransitionSeconds, -1);

        return;
    }

    if (moving(code)) {
        menuSound(kMenuCueMove);
        rewardsShow();
    }
}

}  // namespace Rabbids
