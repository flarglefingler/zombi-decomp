#include "Rabbids/Gameplay/Traversal/slide_area.h"

#include <cmath>

#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

namespace {
// X and Y turned by π about Z, with cos and sin of π as doubles (0x1032B2C0) taken to float
void turnHalf(Gear::Vec3& X, Gear::Vec3& Y) {
    const f32 c = f32(std::cos(3.1415927410125732)), s = f32(std::sin(3.1415927410125732));
    const Gear::Vec3 x = X, y = Y;
    Y = {y.x * c - x.x * s, y.y * c - x.y * s, y.z * c - x.z * s};
    X = {y.x * s + x.x * c, y.y * s + x.y * c, y.z * s + x.z * c};
}
}  // namespace

SlideArea::SlideArea(const reflx::View& values) : InteractiveTemplate(values, kClassName), m_Text(values, "m_Text") {
    Tuning t(values, kClassName);
    allowedAngle_ = t.f("m_AllowedAngle");
    m_AllowedVerticalAngle = t.f("m_AllowedVerticalAngle");
    m_Range = t.f("m_Range");
    angle_ = t.f("m_Angle");
    m_InteractionWidth = t.f("m_InteractionWidth");
    m_InteractionOnlyInZDE = t.b("m_InteractionOnlyInZDE");
}

void SlideArea::reset() {
    // 0x1017BF10 (the ControlApplyOn / Off callbacks: as the crouch area's, crouch_area.cpp)
    InteractiveTemplate::reset();
    type_ = 3;
    enabledSet(true);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C into +0x100: rows X, Y, Z, T
    frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
    frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    turnHalf(frameX_, frameY_);
    frameT_ = {frameT_.x + frameZ_.x * 0.6f, frameT_.y + frameZ_.y * 0.6f, frameT_.z + frameZ_.z * 0.6f};
    allowedAngleInit_ = allowedAngle_;
    angleInit_ = angle_;
    player_ = nullptr;
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0xF);
}

void SlideArea::refresh(Player* player) {
    // 0x1017B880
    player_ = player;
    InteractiveTemplate::refresh(player);
    frame();
}

void SlideArea::frame() {
    // 0x1017B8B0
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    if (!player_ || !player_->actor) {
        // As the reset's
        frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
        frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
        turnHalf(frameX_, frameY_);
        frameT_ = {frameT_.x + frameZ_.x * 0.6f, frameT_.y + frameZ_.y * 0.6f, frameT_.z + frameZ_.z * 0.6f};

        return;
    }

    // T the object's position, Y its horizontal sight, Z up (DAT_1035C0E8), X = Y × Z
    const Gear::Vec3 T = object->posGet();
    Gear::Vec3 Y{m.at(0, 1), m.at(1, 1), 0.0f};
    const Gear::Vec3 Z{0, 0, 1};
    const f32 n = 1.0f / std::sqrt(Y.x * Y.x + Y.y * Y.y + Y.z * Y.z);

    Y = {n * Y.x, n * Y.y, n * Y.z};
    Gear::Vec3 X{Z.z * Y.y - Z.y * Y.z, Z.x * Y.z - Z.z * Y.x, Z.y * Y.x - Z.x * Y.y};

    // Turned toward the player's side
    const Gear::Vec3 P = player_->actor->object->posGet();
    const f32 dx = P.x - T.x, dy = P.y - T.y;
    if (Y.y * dy + dx * Y.x + Y.z * 0.0f < 0.0f) turnHalf(X, Y);

    // Within 1 m, facing it widens the cone and the allowed angle: f = π/2 − the angle between Y
    // and the player's back (MTH_VecAngle about Z), (1 − d²)·100·f and (1 − d²)·30·f degrees more
    const f32 d2 = dy * dy + dx * dx;
    if (1.0f <= d2) {
        angle_ = angleInit_;
        allowedAngle_ = allowedAngleInit_;
    } else {
        Gear::Mat4 am;
        player_->actor->object->matrixGetM44(&am);  // FUN_1019A180: the actor object's sight
        const Gear::Vec3 back{-am.at(0, 1), -am.at(1, 1), -am.at(2, 1)};
        const f32 k = 1.0f - d2;
        f32 f = 1.5707964f - std::fabs(vecAngle(Y, back, Z));  // 0x10300540

        if (f < 0.0f) f = 0.0f;
        f32 a = k * 100.0f * f + angleInit_;
        if (180.0f - a < 0.0f) a = 180.0f;
        angle_ = a;
        allowedAngle_ = k * 30.0f * f + allowedAngleInit_;
    }

    // Across the width: the player's offset along X, within ±max(W − 0.6, 0)
    f32 halfW = m_InteractionWidth - 0.6f;
    if (halfW < 0.0f) halfW = 0.0f;
    f32 lat = X.x * dx + X.y * dy + X.z * 0.0f;
    const f32 sign = lat < 0.0f ? -1.0f : 1.0f;
    lat = std::fabs(lat);
    if (halfW - lat < 0.0f) lat = halfW;
    lat = lat * sign;

    // The point: 0.25 m out along Y, at the offset, raised by 0.6 × (the eye − the feet) (the eye
    // the head joint the puppet cached, PA vt+0x5C)
    const f32 feetZ = P.z;
    const HumanPuppet* puppet = player_->actor->puppet();
    const f32 eyeZ = puppet ? puppet->headFrameCached().at(2, 3) : feetZ;
    const f32 z0 = X.z * lat + T.z;

    frameX_ = X;
    frameY_ = Y;
    frameZ_ = Z;
    frameT_ = {Y.x * 0.25f + X.x * lat + T.x, Y.y * 0.25f + X.y * lat + T.y, (eyeZ - feetZ) * 0.6f + Y.z * 0.25f + z0};
}

bool SlideArea::canInteract(Player* player) {
    // 0x1017B590
    const bool r = InteractiveTemplate::canInteract(player);
    if (!r || !player) return r;
    if (!m_InteractionOnlyInZDE || !zoneF_) {
        const HumanPuppet* fp = player->actor->puppet();  // +0xBC, vt+0x94(0)
        if (!fp) return r;
        const Gear::Vec3 O = object->posGet(), Pp = fp->object->posGet();
        if (m_InteractionWidth + 0.1f <
            std::fabs((Pp.y - O.y) * frameX_.y + (Pp.x - O.x) * frameX_.x + (Pp.z - O.z) * frameX_.z))
            return false;

        return r;
    }

    const Gear::Vec3 Pa = player->actor->object->posGet();  // FUN_1019A150
    if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &Pa) == 0) return false;
    return r;
}

void SlideArea::promptShow(bool show) {
    // 0x1017B6E0: its text to the HUD with its icon
    if (!user()) return;
    const std::string text = m_Text.text();
    if (text.empty()) return;
    promptToHud(*this, show, text);
}

}  // namespace Rabbids
