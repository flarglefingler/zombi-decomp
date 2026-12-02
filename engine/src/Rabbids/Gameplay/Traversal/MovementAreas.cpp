#include "Rabbids/Gameplay/Traversal/MovementAreas.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Gameplay/Hazards/Destructible.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Math/Vector.h"

// The four places the player moves through with E, in this order: rabbids::Ladder (constructor 0x10174AB0, its
// two callbacks and the unfold of a type 3 ladder), rabbids::CrouchArea (0x10179750, where the player crouches),
// rabbids::SlideArea (0x1017B4A0, where the player slides under) and rabbids::ObstacleLow (0x1016A7F0, a low
// obstacle vaulted or climbed). Each class's reset builds its frame from its object; the slide area and the
// obstacle follow the player (frame()).
// Was: ladder.cpp (Ladder), crouch_area.cpp (CrouchArea), slide_area.cpp (SlideArea), obstacle_low.cpp (ObstacleLow).
// Docs: docs/player.md (Vault and ladders, Crouch, Slide under).

namespace Rabbids {

namespace {

// float(π) read back as a double (0x1032B2C0): cos and sin of it, taken to float, turn a frame by π about Z
constexpr double kPiAsFloat = 3.1415927410125732;
constexpr f32 kHalfPi = 1.5707964f;  // π/2 as a float (the slide area's facing, 0x1017B8B0)

// The zone modifier's component class (ZDE) and the zone ID that limits the interaction (m_InteractionOnlyInZDE)
constexpr i32 kZoneModifierClass = 0x13;
constexpr i32 kInteractionZoneId = 0xF;

// Ladder (0x10175410, 0x10174E60, 0x101751A0)
constexpr size_t kSecondPart = 1;  // m_LadderParts[1]: the part that unfolds on shoot and plays the sound
constexpr i32 kLadderPartCount = 2;
constexpr u8 kCoopTagUnfold =
    1;  // ours (co-op): the pull-down ladder's top, which a guest's use forwards (CoopLink::useReceive)
constexpr f32 kUnfoldSpeed = 9.0f;                   // m/s a sliding part moves toward the ladder
constexpr i64 kUnfoldSoundFlags = i64(0xFFFFFFFFu);  // [I] untraced: the flags word of the unfold sound

// Crouch area: the anchor sits 3 cm behind its point, against Y' (0x10179BB0)
constexpr f32 kCrouchAnchorSetback = 0.03f;

// Slide area (0x1017B8B0)
constexpr f32 kSlideApproachOut = 0.25f;            // the point is 0.25 m out from the object along Y
constexpr f32 kSlideEyeFraction = 0.6f;             // the point is raised by this part of (eye - feet)
constexpr f32 kSlideNearDistanceSquared = 1.0f;     // within 1 m the cone and the allowed angle widen
constexpr f32 kSlideConeWidenPerFacing = 100.0f;    // degrees (1 - d^2) * 100 * facing
constexpr f32 kSlideAllowedWidenPerFacing = 30.0f;  // degrees (1 - d^2) * 30 * facing
constexpr f32 kMaxCone = 180.0f;                    // the cone is capped at the half circle

// Shared by the slide area and the obstacle: the player's offset across the width stays within W - 0.6 either
// side (never below 0), and the use passes within W + 0.1 of the object across its frame
constexpr f32 kWidthEdgeMargin = 0.6f;
constexpr f32 kWidthUseSlack = 0.1f;

// Low obstacle (0x1016AD60, 0x1016A9D0)
constexpr f32 kVaultEyeFraction = 0.8f;  // the point is raised by this part of (eye - feet)
constexpr f32 kClimbOverMaxRise = 0.5f;  // a ClimbOver is refused with the player more than 0.5 m above the object

}  // namespace

Ladder::Ladder(const reflx::View& values) : m_TrigLadderUnfold(values.structField("m_TrigLadderUnfold")) {
    // 0x10174AB0: the callbacks (0x1015D4B0) from their structs
    Tuning tuning(values, kClassName);
    down_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderDownCallback"));
    up_ = std::make_unique<InteractiveCallback>(values.structField("m_LadderUpCallback"));
    m_UnfoldLadderOnShoot = tuning.readBool("m_UnfoldLadderOnShoot");
    m_LadderBarDistance = tuning.readFloat("m_LadderBarDistance");
    m_LadderBarOffset = tuning.readFloat("m_LadderBarOffset");
    m_LadderBarCount = tuning.readInt("m_LadderBarCount");
    m_LadderType = tuning.readInt("m_LadderType");
    for (size_t i = 0; i < 2; i++) m_LadderParts[i] = values.keyElement("m_LadderParts", i).value_or(0);
}

void Ladder::reset() {
    // 0x10175410
    m_TrigLadderUnfold.bind(modifier);
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);  // vt+0x3C
    bottom_ = matrix;
    top_ = matrix;

