#include "Rabbids/Gameplay/Traversal/MovementAreas.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Math/Vector.h"

// MovementAreas (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ladder.cpp                         (no class of its own)
//   crouch_area.cpp                      (no class of its own)
//   slide_area.cpp                        (no class of its own)
//   obstacle_low.cpp                    (no class of its own)

namespace Rabbids {

Ladder::Ladder(const reflx::View& values) : m_TrigLadderUnfold(values.structField("m_TrigLadderUnfold")) {
    // 0x10174AB0: the callbacks (0x1015D4B0) from their structs
    Tuning t(values, kClassName);
    down_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderDownCallback"));
    up_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderUpCallback"));
    m_UnfoldLadderOnShoot = t.b("m_UnfoldLadderOnShoot");
    m_LadderBarDistance = t.f("m_LadderBarDistance");
    m_LadderBarOffset = t.f("m_LadderBarOffset");
    m_LadderBarCount = t.i("m_LadderBarCount");
    m_LadderType = t.i("m_LadderType");
    for (size_t i = 0; i < 2; i++) m_LadderParts[i] = values.keyElement("m_LadderParts", i).value_or(0);
}

void Ladder::reset() {
    // 0x10175410
    m_TrigLadderUnfold.bind(modifier);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C
    bottom_ = m;
    top_ = m;

    // By type (the jump table 0x10175778): the top's height, the bottom callback enabled, unfolded
    f32 h = 0.0f;
    bool bottomOn = true, unfolded = true;
    switch (m_LadderType) {
        case 0:
            h = 5.0f;
            break;
        case 1:
            h = 7.0f;
            break;
        case 2:
            h = 9.0f;
            break;
        case 3:
            h = 5.0f;
            bottomOn = false;
            unfolded = false;
            break;
        case 4:
            h = 3.0f;
            break;
        case 5:
            h = 4.0f;
            break;
        default:
            break;
    }

    // The top frame: raised h along Z
    top_.at(0, 3) = top_.at(0, 3) + top_.at(0, 2) * h;
    top_.at(1, 3) = top_.at(1, 3) + top_.at(1, 2) * h;
    top_.at(2, 3) = top_.at(2, 3) + top_.at(2, 2) * h;

    // The bottom frame: turned by π about Z (cos and sin of π as doubles, to float), raised 1 m
    const f32 c = f32(std::cos(3.1415927410125732)), s = f32(std::sin(3.1415927410125732));
    for (int r = 0; r < 3; r++) {
        const f32 x = bottom_.at(r, 0), y = bottom_.at(r, 1);
        bottom_.at(r, 0) = x * c + y * s;
        bottom_.at(r, 1) = y * c - x * s;
    }

    for (int r = 0; r < 3; r++) bottom_.at(r, 3) = bottom_.at(r, 3) + bottom_.at(r, 2);

    // The top callback first: the ladder's object, its reset, its point the top frame's T, its
    // direction the top's Y, 1 m high, "unfolded" by type, its activation the unfold, enabled
    up_->objectSet(object, modifier);  // 0x1015E270
    up_->reset();
    up_->baseSet({top_.at(0, 3), top_.at(1, 3), top_.at(2, 3)}, {top_.at(0, 1), top_.at(1, 1), top_.at(2, 1)});
    up_->pointHeightSet(1.0f);
    up_->reachPositionSet(unfolded);
    up_->activationSet([this] { unfold(); });  // 0x10175160
    up_->enable(true);

    // Then the bottom's: its point the bottom frame's T, its direction the bottom's Y (the ladder's
    // −Y), enabled by type, its activation nothing (0x10254C80)
    down_->objectSet(object, modifier);
    down_->reset();
    down_->baseSet({bottom_.at(0, 3), bottom_.at(1, 3), bottom_.at(2, 3)},
                   {bottom_.at(0, 1), bottom_.at(1, 1), bottom_.at(2, 1)});
    down_->pointHeightSet(1.0f);
    down_->enable(bottomOn);
    down_->activationSet({});
    unfolding_ = false;
    sounds_.init(object);  // 0x10175410 -> 0x10039B30
}

void Ladder::init() {
    // 0x10175250 -> 0x101BE130: type 3 alone restores its `unfold` record. The top
    // interaction is already completed and the bottom becomes usable before play resumes.
    if (m_LadderType != 3 || !object) return;
    const Universe* universe = Universe::instance();
    const bool saved = universe && universe->saves().ladderUnfolded(object->saveKeyGet());
    if (saved) {
        m_UnfoldLadderOnShoot = false;
        up_->reachPositionSet(true);
        down_->enable(true);
        if (m_TrigLadderUnfold.hasMethod()) m_TrigLadderUnfold.run();
    }

    for (size_t i = 0; i < 2; ++i) {
        OBJ* part = m_LadderParts[i] ? g_ai_EngineInterface->levelObjectGet(m_LadderParts[i]) : nullptr;
        if (!part) continue;

        // 0x10161350: both callbacks exclude the two sliding parts from their sight test.
        up_->exclusionAdd(part);
        down_->exclusionAdd(part);
        if (i == 1 && m_UnfoldLadderOnShoot) {
            if (auto* destructible = instanceOf<GPE_Destructible>(part)) {
                // 0x10175250 installs 0x101750C0 -> 0x101751A0 on +0x1B8/+0x1C0.
                destructible->destructionCallbackSet([this] { unfold(); });
            }
        }

        if (saved) {
            const Gear::Vec3 base = object->posGet();
            part->posSet(&base);
        }
    }
}

void Ladder::update(f32 dt) {
    // AIBasic's vt+0x1C (0x10251910) -> vt+0x48 (0x10174E60).
    up_->callbackUpdate(dt);
    down_->callbackUpdate(dt);
    if (!unfolding_) return;
    i32 arrived = 0;
    for (u32 key : m_LadderParts) {
        OBJ* part = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
        if (!part) continue;
        const Gear::Vec3 from = part->posGet();
        const Gear::Vec3 to = object->posGet();
        const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

        // 0x10174E60: a part at or below the owner has arrived; otherwise move it toward
        // the owner by at most 9 m/s. The arrival is counted on the following update.
        if (delta.z >= 0.0f ||
            (std::fabs(delta.x) <= 1e-7f && std::fabs(delta.y) <= 1e-7f && std::fabs(delta.z) <= 1e-7f)) {
            arrived++;
            continue;
        }

        const f32 distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        const f32 step = std::min(distance, dt * 9.0f);
        if (distance > 0.0f) {
            const f32 t = step / distance;
            const Gear::Vec3 pos{from.x + delta.x * t, from.y + delta.y * t, from.z + delta.z * t};
            part->posSet(&pos);
        }
    }

    if (arrived == 2) {
        down_->enable(true);
        if (m_TrigLadderUnfold.hasMethod()) m_TrigLadderUnfold.run();
        unfolding_ = false;
    }
}

void Ladder::unfold() {
    // 0x101751A0: +0x680, the top's m_Reach_Position, item 0 of the ladder's sound
    // kit at the second part, then 0x101BFBB0's save record.
    unfolding_ = true;
    up_->reachPositionSet(true);
    SoundInstanceList list;
    OBJ* owner = m_LadderParts[1] ? g_ai_EngineInterface->levelObjectGet(m_LadderParts[1]) : nullptr;
    sounds_.play(list, 0, owner, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    if (Universe* universe = Universe::instance(); universe && object)
        universe->saves().ladderWrite(object->saveKeyGet(), true);
}

CrouchArea::CrouchArea(const reflx::View& values) : InteractiveTemplate(values, kClassName), m_Text(values, "m_Text") {
    Tuning t(values, kClassName);
    m_AllowedAngle = t.f("m_AllowedAngle");
    m_AllowedVerticalAngle = t.f("m_AllowedVerticalAngle");
    m_Range = t.f("m_Range");
    m_Angle = t.f("m_Angle");
    m_InteractionOnlyInZDE = t.b("m_InteractionOnlyInZDE");
    m_NoZombieGrab = t.b("m_NoZombieGrab");
}

void CrouchArea::reset() {
    // 0x10179BB0
    InteractiveTemplate::reset();

    // (Callback_ControlApplyOn / Off hooked on the object's apply events 0x14FFFF / 0x15FFFF, which
    // enable and disable the area: no such events here, the area stays enabled)
    type_ = 2;
    enabledSet(true);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // rows X +0xFC, Y +0x10C, Z +0x11C, T +0x12C
    const Gear::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)}, Y{m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    frameZ_ = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    const Gear::Vec3 T{m.at(0, 3), m.at(1, 3), m.at(2, 3)};

    // X and Y turned by π about Z: cos and sin of π as a double (0x1032B2C0), to float
    const f32 c = f32(std::cos(3.1415927410125732)), s = f32(std::sin(3.1415927410125732));
    frameX_ = {Y.x * s + X.x * c, Y.y * s + X.y * c, Y.z * s + X.z * c};
    frameY_ = {Y.x * c - X.x * s, Y.y * c - X.y * s, Y.z * c - X.z * s};

    // The anchor: (T + Z·0.9) + Y'·0.03 = T + 0.9·Z − 0.03·Y
    anchor_ = {T.x + frameZ_.x * 0.9f + frameY_.x * 0.03f, T.y + frameZ_.y * 0.9f + frameY_.y * 0.03f,
               T.z + frameZ_.z * 0.9f + frameY_.z * 0.03f};
    zone0_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0);
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, 0x13, 0xF);
}

void CrouchArea::promptShow(bool show) {
    // 0x101799D0: its text (0x10010D10, none: nothing) to the HUD with its icon
    if (!user()) return;
    const std::string text = m_Text.text();
    if (text.empty()) return;
    promptToHud(*this, show, text);
}

bool CrouchArea::canInteract(Player* player) {
    // 0x10179910
    if (!InteractiveTemplate::canInteract(player) || !player) return false;
    if (player->actor->inCrouchArea()) return false;  // vt+0x134
    if (m_InteractionOnlyInZDE && zoneF_) {
        const Gear::Vec3 p = player->actor->object->posGet();  // FUN_1019A150
        if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &p) == 0) return false;
    }

    return true;
}

void CrouchArea::use(Player* player) {
    // 0x10179B50
    InteractiveTemplate::use(player);
    player->actor->crouchAreaSet(this);  // 0x100DD6C0: PA +0xC90 = +0xC98 = the area
}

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
    // 0x1017BF10 (the ControlApplyOn / Off callbacks: as the crouch area's, MovementAreas.cpp)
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
