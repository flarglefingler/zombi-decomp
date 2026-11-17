#include <cmath>

#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/AppMacroMapTables.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/Missions/MissionManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Flow/Loading/LoadingKinds.h"
#include "Rabbids/Effects/CharacterVFX.h"
#include "Rabbids/Effects/SFXManager.h"

// The macro map's screen and its input (rabbids::APPMacroMap, the GamePad's map of London,
// docs/gameplay/flow/macro_map.md 3 and 4), two parts of the class in this order:
//   - the screen: ready() makes the elements on FIRe's player 2, scrollKeep() holds the scroll inside the map
//     (0x10213B00) and screenUpdate() (0x10215B00) sends them every update;
//   - the input: the touch (on PC the mouse) that drags the map, the sewer buttons and the popup's yes and no, the
//     stick, E and Escape (input(), 0x10216770, and the popup's helpers).
// Was: app_macro_map_screen.cpp, app_macro_map_input.cpp.

namespace Rabbids {

// rabbids::APPMacroMap's screen: its elements on FIRe's player 2 (HUD_COMMANDER's dps_macro_map_content),
// made at its readiness and sent each update, and the scroll kept within the map (docs/gameplay/flow/
// macro_map.md 3).
namespace {

constexpr u32 kPlayer = 2;

// The map's window on the GamePad's 854 x 480 screen and how far the scroll may go past its content (0x10213B00)
constexpr f32 kScreenWidth = 854.0f;
constexpr f32 kScreenHeight = 480.0f;
constexpr f32 kViewWidth = 684.0f;
constexpr f32 kViewHeight = 384.0f;
constexpr f32 kScrollMarginX = 171.0f;  // past the content's left and right edges
constexpr f32 kScrollMarginY = 96.0f;   // past the content's top and bottom edges
constexpr f32 kScrollBlendRate = 10.0f;  // per second, blending back inside the limits unless dragged

// The screen frame's place on the screen (0x10215B00): the map's offset too
constexpr f32 kFrameX = 85.0f;
constexpr f32 kFrameY = 48.0f;

// The frames of a sewer button (its elements' frames, 0x10096440): the current place's and the places without a
// discovered shortcut stop at 1; the others play 2 on the selection (or the destination) and 3 elsewhere
constexpr i32 kButtonFrameOff = 1;
constexpr i32 kButtonFrameChosen = 2;
constexpr i32 kButtonFrameIdle = 3;

// The popup's choice (popupChoice_)
constexpr i32 kChoiceYes = 0;
constexpr i32 kChoiceNo = 1;

// The popup's frames: its content's is the destination + 2; yes and no show 2 when chosen and 1 otherwise
constexpr i32 kPopupContentFrameBase = 2;
constexpr i32 kPopupChoiceChosenFrame = 2;
constexpr i32 kPopupChoiceIdleFrame = 1;

// An element made once (0x1000C300(0x3C), 0x101252B0 on player 2, vt+0x14) when its name exists
void makeOnce(std::unique_ptr<HudElement>& element, const char* name) {
    if (element || !name) return;
    element = std::make_unique<HudElement>(name, kPlayer);
    element->elementCreate();
}

// The DLL's inline show / hide (0x10098A80's body)
void setVisible(HudElement* element, bool on) {
    if (element) element->visibleSet(on);
}

// The element's frame set and stopped when it differs or still plays, the frame to be sent
void frameStopped(HudElement* element, i32 frame) {
    if (element->frame() != frame || (element->flags() & HudElement::kFlagFramePlays)) {
        element->frameSet(frame);
        element->flagsSet((element->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
    }
}

}  // namespace

bool APPMacroMap::ready() {
    // 0x10214280
    if (!DRCApplication::ready()) return false;  // 0x101CF0B0
    const PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (!actor || !actor->inventory()) return false;  // (vt+0x12C's +0xDB0)
    Hud* hud = gameHud();                             // 0x100241F0
    if (!hud) return false;

    // (0x102DB5C0: the first game player of state 1 with an actor, unused)
    hudDrc_ = hud->drcPart();  // (its +0xD8, +0x758)
    if (!hudDrc_) return false;
    DRCManager* drcManager = DRCManager::instance();  // (the AI manager's +0x5C, kept at +0x94)
    if (!drcManager || drcManager->macroMapElement() == -1) return false;

    // The game player 0's controller (+0x34, +0xA0: the player manager stands in, T10); the map's size
    // (dps_macro_map, FIRe vt+0x94)
    controller_ = PlayerManager::instance();
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
        fire->movieElementSizeGet(kPlayer, drcManager->macroMapElement(), &contentWidth_, &contentHeight_);

    for (i32 i = 0; i < kLevels; i++) {
        Level& level = levels_[size_t(i)];
        makeOnce(level.objective, macro_map::kObjectives[i]);
        makeOnce(level.zombie, macro_map::kZombies[i]);
        makeOnce(level.part, macro_map::kParts[i]);
        makeOnce(level.glow, macro_map::kGlows[i]);
        makeOnce(level.sewerEl, macro_map::kSewers[i]);
        if (!level.button && macro_map::kSewerButtons[i]) {
            makeOnce(level.button, macro_map::kSewerButtons[i]);
            level.button->update(g_AIFunctionTable->TIME_GetDT());  // (vt+0x10)
        }

        makeOnce(level.shelterEl, macro_map::kShelters[i]);
        makeOnce(level.flag, macro_map::kShelterFlags[i]);
        makeOnce(level.pinEl, macro_map::kPins[i]);
    }

    for (i32 i = 0; i < kLinks; i++) {
        makeOnce(links_[size_t(i)].element, macro_map::kLinks[i]);
    }

    for (i32 i = 0; i < kRegions; i++) {
        Region& region = regions_[size_t(i)];
        if (!region.name) {
            makeOnce(region.name, macro_map::kRegions[i]);
            region.on = false;
        }
    }

    makeOnce(frame_, "dps_macromap_screenframe");
    makeOnce(mask_, "dps_macromap_mask");
    makeOnce(black_, "dps_macromap_blackbackground");
    makeOnce(popupEl_, "dps_macromap_popup");
    makeOnce(content_, "dps_macromap_popup_content");
    makeOnce(text_, "dps_macromap_text");
    makeOnce(yes_, "dps_macromap_popup_yes");
    makeOnce(no_, "dps_macromap_popup_no");
    popup_ = false;
    makeOnce(back_, "dps_macro_map_back_button");
    popupChoice_ = kChoiceYes;
    popupTimer_ = 0;

    return true;
}

void APPMacroMap::scrollKeep(f32 dt) {
    // 0x10213B00
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    (void)dt;

    if (kScrollMarginX < scrollX_) scrollX_ = kScrollMarginX;
    const f32 left = -((contentWidth_ - kViewWidth) + kScrollMarginX);
    if (scrollX_ <= left) scrollX_ = left;
    if (ai.MTH_FloatNullEpsilon(scrollX_) == 0 && 0.0f < scrollX_ && !dragging_) {
        scrollX_ = ai.MTH_FloatBlend(scrollX_, 0.0f, ai.TIME_GetDT() * kScrollBlendRate);
        velocity_.x = 0;
    }

    if (scrollX_ <= -(contentWidth_ - kViewWidth) && !dragging_) {
        scrollX_ = ai.MTH_FloatBlend(scrollX_, -(contentWidth_ - kViewWidth), ai.TIME_GetDT() * kScrollBlendRate);
        velocity_.x = 0;
    }

    if (kScrollMarginY < scrollY_) {
        scrollY_ = kScrollMarginY;
        velocity_.y = 0;
    }

    const f32 top = -((contentHeight_ - kViewHeight) + kScrollMarginY);
    if (scrollY_ <= top) {
        scrollY_ = top;
        velocity_.y = 0;
    }

    if (0.0f < scrollY_ && !dragging_) scrollY_ = ai.MTH_FloatBlend(scrollY_, 0.0f, ai.TIME_GetDT() * kScrollBlendRate);
    if (scrollY_ <= -(contentHeight_ - kViewHeight) && !dragging_)
        scrollY_ = ai.MTH_FloatBlend(scrollY_, -(contentHeight_ - kViewHeight), ai.TIME_GetDT() * kScrollBlendRate);
}

// One routine of the DLL (0x10215B00), several steps in a row without a seam to cut at: it stays whole (its steps
// would need private members declared in APPMacroMap.h).
void APPMacroMap::screenUpdate(f32 dt) {
    // 0x10215B00
    scrollKeep(dt);
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    DRCManager* drcManager = manager_;
    f32 contentX = scrollX_;
    f32 contentY = scrollY_;

    // Outside the travel and the quick view the carousel's ratio (0x102AAF80: 1) × 384 + the scroll − 384
    if (!travel_ && !quickView_) contentY = 1.0f * kViewHeight + (scrollY_ - kViewHeight);
    if (fire && drcManager)
        fire->movieElementSetPosXY(kPlayer, drcManager->macroMapContentElement(), contentX + kFrameX,
                                   contentY + kFrameY);
    if (frame_) frame_->positionSet(kFrameX, kFrameY);  // (vt+4)
    if (black_) black_->positionSet(kFrameX, kFrameY);
    const GameManager* gameManager = GameManager::instance();
    const MissionManager* missionManager = MissionManager::instance();  // (DAT_1039602C)

    for (i32 i = 0; i < kLevels; i++) {
        Level& level = levels_[size_t(i)];
        setVisible(level.part.get(), level.visited);
        if (lostItemsPlace_ == kLevels) {
            // The mission manager's objective at the level (0x102E6E20)
            if (level.objective)
                setVisible(level.objective.get(), missionManager ? missionManager->macroMapObjective(i) : false);
        } else {
            setVisible(level.objective.get(), lostItemsPlace_ == i);
        }

        setVisible(level.zombie.get(), zombiePlace_ == i);
        setVisible(level.glow.get(), level.current);
        const bool hasSewer = level.sewer && level.visited;
        setVisible(level.sewerEl.get(), hasSewer);
        if (level.button) {
            const bool buttonShown = travel_ && hasSewer;
            setVisible(level.button.get(), buttonShown);
            if (buttonShown) {
                // 0x101B3520
                const bool shortcutOpen = gameManager && gameManager->shortcutDiscovered(m_LevelToMapId[size_t(i)]);
                if (i == currentPlace_ || !shortcutOpen) {
                    frameStopped(level.button.get(), kButtonFrameOff);
                } else if (i == selection_) {
                    if (destination_ == -1) level.button->framePlaySet(kButtonFrameChosen, false);  // 0x10096440
                } else if (i == destination_) {
                    level.button->framePlaySet(kButtonFrameChosen, false);
                } else {
                    level.button->framePlaySet(kButtonFrameIdle, false);
                }
            }
        }

        setVisible(level.shelterEl.get(), level.shelter);
        setVisible(level.flag.get(), i == shelter_);
        setVisible(level.pinEl.get(), level.pin);
    }

    for (Level& level : levels_) {
        for (HudElement* element :
             {level.zombie.get(), level.objective.get(), level.part.get(), level.glow.get(), level.sewerEl.get(),
              level.button.get(), level.shelterEl.get(), level.flag.get(), level.pinEl.get()}) {
            if (element) element->update(dt);  // (vt+0x10)
        }
    }

    for (Link& link : links_) {
        if (link.element) {
            setVisible(link.element.get(), link.open);
            link.element->update(dt);
        }
    }

    for (i32 i = 0; i < kRegions; i++) {
        Region& region = regions_[size_t(i)];
        if (!region.name) continue;
        setVisible(region.name.get(), regionVisited(i));
        region.name->update(dt);
    }

    if (frame_) {
        setVisible(frame_.get(), true);
        frame_->update(dt);
    }

    if (popupEl_) {
        if (!popup_ || !travel_) {
            setVisible(popupEl_.get(), false);
        } else {
            setVisible(popupEl_.get(), true);
            setVisible(content_.get(), true);

            // Its content's frame the destination + 2 (written out: frameStopped here moves a load)
            if (content_->frame() != destination_ + kPopupContentFrameBase ||
                (content_->flags() & HudElement::kFlagFramePlays)) {
                content_->frameSet(destination_ + kPopupContentFrameBase);
                content_->flagsSet((content_->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
            }

            setVisible(text_.get(), true);
            setVisible(yes_.get(), true);
            setVisible(no_.get(), true);

            // Yes at frame 2 and no at 1 while yes is chosen, else the other way
            frameStopped(yes_.get(), popupChoice_ == kChoiceYes ? kPopupChoiceChosenFrame : kPopupChoiceIdleFrame);
            frameStopped(no_.get(), popupChoice_ == kChoiceYes ? kPopupChoiceIdleFrame : kPopupChoiceChosenFrame);
        }

        popupEl_->update(dt);
        content_->update(dt);
        text_->update(dt);
        yes_->update(dt);
        no_->update(dt);
    }

    if (mask_) {
        setVisible(mask_.get(), true);
        mask_->update(dt);
    }

    if (black_) {
        setVisible(black_.get(), true);
        black_->update(dt);
    }

    if (back_) {
        setVisible(back_.get(), travel_);
        back_->update(dt);
    }
}

// rabbids::APPMacroMap's input: the touch (on PC the mouse) that drags the map with its inertia and taps
// the sewer buttons and the popup, the stick that scrolls it or, travelling, picks the manhole to travel
// to, E that asks and confirms, Escape that closes the popup (docs/gameplay/flow/macro_map.md 4).
namespace {

// The touch flags of PlayerManager::touchFlags (+0x33A8)
constexpr u32 kTouchPressed = 8, kTouchHeld = 0x10, kTouchReleased = 0x20;

// The menus' action of the controller (menuPressed): E, and the pad's A; and the Escape key's code
constexpr u32 kMenuActionPress = 0x103;
constexpr i64 kKeyEscape = 0x1B;

// The DRC manager's sounds (0x102ABF90) of the popup closing and opening, and the notice (0x101CF150) of the
// popup's choice moving
constexpr i32 kSoundPopupClose = 0x1C;
constexpr i32 kSoundPopupOpen = 0x1D;
constexpr i32 kNoticeChoiceMoved = 0xE;

// The generic action the chosen manhole is told (0x10212C40's vt+0xF8): the travel starts
constexpr i32 kManholeTravel = 0x100002E;

// The travel's fade out (0x10024270, 0x1028E960): way 2 (to the colour) over two seconds, black, the SFX manager's
// own sounds (-1)
constexpr i32 kFadeWayToColour = 2;
constexpr f32 kFadeDuration = 2.0f;
constexpr i32 kFadeColourBlack = 0;
constexpr i32 kFadeOwnSounds = -1;

// The popup's animation frames (0x10096440): the opening plays 2, the closing 8
constexpr i32 kPopupFrameOpening = 2;
constexpr i32 kPopupFrameClosed = 8;

// The touch's place as a ratio of the screen: the popup's yes and no rectangles (x from, x to; y from, y to)
constexpr f32 kYesLeft = 0.33372363f;
constexpr f32 kYesRight = 0.46252924f;
constexpr f32 kNoLeft = 0.5386417f;
constexpr f32 kNoRight = 0.66744727f;
constexpr f32 kPopupButtonTop = 0.5291667f;
constexpr f32 kPopupButtonBottom = 0.6f;

// Outside the travel a touch at the screen's bottom centre (the carousel's call) isn't the map's: y past 0.9, x
// within 0.4 and 0.6
constexpr f32 kBottomTouchTop = 0.9f;
constexpr f32 kBottomTouchLeft = 0.4f;
constexpr f32 kBottomTouchRight = 0.6f;

// A tap on a sewer button: the touch must come this long after the last tap and be within this distance of the
// button's place, both in the map window's ratio (the button's place × 0.8 + the scroll over 684 × 384; the touch's
// place less the window's origin (85 / 854, 48 / 480) over the window's size (684 / 854, 384 / 480))
constexpr f32 kTapDelay = 0.1f;
constexpr f32 kButtonTapRadius = 0.1f;
constexpr f32 kButtonPlaceScale = 0.8f;
constexpr f32 kWindowOriginX = 0.09953161f;
constexpr f32 kWindowOriginY = 0.10000001f;
constexpr f32 kWindowSizeX = 0.80093676f;
constexpr f32 kWindowSizeY = 0.8000001f;

// The drag: the samples kept (the last 30), the distance a drag moves the scroll past, and the release's inertia:
// the last half second's samples, the speed that starts it (past 10) and the speed it is cut to (100), the
// normalised velocity's scale (6)
constexpr i32 kDragSamples = 30;
constexpr f32 kDragStartDistance = 10.0f;
constexpr f32 kInertiaWindow = 0.5f;
constexpr f32 kInertiaMinSpeed = 10.0f;
constexpr f32 kInertiaSpeedLimit = 100.0f;
constexpr f32 kInertiaVelocityScale = 6.0f;

// The back button (the bottom left): a press with x below 85.4 and y past 393.6 on the 854 × 480 screen
constexpr f32 kBackButtonTop = 393.6f;
constexpr f32 kBackButtonRight = 85.4f;

// The stick (0x110): outside the travel it scrolls past 0.2 long at 200 a second; travelling it picks a direction
// past 0.8 long with its components past 0.7 once its timer (blended to 50 at 3 a second) passes 20
constexpr f32 kStickScrollDeadZone = 0.2f;
constexpr f32 kStickScrollSpeed = 200.0f;
constexpr f32 kStickPickLength = 0.8f;
constexpr f32 kStickAxisThreshold = 0.7f;
constexpr f32 kStickTimerReady = 20.0f;
constexpr f32 kStickTimerMax = 50.0f;
constexpr f32 kStickTimerBlendRate = 3.0f;

// The eight directions of the stick (the first index of the navigation table's rows by direction)
constexpr i32 kDirectionUp = 0;
constexpr i32 kDirectionUpRight = 1;
constexpr i32 kDirectionRight = 2;
constexpr i32 kDirectionDownRight = 3;
constexpr i32 kDirectionDown = 4;
constexpr i32 kDirectionDownLeft = 5;
constexpr i32 kDirectionLeft = 6;
constexpr i32 kDirectionUpLeft = 7;

// The scroll moving to the selection's: 500 a second, or the distance × 6.25 within 80 of it
constexpr f32 kScrollFollowSpeed = 500.0f;
constexpr f32 kScrollSlowRange = 80.0f;
constexpr f32 kScrollSlowFactor = 6.25f;

// 0x10288D60 with the game manager: a cinematic doesn't lock the inputs
bool inputsAllowed() {
    const GameManager* gameManager = GameManager::instance();
    return !gameManager || gameManager->stickRead();
}

}  // namespace

void APPMacroMap::popupNo() {
    // 0x102149B0
    destination_ = -1;
    if (popupEl_ && (popupEl_->frame() != kPopupFrameClosed || !(popupEl_->flags() & HudElement::kFlagFramePlays))) {
        popupEl_->flagsSet(popupEl_->flags() | (HudElement::kFlagFramePlays | HudElement::kFlagFrameToSend));
        popupEl_->frameSet(kPopupFrameClosed);
    }

    popup_ = false;
    popupClosed_ = true;  // (+0x8AC, +0x8AD: one word, 0x100)
    if (manager_) manager_->soundPlay(kSoundPopupClose);  // 0x102ABF90
}

void APPMacroMap::popupClose() {
    // 0x102149F0
    if (popupEl_ && (popupEl_->frame() != kPopupFrameClosed || !(popupEl_->flags() & HudElement::kFlagFramePlays))) {
        popupEl_->flagsSet(popupEl_->flags() | (HudElement::kFlagFramePlays | HudElement::kFlagFrameToSend));
        popupEl_->frameSet(kPopupFrameClosed);
    }

    popup_ = false;
    popupClosed_ = true;
    if (manager_) manager_->soundPlay(kSoundPopupClose);
}

void APPMacroMap::popupOpen(i32 level, f32 now) {
    // The popup asked for a level: shown, the destination, its frame 2 playing (0x10096440(2, 1)),
    // +0x1448, the time, the manager's sound 0x1D, the choice yes
    popup_ = true;
    destination_ = level;
    if (popupEl_) popupEl_->framePlaySet(kPopupFrameOpening, true);
    popupOpened_ = true;
    lastTap_ = now;
    if (manager_) manager_->soundPlay(kSoundPopupOpen);
    popupChoice_ = kChoiceYes;
}

void APPMacroMap::travelChoose() {
    // A destination below 20: the manhole (0x1001E210 -> 0x10212C40) told vt+0xF8(0x100002E), the
    // travel chosen (+0x8B6) at this time (+0x8B8), the SFX manager's fade {2, 2.0, 0, −1} (0x10024270,
    // 0x1028E960)
    if (destination_ < 0 || kLevels <= destination_) return;
    OBJ* manholeObject = manhole_ ? g_AIFunctionTable->SCR_ObjRefResolve(manhole_) : nullptr;
    if (manholeObject)
        if (ShortcutLoading* shortcut = instanceOf<ShortcutLoading>(manholeObject))
            shortcut->animToPlaySet(kManholeTravel);
    travelling_ = true;
    travelTime_ = g_AIFunctionTable->TIME_Get();
    if (SFXManager* sfxManager = SFXManager::instance())
        sfxManager->fade(FadeParams{kFadeWayToColour, kFadeDuration, kFadeColourBlack, kFadeOwnSounds});
}

// One routine of the DLL (0x10216770), its steps share many locals (the touch, the press's place, the time): it
// stays whole, in paragraphs (its steps would need private members declared in APPMacroMap.h).
void APPMacroMap::input(f32 dt) {
    // 0x10216770
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    PlayerManager* controller = controller_;
    if (!controller) return;
    const f32 now = ai.TIME_Get();
    pressed_ = false;
    const u32 touch = controller->touchFlags();

    // Held while the popup isn't shown and no zone press: a drag
    if ((touch & kTouchHeld) && popupEl_ && !(popupEl_->flags() & HudElement::kFlagVisible) && !zonePressed_)
        dragging_ = true;
    const Gear::Vec3 touchAt = controller->touchScreen();  // 0x10196D20

    // Outside the travel a touch at the screen's bottom centre (the carousel's call) isn't the map's
    bool bottomCentre = false;
    if (!travel_ && kBottomTouchTop < touchAt.y && kBottomTouchLeft < touchAt.x)
        bottomCentre = touchAt.x < kBottomTouchRight;
    if ((touch & kTouchPressed) && bottomCentre) bottomPress_ = true;
    if (bottomPress_ && (touch & kTouchReleased)) bottomPress_ = false;
    bool tapHandled = false;

    if (travel_ && kTapDelay < now - lastTap_ && controller->zonePressed(zone_)) {
        zonePressed_ = true;
        if (!popup_) {
            // A sewer button of a discovered shortcut but the current place's, within 0.1 of the touch
            const GameManager* gameManager = GameManager::instance();
            for (i32 i = 0; i < kLevels; i++) {
                if (!levels_[size_t(i)].sewer) continue;
                if (!gameManager || !gameManager->shortcutDiscovered(m_LevelToMapId[size_t(i)]) || i == currentPlace_)
                    continue;
                const f32 tapTime = ai.TIME_Get();
                if (!(kTapDelay < tapTime - lastTap_)) continue;
                const f32 buttonX = (buttonAt_[size_t(i)].x * kButtonPlaceScale + scrollX_) / kViewWidth;
                if (!(0.0f < buttonX && buttonX < 1.0f)) continue;
                const f32 buttonY = (buttonAt_[size_t(i)].y * kButtonPlaceScale + scrollY_) / kViewHeight;
                if (!(0.0f < buttonY && buttonY < 1.0f)) continue;
                Gear::Vec3 touchPoint{(touchAt.x - kWindowOriginX) / kWindowSizeX,
                                      (touchAt.y - kWindowOriginY) / kWindowSizeY, 1.0f};
                Gear::Vec3 buttonPoint{buttonX, buttonY, 1.0f};

                if (ai.MTH_VecDistance(&touchPoint, &buttonPoint) < kButtonTapRadius) {
                    popupOpen(i, now);
                    tapHandled = true;
                }
            }
        } else if (kYesLeft < touchAt.x && touchAt.x < kYesRight && kPopupButtonTop < touchAt.y &&
                   touchAt.y < kPopupButtonBottom) {
            // The popup's yes
            lastTap_ = now;
            travelChoose();
            popupClose();
            tapHandled = true;
        } else if (kNoLeft < touchAt.x && touchAt.x < kNoRight && kPopupButtonTop < touchAt.y &&
                   touchAt.y < kPopupButtonBottom) {
            // Its no
            lastTap_ = now;
            popupNo();
            tapHandled = true;
        }
    }

    if ((!travel_ || !popup_) && !bottomPress_ && !tapHandled) {
        if (touch & kTouchPressed) {
            // The press: its place (the last move's, × 854 and × 480), its time, the scroll's start
            const Gear::Vec3 lastTouch = controller->touchScreenLast();  // 0x10196E00
            pressAt_ = {lastTouch.x * kScreenWidth, lastTouch.y * kScreenHeight, lastTouch.z};
            pressTime_ = now;
            pressed_ = true;
            dragFromX_ = scrollX_;
            dragFromY_ = scrollY_;
            zonePressed_ = false;
            moving_ = false;
        }

        dragging_ = false;
        if (!(touch & kTouchHeld) || (manager_ && manager_->askedIs(type_)) || zonePressed_) {
            if (!travel_) {
                // The stick (0x110) scrolls past 0.2 at 200 a second (x the other way)
                Gear::Vec3 scrollStick{};
                if (inputsAllowed() && controller->menuStick(&scrollStick) &&
                    kStickScrollDeadZone < std::sqrt(scrollStick.y * scrollStick.y + scrollStick.x * scrollStick.x +
                                                     scrollStick.z * scrollStick.z)) {
                    scrollX_ = scrollX_ - scrollStick.x * dt * kStickScrollSpeed;
                    scrollY_ = scrollStick.y * dt * kStickScrollSpeed + scrollY_;
                }
            }
        } else {
            // Held: a drag sample (the last 30 kept)
            dragging_ = true;
            const Gear::Vec3 lastTouch = controller->touchScreenLast();
            dragX_ = lastTouch.x * kScreenWidth;
            dragY_ = lastTouch.y * kScreenHeight;
            if (kDragSamples - 1 < sampleCount_) {
                for (i32 i = 0; i < kDragSamples - 1; i++) {
                    samples_[size_t(i)] = samples_[size_t(i + 1)];
                    sampleTimes_[size_t(i)] = sampleTimes_[size_t(i + 1)];
                }

                sampleCount_ = kDragSamples - 1;
            }

            samples_[size_t(sampleCount_)] = {dragX_, dragY_, 0};
            sampleTimes_[size_t(sampleCount_)] = now;
            sampleCount_++;
        }
    }

    if ((touch & kTouchReleased) && (!travel_ || !popup_)) {
        // The release: the velocity of the last half second's samples, the inertia past 10 (100 at most)
        i32 recentCount = 0;
        const f32 releaseTime = ai.TIME_Get();
        f32 sumX = 0, sumY = 0;

        if (0 < sampleCount_) {
            f32 earliest = releaseTime;
            for (i32 i = 0; i < sampleCount_ - 1; i++) {
                const f32 sampleTime = sampleTimes_[size_t(i)];
                if (releaseTime - sampleTime < kInertiaWindow) {
                    recentCount++;
                    sumX += samples_[size_t(i + 1)].x - samples_[size_t(i)].x;
                    sumY += samples_[size_t(i + 1)].y - samples_[size_t(i)].y;
                    if (sampleTime < earliest) earliest = sampleTime;
                }
            }

            const f32 inverseSpan = 1.0f / (releaseTime - earliest);
            Gear::Vec3 flick{(1.0f / f32(recentCount)) * sumX * inverseSpan,
                             (1.0f / f32(recentCount)) * sumY * inverseSpan, 0.0f};
            const f32 flickLength = ai.MTH_VecNorm(&flick);

            if (kInertiaMinSpeed < ai.MTH_FloatAbs(flickLength)) {
                if (kInertiaSpeedLimit < flickLength) {
                    // (Its × 100 overwritten below by the normalised velocity × 6: known-bugs.md #183)
                    const f32 inverseLength =
                        1.0f / std::sqrt(flick.y * flick.y + flick.x * flick.x + flick.z * flick.z);
                    flick = {inverseLength * flick.x, inverseLength * flick.y, inverseLength * flick.z};
                    velocity_ = {flick.x * kInertiaSpeedLimit, flick.y * kInertiaSpeedLimit,
                                 flick.z * kInertiaSpeedLimit};
                }

                velocity_ = {flick.x * kInertiaVelocityScale, flick.y * kInertiaVelocityScale,
                             flick.z * kInertiaVelocityScale};
                inertia_ = true;
            }
        }

        sampleCount_ = 0;
    }

    if (dragging_ && !bottomCentre && !bottomPress_) {
        // A drag past 10 pixels moves the scroll from its start
        Gear::Vec3 dragPoint{dragX_, dragY_, 0}, pressPoint = pressAt_;
        if (kDragStartDistance < ai.MTH_VecDistance(&dragPoint, &pressPoint)) {
            scrollX_ = (dragX_ - pressAt_.x) + dragFromX_;
            scrollY_ = (dragY_ - pressAt_.y) + dragFromY_;
            scrollKeep(dt);
        }
    }

    // Travelling, a press at the back button (the bottom left, x below 85.4 and y past 393.6): done
    // (+0xD0's 1) and the travel closed (0x102ACCF0)
    if (pressed_ && travel_ && !bottomCentre && kBackButtonTop < pressAt_.y && pressAt_.x < kBackButtonRight) {
        flags_ |= kScreenDone;
        if (manager_) manager_->macroMapTravelClose();
    }

    if (!on_) return;
    selectTimer_ = ai.MTH_FloatBlend(selectTimer_, kStickTimerMax, ai.TIME_GetDT() * kStickTimerBlendRate);
    if (!popup_) {
        if (!travel_) return;
        if (!dragging_) {
            // The stick (0x110) past 0.8 long with the timer past 20: one of eight directions (past 0.7)
            // other than the last, its first level of the navigation with a sewer flag
            Gear::Vec3 navigationStick{};
            if (!inputsAllowed() || !controller->menuStick(&navigationStick) ||
                std::sqrt(navigationStick.y * navigationStick.y + navigationStick.x * navigationStick.x +
                          navigationStick.z * navigationStick.z) <= kStickPickLength) {
                stickDir_ = -1;
            } else if (kStickTimerReady < selectTimer_) {
                i32& direction = stickDir_;
                if (kStickAxisThreshold < navigationStick.x && kStickAxisThreshold < navigationStick.y &&
                    direction != kDirectionUpRight)
                    direction = kDirectionUpRight;
                else if (navigationStick.x < -kStickAxisThreshold && kStickAxisThreshold < navigationStick.y &&
                         direction != kDirectionUpLeft)
                    direction = kDirectionUpLeft;
                else if (kStickAxisThreshold < navigationStick.x && navigationStick.y < -kStickAxisThreshold &&
                         direction != kDirectionDownRight)
                    direction = kDirectionDownRight;
                else if (navigationStick.x < -kStickAxisThreshold && navigationStick.y < -kStickAxisThreshold &&
                         direction != kDirectionDownLeft)
                    direction = kDirectionDownLeft;
                else if (kStickAxisThreshold < navigationStick.x && direction != kDirectionRight)
                    direction = kDirectionRight;
                else if (navigationStick.x < -kStickAxisThreshold && direction != kDirectionLeft)
                    direction = kDirectionLeft;
                else if (kStickAxisThreshold < navigationStick.y && direction != kDirectionUp)
                    direction = kDirectionUp;
                else if (navigationStick.y < -kStickAxisThreshold && direction != kDirectionDown)
                    direction = kDirectionDown;
                if (direction != -1 && 0 <= selection_ && selection_ < kLevels) {
                    for (i8 candidate : macro_map::kNavigation[size_t(selection_)][size_t(direction)]) {
                        if (candidate == -1 || !levels_[size_t(candidate)].sewer) continue;
                        if (candidate != selection_) {
                            selection_ = candidate;
                            selectTimer_ = 0;
                            moving_ = true;
                        }

                        break;
                    }
                }
            }

            if (!moving_) {
                stickDir_ = -1;
            } else {
                // The scroll moves to the selection's (500 a second, distance × 6.25 within 80)
                const f32 targetX = macro_map::kScrolls[size_t(selection_)][0];
                const f32 targetY = macro_map::kScrolls[size_t(selection_)][1];
                if (scrollX_ != targetX || scrollY_ != targetY) {
                    const f32 deltaY = targetY - scrollY_, deltaX = targetX - scrollX_;
                    const f32 distance = std::sqrt(deltaY * deltaY + deltaX * deltaX);
                    f32 speed = distance < kScrollSlowRange ? distance * kScrollSlowFactor : kScrollFollowSpeed;

                    speed = speed * dt;
                    if (speed + 1.0f < distance) {
                        scrollX_ = deltaX * speed * (1.0f / distance) + scrollX_;
                        scrollY_ = deltaY * speed * (1.0f / distance) + scrollY_;
                    } else {
                        scrollX_ = targetX;
                        scrollY_ = targetY;
                        moving_ = false;
                    }
                }
            }
        }

        // E (0x103) on a discovered shortcut but the current place's: the popup for it
        const GameManager* gameManager = GameManager::instance();
        if (!gameManager || !gameManager->shortcutDiscovered(m_LevelToMapId[size_t(selection_)])) return;
        if (!inputsAllowed() || !controller->menuPressed(kMenuActionPress)) return;
        if (currentPlace_ == selection_) return;
        popupOpen(selection_, now);

        return;
    }

    // The popup: the stick picks yes or no (x past 0.7, the timer past 20; the notice 0xE)
    popupTimer_ = ai.MTH_FloatBlend(popupTimer_, kStickTimerMax, ai.TIME_GetDT() * kStickTimerBlendRate);
    Gear::Vec3 popupStick{};
    if (inputsAllowed() && controller->menuStick(&popupStick) &&
        kStickPickLength <
            std::sqrt(popupStick.y * popupStick.y + popupStick.x * popupStick.x + popupStick.z * popupStick.z) &&
        kStickTimerReady < popupTimer_) {
        i32 choice = popupChoice_;
        if (kStickAxisThreshold < popupStick.x)
            choice = popupChoice_ + 1;
        else if (popupStick.x < -kStickAxisThreshold)
            choice = popupChoice_ - 1;
        if (choice < kChoiceYes)
            choice = kChoiceYes;
        else if (choice > kChoiceNo)
            choice = kChoiceNo;
        if (choice != popupChoice_) {
            popupTimer_ = 0;
            popupChoice_ = choice;
            notice(kNoticeChoiceMoved);  // 0x101CF150
        }
    }

    // E: yes travels, no closes it; Escape closes it
    if (inputsAllowed() && controller->menuPressed(kMenuActionPress)) {
        if (popupChoice_ == kChoiceYes) {
            travelChoose();
            popupClose();
            return;
        }

        lastTap_ = now;
        popupNo();
        return;
    }

    if (ai.IO_KeyboardKeyJustPressed(kKeyEscape) != 0) {
        lastTap_ = now;
        popupNo();
    }
}

}  // namespace Rabbids