    // By type (the jump table 0x10175778): the top's height, the bottom callback enabled, unfolded
    f32 topHeight = 0.0f;
    bool bottomOn = true;
    bool unfolded = true;

    switch (m_LadderType) {
        case 0:
            topHeight = 5.0f;  // type 0: the top is 5 m up
            break;
        case 1:
            topHeight = 7.0f;  // type 1: 7 m
            break;
        case 2:
            topHeight = 9.0f;  // type 2: 9 m
            break;
        case 3:
            topHeight = 5.0f;  // type 3: 5 m, the bottom callback disabled and folded until it unfolds
            bottomOn = false;
            unfolded = false;
            break;
        case 4:
            topHeight = 3.0f;  // type 4: 3 m
            break;
        case 5:
            topHeight = 4.0f;  // type 5: 4 m
            break;
        default:
            break;
    }

    // The top frame: raised topHeight along Z
    top_.at(0, 3) = top_.at(0, 3) + top_.at(0, 2) * topHeight;
    top_.at(1, 3) = top_.at(1, 3) + top_.at(1, 2) * topHeight;
    top_.at(2, 3) = top_.at(2, 3) + top_.at(2, 2) * topHeight;

    // The bottom frame: turned by π about Z (cos and sin of π as doubles, to float), raised 1 m
    const f32 cosPi = f32(std::cos(kPiAsFloat));
    const f32 sinPi = f32(std::sin(kPiAsFloat));
    for (int row = 0; row < 3; row++) {
        const f32 x = bottom_.at(row, 0);
        const f32 y = bottom_.at(row, 1);
        bottom_.at(row, 0) = x * cosPi + y * sinPi;
        bottom_.at(row, 1) = y * cosPi - x * sinPi;
    }

    for (int row = 0; row < 3; row++) bottom_.at(row, 3) = bottom_.at(row, 3) + bottom_.at(row, 2);

    // The top callback first: the ladder's object, its reset, its point the top frame's T, its
    // direction the top's Y, 1 m high, "unfolded" by type, its activation the unfold, enabled
    up_->objectSet(object, modifier);  // 0x1015E270
    up_->reset();
    up_->baseSet({top_.at(0, 3), top_.at(1, 3), top_.at(2, 3)},    // the point: the top frame's T
                 {top_.at(0, 1), top_.at(1, 1), top_.at(2, 1)});  // the direction: the top frame's Y
    up_->pointHeightSet(1.0f);
    up_->reachPositionSet(unfolded);
    up_->activationSet([this] { unfold(); });  // 0x10175160
    up_->enable(true);
    if (m_LadderType == 3)
        up_->coopTagSet(kCoopTagUnfold);  // ours: a guest's pull of the top goes to the host (CoopLink)

    // Then the bottom's: its point the bottom frame's T, its direction the bottom's Y (the ladder's
    // −Y), enabled by type, its activation nothing (0x10254C80)
    down_->objectSet(object, modifier);
    down_->reset();
    down_->baseSet({bottom_.at(0, 3), bottom_.at(1, 3), bottom_.at(2, 3)},    // the point: the bottom frame's T
                   {bottom_.at(0, 1), bottom_.at(1, 1), bottom_.at(2, 1)});  // the direction: the bottom frame's Y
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
        if (i == kSecondPart && m_UnfoldLadderOnShoot) {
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
        const f32 step = std::min(distance, dt * kUnfoldSpeed);
        if (distance > 0.0f) {
            const f32 t = step / distance;
            const Gear::Vec3 pos{from.x + delta.x * t, from.y + delta.y * t, from.z + delta.z * t};
            part->posSet(&pos);
        }
    }

