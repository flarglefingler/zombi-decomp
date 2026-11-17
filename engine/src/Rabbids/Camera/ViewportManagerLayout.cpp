#include "Rabbids/Camera/ViewportManager.h"

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Managers/GameManager.h"

// The views manager's display modes and layout (ViewportManager.h): the displays and flags of each view by its display
// mode (displayModeSet), the layout that puts the screens' and the game players' cameras in the views (layout and its
// parts: screensCameras, playersCameras, playerCameras, cameraPut, viewsDefault), and the views' rectangles (tvRect,
// mainRect). This part of the views manager is built without -ffp-contract=off (the core, ViewportManager.cpp, is
// built with it: the rectangles' arithmetic here is fused).
// Was: viewport_manager_display.cpp, viewport_manager_layout.cpp.
// Specified by docs/player.md, Camera, The views.

namespace Rabbids {

namespace {

// The display modes the layout gives a view (displayModeSet's `mode`, 0x102E0040). The mode numbers are the DLL's;
// their names are [I], named by the place of the layout that gives them (0x102DFBE0, 0x102DF9E0, 0x102DFAE0):
//   0 every display, the flags on (a released view; the GamePad's views by default)
//   1 every display (the TV's view 0 by default; a GamePad camera's main view with the screen shown)
//   2 the displays + 0x20 (a screen's own camera of another context than 1; a camera of a player not of state 1)
//   3 the displays + 0x10 (a camera of a player of state 1)
//   4 the displays as they are (the layout gives none)
//   5 the displays + a minimap's (the picture in picture of a GamePad camera)
//   6 the second word + 0x200000, the TV's and the second view's displays both (an application's camera, context 4)
//   7 the displays + 0x40 (a screen's own camera of context 1; the player's third person)
constexpr u32 kModeReleased = 0;
constexpr u32 kModeEveryDisplay = 1;
constexpr u32 kModeCamera = 2;
constexpr u32 kModePlayerState1 = 3;
constexpr u32 kModeMinimap = 5;
constexpr u32 kModeApplication = 6;
constexpr u32 kModeThirdPerson = 7;

// The displays by the view's kind (displayModeSet, 0x102E0040): the TV's 0x100, the GamePad's 0x200, the second
// GamePad view's 0x200; in mode 6 0x400 (both) for the TV's and the second GamePad view's
constexpr u32 kDisplayTv = 0x100;
constexpr u32 kDisplayGamePad = 0x200;
constexpr u32 kDisplayBoth = 0x400;

// What the modes add to the displays (first word) or the second word, [I] named by the mode that adds them
constexpr u32 kDisplayAddedByCamera = 0x20;
constexpr u32 kDisplayAddedByPlayerState1 = 0x10;
constexpr u32 kDisplayAddedByMinimap = 0x100000;
constexpr u32 kDisplay2SetByApplication = 0x200000;
constexpr u32 kDisplayAddedByThirdPerson = 0x40;

// Every bit of a displays word (modes 0 and 1, and the mask of both setters), the views' own bits of the first word
// (1 << the view's index, kept to the four views by 0xF; the index is masked by 0x1F as the hardware shifts)
constexpr u32 kAllDisplayBits = 0xFFFFFFFFu;
constexpr u32 kViewOwnBits = 0xF;
constexpr u32 kShiftMask = 0x1F;

// What the game manager takes out of the second word: 0x10000 unless its 0x10288CB0 allows, 0x20000 unless its
// 0x10288C60 does ([I] named by the manager's functions: allows2A, allows2C)
constexpr u32 kDisplay2Without2A = 0x10000;
constexpr u32 kDisplay2Without2C = 0x20000;

// The flags CAM_ViewFlagsSet gets (the set and the clear words, 0x102E0040): [I] named by use, the bit that is set
// when the view is on (0x80), the one set for the GamePad's main view with a GamePad pad (0x800), and both cleared
constexpr i64 kViewFlagOn = 0x80;
constexpr i64 kViewFlagGamePad = 0x800;
constexpr i64 kViewFlagsBoth = 0x880;

// The manager's flags (+0x8C) the display modes test: 2 an application is ready and 4 (which its ready clears) are the
// two bits 0x102E0040 looks at (the mask 6)
constexpr u32 kFlagsTested = ViewportManager::kFlagApplicationReady | ViewportManager::kFlagCleared;

// The default scale of the picture in picture (0x3E8F5C29), the far edge its origin is measured from (0.96 − the
// scale: 0x102DF440), and the main view's scale when the GamePad's screen is shown (854 of 1280 pixels, 0x1019A370)
constexpr f32 kPipScaleDefault = 0.28f;
constexpr f32 kPipFarEdge = 0.96f;
constexpr f32 kMainScaleGamePad = 854.0f / 1280.0f;

}  // namespace

// The views manager's display modes (0x102E0040): a view's displays (lynutils::DisplayInterface)
// and flags (CAM_ViewFlagsSet) by its kind and the mode the layout gives it. docs/player.md,
// Camera, The views.
void ViewportManager::displayModeSet(View& view, u32 mode) {
    // 0x102E0040. The displays by the view's kind: the TV's 0x100, the GamePad's 0x200, the second
    // GamePad view's 0x200 (0x400, both, in mode 6, as the TV view's), none for kind 3
    u32 displays = 0, displays2 = 0;
    if (view.kind == kKindTv)
        displays = mode == kModeApplication ? kDisplayBoth : kDisplayTv;
    else if (view.kind == kKindGamePad)
        displays = kDisplayGamePad;
    else if (view.kind == kKindGamePadSecond)
        displays = mode == kModeApplication ? kDisplayBoth : kDisplayGamePad;

    if (mode <= kModeThirdPerson) {
        // The flags (CAM_ViewFlagsSet's set and clear) by the kind and the manager's +0x8C & 6: mode
        // 0 always (0x80, 0x800); the others (0x80, 0x800) for the TV's with +0x8C & 6 of 4 and the
        // others' without it, the GamePad's main (0x800, 0x80) with it and a GamePad pad (io::Interface
        // vt+0x18 ≥ 0), else (0, 0x880). A kind past 3 has none
        if (0 <= view.kind && view.kind <= kKindNone) {
            const u32 testedFlags = flags & kFlagsTested;
            bool on;
            if (mode == kModeReleased)
                on = true;
            else if (view.kind == kKindTv)
                on = testedFlags == kFlagCleared;
            else
                on = testedFlags == 0;
            if (on)
                g_AIFunctionTable->CAM_ViewFlagsSet(view.index, kViewFlagOn, kViewFlagGamePad);
            else if (view.kind == kKindGamePadSecond && g_io_Interface && -1 < g_io_Interface->drcPadIndex())
                g_AIFunctionTable->CAM_ViewFlagsSet(view.index, kViewFlagGamePad, kViewFlagOn);
            else
                g_AIFunctionTable->CAM_ViewFlagsSet(view.index, 0, kViewFlagsBoth);
        }

        // The mode's displays: 0 and 1 every display (−1, both words); 2 | 0x20; 3 | 0x10; 4 as they
        // are; 5 | 0x10 with the game flags' bit 6 (+0x10CC's +0x84), else | 0x100000 ([I] the game
        // flags are 0: docs/deviations.md T18); 6 the second word 0x200000; 7 | 0x40
        switch (mode) {
            case kModeReleased:
            case kModeEveryDisplay:
                displays = kAllDisplayBits;
                displays2 = kAllDisplayBits;
                break;
            case kModeCamera:
                displays |= kDisplayAddedByCamera;
                break;
            case kModePlayerState1:
                displays |= kDisplayAddedByPlayerState1;
                break;
            case kModeMinimap:
                displays |= kDisplayAddedByMinimap;
                break;
            case kModeApplication:
                displays2 = kDisplay2SetByApplication;
                break;
            case kModeThirdPerson:
                displays |= kDisplayAddedByThirdPerson;
                break;
            default:
                break;
        }
    }

    displays |= (1u << (u32(view.index) & kShiftMask)) & kViewOwnBits;

    // With the game manager (the AI manager's +0x44): 0x10000 unless its 0x10288CB0 allows, 0x20000
    // unless its 0x10288C60 does
    if (const GameManager* gameManager = GameManager::instance()) {
        if (!gameManager->allows2A()) displays2 |= kDisplay2Without2A;
        if (!gameManager->allows2C()) displays2 |= kDisplay2Without2C;
    }

    g_lynutils_DisplayInterface->viewDisplaySet(u32(view.index), displays, kAllDisplayBits);    // vt+0x18
    g_lynutils_DisplayInterface->viewDisplay2Set(u32(view.index), displays2, kAllDisplayBits);  // vt+0x1C
    g_lynutils_DisplayInterface->viewDisplayOnSet(u32(view.index), true);                       // vt+0x40
}

// The views manager's layout (0x102DF440): the screens' and the game players' cameras put in the
// views, the views left given their default, the rectangles and the count's sound. docs/player.md,
// Camera, The views.
namespace {

// 0x10288C10 through 0x10009250 (the game manager): its HUD's gauges shown
bool hudGaugesShown() {
    const GameManager* gameManager = GameManager::instance();
    return gameManager && gameManager->hudGaugesShown();
}

}  // namespace

void ViewportManager::layout() {
    // 0x102DF440
    mainScale_ = 1.0f;
    pipScale_ = kPipScaleDefault;  // 0x3E8F5C29
    secondScale_ = 1.0f;
    Taken taken;
    if (!(flags & kFlagCamerasLeftOut)) {
        screensCameras(taken);
        playersCameras(taken);
    }

    viewsDefault(taken);
    tvRect(taken.tv, 1.0f);
    mainRect(taken.main, mainScale_);
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    if (taken.pip) {
        const f32 origin = kPipFarEdge - pipScale_;
        pipOrigin_[0] = pipOrigin_[1] = origin;
        aiFunctions.CAM_ViewRectSet(taken.pip->index, origin, origin, pipScale_, pipScale_);
    }

    if (taken.second) {
        const f32 origin = 1.0f - secondScale_;
        secondOrigin_[0] = secondOrigin_[1] = origin;
        aiFunctions.CAM_ViewRectSet(taken.second->index, origin, origin, secondScale_, secondScale_);
    }

    // The sound of the count of views with a camera: the last one stopped (slib::ai vt+0x68), the
    // kit's item count − 1 played (SND_InstanceRqPlay). Mng_Viewport.skm's ID is 0, so its kit
    // (asked for by ID 1) is none and nothing plays
    if (sound_) g_slib_ai->instanceStop(i32(sound_));
    i64 viewsWithCamera = 0;
    for (const View& view : views_) viewsWithCamera += view.camera != nullptr;
    sound_ = aiFunctions.SND_InstanceRqPlay(soundKit_, viewsWithCamera - 1);
}

void ViewportManager::screensCameras(Taken& taken) {
    // 0x102DF9E0
    if (CAM_BaseCamera* camera = screenCameras_[size_t(kScreenTv)]) {
        View& view = views_[kViewTv];
        displayModeSet(view, camera->context() == CAM_BaseCamera::kContextThirdPerson ? kModeThirdPerson : kModeCamera);
        cameraSet(view, camera);
        view.rank = -1;
        playerSet(view, -1);
        taken.tv = &view;
    }

    if (CAM_BaseCamera* camera = screenCameras_[size_t(kScreenGamePadSecond)]) {
        for (View** takenView : {&taken.main, &taken.pip, &taken.second}) {
            View& view = views_[takenView == &taken.main  ? kViewMain
                                : takenView == &taken.pip ? kViewPip
                                                          : kViewSecond];

            displayModeSet(view, kModeReleased);
            cameraSet(view, camera);
            view.rank = -1;
            playerSet(view, -1);
            *takenView = &view;
        }
    }
}

void ViewportManager::playersCameras(Taken& taken) {
    // 0x102DFE30 (with the players list): the first slot's player of state 1 with an actor
    // (0x102DB5C0), then the first two of state 0 with an actor (0x102DB610), each through its
    // actor's game player (+0x328)
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;

    for (u32 i = 0; i < 4; i++) {
        Player* slotPlayer = playerManager->player(i);
        if (slotPlayer && slotPlayer->state == 1 && slotPlayer->actor) {
            if (Player* gamePlayer = slotPlayer->actor->player()) playerCameras(taken, *gamePlayer);
            break;
        }
    }

    u32 found = 0;
    for (u32 i = 0; i < 4 && found < 2; i++) {
        Player* slotPlayer = playerManager->player(i);
        if (!slotPlayer || slotPlayer->state != 0 || !slotPlayer->actor) continue;

        found++;
        if (Player* gamePlayer = slotPlayer->actor->player()) playerCameras(taken, *gamePlayer);
    }
}

void ViewportManager::playerCameras(Taken& taken, Player& player) {
    // 0x102DFD80
    CAM_BaseCamera* first = player.cameras[0];
    if (!first) return;

    CAM_BaseCamera* second = player.cameras[1];
    if (second && (second->context() == CAM_BaseCamera::kContextApplication4 ||
                   second->context() == CAM_BaseCamera::kContextApplication5 ||
                   second->context() == CAM_BaseCamera::kContextApplicationSniper)) {
        first = second;
        second = nullptr;
        first->displayTarget = 0;
    }

    cameraPut(taken, player, first, first->displayTarget);
    if (second && second->displayTarget != first->displayTarget)
        cameraPut(taken, player, second,
                  second->context() == CAM_BaseCamera::kContextGamePad ? kScreenGamePad : second->displayTarget);
    if (player.drcDisplay) mainScale_ = kMainScaleGamePad;  // (0x1019A370)
}

void ViewportManager::cameraPut(Taken& taken, Player& player, CAM_BaseCamera* camera, i32 screen) {
    // 0x102DFBE0
    if (0 <= screen && screen < i32(kScreenCount) && screenCameras_[size_t(screen)]) return;

    View* view = nullptr;
    View* pip = nullptr;
    View* second = nullptr;

    if (screen == kScreenTv) {
        view = &views_[kViewTv];
        taken.tv = view;
    } else if (screen == kScreenGamePad) {
        if (taken.pip) return;

        view = &views_[kViewMain];
        pip = &views_[kViewPip];
        second = &views_[kViewSecond];
        taken.main = view;
        taken.pip = pip;
        taken.second = second;
    } else if (screen == kScreenGamePadSecond) {
        if (taken.main || !player.drc) return;

        view = &views_[kViewMain];
        taken.main = view;
    } else {
        return;
    }

    const i32 context = camera->context();
    if (context == CAM_BaseCamera::kContextGamePad) {
        // A GamePad camera: the main view's mode 1 with the GamePad's screen shown (0x1019A370),
        // else 0; the picture in picture's 5 with +0x27 (0x1019A380) and the HUD's gauges, else 0;
        // the second view's 1 with the screen shown and the gauges, else 0; each rank 1
        displayModeSet(*view, player.drcDisplay ? kModeEveryDisplay : kModeReleased);
        view->rank = 1;
        if (pip) {
            displayModeSet(*pip, player.minimapShown && hudGaugesShown() ? kModeMinimap : kModeReleased);
            pip->rank = 1;
        }

        if (second) {
            displayModeSet(*second, player.drcDisplay && hudGaugesShown() ? kModeEveryDisplay : kModeReleased);
            second->rank = 1;
        }
    } else if (context == CAM_BaseCamera::kContextApplication4) {
        displayModeSet(*view, kModeApplication);
        view->rank = 2;
    } else if (player.state == 1) {
        displayModeSet(*view, kModePlayerState1);
        view->rank = 3;
    } else if (context == CAM_BaseCamera::kContextThirdPerson) {
        displayModeSet(*view, kModeThirdPerson);
        view->rank = 4;
    } else {
        displayModeSet(*view, kModeCamera);
        view->rank = 5;
    }

    // The camera and the player for the view and the picture in picture (the second view keeps
    // none)
    cameraSet(*view, camera);
    playerSet(*view, player.index);
    if (pip) {
        cameraSet(*pip, camera);
        playerSet(*pip, player.index);
    }
}

void ViewportManager::viewsDefault(Taken& taken) {
    // 0x102DFAE0: view 0 mode 1, the GamePad's mode 0
    struct Default {
        View** slot;
        size_t view;
        u32 mode;
    };

    for (const Default& entry :
         {Default{&taken.tv, kViewTv, kModeEveryDisplay}, Default{&taken.main, kViewMain, kModeReleased},
          Default{&taken.pip, kViewPip, kModeReleased}, Default{&taken.second, kViewSecond, kModeReleased}}) {
        if (*entry.slot) continue;

        View& view = views_[entry.view];
        displayModeSet(view, entry.mode);
        view.camera = nullptr;
        view.rank = -1;
        playerSet(view, -1);
        *entry.slot = &view;
    }
}

void ViewportManager::tvRect(View* view, f32 scale) {
    // 0x102DF840: full while there's no IO interface or the GamePad's pad index is set (≥ 0); else
    // centred across at the scale, from the top
    if (!view) return;

    f32 x = 0.0f;
    if (!g_io_Interface || 0 <= g_io_Interface->drcPadIndex())
        scale = 1.0f;
    else
        x = (1.0f - scale) * 0.5f;
    g_AIFunctionTable->CAM_ViewRectSet(view->index, x, 0.0f, scale, scale);
}

void ViewportManager::mainRect(View* view, f32 scale) {
    // 0x102DF7A0: its origin (+0x44, +0x48) 0.5 − scale / 2; full while the GamePad's pad index is
    // set, else centred at the scale
    if (!view) return;

    const i32 pad = g_io_Interface ? g_io_Interface->drcPadIndex() : 0;
    f32 origin = 0.5f - scale * 0.5f;
    mainOrigin_[0] = mainOrigin_[1] = origin;
    if (-1 < pad) {
        scale = 1.0f;
        origin = 0.0f;
    }

    g_AIFunctionTable->CAM_ViewRectSet(view->index, origin, origin, scale, scale);
}

}  // namespace Rabbids
