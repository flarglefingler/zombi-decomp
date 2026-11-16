#include "Rabbids/Gameplay/Traversal/obstacle_low.h"

#include <cmath>

#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

namespace {
constexpr u32 kJumpOver = 0x1000004, kClimbOver = 0x1000005, kClimbOverZde = 0x100001D;
}

ObstacleLow::ObstacleLow(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), m_JumpOverText(values, "m_JumpOverText"),
      m_ClimbOverText(values, "m_ClimbOverText") {
    Tuning t(values, kClassName);
    m_InteractionAngleFromSight = t.f("m_InteractionAngleFromSight");
    m_InteractionLength = t.f("m_InteractionLength");
    m_InteractionWidth = t.f("m_InteractionWidth");
    m_Range = t.f("m_Range");
    m_InteractionAnimation = t.u("m_InteractionAnimation");
    m_Interaction2Sides = t.b("m_Interaction2Sides");
    m_InteractionOnlyInZDE = t.b("m_InteractionOnlyInZDE");
}

void ObstacleLow::reset() {
    // 0x1016B2C0 (the ControlApplyOn / Off callbacks: as the crouch area's)
    InteractiveTemplate::reset();
    type_ = 4;
    player_ = nullptr;
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0xF);
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
    frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};
    cone_ = 60.0f;
    enabledSet(true);
}

f32 ObstacleLow::pointHeight() const {
    // 0x1016ACD0
    return frameT_.z - object->posGet().z;
}

void ObstacleLow::refresh(Player* player) {
    // 0x1016AD30
    player_ = player;
    InteractiveTemplate::refresh(player);
    frame();
}

void ObstacleLow::frame() {
    // 0x1016AD60
    Gear::Mat4 m;
    if (!player_ || !player_->actor) {
        object->matrixGetM44(&m);
        frameX_ = {m.at(0, 0), m.at(1, 0), m.at(2, 0)};
        frameY_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
        frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
        frameT_ = {m.at(0, 3), m.at(1, 3), m.at(2, 3)};

        return;
    }

    object->matrixGetM44(&m);
    const Gear::Vec3 T = object->posGet();
    Gear::Vec3 Y{m.at(0, 1), m.at(1, 1), 0.0f};
    const Gear::Vec3 Z{0, 0, 1};
    const f32 len = std::sqrt((Y.x * Y.x + Y.y * Y.y) + Y.z * Y.z);

    Y = Y * (1.0f / len);
    const Gear::Vec3 X{Y.y * Z.z - Y.z * Z.y, Y.z * Z.x - Y.x * Z.z, Y.x * Z.y - Y.y * Z.x};
    const f32 c = std::cos(m_InteractionAngleFromSight), s = std::sin(m_InteractionAngleFromSight);
    Gear::Vec3 Xp{X.x * c + Y.x * s, X.y * c + Y.y * s, X.z * c + Y.z * s};
    Gear::Vec3 Yp{Y.x * c - X.x * s, Y.y * c - X.y * s, Y.z * c - X.z * s};
    const Gear::Vec3 P = player_->actor->object->posGet();
    const Gear::Vec3 d{P.x - T.x, P.y - T.y, 0.0f};

    if (m_Interaction2Sides && (Yp.x * d.x + Yp.y * d.y) + Yp.z * d.z < 0.0f) {
        Xp = Xp * -1.0f;
        Yp = Yp * -1.0f;
    }

    f32 halfW = m_InteractionWidth - 0.6f;
    if (halfW < 0.0f) halfW = 0.0f;
    f32 lat = (Xp.x * d.x + Xp.y * d.y) + Xp.z * d.z;
    const f32 sign = lat >= 0.0f ? 1.0f : -1.0f;
    f32 a = std::fabs(lat);

    if (halfW - a < 0.0f) a = halfW;
    lat = a * sign;
    const f32 feetZ = player_->actor->object->posGet().z;

    // The eye: the head joint's world position the puppet cached at the end of its last after-apply
    // (PA vt+0x5C -> the puppet's +0x708)
    const HumanPuppet* puppet = player_->actor->puppet();
    const f32 eyeZ = puppet ? puppet->headFrameCached().at(2, 3) : feetZ;
    frameX_ = Xp;
    frameY_ = Yp;
    frameZ_ = Z;
    frameT_ = {(T.x + Xp.x * lat) + Yp.x * m_InteractionLength, (T.y + Xp.y * lat) + Yp.y * m_InteractionLength,
               (eyeZ - feetZ) * 0.8f + (Yp.z * m_InteractionLength + (T.z + Xp.z * lat))};
    cone_ = std::fabs(halfW) <= 1e-7f ? 160.0f : 60.0f;
}

bool ObstacleLow::canInteract(Player* player) {
    // 0x1016A9D0
    const bool r = InteractiveTemplate::canInteract(player);
    if (!r || !player) return r;
    if (!m_InteractionOnlyInZDE || !zoneF_) {
        const HumanPuppet* fp = player->actor->puppet();
        if (!fp) return r;
        const Gear::Vec3 Pp = fp->object->posGet(), To = object->posGet();
        if (m_InteractionAnimation == kClimbOver && Pp.z - To.z > 0.5f) return false;
        const Gear::Vec3 d = Pp - To;
        if (m_InteractionWidth + 0.1f < std::fabs((frameX_.y * d.y + frameX_.x * d.x) + frameX_.z * d.z)) return false;

        return r;
    }

    const Gear::Vec3 Pa = player->actor->object->posGet();
    if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &Pa) == 0) return false;
    return r;
}

void ObstacleLow::promptShow(bool show) {
    // 0x1016AB40: the text by the animation
    if (!user()) return;
    const StringStruct* s = m_InteractionAnimation == kJumpOver ? &m_JumpOverText
                            : m_InteractionAnimation == kClimbOver || m_InteractionAnimation == kClimbOverZde
                                ? &m_ClimbOverText
                                : nullptr;

    if (!s) return;
    const std::string text = s->text();
    if (text.empty()) return;
    promptToHud(*this, show, text);  // with its icon
}

}  // namespace Rabbids
