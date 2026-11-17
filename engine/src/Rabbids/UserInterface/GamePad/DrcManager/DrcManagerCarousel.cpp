// rabbids::DRCManager's carousel: the strip of the group-1 applications at the top of the GamePad's
// screen (FIRe player 2's dps_carousel), its title ("1 - MY RESOURCES") and its icons
// (CarouselSetIconEvent), the switch to the next or previous application by C and V or a tap on the
// strip, its fade (dps_fade_screen); the call buttons (dps_call, dps_call_back); and the close of a
// group-1 application by its keys (0x102AD320's first part). docs/gameplay/inventory.md 9.4, The
// carousel.
// Not merged from other files (it keeps its own name), only rewritten for readability in wave 4.8b.
#include <cstdio>

#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 2;  // FIRe's player 2: the GamePad's movie, HUD_COMMANDER

// The table of applications: the last type's index (kTypes - 1), and the group of the carousel's applications
constexpr i32 kLastType = 0x20;
constexpr i32 kCarouselGroup = 1;

// The strip's seven icons around the asked application, and the event's arguments (the seven icons and the title)
constexpr size_t kCarouselIcons = 7;
constexpr size_t kCarouselEventArguments = 8;

// The room of the group index's text (0x102FDC20's "%d")
constexpr size_t kNumberTextSize = 16;

// The sound item of a switch's start (0x102AC690's caller, the carousel's sound)
constexpr i32 kCarouselSwitchSound = 0x11;

// The play flags of the sound helper (0x1003A180's -1: no flags)
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);

// The keys: the menus' set's actions (0x10007220; Q or B closes, Tab or Back closes, C one to the left, V one to
// the right) and the keyboard's Escape (IO_KeyboardKeyJustPressed(0x1B))
constexpr u32 kMenuActionClose = 0x119;
constexpr u32 kMenuActionBack = 0x11A;
constexpr u32 kMenuActionCarouselLeft = 0x11B;
constexpr u32 kMenuActionCarouselRight = 0x11C;
constexpr i64 kKeyEscape = 0x1B;

// The controller's touch flags of the frame: released (+0x33A8's 0x20)
constexpr u32 kTouchReleased = 0x20;

// A tap on the strip (0x102AEA00's carousel part): the most the press may move (0.05) and the screen's x edges
// of its four zones (0.3..0.38 two to the left, 0.38..0.46 one, 0.54..0.62 one to the right, 0.62..0.7 two)
constexpr f32 kTapMaxMove = 0.05f;
constexpr f32 kTapEdgeFarLeft = 0.3f;
constexpr f32 kTapEdgeLeft = 0.38f;
constexpr f32 kTapEdgeMiddleLeft = 0.46f;
constexpr f32 kTapEdgeMiddleRight = 0.54f;
constexpr f32 kTapEdgeRight = 0.62f;
constexpr f32 kTapEdgeFarRight = 0.7f;

// The strip's frames: it has 101 frames and the middle one (0x33, the slide 0) is where it rests. The slide (-1..1)
// sets the frame by 50 a step ([I] the constants are named by their use in the switch's title changes)
constexpr i32 kStripFrameMiddle = 0x33;
constexpr f32 kStripFramesPerStep = 50.0f;
constexpr f32 kStripFramesPerTwoSteps = 100.0f;
constexpr f32 kStripFrameMiddleFloat = 51.0f;
constexpr f32 kStripFrameLast = 101.0f;

// The frames where a switch's title changes (carouselSwitch: one to the left 1, two 2, two to the right -2, one -1)
constexpr i32 kFrameLeftOneTitle = 0x1A;
constexpr i32 kFrameLeftTwoFirstTitle = 0x19;
constexpr i32 kFrameLeftTwoSecondTitle = 0x4B;
constexpr i32 kFrameRightTwoFirstTitle = 0x4D;
constexpr i32 kFrameRightTwoSecondTitle = 0x1A;
constexpr i32 kFrameRightOneTitle = 0x4C;

// The title the strip shows by its frame (carouselUpdate): up to the first the next one's, from the second the
// previous one's
constexpr i32 kFrameShowNextTitleUpTo = 0x19;
constexpr i32 kFrameShowPreviousTitleFrom = 0x4C;