    if (arrived == kLadderPartCount) {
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
    OBJ* owner =
        m_LadderParts[kSecondPart] ? g_ai_EngineInterface->levelObjectGet(m_LadderParts[kSecondPart]) : nullptr;

    sounds_.play(list, 0, owner, 0, false, kUnfoldSoundFlags, -1, -1, 0);
    if (Universe* universe = Universe::instance(); universe && object)
        universe->saves().ladderWrite(object->saveKeyGet(), true);
    CoopLink::ladderUnfolded(*this);  // ours (co-op)
}

CrouchArea::CrouchArea(const reflx::View& values) : InteractiveTemplate(values, kClassName), m_Text(values, "m_Text") {
    Tuning tuning(values, kClassName);
    m_AllowedAngle = tuning.readFloat("m_AllowedAngle");
    m_AllowedVerticalAngle = tuning.readFloat("m_AllowedVerticalAngle");
    m_Range = tuning.readFloat("m_Range");
    m_Angle = tuning.readFloat("m_Angle");
    m_InteractionOnlyInZDE = tuning.readBool("m_InteractionOnlyInZDE");
    m_NoZombieGrab = tuning.readBool("m_NoZombieGrab");
}

void CrouchArea::reset() {
    // 0x10179BB0
    InteractiveTemplate::reset();

    // (Callback_ControlApplyOn / Off hooked on the object's apply events 0x14FFFF / 0x15FFFF, which
    // enable and disable the area: no such events here, the area stays enabled)
    type_ = kType;
    enabledSet(true);
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);  // rows X +0xFC, Y +0x10C, Z +0x11C, T +0x12C
    const Gear::Vec3 axisX{matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
    const Gear::Vec3 axisY{matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
    frameZ_ = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
    const Gear::Vec3 translation{matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};

    // X and Y turned by π about Z: cos and sin of π as a double (0x1032B2C0), to float
    const f32 cosPi = f32(std::cos(kPiAsFloat));
    const f32 sinPi = f32(std::sin(kPiAsFloat));
    frameX_ = {axisY.x * sinPi + axisX.x * cosPi, axisY.y * sinPi + axisX.y * cosPi, axisY.z * sinPi + axisX.z * cosPi};
    frameY_ = {axisY.x * cosPi - axisX.x * sinPi, axisY.y * cosPi - axisX.y * sinPi, axisY.z * cosPi - axisX.z * sinPi};

    // The anchor: (T + Z·0.9) + Y'·0.03 = T + 0.9·Z − 0.03·Y
    anchor_ = {translation.x + frameZ_.x * kPointHeight + frameY_.x * kCrouchAnchorSetback,
               translation.y + frameZ_.y * kPointHeight + frameY_.y * kCrouchAnchorSetback,
               translation.z + frameZ_.z * kPointHeight + frameY_.z * kCrouchAnchorSetback};
    zone0_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kZoneModifierClass, 0);
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kZoneModifierClass, kInteractionZoneId);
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
        const Gear::Vec3 actorPosition = player->actor->object->posGet();  // FUN_1019A150
        if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &actorPosition) == 0) return false;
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
void turnHalf(Gear::Vec3& axisX, Gear::Vec3& axisY) {
    const f32 cosPi = f32(std::cos(kPiAsFloat));
    const f32 sinPi = f32(std::sin(kPiAsFloat));
    const Gear::Vec3 oldX = axisX;
    const Gear::Vec3 oldY = axisY;

    axisY = {oldY.x * cosPi - oldX.x * sinPi, oldY.y * cosPi - oldX.y * sinPi, oldY.z * cosPi - oldX.z * sinPi};
    axisX = {oldY.x * sinPi + oldX.x * cosPi, oldY.y * sinPi + oldX.y * cosPi, oldY.z * sinPi + oldX.z * cosPi};
}
}  // namespace

SlideArea::SlideArea(const reflx::View& values) : InteractiveTemplate(values, kClassName), m_Text(values, "m_Text") {
    Tuning tuning(values, kClassName);
    allowedAngle_ = tuning.readFloat("m_AllowedAngle");
    m_AllowedVerticalAngle = tuning.readFloat("m_AllowedVerticalAngle");
    m_Range = tuning.readFloat("m_Range");
    angle_ = tuning.readFloat("m_Angle");
    m_InteractionWidth = tuning.readFloat("m_InteractionWidth");
    m_InteractionOnlyInZDE = tuning.readBool("m_InteractionOnlyInZDE");
}

