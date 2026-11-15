#include "rabbids/managers/viewport_manager.h"

#include "rabbids/camera/cam_base_camera.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
ViewportManager* g_instance = nullptr;  // DAT_10395FE4
}  // namespace

ViewportManager* ViewportManager::instance() { return g_instance; }

ViewportManager::ViewportManager(const reflx::View&) {
    // 0x102DF130
    g_instance = this;
    for (i32 i = 0; i < 4; i++) views_[size_t(i)] = {i, i, nullptr, -1, -1};
    listener_.owner = this;
    g_LyNUserManagerInterface->zd_UserAdd(&listener_, LyNUserManagerInterface::kPrepareEnd);  // vt+0xC
}

ViewportManager::~ViewportManager() {
    // 0x102DF370: the views released (0x102DF990), the listener taken out (vt+0x10), the global
    // cleared
    viewsRelease();
    g_LyNUserManagerInterface->zd_UserRemove(&listener_);
    if (g_instance == this) g_instance = nullptr;
}

void ViewportManager::zd_Reset() {
    // 0x102E0D30
    viewsRelease();
    screenCameras_ = {};
}

void ViewportManager::zd_Init() {
    // 0x102E09A0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    soundKit_ = ai.OBJ_MDFGetByID(object, 0x16, 1);
    volume65_ = ai.WOR_MDFGetByID(0x28, 0x65);
    volume66_ = ai.WOR_MDFGetByID(0x28, 0x66);
    if (zd_MDF* m = ai.WOR_MDFGetByID(0x28, 0x67)) ai.MDF_Seti(m, 0x322, 0, 0);
    ai.K3D_RatioSet(3);
    ai.K3D_ClearUncoveredScreenSet(1, 0x121212);
    layout();
}

f32 ViewportManager::focalOf(const zd_View& v) {
    // 0x102DFEE0 / 0x102E0A60: the camera's +0x34 × +0x28; for view 0 × the FOV option (the
    // universe's +0x10E8, degrees, an unsigned integer as a double) × π/180
    const CAM_BaseCamera& c = *v.camera;
    if (v.index != 0) return c.zoom * c.focaleCurrent;
    const PlayerManager* pm = PlayerManager::instance();
    const int fov = pm ? pm->options.fov : 60;  // [I] the options (the player manager's stand in)

    return c.zoom * c.focaleCurrent * f32(double(u32(fov))) * 0.017453292f;
}

void ViewportManager::zd_Update(f32) {
    // 0x102E0A60
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (const zd_View& v : views_) {
        if (!v.camera) continue;
        const f32 f = focalOf(v);
        if (0.0f < f) ai.CAM_ViewFocalSet(v.index, f);
    }

    u8 n = 0;
    for (const zd_View& v : views_) n = u8(n + (v.camera != nullptr));
    if (1 < n && volume66_) {
        ai.MDF_ControlApplySet(volume66_, 1);
        ai.K3D_LodOffsetSet(2 < n ? 2 : 1);
        return;
    }

    if (volume66_) {
        ai.MDF_ControlApplySet(volume66_, 0);
        ai.K3D_LodOffsetSet(0);
    }
}

void ViewportManager::frameEnd() {
    // 0x102E0C10
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (u32 i = 0; i < 4; i++) {
        zd_View& v = views_[i];
        if (v.camera) {
            if (zd_OBJ* o = v.camera->viewObject()) ai.CAM_ViewMatrixSet(v.index, o);
        }

        CAM_BaseCamera* cam = v.camera;
        if (cam) cam->frameEnd();  // vt+0x50
        zd_OBJ* o = v.camera ? v.camera->viewObject() : nullptr;
        if (!o) continue;
        g_slib_ai->zd_ListenerObjectSet(i, o);         // vt+0x118
        if (i == 0) g_slib_ai->zd_EnvironmentListenerSet(o);  // vt+0x148
        if (!cam) continue;

        // The target's puppet (its vt+0xC; view 2: view 0's camera's target's)
        PlayableActor* target = cam->target();
        if (i == 2) target = views_[0].camera ? views_[0].camera->target() : nullptr;
        const HumanPuppet* p = target ? target->puppet() : nullptr;
        if (!p || (p->kind() != 2 && i != 2)) continue;

        // Its vt+0xF0: the first-person puppet's cached head frame's position (+0x708)
        const core::Mat4& h = p->headFrameCached();
        const core::Vec3 pos{h.m[12], h.m[13], h.m[14]};
        g_slib_ai->zd_ListenerPositionSet(i, &pos);  // vt+0x110
    }
}

u32 ViewportManager::cameraKinds(const CAM_BaseCamera* camera) const {
    // 0x102DF700
    u32 kinds = 0;
    for (const zd_View& v : views_) {
        if (!v.camera) continue;
        if (camera == v.camera && camera->context() == 0) {
            kinds |= 1;
        } else {
            const i32 c = v.camera->context();
            if (c == 4 || (c != 2 && c != 3)) kinds |= 2;
        }
    }

    return kinds;
}

namespace {
// 0x102E07D0/0x102E0890 assemble the source frame from CAM_ViewHorizonGet,
// CAM_ViewSightGet, CAM_ViewBankingGet and CAM_ViewPosGet, in that order.
core::Mat4 currentViewFrame() {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Vec3 horizon, sight, banking, position;
    ai.CAM_ViewHorizonGet(0, &horizon);
    ai.CAM_ViewSightGet(0, &sight);
    ai.CAM_ViewBankingGet(0, &banking);
    ai.CAM_ViewPosGet(0, &position);
    core::Mat4 frame;
    const core::Vec3 columns[] = {horizon, sight, banking, position};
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
        PlayerManager* pm = PlayerManager::instance();
        zd_Player* player = pm && views_[0].player >= 0 ? pm->player(u32(views_[0].player)) : nullptr;
        CAM_BaseCamera* returning = player ? player->cameras[0] : nullptr;

        if (returning) returning->blendStart(currentViewFrame(), blendDuration, -1, nullptr);
    }

    return true;
}

u32 ViewportManager::cameraViews(const CAM_BaseCamera* camera) const {
    // 0x102DF620
    u32 mask = 0;
    for (const zd_View& v : views_)
        if (v.camera == camera) mask |= 1u << (u32(v.index) & 0x1F);

    return mask;
}

void ViewportManager::cameraSet(zd_View& v, CAM_BaseCamera* camera) {
    // 0x102DFEE0: a new camera gives its focal when it's positive
    if (v.camera == camera) return;
    v.camera = camera;
    if (!camera) return;
    const f32 f = focalOf(v);
    if (0.0f < f) g_AIFunctionTable->CAM_ViewFocalSet(v.index, f);
}

void ViewportManager::playerSet(zd_View& v, i32 player) {
    // 0x102DFF90 (the players list's slot, when active, 0x102DBCF0)
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* p = pm && 0 <= v.player ? pm->player(u32(v.player)) : nullptr;
    if (v.player != player) {
        if (p && p->view == &v) p->view = nullptr;
        v.player = player;
    }

    p = pm && 0 <= v.player ? pm->player(u32(v.player)) : nullptr;
    if (!p) return;
    if (p->view && p->view->rank < v.rank) playerSet(*p->view, -1);
    if (!p->view) p->view = &v;
}

void ViewportManager::viewsRelease() {
    // 0x102DF990 (with the players list)
    if (!PlayerManager::instance()) return;
    for (zd_View& v : views_) {
        displayModeSet(v, 0);
        v.rank = -1;
        v.camera = nullptr;
        playerSet(v, -1);
    }
}

}  // namespace rabbids