// The switch's slide: it blends toward 1.1 (the slide is over past 1) at 12.5 a second for one step and 5.125 for
// two, the fade (dps_fade_screen's frames 0..99) toward 110 at 10 a second for one step and 5 for two
constexpr f32 kSlideTarget = 1.1f;
constexpr f32 kSlideRateOneStep = 12.5f;
constexpr f32 kSlideRateTwoSteps = 5.125f;
constexpr f32 kFadeTarget = 110.0f;
constexpr f32 kFadeRateOneStep = 10.0f;
constexpr f32 kFadeRateTwoSteps = 5.0f;
constexpr i32 kFadeLastFrame = 99;
constexpr f32 kFadeLastFrameFloat = 99.0f;

// The fade's fall (+0x5DC never set): to 0 at 5 a second
constexpr f32 kFadeDownRate = 5.0f;

// The slide's end (0x102AD320): around its middle it blends back to 0 at 5 a second (to -1 at 5 below -0.5, to
// 1.1 at 10 above 0.5), is done within 0.01 of its end and swipes the application when it passed 0.9
constexpr f32 kSlideEndHalf = 0.5f;
constexpr f32 kSlideEndRate = 5.0f;
constexpr f32 kSlideEndFarRate = 10.0f;
constexpr f32 kSlideEndSettled = 0.01f;
constexpr f32 kSlideSwipe = 0.9f;

// The call buttons (0x102AE350): dps_call's alpha blends at 15 a second to 1, or to 0.2; at (427, 480) and the
// strip at (427, 0)
constexpr f32 kCallBlendRate = 15.0f;
constexpr f32 kCallDimAlpha = 0.2f;
constexpr f32 kCallPositionX = 427.0f;
constexpr f32 kCallPositionY = 480.0f;

// The applications that hide the call button besides the aim's (0x12): types 0x11 and 0x1F ([I] not named by the
// tables traced here; docs/gameplay/inventory.md 9.4)
constexpr i32 kHidesCallButtonA = 0x11;
constexpr i32 kHidesCallButtonB = 0x1F;

// The events' last two pairs the update moves on (+0x6E0): 0x2000 / 0x4000 ([I] its setter isn't mirrored; seen as
// 0x8000 / 0x10000) and the lockpick's 0x20000 / 0x40000 (DRCManager::kDoorPickingEntering / Exiting)
constexpr u32 kEventPairSecond = 0x2000u;

// (int) of a float: FISTP with the control word's 0xC00 (toward zero)
i32 truncated(f32 value) { return i32(i64(value)); }

}  // namespace

i32 DRCManager::groupOneNext(i32 type) const {
    // 0x102AAEC0
    for (i32 k = 0; k < kTypes; k++) {
        const i32 candidate = (type + 1 + k) % kTypes;
        if (entries_[size_t(candidate)].group == kCarouselGroup) return candidate;
    }

    return -1;
}

i32 DRCManager::groupOnePrevious(i32 type) const {
    // 0x102AAF20: one back each step, −1 wrapping to 0x20
    for (i32 k = 0; k <= kLastType; k++) {
        const i32 candidate = type - 1 < 0 ? type + kLastType : type - 1;
        if (entries_[size_t(candidate)].group == kCarouselGroup) return candidate;

        type = type - 1;
    }

    return -1;
}

i32 DRCManager::groupOneCount() const {
    // 0x102AAE80
    i32 count = 0;
    for (const Entry& entry : entries_)
        if (entry.present && entry.group == kCarouselGroup) count++;

    return count;
}

void DRCManager::carouselRight(i32 steps) {
    // 0x102AC0B0
    const i32 current = current_;
    const i32 asked = asked_;
    if (groupOneCount() < 2) return;

    for (i32 k = 0; k <= kLastType; k++) {
        const i32 candidate = (asked_ + 1 + k) % kTypes;
        if (entries_[size_t(candidate)].group == kCarouselGroup && --steps < 1) {
            asked_ = candidate;
            if (current == asked) current_ = candidate;

            return;
        }
    }
}