void SlideArea::reset() {
    // 0x1017BF10 (the ControlApplyOn / Off callbacks: as the crouch area's, MovementAreas.cpp)
    InteractiveTemplate::reset();
    type_ = kType;
    enabledSet(true);
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);  // vt+0x3C into +0x100: rows X, Y, Z, T
    frameX_ = {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
    frameY_ = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
    frameZ_ = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
    frameT_ = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    turnHalf(frameX_, frameY_);
    frameT_ = {frameT_.x + frameZ_.x * kPointHeight, frameT_.y + frameZ_.y * kPointHeight,
               frameT_.z + frameZ_.z * kPointHeight};
    allowedAngleInit_ = allowedAngle_;
    angleInit_ = angle_;
    player_ = nullptr;
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kZoneModifierClass, kInteractionZoneId);
}

void SlideArea::refresh(Player* player) {
    // 0x1017B880
    player_ = player;
    InteractiveTemplate::refresh(player);
    frame();
}

void SlideArea::frame() {
    // 0x1017B8B0
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);
    if (!player_ || !player_->actor) {
        // As the reset's
        frameX_ = {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
        frameY_ = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
        frameZ_ = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
        frameT_ = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
        turnHalf(frameX_, frameY_);
        frameT_ = {frameT_.x + frameZ_.x * kPointHeight, frameT_.y + frameZ_.y * kPointHeight,
                   frameT_.z + frameZ_.z * kPointHeight};

        return;
    }

    // T the object's position, Y its horizontal sight, Z up (DAT_1035C0E8), X = Y × Z
    const Gear::Vec3 origin = object->posGet();
    Gear::Vec3 axisY{matrix.at(0, 1), matrix.at(1, 1), 0.0f};
    const Gear::Vec3 axisZ{0, 0, 1};
    const f32 inverseLength = 1.0f / std::sqrt(axisY.x * axisY.x + axisY.y * axisY.y + axisY.z * axisY.z);

    axisY = {inverseLength * axisY.x, inverseLength * axisY.y, inverseLength * axisY.z};
    Gear::Vec3 axisX{axisZ.z * axisY.y - axisZ.y * axisY.z, axisZ.x * axisY.z - axisZ.z * axisY.x,
                     axisZ.y * axisY.x - axisZ.x * axisY.y};

    // Turned toward the player's side
    const Gear::Vec3 playerPosition = player_->actor->object->posGet();
    const f32 dx = playerPosition.x - origin.x;
    const f32 dy = playerPosition.y - origin.y;

    if (axisY.y * dy + dx * axisY.x + axisY.z * 0.0f < 0.0f) turnHalf(axisX, axisY);

    // Within 1 m, facing it widens the cone and the allowed angle: f = π/2 − the angle between Y
    // and the player's back (MTH_VecAngle about Z), (1 − d²)·100·f and (1 − d²)·30·f degrees more
    const f32 distanceSquared = dy * dy + dx * dx;
    if (kSlideNearDistanceSquared <= distanceSquared) {
        angle_ = angleInit_;
        allowedAngle_ = allowedAngleInit_;
    } else {
        Gear::Mat4 actorMatrix;
        player_->actor->object->matrixGetM44(&actorMatrix);  // FUN_1019A180: the actor object's sight
        const Gear::Vec3 back{-actorMatrix.at(0, 1), -actorMatrix.at(1, 1), -actorMatrix.at(2, 1)};
        const f32 closeness = 1.0f - distanceSquared;
        f32 facing = kHalfPi - std::fabs(vecAngle(axisY, back, axisZ));  // 0x10300540

        if (facing < 0.0f) facing = 0.0f;
        f32 widenedCone = closeness * kSlideConeWidenPerFacing * facing + angleInit_;
        if (kMaxCone - widenedCone < 0.0f) widenedCone = kMaxCone;
        angle_ = widenedCone;
        allowedAngle_ = closeness * kSlideAllowedWidenPerFacing * facing + allowedAngleInit_;
    }

    // Across the width: the player's offset along X, within ±max(W − 0.6, 0)
    f32 halfWidth = m_InteractionWidth - kWidthEdgeMargin;
    if (halfWidth < 0.0f) halfWidth = 0.0f;
    f32 lateral = axisX.x * dx + axisX.y * dy + axisX.z * 0.0f;
    const f32 lateralSign = lateral < 0.0f ? -1.0f : 1.0f;
    lateral = std::fabs(lateral);
    if (halfWidth - lateral < 0.0f) lateral = halfWidth;
    lateral = lateral * lateralSign;

    // The point: 0.25 m out along Y, at the offset, raised by 0.6 × (the eye − the feet) (the eye
    // the head joint the puppet cached, PA vt+0x5C)
    const f32 feetZ = playerPosition.z;
    const HumanPuppet* puppet = player_->actor->puppet();
    const f32 eyeZ = puppet ? puppet->headFrameCached().at(2, 3) : feetZ;
    const f32 baseZ = axisX.z * lateral + origin.z;

    frameX_ = axisX;
    frameY_ = axisY;
    frameZ_ = axisZ;
    frameT_ = {axisY.x * kSlideApproachOut + axisX.x * lateral + origin.x,
               axisY.y * kSlideApproachOut + axisX.y * lateral + origin.y,
               (eyeZ - feetZ) * kSlideEyeFraction + axisY.z * kSlideApproachOut + baseZ};
}

