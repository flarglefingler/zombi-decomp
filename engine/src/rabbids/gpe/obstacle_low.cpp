#include "rabbids/gpe/obstacle_low.h"

#include <cmath>

#include "rabbids/managers/game_manager.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
constexpr u32 kJumpOver = 0x1000004, kClimbOver = 0x1000005, kClimbOverZde = 0x100001D;
}

ObstacleLow::ObstacleLow(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), jumpOverText_(values, "m_JumpOverText"),
      climbOverText_(values, "m_ClimbOverText") {
    Tuning t(values, kClassName);
    angleFromSight_ = t.f("m_InteractionAngleFromSight");
    length_ = t.f("m_InteractionLength");
    width_ = t.f("m_InteractionWidth");
    range_ = t.f("m_Range");
    animation_ = t.u("m_InteractionAnimation");
    twoSides_ = t.b("m_Interaction2Sides");
    onlyInZde_ = t.b("m_InteractionOnlyInZDE");
}

void ObstacleLow::zd_Reset() {
    // 0x1016B2C0 (the ControlApplyOn / Off callbacks: as the crouch area's)
    InteractiveTemplate::zd_Reset();
    type_ = 4;
    player_ = nullptr;
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0xF);
    core::Mat4 m;
    object->zd_MatrixGetM44(&m);
    frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
    frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    cone_ = 60.0f;
    enabledSet(true);
}

f32 ObstacleLow::pointHeight() const {
    // 0x1016ACD0
    return frameT_.z - object->zd_PosGet().z;
}

void ObstacleLow::refresh(zd_Player* player) {
    // 0x1016AD30
    player_ = player;
    InteractiveTemplate::refresh(player);
    frame();
}

void ObstacleLow::frame() {
    // 0x1016AD60
    core::Mat4 m;
    if (!player_ || !player_->actor) {
        object->zd_MatrixGetM44(&m);
        frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
        frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};

        return;
    }

    object->zd_MatrixGetM44(&m);
    const core::Vec3 T = object->zd_PosGet();
    core::Vec3 Y{m.at(0, 1), m.at(1, 1), 0.0f};
    const core::Vec3 Z{0, 0, 1};
    const f32 len = std::sqrt((Y.x * Y.x + Y.y * Y.y) + Y.z * Y.z);

    Y = Y * (1.0f / len);
    const core::Vec3 X{Y.y * Z.z - Y.z * Z.y, Y.z * Z.x - Y.x * Z.z, Y.x * Z.y - Y.y * Z.x};
    const f32 c = std::cos(angleFromSight_), s = std::sin(angleFromSight_);
    core::Vec3 Xp{X.x * c + Y.x * s, X.y * c + Y.y * s, X.z * c + Y.z * s};
    core::Vec3 Yp{Y.x * c - X.x * s, Y.y * c - X.y * s, Y.z * c - X.z * s};
    const core::Vec3 P = player_->actor->object->zd_PosGet();
    const core::Vec3 d{P.x - T.x, P.y - T.y, 0.0f};

    if (twoSides_ && (Yp.x * d.x + Yp.y * d.y) + Yp.z * d.z < 0.0f) {
        Xp = Xp * -1.0f;
        Yp = Yp * -1.0f;
    }

    f32 halfW = width_ - 0.6f;
    if (halfW < 0.0f) halfW = 0.0f;
    f32 lat = (Xp.x * d.x + Xp.y * d.y) + Xp.z * d.z;
    const f32 sign = lat >= 0.0f ? 1.0f : -1.0f;
    f32 a = std::fabs(lat);

    if (halfW - a < 0.0f) a = halfW;
    lat = a * sign;
    const f32 feetZ = player_->actor->object->zd_PosGet().z;

    // The eye: the head joint's world position the puppet cached at the end of its last after-apply
    // (PA vt+0x5C -> the puppet's +0x708)
    const HumanPuppet* puppet = player_->actor->puppet();
    const f32 eyeZ = puppet ? puppet->headFrameCached().at(2, 3) : feetZ;
    frameX_ = Xp;
    frameY_ = Yp;
    frameZ_ = Z;
    frameT_ = {(T.x + Xp.x * lat) + Yp.x * length_, (T.y + Xp.y * lat) + Yp.y * length_,
               (eyeZ - feetZ) * 0.8f + (Yp.z * length_ + (T.z + Xp.z * lat))};
    cone_ = std::fabs(halfW) <= 1e-7f ? 160.0f : 60.0f;
}

bool ObstacleLow::canInteract(zd_Player* player) {
    // 0x1016A9D0
    const bool r = InteractiveTemplate::canInteract(player);
    if (!r || !player) return r;
    if (!onlyInZde_ || !zoneF_) {
        const HumanPuppet* fp = player->actor->puppet();
        if (!fp) return r;
        const core::Vec3 Pp = fp->object->zd_PosGet(), To = object->zd_PosGet();
        if (animation_ == kClimbOver && Pp.z - To.z > 0.5f) return false;
        const core::Vec3 d = Pp - To;
        if (width_ + 0.1f < std::fabs((frameX_.y * d.y + frameX_.x * d.x) + frameX_.z * d.z)) return false;

        return r;
    }

    const core::Vec3 Pa = player->actor->object->zd_PosGet();
    if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &Pa) == 0) return false;
    return r;
}

void ObstacleLow::promptShow(bool show) {
    // 0x1016AB40: the text by the animation
    if (!user()) return;
    const StringStruct* s = animation_ == kJumpOver                                   ? &jumpOverText_
                            : animation_ == kClimbOver || animation_ == kClimbOverZde ? &climbOverText_
                                                                                      : nullptr;

    if (!s) return;
    const std::string text = s->text();
    if (text.empty()) return;
    zd_PromptToHud(*this, show, text);  // with its icon
}

}  // namespace rabbids