void DRCManager::carouselLeft(i32 steps) {
    // 0x102AC150
    const i32 current = current_;
    const i32 asked = asked_;
    if (groupOneCount() < 2) return;

    for (i32 k = 0; k <= kLastType; k++) {
        const i32 back = asked_ - k;
        const i32 candidate = back - 1 < 0 ? back + kLastType : back - 1;
        if (entries_[size_t(candidate)].group == kCarouselGroup && --steps < 1) {
            asked_ = candidate;
            if (current == asked) current_ = candidate;

            return;
        }
    }
}

std::string DRCManager::carouselTitle(i32 type) const {
    // "%d - %ls" (0x102FDC20 into 0x104 characters): the entry's +0x18 and its application's
    // vt+0x68. [I] An entry with no instance here has no name: ""
    if (type < 0 || type >= kTypes) return "";

    const Entry& entry = entries_[size_t(type)];
    char number[kNumberTextSize];
    std::snprintf(number, sizeof number, "%d", entry.groupIndex);

    return std::string(number) + " - " + (entry.app ? entry.app->name() : std::string());
}

void DRCManager::carouselIconsSend(const std::array<i32, 7>& types, const std::string& title) const {
    // 0x102AC1D0: each type's entry's icon (+0x0C, into 0x104 characters), then the title
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;

    std::array<std::string, kCarouselEventArguments> texts;
    for (size_t i = 0; i < kCarouselIcons; i++) {
        const i32 type = types[i];
        texts[i] = 0 <= type && type < kTypes ? entries_[size_t(type)].icon : std::string();
    }

    texts[kCarouselIcons] = title;

    const char* argv[kCarouselEventArguments];
    for (size_t i = 0; i < kCarouselEventArguments; i++) argv[i] = texts[i].c_str();

    fire->eventCall(kPlayer, "CarouselSetIconEvent", kCarouselEventArguments, argv);
}

void DRCManager::carouselNeighbours() {
    // 0x102AC690: the seven around the asked one for the slide (the current one's title)
    const std::string title = carouselTitle(current_);
    const i32 asked = asked_;
    if (switching_ == 1 || switching_ == 2) {
        // To the left: the strip slides right, the three before it and the three after it
        const i32 previousOne = groupOnePrevious(asked);
        const i32 previousTwo = groupOnePrevious(previousOne);
        const i32 previousThree = groupOnePrevious(previousTwo);
        const i32 nextOne = groupOneNext(asked);
        const i32 nextTwo = groupOneNext(nextOne);
        const i32 previousFour = groupOnePrevious(previousThree);

        neighbours_ = {previousFour, previousThree, previousTwo, previousOne, asked, nextOne, nextTwo};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    } else if (switching_ == -1 || switching_ == -2) {
        const i32 previousOne = groupOnePrevious(asked);
        const i32 nextOne = groupOneNext(asked);
        const i32 nextTwo = groupOneNext(nextOne);
        const i32 nextThree = groupOneNext(nextTwo);
        const i32 nextFour = groupOneNext(nextThree);
        const i32 previousTwo = groupOnePrevious(previousOne);

        neighbours_ = {previousTwo, previousOne, asked, nextOne, nextTwo, nextThree, nextFour};
        carouselIconsSend(neighbours_, title);
        slide_ = 0;
    }

    switchSkip_ = true;  // (+0x5E4 and +0x5E5: one word, 0x101)
    sliding_ = true;
}

bool DRCManager::carouselShown() const {
    // 0x102AA860 (0x102ABF40: a request, +0x62B or +0x62A)
    if (current_ == -1) return false;

    const AppInventory* inventoryApp = inventory();
    if (current_ == kInventory) return inventoryApp && !inventoryApp->looting() && inventoryApp->dragged() == -1;

    if (current_ == kMacroMap) {
        // Neither travelling nor in the quick view (its +0x8B4, +0x8B5)
        const APPMacroMap* map = macroMap();
        return map && !map->travel() && !map->quickView();
    }

    if (current_ != kQuestItems && entries_[size_t(current_)].group != kCarouselGroup) {
        const bool request = open_ || close_;
        if (request && asked_ == kInventory) return !(inventoryApp && inventoryApp->looting());
        if (!request) return false;

        return entries_[size_t(asked_)].group == kCarouselGroup;
    }

    return true;
}

