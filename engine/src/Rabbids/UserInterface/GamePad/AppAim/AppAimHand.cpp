#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"

#include <cmath>

#include "Abi/AiFunctionTable.h"
#include "Abi/Input.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

// APPAim's scanner in the player's own hand (ZD_VR builds, docs/after-finishing/vr.md). Ours, not the game's: the pad is held
// by its right edge, a camera on its back looks where the hand points, and the scan is made from there. View 0 stays the
// player's, as does the body. Without a tracked hand the scanner is the game's.
namespace Rabbids {

#ifdef ZD_VR

namespace {

// GPE_DRC.obj's own axes: Z out of its back, Y up, X to the left of who looks at its screen. Metres; it is held larger than
// it is, for its print to be read in a headset
constexpr f32 kPadScale = 1.35f;
constexpr f32 kPalmOut = 0.1085f * kPadScale;  // the palms from its middle, as the game's third-person body holds it
constexpr f32 kPalmDown = 0.0225f * kPadScale;
constexpr f32 kScreenWidth = 0.1622f * kPadScale;  // between its bezels
constexpr f32 kScreenHeight = 0.1009f * kPadScale;
constexpr f32 kScreenUp = 0.0105f * kPadScale;
constexpr f32 kScreenOut = 0.0183f * kPadScale;  // to the eye's side: a millimetre over the glass
constexpr f32 kLensAhead = 0.03f;
constexpr f32 kDegreesToRadians = 3.14159265f / 180.0f;
constexpr int kDefaultFovDegrees = 60;

void rowSet(Gear::Mat4& matrix, int row, Gear::Vec3 value) {
    matrix.m[row * 4] = value.x;
    matrix.m[row * 4 + 1] = value.y;
    matrix.m[row * 4 + 2] = value.z;
}

Gear::Vec3 rowOf(const Gear::Mat4& matrix, int row) {
    return {matrix.m[row * 4], matrix.m[row * 4 + 1], matrix.m[row * 4 + 2]};
}

}  // namespace

bool APPAim::inHand() const {
    return currentType_ == kModeScanner && player_ && player_->actor && player_->actor->scannerInHand();
}

bool APPAim::shown() const { return inHand() && scannerShown_; }

bool APPAim::held() const {
    // `scannerShown_` stays set after the first time: the behaviour shows the model once the weapon is down
    const OBJ* model = shown() ? scannerObject() : nullptr;
    return model && model->controlRenderGet();
}

f32 APPAim::handFocal() const {
    // ViewportManager::focalOf's for view 0
    const PlayerManager* playerManager = PlayerManager::instance();
    const int fov = playerManager ? playerManager->options.fov : kDefaultFovDegrees;
    return m_ScannerFocal * (camera_ ? camera_->focaleCurrent : 1.0f) * f32(fov) * kDegreesToRadians;
}

f32 APPAim::handSpan() { return 2 * kPalmOut; }

void APPAim::hold(const Gear::Mat4& aim, Gear::Vec3 grip) {
    OBJ* model = scannerObject();
    if (!model || !object) return;
    const Gear::Vec3 right = rowOf(aim, 0), ahead = rowOf(aim, 1), up = rowOf(aim, 2);
    const Gear::Vec3 middle = grip - right * kPalmOut + up * kPalmDown;

    Gear::Mat4 pad = aim;
    rowSet(pad, 0, right * -kPadScale);
    rowSet(pad, 1, up * kPadScale);
    rowSet(pad, 2, ahead * kPadScale);
    rowSet(pad, 3, middle);
    model->matrixSetM44(&pad);

    view_ = aim;
    rowSet(view_, 3, middle + up * kScreenUp + ahead * kLensAhead);
    object->matrixSetM44(&view_);
    blueLightPlace();

    io::HandScanner shown;
    shown.screen = aim;
    rowSet(shown.screen, 3, middle + up * kScreenUp - ahead * kScreenOut);
    shown.width = kScreenWidth;
    shown.height = kScreenHeight;
    shown.view = view_;
    shown.fovY = handFocal();
    g_io_Interface->handScannerSet(shown);
}

Gear::Vec3 APPAim::scanEye() const {
    if (inHand()) return rowOf(view_, 3);
    Gear::Vec3 eye;
    g_AIFunctionTable->CAM_ViewPosGet(0, &eye);
    return eye;
}

Gear::Vec3 APPAim::scanPoint(const Gear::Vec3& position) const {
    Gear::Vec3 point;
    if (!inHand()) {
        g_AIFunctionTable->CAM_View3Dto2D(0, &position, &point);
        return point;
    }

    const Gear::Vec3 from = position - rowOf(view_, 3);
    const f32 depth = Gear::dot(from, rowOf(view_, 1));
    if (depth <= 0) return {-1, -1, depth};
    const f32 scale = 0.5f / (depth * std::tan(handFocal() * 0.5f));
    return {0.5f + Gear::dot(from, rowOf(view_, 0)) * scale * kScreenHeight / kScreenWidth,
            0.5f - Gear::dot(from, rowOf(view_, 2)) * scale, depth};
}

#else

bool APPAim::inHand() const { return false; }

Gear::Vec3 APPAim::scanEye() const {
    Gear::Vec3 eye;
    g_AIFunctionTable->CAM_ViewPosGet(0, &eye);
    return eye;
}

Gear::Vec3 APPAim::scanPoint(const Gear::Vec3& position) const {
    Gear::Vec3 point;
    g_AIFunctionTable->CAM_View3Dto2D(0, &position, &point);
    return point;
}

#endif

}  // namespace Rabbids
