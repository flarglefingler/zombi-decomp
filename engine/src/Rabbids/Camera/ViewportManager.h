#pragma once

#include <array>
#include <memory>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/UserManager.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::ViewportManager (Mng_Viewport.obj's AI, in the kit world _kit_fixe; hash 0xB23E25B6,
// size 0x90, registration 0x102E0D80, constructor 0x102DF130, vtable 0x1034EAD8; base
// rabbids::AIMng): the views manager (DAT_10395FE4). It keeps the engine's four views (CAM_View*:
// view 0 the TV's, views 2, 1 and 3 the GamePad's main, picture in picture and second), puts the
// game players' cameras in them by their screen and kind (the layout, 0x102DF440), gives each view
// its displays through lynutils::DisplayInterface and its flags (CAM_ViewFlagsSet) by a display
// mode (0x102E0040), its rectangle (CAM_ViewRectSet), its focal each frame (0x102E0A60), and its
// camera's matrix and the sound's listeners at the frame's end (event 0x1000000, 0x102E0C10). The
// player's puppets ask it which kinds of view a camera is in and in which views (0x102DF700,
// 0x102DF620). docs/player.md, Camera, The views.
// Its code is in two files: ViewportManager.cpp (the views, the focal, the frame end, the cinematic cameras'
// screens; built with -ffp-contract=off) and ViewportManagerLayout.cpp (the layout, its parts and the display
// modes). Was: viewport_manager.cpp (ViewportManager.cpp), viewport_manager_display.cpp and
// viewport_manager_layout.cpp (ViewportManagerLayout.cpp).
namespace Rabbids {

class CAM_BaseCamera;
struct Player;

// A view (0x14 bytes, made by the constructor): +0 the engine's view index, +4 its kind (0 the
// TV's, 1 and 2 the GamePad's, 3 none: the displays its modes give, 0x102E0040), +8 its camera, +0xC
// the game player's slot whose view it is (−1 none), +0x10 its rank among that player's views (−1
// none; 1 a GamePad camera's, 2 a context-4 camera's, 3 a player of state 1's, 4 the third person's,
// 5 the others'; the highest is the player's main view, 0x102DFF90)
struct View {
    i32 index = 0;
    i32 kind = 0;
    CAM_BaseCamera* camera = nullptr;
    i32 player = -1;
    i32 rank = -1;
};

class ViewportManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ViewportManager";

    // The engine's four views (View::index; views_ is in this order of index, 0x102DF130): the TV's, the GamePad's
    // picture in picture, its main view and its second (0x102DF440)
    static constexpr size_t kViewCount = 4;
    static constexpr size_t kViewTv = 0;
    static constexpr size_t kViewPip = 1;
    static constexpr size_t kViewMain = 2;
    static constexpr size_t kViewSecond = 3;

    // The views' kinds (View::kind, 0x102E0040): the TV's, the GamePad's (main and picture in picture), the second
    // GamePad view's, and none
    static constexpr i32 kKindTv = 0;
    static constexpr i32 kKindGamePad = 1;
    static constexpr i32 kKindGamePadSecond = 2;
    static constexpr i32 kKindNone = 3;

    // The screens a camera is put on (CAM_BaseCamera::displayTarget, 0x102DFBE0): 0 view 0, 1 views 2, 1 and 3
    // (the GamePad), 2 view 2 with the GamePad flag; the manager keeps a slot for a camera of its own for each of
    // kScreenCount (screenCameras_, 0x102DF9E0)
    static constexpr i32 kScreenTv = 0;
    static constexpr i32 kScreenGamePad = 1;
    static constexpr i32 kScreenGamePadSecond = 2;
    static constexpr size_t kScreenCount = 4;