bool DRCManager::carouselUsable() const {
    // 0x102ABD50
    if (!currentGroupOne()) return false;

    const i32 type = entries_[size_t(current_)].type;
    if (type == kInventory) {
        const AppInventory* inventoryApp = inventory();
        return !(inventoryApp && inventoryApp->looting());
    }

    if (type != kMacroMap) return true;

    // The macro map's: neither travelling nor in the quick view (+0x8B4, +0x8B5)
    const APPMacroMap* map = macroMap();
    return map && !map->travel() && !map->quickView();
}

void DRCManager::soundPlay(i32 item) {
    // 0x102ABF90: the game player's actor (vt+0x12C(4, ...)) and its camera (0x100DF330(4))
    const CAM_PlayableActorCamera* camera = player_ ? player_->camera() : nullptr;
    sounds_.playItem(item, false, camera ? camera->object : nullptr, 0, false, kNoFlags);  // 0x1003A180
}

void DRCManager::callButtonsUpdate() {
    // 0x102AE350
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    const bool usable = groupOneMayOpen();  // 0x102AA490
    const bool request = close_ || open_ || touchClose_ || touchOpen_;
    const bool minimapOn = entries_[kMiniMap].on();  // (+0x188's +0xA4)

    callShown_ = usable && (minimapOn || request);

    // (The game flags' bit 6, the versus modes': [I] 0)
    if (callShown_ && hasBackpack_) {
        if (aiTable.MTH_FloatNullEpsilon(callAlpha_ - 1.0f) == 0) {
            callAlpha_ = aiTable.MTH_FloatBlend(callAlpha_, 1.0f, aiTable.TIME_GetDT() * kCallBlendRate);
            if (fire) fire->movieElementSetAlpha(kPlayer, callEl_, callAlpha_);
        }

        if (fire) fire->movieElementSetPosXY(kPlayer, callEl_, kCallPositionX, kCallPositionY);
    } else {
        f32 alpha = 0;

        // The macro map current travelling (its +0x8B4), or its quick view asked (+0x6C2)
        const bool travelling = current_ == kMacroMap && macroMap() && macroMap()->travel();
        const bool callHidden = !hasBackpack_ || !usable || travelling || quickViewAsked_ || current_ == kAim ||
                                current_ == kHidesCallButtonA || current_ == kHidesCallButtonB;

        if (callHidden) {
            callAlpha_ = 0;
        } else {
            // The DLL jumps to the call_back part when the alpha is not at 0.2 yet (kept as a goto)
            if (aiTable.MTH_FloatNullEpsilon(callAlpha_ - kCallDimAlpha) != 0) goto callBackPart;

            callAlpha_ = aiTable.MTH_FloatBlend(callAlpha_, kCallDimAlpha, aiTable.TIME_GetDT() * kCallBlendRate);
            alpha = callAlpha_;
        }

        if (fire) fire->movieElementSetAlpha(kPlayer, callEl_, alpha);
    }
callBackPart:
    // dps_call_back and its text: the minimap off or a request (and neither +0x6C2 nor +0x6C1)
    if (fire) {
        const bool back = (!minimapOn || request) && !quickViewAsked_ && !travelAsked_;
        fire->movieElementSetVisible(kPlayer, callBackEl_, back);
        fire->movieElementSetVisible(kPlayer, callBackTxtEl_, back);
        if (back) fire->movieElementSetPosXY(kPlayer, callBackEl_, kCallPositionX, kCallPositionY);

        // The strip
        const bool shown = carouselShown();
        fire->movieElementSetVisible(kPlayer, carouselEl_, shown);
        if (shown) fire->movieElementSetPosXY(kPlayer, carouselEl_, kCallPositionX, 0.0f);
    }

    // The events' last two pairs moved on (as the update's end does them again)
    for (u32 pending : {kEventPairSecond, kDoorPickingEntering}) {
        const u32 seen = pending << 2;
        events_ &= ~(seen | (seen << 1));
        if (events_ & pending) events_ = (events_ & ~pending) | seen;
        if (events_ & (pending << 1)) events_ = (events_ & ~(pending << 1)) | (seen << 1);
    }
}

