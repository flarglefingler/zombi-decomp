#include "Rabbids/Camera/ViewportManager.h"

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Managers/GameManager.h"

// The views manager's core (ViewportManager.h): the global, the constructor and destructor, the init, the focal of each
// view's camera, the frame end (the engine views' matrices, the sound's listeners), the views' camera kinds and the
// views' camera and player. The layout and the display modes are in ViewportManagerLayout.cpp (this file is built with
// -ffp-contract=off, that one is not).
// Was: viewport_manager.cpp.
// Specified by docs/player.md, Camera, The views.

namespace Rabbids {

namespace {
ViewportManager* g_instance = nullptr;  // DAT_10395FE4

// The manager's init (0x102E09A0): the sound kit it asks its object for (modifier 0x16, ID 1; [I] the kind and the
// ID are named by use, the kit is the count's sound), and the render parameter blocks it asks the worlds for (component
// class 0x28, the .rdp's, RenderParamsModifier.h) by their IDs: [I] named by use, the 0x65 (+0x64) and the 0x66 (+0x68,
// which the update applies with more than one view) kept, the 0x67 given the integer parameter 0x322 of value 0
constexpr i64 kSoundKitModifier = 0x16;
constexpr i64 kSoundKitId = 1;
constexpr i64 kRenderParamsClass = 0x28;
constexpr i64 kRenderParamsId65 = 0x65;
constexpr i64 kRenderParamsId66 = 0x66;
constexpr i64 kRenderParamsId67 = 0x67;
constexpr i64 kRenderParamsId67Parameter = 0x322;  // [I] MDF_Seti's parameter, named by use

// The render's ratio mode (K3D_RatioSet, [I] named by use) and the colour of the uncovered screen (0x121212,
// K3D_ClearUncoveredScreenSet's) that the init sets
constexpr i64 kRenderRatio = 3;
constexpr u32 kUncoveredScreenColour = 0x121212;

// The field of view option when there's no player manager (60 degrees, [I] the options' stand in) and the factor of
// degrees to radians the focal of view 0 is multiplied by (0x102DFEE0)
constexpr int kDefaultFovDegrees = 60;
constexpr f32 kDegreesToRadians = 0.017453292f;

// The levels of detail's offset by the number of views with a camera (0x102E0A60): two views 1, more 2
constexpr i64 kLodOffsetTwoViews = 1;
constexpr i64 kLodOffsetMoreViews = 2;

// The view index's shift count is masked by 0x1F (cameraViews, 0x102DF620: the views that have the camera as
// 1 << index)
constexpr u32 kShiftMask = 0x1F;

// The puppet kind of a third-person puppet (HumanPuppet::kind(), +0x288 of 2, 0x102E0C10)
constexpr i32 kPuppetKindThirdPerson = 2;
}  // namespace

ViewportManager* ViewportManager::instance() { return g_instance; }

ViewportManager::ViewportManager(const reflx::View&) {
    // 0x102DF130
    g_instance = this;
    for (i32 i = 0; i < i32(kViewCount); i++) views_[size_t(i)] = {i, i, nullptr, -1, -1};
    listener_.owner = this;
    g_LyNUserManagerInterface->userAdd(&listener_, LyNUserManagerInterface::kPrepareEnd);  // vt+0xC
}

ViewportManager::~ViewportManager() {
    // 0x102DF370: the views released (0x102DF990), the listener taken out (vt+0x10), the global
    // cleared
    viewsRelease();
    g_LyNUserManagerInterface->userRemove(&listener_);
    if (g_instance == this) g_instance = nullptr;
}

void ViewportManager::reset() {
    // 0x102E0D30
    viewsRelease();
    screenCameras_ = {};
}

void ViewportManager::init() {
    // 0x102E09A0
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    soundKit_ = aiFunctions.OBJ_MDFGetByID(object, kSoundKitModifier, kSoundKitId);
    volume65_ = aiFunctions.WOR_MDFGetByID(kRenderParamsClass, kRenderParamsId65);
    volume66_ = aiFunctions.WOR_MDFGetByID(kRenderParamsClass, kRenderParamsId66);
    if (MDF* modifier = aiFunctions.WOR_MDFGetByID(kRenderParamsClass, kRenderParamsId67))
        aiFunctions.MDF_Seti(modifier, kRenderParamsId67Parameter, 0, 0);
    aiFunctions.K3D_RatioSet(kRenderRatio);
    aiFunctions.K3D_ClearUncoveredScreenSet(1, kUncoveredScreenColour);
    layout();
}

f32 ViewportManager::focalOf(const View& view) {
    // 0x102DFEE0 / 0x102E0A60: the camera's +0x34 × +0x28; for view 0 × the FOV option (the
    // universe's +0x10E8, degrees, an unsigned integer as a double) × π/180
    const CAM_BaseCamera& camera = *view.camera;
    if (view.index != 0) return camera.zoom * camera.focaleCurrent;

    const PlayerManager* playerManager = PlayerManager::instance();

    // [I] the options (the player manager's stand in)
    const int fov = playerManager ? playerManager->options.fov : kDefaultFovDegrees;

    return camera.zoom * camera.focaleCurrent * f32(double(u32(fov))) * kDegreesToRadians;
}

void ViewportManager::update(f32) {
    // 0x102E0A60
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    for (const View& view : views_) {
        if (!view.camera) continue;

        const f32 focal = focalOf(view);
        if (0.0f < focal) aiFunctions.CAM_ViewFocalSet(view.index, focal);
    }

    u8 viewsWithCamera = 0;
    for (const View& view : views_) viewsWithCamera = u8(viewsWithCamera + (view.camera != nullptr));
    if (1 < viewsWithCamera && volume66_) {
        aiFunctions.MDF_ControlApplySet(volume66_, 1);
        aiFunctions.K3D_LodOffsetSet(2 < viewsWithCamera ? kLodOffsetMoreViews : kLodOffsetTwoViews);
        return;
    }

    if (volume66_) {
        aiFunctions.MDF_ControlApplySet(volume66_, 0);
        aiFunctions.K3D_LodOffsetSet(0);
    }
}

void ViewportManager::frameEnd() {
    // 0x102E0C10
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    for (u32 i = 0; i < u32(kViewCount); i++) {
        View& view = views_[i];
        if (view.camera) {
            if (OBJ* cameraObject = view.camera->viewObject()) aiFunctions.CAM_ViewMatrixSet(view.index, cameraObject);
        }

        CAM_BaseCamera* camera = view.camera;
        if (camera) camera->frameEnd();  // vt+0x50
        OBJ* listenerObject = view.camera ? view.camera->viewObject() : nullptr;
        if (!listenerObject) continue;

        g_slib_ai->listenerObjectSet(i, listenerObject);  // vt+0x118
        if (i == kViewTv) g_slib_ai->environmentListenerSet(listenerObject);  // vt+0x148
        if (!camera) continue;

        // The target's puppet (its vt+0xC; view 2: view 0's camera's target's)
        PlayableActor* target = camera->target();
        if (i == kViewMain) target = views_[kViewTv].camera ? views_[kViewTv].camera->target() : nullptr;
        const HumanPuppet* puppet = target ? target->puppet() : nullptr;
        if (!puppet || (puppet->kind() != kPuppetKindThirdPerson && i != kViewMain)) continue;

        // Its vt+0xF0: the first-person puppet's cached head frame's position (+0x708)
        const Gear::Mat4& head = puppet->headFrameCached();
        const Gear::Vec3 position{head.m[12], head.m[13], head.m[14]};
        g_slib_ai->listenerPositionSet(i, &position);  // vt+0x110
    }
}

u32 ViewportManager::cameraKinds(const CAM_BaseCamera* camera) const {
    // 0x102DF700
    u32 kinds = 0;
    for (const View& view : views_) {
        if (!view.camera) continue;

        if (camera == view.camera && camera->context() == CAM_BaseCamera::kContextFirstPerson) {
            kinds |= 1;
        } else {
            const i32 context = view.camera->context();
            if (context == CAM_BaseCamera::kContextApplication4 ||
                (context != CAM_BaseCamera::kContextGamePad && context != CAM_BaseCamera::kContextOther))
                kinds |= 2;
        }
    }

    return kinds;
}

namespace {
// 0x102E07D0/0x102E0890 assemble the source frame from CAM_ViewHorizonGet,
// CAM_ViewSightGet, CAM_ViewBankingGet and CAM_ViewPosGet, in that order.
Gear::Mat4 currentViewFrame() {
    const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
    Gear::Vec3 horizon, sight, banking, position;
    aiFunctions.CAM_ViewHorizonGet(0, &horizon);
    aiFunctions.CAM_ViewSightGet(0, &sight);
    aiFunctions.CAM_ViewBankingGet(0, &banking);
    aiFunctions.CAM_ViewPosGet(0, &position);
    Gear::Mat4 frame;
    const Gear::Vec3 columns[] = {horizon, sight, banking, position};
    for (int c = 0; c < 4; c++) {
        frame.at(0, c) = columns[c].x;
        frame.at(1, c) = columns[c].y;
        frame.at(2, c) = columns[c].z;
    }

    return frame;
}
}  // namespace

void ViewportManager::cinematicCameraStart(CAM_BaseCamera* camera, f32 blendDuration) {
    // 0x102E07D0: only a changed slot starts a new blend and relayout.
    if (!camera || camera->displayTarget < 0 || camera->displayTarget >= i32(screenCameras_.size())) return;

    CAM_BaseCamera*& current = screenCameras_[size_t(camera->displayTarget)];
    if (current == camera) return;

    current = camera;
    if (blendDuration > 0) camera->blendStart(currentViewFrame(), blendDuration, -1, nullptr);
    layout();
}

bool ViewportManager::cinematicCameraStop(CAM_BaseCamera* camera, f32 blendDuration) {
    // 0x102E0890: release only that same camera; blend the returning player's camera
    // from the final cinematic view if a duration was supplied.
    if (!camera || camera->displayTarget < 0 || camera->displayTarget >= i32(screenCameras_.size())) return false;

    CAM_BaseCamera*& current = screenCameras_[size_t(camera->displayTarget)];
    if (current != camera) return false;

    current = nullptr;
    layout();
    if (blendDuration > 0) {
        PlayerManager* playerManager = PlayerManager::instance();
        Player* player =
            playerManager && views_[kViewTv].player >= 0 ? playerManager->player(u32(views_[kViewTv].player)) : nullptr;
        CAM_BaseCamera* returning = player ? player->cameras[0] : nullptr;

        if (returning) returning->blendStart(currentViewFrame(), blendDuration, -1, nullptr);
    }

    return true;
}

u32 ViewportManager::cameraViews(const CAM_BaseCamera* camera) const {
    // 0x102DF620
    u32 mask = 0;
    for (const View& view : views_)
        if (view.camera == camera) mask |= 1u << (u32(view.index) & kShiftMask);

    return mask;
}

void ViewportManager::cameraSet(View& view, CAM_BaseCamera* camera) {
    // 0x102DFEE0: a new camera gives its focal when it's positive
    if (view.camera == camera) return;

    view.camera = camera;
    if (!camera) return;

    const f32 focal = focalOf(view);
    if (0.0f < focal) g_AIFunctionTable->CAM_ViewFocalSet(view.index, focal);
}

void ViewportManager::playerSet(View& view, i32 player) {
    // 0x102DFF90 (the players list's slot, when active, 0x102DBCF0)
    PlayerManager* playerManager = PlayerManager::instance();
    Player* viewPlayer = playerManager && 0 <= view.player ? playerManager->player(u32(view.player)) : nullptr;
    if (view.player != player) {
        if (viewPlayer && viewPlayer->view == &view) viewPlayer->view = nullptr;
        view.player = player;
    }

    viewPlayer = playerManager && 0 <= view.player ? playerManager->player(u32(view.player)) : nullptr;
    if (!viewPlayer) return;

    if (viewPlayer->view && viewPlayer->view->rank < view.rank) playerSet(*viewPlayer->view, -1);
    if (!viewPlayer->view) viewPlayer->view = &view;
}

void ViewportManager::viewsRelease() {
    // 0x102DF990 (with the players list)
    if (!PlayerManager::instance()) return;

    for (View& view : views_) {
        displayModeSet(view, 0);
        view.rank = -1;
        view.camera = nullptr;
        playerSet(view, -1);
    }
}

}  // namespace Rabbids