    // 0x102DF130: the global, the four views ({0, 0}, {1, 1}, {2, 2}, {3, 3}, no camera, no player,
    // no rank), the user manager's listener on event 0x1000000, the GamePad scale 1, the picture
    // in picture's 0.28 and the second view's 1 (+0x38..+0x40)
    explicit ViewportManager(const reflx::View& values);
    ~ViewportManager() override;

    // vt+0x10 (0x102E0D30): the views released (0x102DF990) and the screens' cameras cleared
    void reset() override;

    // vt+0x14 (0x102E09A0): its sound kit (OBJ_MDFGetByID(object, 0x16, 1), +0x60), the worlds' own
    // modifiers of class 0x28 with IDs 0x65 (+0x64), 0x66 (+0x68) and 0x67 (MDF_Seti(0x322, 0, 0)),
    // K3D_RatioSet(3), K3D_ClearUncoveredScreenSet(1, 0x121212), then the layout
    void init() override;

    // vt+0x1C (0x102E0A60): each view's focal from its camera (0x102DFEE0's); with more than one
    // view with a camera, +0x68's apply on and the levels of detail's offset 1 (two) or 2 (more),
    // else (with +0x68) off and 0
    void update(f32 dt) override;

    // DAT_10395FE4, null without the manager
    static ViewportManager* instance();

    // 0x102DF440: the layout. The scales (+0x38 the GamePad's main view 1, +0x3C the picture in
    // picture 0.28, +0x40 the second view 1); unless +0x8C has 1, the screens' cameras (0x102DF9E0)
    // and the game players' (0x102DFE30); the views left without a camera given their default
    // (0x102DFAE0); the rectangles (0x102DF840, 0x102DF7A0, the picture in picture at 0.96 − its
    // scale, the second view's at 1 − its scale); then the sound of the count of views with a
    // camera (its kit's item count − 1, the last one stopped)
    void layout();

    // 0x102DF700: how a camera is seen: 1 when a view has it with context 0 (the first person), 2
    // when a view has another camera, or this one, of context 4 or another than 2 and 3
    u32 cameraKinds(const CAM_BaseCamera* camera) const;

    // 0x102DF620: the views that have the camera, as 1 << their index
    u32 cameraViews(const CAM_BaseCamera* camera) const;

    // 0x102E07D0 / 0x102E0890: a cinematic camera takes or releases its display target's
    // screen camera slot; a positive duration starts the view blend on the entering or
    // returning camera.
    void cinematicCameraStart(CAM_BaseCamera* camera, f32 blendDuration);
    bool cinematicCameraStop(CAM_BaseCamera* camera, f32 blendDuration);

    // +0x8C: 2 an application is ready (DRCApplication::ready, 0x101CF0B0, which clears 4); 1 the
    // game players' cameras left out of the layout; the display modes test 6
    u32 flags = 0;
    static constexpr u32 kFlagCamerasLeftOut = 1;
    static constexpr u32 kFlagApplicationReady = 2;
    static constexpr u32 kFlagCleared = 4;  // [I] named by use: the bit DRCApplication::ready clears

    const std::array<View, kViewCount>& views() const { return views_; }

    // The GamePad's main view's scale (+0x38) and origin (+0x44, +0x48), which the touch's positions
    // on the GamePad's screen read (0x10196D20)
    f32 mainScale() const { return mainScale_; }
    f32 mainOrigin(int axis) const { return mainOrigin_[axis & 1]; }

private:
    // The user manager's listener (+0x30, vtable 0x1034EB50), on event 0x1000000
    struct Listener final : LyNUser {
        ViewportManager* owner = nullptr;
        void prepareEnd() override { owner->frameEnd(); }  // vt+0x6C (0x102E0C10)
    };

    // 0x102E0C10: each view with a camera: the engine view's matrix from its camera's view object
    // (vt+0x54), the camera's vt+0x50; then the sound's listener `i` on its view object (slib::ai
    // vt+0x118), the environment's on view 0's (vt+0x148), and for a third-person puppet (+0x288 of
    // 2) of its target's (view 2's: view 0's camera's target's) the listener's position its
    // vt+0xF0 (vt+0x110)
    void frameEnd();