void DRCManager::carouselInput() {
    // 0x102AEA00's carousel part
    if (!currentGroupOne() || !controller_) return;
    if (const DRCApplication* app = entries_[size_t(current_)].app; app && app->vtA4()) return;

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    if ((controller_->touchFlags() & kTouchReleased) && carouselUsable() && switching_ == 0) {
        // A tap on the strip: released on its zone, pressed there, not past 0.05 (its press's place
        // +0x3374 to the position +0x2C68), the strip not sliding
        const u32 strip = zones_[kZoneStrip];
        if (controller_->zoneReleased(strip) && controller_->zoneStartInside(strip) && !sliding_) {
            Gear::Vec3 pressPoint = controller_->touchStart();
            Gear::Vec3 touchPoint = controller_->touchPosition();
            if (aiTable.MTH_VecDistance(&pressPoint, &touchPoint) < kTapMaxMove) {
                const f32 x = controller_->touchScreen().x;  // 0x10196D20
                if (kTapEdgeMiddleRight < x && x < kTapEdgeRight) {
                    switching_ = -1;
                } else if (kTapEdgeRight < x && x < kTapEdgeFarRight) {
                    switching_ = -2;
                    titleFar_ = true;
                } else if (kTapEdgeLeft < x && x < kTapEdgeMiddleLeft) {
                    switching_ = 1;
                } else if (kTapEdgeFarLeft < x && x < kTapEdgeLeft) {
                    switching_ = 2;
                    titleFar_ = true;
                }

                if (switching_ != 0) {
                    soundPlay(kCarouselSwitchSound);
                    carouselNeighbours();
                    titleNext_ = true;
                }
            }
        }

        fadeOn_ = false;
        return;
    }

    // C (0x11B) or V (0x11C), with a pad's slot (+4) and the menus' set (and its mask: [I] T81)
    if (!player_ || player_->pad == -1) return;
    if (switching_ != 0 || sliding_) return;

    if (controller_->menuPressed(kMenuActionCarouselLeft)) {
        switching_ = 1;
    } else if (controller_->menuPressed(kMenuActionCarouselRight)) {
        switching_ = -1;
    } else {
        return;
    }

    soundPlay(kCarouselSwitchSound);
    carouselNeighbours();
    titleNext_ = true;
}

void DRCManager::carouselSwitch() {
    // 0x102ADA50
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    const i64 stepCount = aiTable.MTH_IntAbs(switching_);

    if (switchSkip_) {
        switchSkip_ = false;
        return;
    }

    // The fade up to 99
    fade_ = aiTable.MTH_FloatBlend(fade_, kFadeTarget,
                                   aiTable.TIME_GetDT() * (stepCount == 1 ? kFadeRateOneStep : kFadeRateTwoSteps));
    f32 clampedFade = fade_ < 0.0f ? 0.0f : fade_;
    if (kFadeLastFrameFloat - fade_ < 0.0f) clampedFade = kFadeLastFrameFloat;

    fade_ = clampedFade;
    if (fire) {
        fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(clampedFade) + 1, false);
        fire->movieElementSetVisible(kPlayer, fadeEl_, true);
    }

    // The slide to 1.1
    const bool twoSteps = switching_ == 2 || switching_ == -2;
    slide_ = aiTable.MTH_FloatBlend(slide_, kSlideTarget,
                                    aiTable.TIME_GetDT() * (twoSteps ? kSlideRateTwoSteps : kSlideRateOneStep));
    slide_ = aiTable.MTH_FloatMax(slide_, 0.0f);
    if (slide_ <= 1.0f) {
        i32 frame = 0;
        const auto sendTitle = [&](i32 type) { carouselIconsSend(neighbours_, carouselTitle(type)); };
        switch (switching_) {
            case 1:  // one to the left
                frame = truncated(slide_ * kStripFramesPerStep + 1.0f);
                if (frame < kFrameLeftOneTitle) break;

                if (titleNext_) {
                    sendTitle(neighbours_[3]);  // (+0x600)
                    titleNext_ = false;
                }

                break;
            case 2:  // two to the left
                frame = truncated(slide_ * kStripFramesPerTwoSteps + 1.0f);
                if (kFrameLeftTwoFirstTitle < frame && titleFar_) {
                    sendTitle(neighbours_[3]);
                    titleNext_ = false;
                }

                if (kFrameLeftTwoSecondTitle < frame && titleFar_) {
                    sendTitle(neighbours_[2]);  // (+0x5FC)
                    titleFar_ = false;
                }

                break;
            case -2:  // two to the right
                frame = truncated(kStripFrameLast - slide_ * kStripFramesPerTwoSteps);
                if (frame < kFrameRightTwoFirstTitle && titleFar_) {
                    sendTitle(neighbours_[3]);
                    titleFar_ = false;
                }

                if (frame <= kFrameRightTwoSecondTitle && titleNext_) {
                    sendTitle(neighbours_[4]);  // (+0x604)
                    titleNext_ = false;
                }

                break;
            case -1:  // one to the right
                frame = truncated(kStripFrameLast - slide_ * kStripFramesPerStep);
                if (kFrameRightOneTitle < frame) break;

                if (titleNext_) {
                    sendTitle(neighbours_[3]);
                    titleNext_ = false;
                }

                break;
            default:
                break;
        }

        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
        return;
    }

    // Past 1: the asked (and current) one moved, the switch over, the strip's middle next
    slide_ = aiTable.MTH_FloatMin(slide_, 1.0f);
    switch (switching_) {
        case 1:
            carouselLeft(1);
            break;
        case 2:
            carouselLeft(2);
            break;
        case -2:
            carouselRight(2);
            break;
        case -1:
            carouselRight(1);
            break;
        default:
            break;
    }

    const i32 asked = asked_;
    switching_ = 0;
    slide_ = 0;

    const i32 previousOne = groupOnePrevious(asked);
    const i32 previousTwo = groupOnePrevious(previousOne);
    const i32 previousThree = groupOnePrevious(previousTwo);
    const i32 nextOne = groupOneNext(asked);
    const i32 nextTwo = groupOneNext(nextOne);
    const i32 nextThree = groupOneNext(nextTwo);

    carouselIconsSend({previousThree, previousTwo, previousOne, asked_, nextOne, nextTwo, nextThree},
                      carouselTitle(asked_));
    carouselFrame_ = kStripFrameMiddle;
}