bool SlideArea::canInteract(Player* player) {
    // 0x1017B590
    const bool baseResult = InteractiveTemplate::canInteract(player);
    if (!baseResult || !player) return baseResult;

    if (!m_InteractionOnlyInZDE || !zoneF_) {
        const HumanPuppet* fpsPuppet = player->actor->puppet();  // +0xBC, vt+0x94(0)
        if (!fpsPuppet) return baseResult;

        const Gear::Vec3 objectPosition = object->posGet();
        const Gear::Vec3 puppetPosition = fpsPuppet->object->posGet();
        if (m_InteractionWidth + kWidthUseSlack < std::fabs((puppetPosition.y - objectPosition.y) * frameX_.y +
                                                            (puppetPosition.x - objectPosition.x) * frameX_.x +
                                                            (puppetPosition.z - objectPosition.z) * frameX_.z)) {
            return false;
        }

        return baseResult;
    }

    const Gear::Vec3 actorPosition = player->actor->object->posGet();  // FUN_1019A150
    if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &actorPosition) == 0) return false;

    return baseResult;
}

void SlideArea::promptShow(bool show) {
    // 0x1017B6E0: its text to the HUD with its icon
    if (!user()) return;

    const std::string text = m_Text.text();
    if (text.empty()) return;

    promptToHud(*this, show, text);
}

namespace {
// m_InteractionAnimation's generic action ids: JumpOver, and the two ClimbOver (the second in the zones)
constexpr u32 kJumpOver = 0x1000004;
constexpr u32 kClimbOver = 0x1000005;
constexpr u32 kClimbOverZde = 0x100001D;
}  // namespace

ObstacleLow::ObstacleLow(const reflx::View& values)
    : InteractiveTemplate(values, kClassName), m_JumpOverText(values, "m_JumpOverText"),
      m_ClimbOverText(values, "m_ClimbOverText") {
    Tuning tuning(values, kClassName);
    m_InteractionAngleFromSight = tuning.readFloat("m_InteractionAngleFromSight");
    m_InteractionLength = tuning.readFloat("m_InteractionLength");
    m_InteractionWidth = tuning.readFloat("m_InteractionWidth");
    m_Range = tuning.readFloat("m_Range");
    m_InteractionAnimation = tuning.readUint("m_InteractionAnimation");
    m_Interaction2Sides = tuning.readBool("m_Interaction2Sides");
    m_InteractionOnlyInZDE = tuning.readBool("m_InteractionOnlyInZDE");
}