    // The layout's parts (ViewportManagerLayout.cpp). Each takes the four views it hands out: the
    // TV's (view 0), the GamePad's main (2), its picture in picture (1) and its second (3)
    struct Taken {
        View* tv = nullptr;
        View* main = nullptr;
        View* pip = nullptr;
        View* second = nullptr;
    };

    // 0x102DF9E0: the screens' own cameras (+0x7C the TV's: mode 7 for context 1, else 2; +0x84 the
    // GamePad's second screen's: the main, picture in picture and second views, mode 0)
    void screensCameras(Taken& taken);

    // 0x102DFE30: the game players' cameras: the first of state 1 (0x102DB5C0), then up to two of
    // state 0 (0x102DB610), each 0x102DFD80
    void playersCameras(Taken& taken);

    // 0x102DFD80: a game player's camera slots: slot 1's alone, on the TV (its m_DisplayTarget 0),
    // for context 4, 5 or 6; else slot 0's on its screen, and slot 1's on its own when that differs
    // (screen 1 for context 2); a GamePad screen shown makes the main view's scale 2/3
    void playerCameras(Taken& taken, Player& player);

    // 0x102DFBE0: a camera on a screen (0 view 0; 1 views 2, 1 and 3; 2 view 2 with the GamePad
    // flag +0x25), unless the screen has its own camera or its views are taken: the display mode by
    // the camera's context and the player, the view's rank, the camera, the player
    void cameraPut(Taken& taken, Player& player, CAM_BaseCamera* camera, i32 screen);

    // 0x102DFAE0: the views not taken: view 0 mode 1, the others mode 0, no camera, no player
    void viewsDefault(Taken& taken);

    // 0x102DF990: every view mode 0, no rank, no camera, no player
    void viewsRelease();

    // 0x102DF840 / 0x102DF7A0: the TV's and the GamePad main view's rectangles (full while the
    // GamePad's pad index, io::Interface vt+0x18, is set; else centred at the scale)
    void tvRect(View* view, f32 scale);
    void mainRect(View* view, f32 scale);

    // 0x102DFEE0: the view's camera; a new one gives its focal (view 0: × the FOV option, degrees
    // to radians)
    void cameraSet(View& view, CAM_BaseCamera* camera);

    // 0x102DFF90: the view's game player; it becomes the player's main view (+0x40) unless that one
    // ranks higher (a lower one is let go, 0x102DFF90(−1))
    void playerSet(View& view, i32 player);

    // 0x102E0040 (ViewportManagerLayout.cpp): the view's displays and flags by the mode
    void displayModeSet(View& view, u32 mode);

    // The focal 0x102DFEE0 / 0x102E0A60 give a view's camera (0 when it isn't positive)
    static f32 focalOf(const View& view);

    Listener listener_;              // +0x30
    f32 mainScale_ = 1;              // +0x38
    f32 pipScale_ = 0.28f;           // +0x3C
    f32 secondScale_ = 1;            // +0x40
    f32 mainOrigin_[2] = {0, 0};     // +0x44, +0x48
    f32 pipOrigin_[2] = {0, 0};      // +0x4C, +0x50
    f32 secondOrigin_[2] = {0, 0};   // +0x54, +0x58
    i64 sound_ = 0;                  // +0x5C: the count's sound instance
    MDF* soundKit_ = nullptr;     // +0x60
    MDF* volume65_ = nullptr;     // +0x64
    MDF* volume66_ = nullptr;     // +0x68
    std::array<View, kViewCount> views_;   // +0x6C..+0x78 (pointers there)

    // +0x7C..+0x88: each screen's own camera, ahead of the players' (0x102DFBE0).
    std::array<CAM_BaseCamera*, kScreenCount> screenCameras_{};
};

}  // namespace Rabbids