void DRCManager::fadeRestore() {
    // 0x101DB420: unlike carouselSwitch, this writes frame 99 without adding one.
    fade_ = kFadeLastFrameFloat;
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        fire->movieElementSetVisible(kPlayer, fadeEl_, true);
        fire->movieElementGotoFrame(kPlayer, fadeEl_, kFadeLastFrame, false);
    }
}

void DRCManager::carouselUpdate() {
    // 0x102AD320
    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (carouselFrame_ != -1) {
        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, carouselFrame_, false);
        carouselFrame_ = -1;
    }

    if (switching_ != 0) {
        carouselSwitch();
        return;
    }

    // The close: a group-1 application current (the macro map neither in its quick view nor travelling,
    // +0x8B5 / +0x8B6), the game player and its controller
    const APPMacroMap* map = current_ == kMacroMap ? macroMap() : nullptr;
    const bool mapBusy = current_ == kMacroMap && (!map || map->quickView() || map->travelling());
    if (currentGroupOne() && !mapBusy && player_ && controller_) {
        bool still = false;
        if (const PlayableActor* actor = player_->actor; actor && actor->object)
            still = actor->fallReference() - actor->object->posGet().z < 0.05f;

        const bool escape = aiTable.IO_KeyboardKeyJustPressed(kKeyEscape) != 0;

        // (The macro map's popup shown or closed this frame, 0x10214850 / 0x10217C20: no close)
        if ((controller_->menuPressed(kMenuActionClose) || controller_->menuPressed(kMenuActionBack) || escape ||
             !still) &&
            !(map && (map->popupShown() || map->popupClosed()))) {
            if (loot_trace::on()) {
                const PlayableActor* actor = player_->actor;
                loot_trace::line("carousel closes application %d: key 0x119 %d key 0x11A %d escape %d not-still %d "
                                 "(fall reference %.3f feet z %.3f)",
                                 current_, controller_->menuPressed(kMenuActionClose) ? 1 : 0,
                                 controller_->menuPressed(kMenuActionBack) ? 1 : 0, escape ? 1 : 0, still ? 0 : 1,
                                 actor ? f64(actor->fallReference()) : 0.0,
                                 actor && actor->object ? f64(actor->object->posGet().z) : 0.0);
            }

            close(entries_[size_t(current_)].type);  // 0x102AA5F0
        }
    }

    // The fade (+0x5DC never set: down to 0 at 5 a second)
    bool fadeShown = true;
    if (!fadeOn_) {
        fade_ = aiTable.MTH_FloatBlend(fade_, 0.0f, aiTable.TIME_GetDT() * kFadeDownRate);
        if (fire) fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(fade_) + 1, false);

        fadeShown = aiTable.MTH_FloatNullEpsilon(fade_) == 0;
    } else {
        const i64 stepCount = aiTable.MTH_IntAbs(switching_);
        fade_ = aiTable.MTH_FloatBlend(fade_, kFadeTarget,
                                       aiTable.TIME_GetDT() * (stepCount == 1 ? kFadeRateOneStep : kFadeRateTwoSteps));
        f32 clampedFade = fade_ < 0.0f ? 0.0f : fade_;
        if (kFadeLastFrameFloat - fade_ < 0.0f) clampedFade = kFadeLastFrameFloat;

        fade_ = clampedFade;
        if (fire) fire->movieElementGotoFrame(kPlayer, fadeEl_, truncated(clampedFade) + 1, false);
    }

    if (fire) fire->movieElementSetVisible(kPlayer, fadeEl_, fadeShown);
    if (slideDone_) {
        slide_ = 0;
        if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, kStripFrameMiddle, false);
    }

    slideDone_ = false;
    if (!currentGroupOne() && !open_ && !close_) return;

    if (sliding_) {
        // The slide's end (+0x5B4 is 0 here: the switch's start and end leave it so; the touch's
        // drag that would move it isn't the PC's)
        f32 distanceFromRest;
        bool stillMoving;
        if (slide_ <= kSlideEndHalf) {
            if (-kSlideEndHalf <= slide_) {
                slide_ = aiTable.MTH_FloatBlend(slide_, 0.0f, aiTable.TIME_GetDT() * kSlideEndRate);
                distanceFromRest = slide_;
            } else {
                slide_ = aiTable.MTH_FloatBlend(slide_, -1.0f, aiTable.TIME_GetDT() * kSlideEndRate);
                distanceFromRest = slide_ + 1.0f;
            }

            stillMoving = kSlideEndSettled < distanceFromRest || distanceFromRest == kSlideEndSettled;
        } else {
            slide_ = aiTable.MTH_FloatBlend(slide_, kSlideTarget, aiTable.TIME_GetDT() * kSlideEndFarRate);
            stillMoving = slide_ - 1.0f < -kSlideEndSettled || slide_ - 1.0f == -kSlideEndSettled;
        }

        if (!stillMoving) {
            fadeOn_ = false;
            sliding_ = false;
            if (kSlideSwipe < slide_) {
                iconsSend_ = true;
                carouselLeft(1);
                swipeLeft_ = true;
            } else if (slide_ < -kSlideSwipe) {
                iconsSend_ = true;
                carouselRight(1);
                swipeRight_ = true;
            }

            slideDone_ = true;
        }
    }

    // The strip's frame by the slide, the title of the one under its middle
    const i32 frame = truncated(slide_ * kStripFramesPerStep + kStripFrameMiddleFloat);
    i32 titleType = asked_;
    if (frame < kFrameShowPreviousTitleFrom) {
        if (frame <= kFrameShowNextTitleUpTo) titleType = groupOneNext(asked_);
    } else {
        titleType = groupOnePrevious(asked_);
    }

    iconsSend_ = true;
    if (fire) fire->movieElementGotoFrame(kPlayer, carouselEl_, frame, false);
    if (iconsSend_) {
        const i32 previousOne = groupOnePrevious(asked_);
        const i32 previousTwo = groupOnePrevious(previousOne);
        const i32 previousThree = groupOnePrevious(previousTwo);
        const i32 nextOne = groupOneNext(asked_);
        const i32 nextTwo = groupOneNext(nextOne);
        const i32 nextThree = groupOneNext(nextTwo);

        carouselIconsSend({previousThree, previousTwo, previousOne, asked_, nextOne, nextTwo, nextThree},
                          carouselTitle(titleType));
        iconsSend_ = false;
    }
}

}  // namespace Rabbids