void ObstacleLow::reset() {
    // 0x1016B2C0 (the ControlApplyOn / Off callbacks: as the crouch area's)
    InteractiveTemplate::reset();
    type_ = kType;
    player_ = nullptr;
    zoneF_ = g_AIFunctionTable->OBJ_MDFGetByID(object, kZoneModifierClass, kInteractionZoneId);
    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);
    frameX_ = {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
    frameY_ = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
    frameZ_ = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
    frameT_ = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    cone_ = kNarrowCone;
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
    Gear::Mat4 matrix;
    if (!player_ || !player_->actor) {
        object->matrixGetM44(&matrix);
        frameX_ = {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
        frameY_ = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
        frameZ_ = {matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
        frameT_ = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};

        return;
    }

    object->matrixGetM44(&matrix);
    const Gear::Vec3 origin = object->posGet();
    Gear::Vec3 axisY{matrix.at(0, 1), matrix.at(1, 1), 0.0f};
    const Gear::Vec3 axisZ{0, 0, 1};
    const f32 length = std::sqrt((axisY.x * axisY.x + axisY.y * axisY.y) + axisY.z * axisY.z);

    axisY = axisY * (1.0f / length);
    const Gear::Vec3 axisX{axisY.y * axisZ.z - axisY.z * axisZ.y, axisY.z * axisZ.x - axisY.x * axisZ.z,
                           axisY.x * axisZ.y - axisY.y * axisZ.x};
    const f32 cosAngle = std::cos(m_InteractionAngleFromSight);
    const f32 sinAngle = std::sin(m_InteractionAngleFromSight);
    Gear::Vec3 turnedX{axisX.x * cosAngle + axisY.x * sinAngle, axisX.y * cosAngle + axisY.y * sinAngle,
                       axisX.z * cosAngle + axisY.z * sinAngle};
    Gear::Vec3 turnedY{axisY.x * cosAngle - axisX.x * sinAngle, axisY.y * cosAngle - axisX.y * sinAngle,
                       axisY.z * cosAngle - axisX.z * sinAngle};
    const Gear::Vec3 playerPosition = player_->actor->object->posGet();
    const Gear::Vec3 toPlayer{playerPosition.x - origin.x, playerPosition.y - origin.y, 0.0f};

    if (m_Interaction2Sides && (turnedY.x * toPlayer.x + turnedY.y * toPlayer.y) + turnedY.z * toPlayer.z < 0.0f) {
        turnedX = turnedX * -1.0f;
        turnedY = turnedY * -1.0f;
    }

    f32 halfWidth = m_InteractionWidth - kWidthEdgeMargin;
    if (halfWidth < 0.0f) halfWidth = 0.0f;
    f32 lateral = (turnedX.x * toPlayer.x + turnedX.y * toPlayer.y) + turnedX.z * toPlayer.z;
    const f32 lateralSign = lateral >= 0.0f ? 1.0f : -1.0f;
    f32 absLateral = std::fabs(lateral);

    if (halfWidth - absLateral < 0.0f) absLateral = halfWidth;
    lateral = absLateral * lateralSign;
    const f32 feetZ = player_->actor->object->posGet().z;

    // The eye: the head joint's world position the puppet cached at the end of its last after-apply
    // (PA vt+0x5C -> the puppet's +0x708)
    const HumanPuppet* puppet = player_->actor->puppet();
    const f32 eyeZ = puppet ? puppet->headFrameCached().at(2, 3) : feetZ;
    frameX_ = turnedX;
    frameY_ = turnedY;
    frameZ_ = axisZ;
    frameT_ = {(origin.x + turnedX.x * lateral) + turnedY.x * m_InteractionLength,
               (origin.y + turnedX.y * lateral) + turnedY.y * m_InteractionLength,
               (eyeZ - feetZ) * kVaultEyeFraction +
                   (turnedY.z * m_InteractionLength + (origin.z + turnedX.z * lateral))};
    cone_ = std::fabs(halfWidth) <= 1e-7f ? kWideCone : kNarrowCone;
}

bool ObstacleLow::canInteract(Player* player) {
    // 0x1016A9D0
    const bool baseResult = InteractiveTemplate::canInteract(player);
    if (!baseResult || !player) return baseResult;

    if (!m_InteractionOnlyInZDE || !zoneF_) {
        const HumanPuppet* fpsPuppet = player->actor->puppet();
        if (!fpsPuppet) return baseResult;

        const Gear::Vec3 puppetPosition = fpsPuppet->object->posGet();
        const Gear::Vec3 obstaclePosition = object->posGet();
        if (m_InteractionAnimation == kClimbOver && puppetPosition.z - obstaclePosition.z > kClimbOverMaxRise) {
            return false;
        }

        const Gear::Vec3 offset = puppetPosition - obstaclePosition;
        if (m_InteractionWidth + kWidthUseSlack <
            std::fabs((frameX_.y * offset.y + frameX_.x * offset.x) + frameX_.z * offset.z)) {
            return false;
        }

        return baseResult;
    }

    const Gear::Vec3 actorPosition = player->actor->object->posGet();
    if (g_AIFunctionTable->ZDE_OverlapBvPos(zoneF_, &actorPosition) == 0) return false;

    return baseResult;
}

void ObstacleLow::promptShow(bool show) {
    // 0x1016AB40: the text by the animation
    if (!user()) return;

    const StringStruct* promptText = nullptr;
    if (m_InteractionAnimation == kJumpOver) {
        promptText = &m_JumpOverText;
    } else if (m_InteractionAnimation == kClimbOver || m_InteractionAnimation == kClimbOverZde) {
        promptText = &m_ClimbOverText;
    }

    if (!promptText) return;

    const std::string text = promptText->text();
    if (text.empty()) return;

    promptToHud(*this, show, text);  // with its icon
}

}  // namespace Rabbids
