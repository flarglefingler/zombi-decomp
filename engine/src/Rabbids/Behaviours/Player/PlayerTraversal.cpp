#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"

#include <cmath>

#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Doors/DoorBlocker.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"

// PlayerTraversal (source): the code of the four behaviours declared in PlayerTraversal.h, in this order: the ladder
// (slot 0x44: the walk to the entry, the climb rung by rung, the exit), the low obstacle (0x4B: the walk-in and the
// vault), deep water (0x58: the bag held over the head) and the door's commode (0x4C: the walk-in, the pull loop,
// the end). Each part keeps its own comments, addresses and markers.
// Was: behaviour_ladder.cpp, behaviour_obstacle.cpp, behaviour_deep_water.cpp, behaviour_commode.cpp.
// Specified by docs/player.md (the ladder 0x44, the obstacle 0x4B, the commode 0x4C), docs/gpe/commodes.md and
// docs/gameplay/water.md 4.
namespace Rabbids {

namespace {

// The bone the ladder's enter, its climb and the commode's pull place the body by (the hash of "SnapBox1")
constexpr u32 kSnapBox1 = 0x9BD6CFAB;

// What the ladder, the obstacle and the commode share
constexpr f32 kGoToTolerance = 0.0001f;       // the command's "within 1e-4" of the point it goes to
constexpr f32 kArrivedDistanceSquared = 0.1f;  // "within 0.316 m" (the squared distance to the stand point)
constexpr u32 kSoftColExcludedBits = 6;        // excludedSet(6, 0): no soft collision while vaulting / pushing
constexpr i64 kHeadSphere = 1;                 // the DYN sphere the head is (zdmOff / zdmOn)
constexpr i64 kAllSpheres = -1;                // every DYN sphere (0x102723F0(-1), 0x10272520(-1))
constexpr u32 kSteeringKinematicBit = 2;  // the steering's +0x1AC bit 2: no DYN, the object moved by the velocity

// The ladder's actions (HumanFPSActionKit: 310 ClimbUp_Enter, 311 / 312 ClimbUp_Left / Right,
// 313 / 314 ClimbDown_Left / Right, 315 / 316 ClimbUp_Left / Right_Exit, 317 / 318 ClimbUp_*_To_Down,
// 319 / 320 ClimbDown_*_To_Up, 321 ClimbDown_Enter, 322 / 323 ClimbDown_*_Exit, 324 / 325
// ClimbUp_WatchOver_Left / Right, 326 _End, 327 _Exit)
constexpr i32 kUpEnter = 310;
constexpr i32 kUpLeft = 311;
constexpr i32 kUpRight = 312;
constexpr i32 kDownLeft = 313;
constexpr i32 kDownRight = 314;
constexpr i32 kUpLeftExit = 315;
constexpr i32 kUpRightExit = 316;
constexpr i32 kUpLeftToDown = 317;
constexpr i32 kUpRightToDown = 318;
constexpr i32 kDownLeftToUp = 319;
constexpr i32 kDownRightToUp = 320;
constexpr i32 kDownEnter = 321;
constexpr i32 kDownLeftExit = 322;
constexpr i32 kDownRightExit = 323;
constexpr i32 kWatchOverLeft = 324;
constexpr i32 kWatchOverRight = 325;
constexpr i32 kWatchOverEnd = 326;
constexpr i32 kWatchOverExit = 327;

// The ladder's numbers: the top rung is the bar count less 7; the weapon flag a ladder sets (bit 0x200 of the
// actor's +0xDE8); the lowering speed of the weapon (0x100E5A40); the view mode of the free look (vt+0x1C8); the
// follow mode that makes the actor follow the puppet exactly
constexpr i32 kBarsAboveTopRung = 7;
constexpr u32 kWeaponFlagLadder = 0x200;
constexpr f32 kLadderLowerSpeed = 1.3f;
constexpr i32 kViewModeFreeLook = 1;
constexpr i32 kFollowModePuppetExact = 2;  // the actor follows the puppet exactly (+0x1A4 = 2, 0x1025B140)

// The next action after a finished one (the jump tables 0x100FC8F0 / 0x100FC904 up,
// 0x100FC910 / 0x100FC924 down, 0x100FC938 / 0x100FC944 the watch-over)
i32 nextUp(i32 finished) {
    switch (finished) {
        case kUpEnter:
            return kUpLeft;
        case kUpLeft:
            return kUpRight;
        case kUpRight:
            return kUpLeft;
        case kDownLeft:
            return kDownLeftToUp;
        case kDownRight:
            return kDownRightToUp;
        case kUpLeftToDown:
        case kUpRightToDown:
            return kDownRightToUp;
        case kDownLeftToUp:
        case kDownRightToUp:
            return kUpRight;
        case kDownEnter:
            return kDownRightToUp;
        default:
            return kUpLeft;  // 315, 316, 322 .. 326, the others
    }
}

i32 nextDown(i32 finished) {
    switch (finished) {
        case kUpEnter:
            return kUpRightToDown;
        case kUpLeft:
            return kUpLeftToDown;
        case kUpRight:
            return kUpRightToDown;
        case kDownLeft:
            return kDownRight;
        case kDownRight:
            return kDownLeft;
        case kDownLeftToUp:
        case kDownRightToUp:
            return kUpLeftToDown;
        case kWatchOverLeft:
        case kWatchOverRight:
        case kWatchOverEnd:
            return kUpLeftToDown;
        default:
            return kDownLeft;  // 315 .. 318, 321 .. 323, the others
    }
}

i32 watchOver(i32 finished) {
    switch (finished) {
        case kUpEnter:
        case kUpLeft:
        case kDownLeftToUp:
        case kDownRightToUp:
        case kWatchOverEnd:
            return kWatchOverLeft;
        case kUpRight:
            return kWatchOverRight;
        default:
            return -1;
    }
}

bool isStep(i32 action) {
    // the finished actions the snap and the choice run after
    return (kUpLeft <= action && action <= kDownRight) || (kUpLeftToDown <= action && action <= kDownRightToUp) ||
           (kWatchOverLeft <= action && action <= kWatchOverEnd);
}

bool nonNull(Gear::Vec3 vec) {
    return 1e-07f < std::fabs(vec.x) || 1e-07f < std::fabs(vec.y) || 1e-07f < std::fabs(vec.z);
}

// `first ? ifFirst : second ? ifSecond : otherwise`, written without the nested ternary (both conditions are
// evaluated before the call, as the compiler evaluates them for the ternary)
i32 choose(bool first, i32 ifFirst, bool second, i32 ifSecond, i32 otherwise) {
    if (first) return ifFirst;
    if (second) return ifSecond;
    return otherwise;
}

Gear::Vec3 translation(const Gear::Mat4& matrix) { return {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)}; }

}  // namespace

Gear::Mat4 BehaviourLadder::snapBox() const {
    // 0x10273E90 (the bone's owner matrix, identity without it) through the puppet's object's
    // matrix (vt+0x3C)
    const HumanPuppet* puppet = actor_->puppet();
    return puppet->matrix() * puppet->boneOrIdentity(kSnapBox1);
}

void BehaviourLadder::place(const Gear::Mat4& frame) {
    // A target block (0x100909D0) with the frame's position, its Y as the sight and the look, its
    // Z as the up, given to the puppet's vt+0xD8 (0x1007A850)
    SteeringTarget target;
    target.pos = translation(frame);
    target.dir = {frame.at(0, 1), frame.at(1, 1), frame.at(2, 1)};
    target.up = {frame.at(0, 2), frame.at(1, 2), frame.at(2, 2)};
    target.look = target.dir;
    actor_->puppet()->place(target);
}

void BehaviourLadder::enter(bool) {
    // 0x100F6D30. (With the ladder's +0x681, never set, it would start on a rung: dead code.)
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    actor.lowerWeapon(kLadderLowerSpeed);  // 0x100E5A40
    state_ = 0;
    if (puppet) puppet->unColAdd(ladder_->object);  // 0x10272350: DYN_UnColAdd
    actor.ladderSet(ladder_);  // 0x100E0750: +0xC8C
    actor.weaponFlagsSet(kWeaponFlagLadder);  // (the RELOAD prompt refreshed as 0x100594B0 does, inline)
    actor.landingReactionsSet(false);  // +0xC70
    if (puppet) lookStart_ = puppet->look();  // vt+0xFC
    timer_ = 0.0f;
    raiseAtStop_ = true;
    restoreAtStop_ = true;
}

i32 BehaviourLadder::update(f32 dt, bool abort) {
    // 0x100FB490: 3 whenever aborted
    if (!ladder_ || !callback_ || !actor_->puppet()) return abort ? kAborted : kFailed;

    i32 result = kRunning;
    if (state_ == 0)
        result = approach(dt);
    else if (state_ == 1)
        result = climb();
    else if (state_ == 2)
        result = leave();
    if (abort) return kAborted;

    return result;
}

i32 BehaviourLadder::approach(f32 dt) {
    // State 0 (0x100FBDF4)
    PlayableActor& actor = *actor_;
    HumanPuppet& puppet = *actor.puppet();
    timer_ = timer_ + dt;
    const bool noReach = !callback_->reachPosition();  // vt+0xA0 (1 in every shipped ladder)
    const i32 playing = puppet.actions().action();  // +0xE8
    if (playing != kUpEnter && playing != kDownEnter) {
        // 0x100FB490: wait for 49/54 Weapon_TakeIn to finish before starting 310/321.
        // PA vt+0x1D4 is 0x100E6D30, which accepts no lowering action or a finished one.
        const bool weaponDown = actor.loweredOrNone();
        if (puppet.actions().notPlaying(playing) || weaponDown) {
            // The entry: the callback's point brought down by its height (vt+0x60), 0.5 m out
            // along its direction (not normalised); the actor's object within 0.316 m of it
            const Gear::Vec3 point = callback_->point();
            const Gear::Vec3 direction = callback_->direction();
            const Gear::Vec3 entryPoint{point.x + direction.x * 0.5f, point.y + direction.y * 0.5f,
                                        (point.z - callback_->pointHeight()) + direction.z * 0.5f};
            const Gear::Vec3 actorPos = actor.object->posGet();
            const Gear::Vec3 toEntry{actorPos.x - entryPoint.x, actorPos.y - entryPoint.y, actorPos.z - entryPoint.z};

            if (toEntry.x * toEntry.x + toEntry.y * toEntry.y + toEntry.z * toEntry.z < kArrivedDistanceSquared) {
                const i32 enterAction = [&] {
                    if (callback_ == &ladder_->down()) return kUpEnter;
                    if (callback_ == &ladder_->up()) return kDownEnter;
                    return -1;
                }();

                enterFrames_ = 0;
                puppet.playAction(enterAction, false, true, 0);  // 0x1025BF60(e, 0, 1)
                actor.followModeSet(kFollowModePuppetExact);  // +0x1A4
                puppet.zdmOff(kAllSpheres);  // 0x102723F0(−1): every sphere off
                puppet.steeringControlSet(kSteeringKinematicBit, 0);  // the steering's +0x1AC |= 2
            }
        }
    }

    if (noReach) return kRunning;
    if (playing == kUpEnter || playing == kDownEnter) {
        enterAlign(playing);
        return kRunning;
    }

    // The walk to the entry: d normalised, the entry 0.5 m out, facing −d; the look slerped from
    // the kept one toward −d by the weapon's lowering
    Gear::Vec3 direction = callback_->direction();
    if (nonNull(direction)) {
        const f32 invLength =
            1.0f / std::sqrt((direction.y * direction.y + direction.x * direction.x) + direction.z * direction.z);
        direction = {direction.x * invLength, direction.y * invLength, direction.z * invLength};
    }

    const Gear::Vec3 point = callback_->point();
    const Gear::Vec3 entry{point.x + direction.x * 0.5f, point.y + direction.y * 0.5f,
                           (point.z - 1.0f) + direction.z * 0.5f};
    const Gear::Vec3 facing{direction.x * -1.0f, direction.y * -1.0f, direction.z * -1.0f};
    Gear::Vec3 sideAxis{1, 0, 0};  // DAT_1035C0D0

    if (1e-07f < std::fabs(std::fabs(facing.z) - 1.0f)) {
        const Gear::Vec3 perpendicular{facing.y, -facing.x, 0.0f};  // facing × (0, 0, 1)
        const f32 invLength = 1.0f / std::sqrt(perpendicular.x * perpendicular.x + perpendicular.y * perpendicular.y);
        sideAxis = {perpendicular.x * invLength, perpendicular.y * invLength, 0.0f};
    }

    const Gear::Vec3 upAxis{sideAxis.y * facing.z - sideAxis.z * facing.y,
                            sideAxis.z * facing.x - sideAxis.x * facing.z,
                            sideAxis.x * facing.y - sideAxis.y * facing.x};
    f32 loweringRatio = 0.0f;

    if (!actor.lowerPending()) {
        loweringRatio = actor.lowering() ? puppet.actions().nodeRatio(-1) : 1.0f;  // 0x100E6DC0, 0x100E6D90
    }

    Gear::Vec3 look = puppet.look();
    if (nonNull(facing) && 1e-07f < std::fabs(std::asin(look.z) - std::asin(facing.z))) {
        look = vecSlerp(lookStart_, facing, loweringRatio, true);
    }

    f32 speed = callback_->approachSpeedRatio();  // vt+0x64: m_SpeedAtInteractionPosition
    if (speed < 0.0f) speed = actor.maxSpeed() <= 0.0001f ? 0.0f : actor.speed() / actor.maxSpeed();

    EntityCommand command;
    CommandSpeed arrive;
    arrive.factor2(speed);
    command.goTo(entry, kGoToTolerance, arrive);
    command.speed.factor2(1.0f);
    command.sight.direction(facing);
    command.sight.up = upAxis;
    command.look.direction(look);
    actor.commandSubmit(command);  // 0x1025B880
    if (1.0f < timer_) return kFailed;  // more than 1 s without starting

    return kRunning;
}

void BehaviourLadder::enterAlign(i32 action) {
    // 0x100FC5C0: the enter pulls SnapBox1 onto the first rung (the bottom's 1, the top's count − 7)
    // over the first half of its action
    HumanPuppet& puppet = *actor_->puppet();
    Gear::Mat4 ladderMatrix;
    ladder_->object->matrixGetM44(&ladderMatrix);
    const i32 rung = callback_ == &ladder_->up() ? ladder_->barCount() - kBarsAboveTopRung : 1;
    const f32 rungHeight = f32(rung) * ladder_->barDistance() + ladder_->barOffset();
    for (int r = 0; r < 3; r++) ladderMatrix.at(r, 3) = ladderMatrix.at(r, 3) + ladderMatrix.at(r, 2) * rungHeight;

    const Gear::Mat4 snapMatrix = snapBox();
    if (enterFrames_ < 2) {
        snapStart_ = snapMatrix;  // +0x14: where SnapBox1 starts (the first two frames)
    } else {
        f32 ratio = 2.0f * puppet.actions().nodeRatio(-1);  // ACT_NodeRatioGet ×2
        if (1.0f - ratio < 0.0f) ratio = 1.0f;

        // The position lerped (0x10042BF0), the rotation slerped through quaternions (0x102FEFB0)
        const Gear::Vec3 startPos = translation(snapStart_);
        const Gear::Vec3 endPos = translation(ladderMatrix);
        const f32 lerpFactor = ratio < 0.0f ? 0.0f : ratio;
        const Gear::Vec3 pos{startPos.x + (endPos.x - startPos.x) * lerpFactor,
                             startPos.y + (endPos.y - startPos.y) * lerpFactor,
                             startPos.z + (endPos.z - startPos.z) * lerpFactor};
        Gear::Mat4 frame = matrixSlerp(snapStart_, ladderMatrix, ratio);

        frame.at(0, 3) = pos.x;
        frame.at(1, 3) = pos.y;
        frame.at(2, 3) = pos.z;

        // The object placed so that SnapBox1 lands on that frame: (Mp · S⁻¹) · M in the DLL's rows
        // (the inverse is the DLL's 0x1005F560, inverseRows)
        place(frame * inverseRows(snapMatrix) * puppet.matrix());

        const i32 nextAction = choose(action == kUpEnter, kUpLeft, action == kDownEnter, kDownLeft, -1);
        if (puppet.actions().notPlaying(action) && nextAction != -1) {
            puppet.playAction(nextAction, false, true, 0);
            puppet.viewModeSet(kViewModeFreeLook, 0.2f);  // vt+0x1C8: the free look
            state_ = 1;
        }
    }

    enterFrames_++;
}

i32 BehaviourLadder::climb() {
    // State 1 (0x100FB5B5)
    PlayableActor& actor = *actor_;
    HumanPuppet& puppet = *actor.puppet();
    Gear::Vec3 look = actor.ladderLook();  // +0xC80
    const i32 playing = puppet.actions().action();

    if (puppet.actions().notPlaying(playing) && isStep(playing)) {
        // Snapped to the nearest rung: SnapBox1's distance from the ladder's origin (3D) in rungs,
        // rounded half away from zero
        const Gear::Mat4 snapMatrix = snapBox();
        Gear::Mat4 ladderMatrix;
        ladder_->object->matrixGetM44(&ladderMatrix);
        const f32 dx = ladderMatrix.at(0, 3) - snapMatrix.at(0, 3);
        const f32 dy = ladderMatrix.at(1, 3) - snapMatrix.at(1, 3);
        const f32 dz = ladderMatrix.at(2, 3) - snapMatrix.at(2, 3);
        const f32 distance = std::sqrt((dy * dy + dx * dx) + dz * dz);
        f32 rungs = (distance - ladder_->barOffset()) * (1.0f / ladder_->barDistance());

        rungs = 0.0f < rungs ? rungs + 0.5f : rungs - 0.5f;
        const i32 rung = i32(rungs);  // cvttss2si
        const f32 rungHeight = f32(rung) * ladder_->barDistance() + ladder_->barOffset();
        for (int r = 0; r < 3; r++) ladderMatrix.at(r, 3) = ladderMatrix.at(r, 3) + ladderMatrix.at(r, 2) * rungHeight;

        place(ladderMatrix * inverseRows(snapMatrix) * puppet.matrix());

        const Gear::Vec3 stickMove = actor.ladderMove();  // +0xC74
        const i32 topRung = ladder_->barCount() - kBarsAboveTopRung;
        if (1e-07f < std::fabs(stickMove.y)) {
            i32 nextAction;
            if (0.0f < stickMove.y) {
                nextAction = nextUp(playing);
                if (topRung <= rung) {
                    if (playing == kWatchOverLeft || playing == kWatchOverRight)
                        nextAction = kWatchOverExit;
                    else if (nextAction == kUpLeft)
                        nextAction = kUpRightExit;
                    else
                        nextAction = kUpLeftExit;

                    state_ = 2;
                }
            } else {
                nextAction = nextDown(playing);
                if (rung <= 1) {
                    nextAction =
                        (nextAction == kDownLeft || nextAction == kUpLeftToDown) ? kDownRightExit : kDownLeftExit;
                    if (restoreAtStop_) puppet.zdmOn(kAllSpheres);  // 0x10272520(−1)
                    puppet.steeringControlSet(0, kSteeringKinematicBit);
                    state_ = 2;
                }
            }

            puppet.playAction(nextAction, false, true, 0);
        } else if (topRung <= rung) {
            if (0.3f < look.y) {
                const i32 peekAction = watchOver(playing);
                if (peekAction != -1) puppet.playAction(peekAction, false, true, 0);
            } else if (look.y < -0.2f || (look.x * look.x + look.y * look.y + look.z * look.z) < 0.01f) {
                if (playing == kWatchOverLeft || playing == kWatchOverRight) {
                    puppet.playAction(kWatchOverEnd, false, true, 0);
                }
            }
        }
    }

    // The free look's target: the body's sight turned by the offsets (yaw about the body's Z,
    // then pitch toward its Z), upward offsets dropped while peeking over
    if ((playing == kWatchOverLeft || playing == kWatchOverRight) && 0.0f < look.y) look.y = 0.0f;
    if (!nonNull(look)) return kRunning;

    const Gear::Mat4 body = puppet.matrix();
    const Gear::Vec3 rightAxis{body.at(0, 0), body.at(1, 0), body.at(2, 0)};
    const Gear::Vec3 sightAxis{body.at(0, 1), body.at(1, 1), body.at(2, 1)};
    const Gear::Vec3 upAxis{body.at(0, 2), body.at(1, 2), body.at(2, 2)};
    const f32 cosYaw = std::cos(look.x);
    const f32 sinYaw = std::sin(look.x);
    const f32 cosPitch = std::cos(look.y);
    const f32 sinPitch = std::sin(look.y);
    const Gear::Vec3 yawed{sightAxis.x * cosYaw - rightAxis.x * sinYaw, sightAxis.y * cosYaw - rightAxis.y * sinYaw,
                           sightAxis.z * cosYaw - rightAxis.z * sinYaw};
    const Gear::Vec3 pitched{yawed.x * cosPitch + upAxis.x * sinPitch, yawed.y * cosPitch + upAxis.y * sinPitch,
                             yawed.z * cosPitch + upAxis.z * sinPitch};
    SteeringTarget target;  // 0x100909D0: its position stays (0, 0, 0)

    target.dir = sightAxis;
    target.look = pitched;
    puppet.targetSet(target);  // vt+0x110
    return kRunning;
}

i32 BehaviourLadder::leave() {
    // State 2 (0x100FB4DA): the facing held until the exit's action has played
    HumanPuppet& puppet = *actor_->puppet();
    const i32 playing = puppet.actions().action();
    const bool done = puppet.actions().notPlaying(playing);  // 0x1025BE80
    const Gear::Mat4 body = puppet.matrix();
    SteeringTarget target;

    target.dir = {body.at(0, 1), body.at(1, 1), body.at(2, 1)};
    target.look = target.dir;
    puppet.targetSet(target);
    return done ? kDone : kRunning;
}

void BehaviourLadder::exit(bool aborted) {
    // 0x100F8FA0
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    actor.followModeSet(0);
    if (raiseAtStop_) actor.raiseWeapon(true);  // 0x100E5870(1)
    if (puppet) {
        puppet->viewModeSet(0, 0.2f);
        puppet->steeringControlSet(0, kSteeringKinematicBit);
    }

    callback_->endUse(aborted);  // vt+0xCC
    if (restoreAtStop_ && puppet) {
        puppet->zdmOn(kAllSpheres);
        puppet->unColRemove(ladder_->object);  // 0x102724B0
    }

    actor.ladderSet(nullptr);  // 0x100E0760
    actor.weaponFlagsClear(kWeaponFlagLadder);  // (as 0x100594F0, inline)
    actor.landingReactionsSet(false);
}

namespace {

// The obstacle's numbers: the weapon's lowering speed (0x100E5A40: 49), the signal list in which the move input moves
// the player (the action's last part), and the generic action `0x100001D` (ClimbOver in the zones: the steering's
// +0x23D is set every frame of the walk-in, no gravity)
constexpr f32 kObstacleLowerSpeed = 1.5f;
constexpr i64 kSignalWalk = 6005;
constexpr u32 kClimbOverInZde = 0x100001D;
// (nonNull: the ladder's, above, which the three files each had)

}  // namespace

void BehaviourObstacle::enter(bool) {
    // 0x100F6EF0: the weapon lowered (0x100E5A40: 49), the landing reactions off (+0xC70), the
    // sight (vt+0xE8: the puppet object's Y) and the look (vt+0xFC) kept, the soft collision's
    // excluded bits 6 (no soft collision here), the walk-in
    PlayableActor& actor = *actor_;
    actor.lowerWeapon(kObstacleLowerSpeed);
    actor.landingReactionsSet(false);
    if (HumanPuppet* puppet = actor.puppet()) {
        sightStart_ = puppet->sight();
        lookStart_ = puppet->look();
        puppet->softColGet()->excludedSet(kSoftColExcludedBits, 0);  // vt+0xE0 -> 0x100130C0
    }

    moveBlend_ = 0.0f;
    state_ = 0;
}

i32 BehaviourObstacle::update(f32 dt, bool abort) {
    // 0x100FC960: 2 without an obstacle; returns 3 whenever aborted
    if (!obstacle_) return kFailed;

    i32 result = kRunning;
    if (state_ == 0)
        result = walkIn(dt);
    else if (state_ == 1)
        result = vault(dt);
    if (abort) return kAborted;

    return result;
}

i32 BehaviourObstacle::walkIn(f32 dt) {
    (void)dt;
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();

    // The stand point: the obstacle's point brought down to its object (vt+0x70 − vt+0x60), half a
    // metre back along its approach axis; facing it (d = −Y)
    Gear::Vec3 obstaclePoint = obstacle_->point();
    obstaclePoint.z = obstaclePoint.z - obstacle_->pointHeight();
    Gear::Vec3 approachAxis = obstacle_->direction();
    if (nonNull(approachAxis)) {
        const f32 invLength = 1.0f / std::sqrt(approachAxis.y * approachAxis.y + approachAxis.x * approachAxis.x +
                                               approachAxis.z * approachAxis.z);
        approachAxis = {approachAxis.x * invLength, approachAxis.y * invLength, approachAxis.z * invLength};
    }

    const Gear::Vec3 facing{approachAxis.x * -1.0f, approachAxis.y * -1.0f, approachAxis.z * -1.0f};
    Gear::Vec3 sideAxis{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(facing.z) - 1.0f)) {
        const f32 negX = facing.x * -1.0f;
        const f32 invLength = 1.0f / std::sqrt(facing.y * facing.y + negX * negX);
        sideAxis = {facing.y * invLength, negX * invLength, invLength * 0.0f};
    }

    const Gear::Vec3 upAxis{sideAxis.y * facing.z - sideAxis.z * facing.y,
                            sideAxis.z * facing.x - sideAxis.x * facing.z,
                            sideAxis.x * facing.y - sideAxis.y * facing.x};
    const Gear::Vec3 standPoint{obstaclePoint.x - facing.x * 0.5f, obstaclePoint.y - facing.y * 0.5f,
                                obstaclePoint.z - facing.z * 0.5f};

    // The turn follows the weapon's lowering: 1.25 × its ratio (0 while it's asked, 1 when none)
    f32 turnRatio = 0.0f;
    if (!actor.lowerPending()) {
        turnRatio = 1.0f;
        if (actor.lowering() && puppet) {
            const f32 scaledRatio = puppet->actions().nodeRatio(-1) * 1.25f;  // 0x10273260(−1)
            if (0.0f <= 1.0f - scaledRatio) turnRatio = scaledRatio;
        }
    }

    // The look slerped from the start's toward d (when their pitches differ), the sight from the
    // start's toward d (FUN_10300CA0, clamped)
    Gear::Vec3 lookTarget = puppet ? puppet->look() : Gear::Vec3{};
    if (nonNull(facing)) {
        const f32 invLength = 1.0f / std::sqrt((facing.y * facing.y + facing.x * facing.x) + facing.z * facing.z);
        const Gear::Vec3 facingUnit{facing.x * invLength, facing.y * invLength, invLength * facing.z};
        if (1e-07f < std::fabs(std::asin(lookTarget.z) - std::asin(facingUnit.z))) {
            lookTarget = vecSlerp(lookStart_, facingUnit, turnRatio, true);
        }
    }

    const Gear::Vec3 sightTarget = vecSlerp(sightStart_, facing, turnRatio, true);

    // The command: to the stand point within 1e-4, arriving at the obstacle's speed ratio (1),
    // cruising at the maximum; the sight exact, with the frame's up; the look
    f32 arriveSpeed = obstacle_->approachSpeedRatio();  // vt+0x64
    if (arriveSpeed < 0.0f) arriveSpeed = actor.maxSpeed() <= 0.0001f ? 0.0f : actor.speed() / actor.maxSpeed();

    EntityCommand command;
    CommandSpeed arrive;
    arrive.factor2(arriveSpeed);
    command.goTo(standPoint, kGoToTolerance, arrive);
    command.speed.factor2(1.0f);
    command.sight.direction(sightTarget);
    command.sight.up = upAxis;
    command.sight.exact = true;
    command.look.direction(lookTarget);

    bool arrived;
    if (arriveSpeed == 0.0f) {
        arrived = actor.reached(standPoint, upAxis, 0.001f);
    } else {
        const Gear::Vec3 pathPrev{standPoint.x - facing.x, standPoint.y - facing.y, standPoint.z - facing.z};
        const Gear::Vec3 pathNext{facing.x + standPoint.x, facing.y + standPoint.y, facing.z + standPoint.z};
        arrived = actor.reachedOnPath(pathPrev, standPoint, pathNext, upAxis, arriveSpeed * 0.2f);
    }

    // There, with the weapon down (or nearly: 0.9 of its lowering): the vault
    if (arrived && !actor.lowerPending() && puppet &&
        (actor.loweredOrNone() || (actor.lowering() && 0.9f < puppet->actions().nodeRatio(-1)))) {
        puppet->playGenericAction(i32(obstacle_->genericAction()), false, true, 0);  // 0x1025BF90(anim, 0, 1)
        obstacle_->use(actor.player());  // vt+0xC8: locked to the player
        for (i32 i = 0; i < obstacle_->unColCount(); i++) puppet->unColAdd(obstacle_->unColObject(i));
        puppet->zdmOff(kHeadSphere);  // 0x102723F0: the head sphere off
        actor.rumbleClimbObstacle();  // 0x10105E50
        state_ = 1;
    }

    actor.commandSubmit(command);  // (the transition's frame too)
    if (u32(obstacle_->genericAction()) == kClimbOverInZde && puppet) puppet->steeringNoGravityFrame();  // st +0x23D
    return kRunning;
}

i32 BehaviourObstacle::vault(f32 dt) {
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (!puppet) return kRunning;

    // The action the generic one maps to (0x100D14C0 without a kept pick: a random pick when it has
    // variations)
    const i32 vaultAction = puppet->genericLookup(obstacle_->genericAction());
    EntityCommand command;

    // In the action's signal list 6005 (its last part) the move input moves the player; the blend
    // +0x28 follows it, read by nothing
    if (puppet->signalNow(kSignalWalk)) {
        const Gear::Vec3 moveInput = actor.moveVelocity();
        if (nonNull(moveInput)) {
            command.relativeMove(moveInput);
            command.speed.value1(
                std::sqrt((moveInput.y * moveInput.y + moveInput.x * moveInput.x) + moveInput.z * moveInput.z));
            moveBlend_ = dt * 10.0f + moveBlend_;
        } else {
            moveBlend_ = moveBlend_ - dt * 10.0f;
        }

        // The clamp to 0 .. 1 stays one nested ternary: an if chain or a helper compiles to other instructions
        moveBlend_ = moveBlend_ < 0.0f ? 0.0f : (1.0f - moveBlend_ < 0.0f ? 1.0f : moveBlend_);
    } else {
        moveBlend_ = 0.0f;
    }

    // The yaw input comes back after 20 % of the action (0 until 0.2, 1 at its end); the head
    // sphere back on past 0.76; at once when the wanted action isn't the vault any more
    Gear::Mat4 body;
    actor.object->matrixGetM44(&body);  // vt+0x3C
    const Gear::Vec3 look = puppet->look();
    const f32* elems = body.m;
    const Gear::Vec3 localLook{look.y * elems[1] + look.x * elems[0] + look.z * elems[2],
                               look.x * elems[4] + look.y * elems[5] + look.z * elems[6],
                               look.x * elems[8] + look.y * elems[9] + look.z * elems[10]};  // FUN_100247F0
    f32 yawScale = 0.0f;

    if (!puppet->actions().pending(vaultAction)) {
        if (puppet->actions().action() == vaultAction) {
            const f32 pastTwentyPercent = puppet->actions().nodeRatio(-1) - 0.2f;
            yawScale = (0.0f <= pastTwentyPercent ? pastTwentyPercent : 0.0f) * 1.25f;
            if (0.7f < yawScale) puppet->zdmOn(kHeadSphere);
        } else {
            yawScale = 1.0f;
            puppet->zdmOn(kHeadSphere);
        }
    }

    const f32 yaw = actor.yawInput() * yawScale;  // +0x880
    const f32 cosYaw = std::cos(yaw);
    const f32 sinYaw = std::sin(yaw);
    const Gear::Vec3 rightAxis{elems[4] * sinYaw + elems[0] * cosYaw, elems[5] * sinYaw + elems[1] * cosYaw,
                               elems[6] * sinYaw + elems[2] * cosYaw};
    const Gear::Vec3 sightAxis{elems[4] * cosYaw - elems[0] * sinYaw, elems[5] * cosYaw - elems[1] * sinYaw,
                               elems[6] * cosYaw - elems[2] * sinYaw};
    const Gear::Vec3 upAxis{elems[8], elems[9], elems[10]};

    command.sight.direction(sightAxis);
    command.sight.exact = true;
    const Gear::Vec3 worldLook{sightAxis.x * localLook.y + rightAxis.x * localLook.x + upAxis.x * localLook.z,
                               sightAxis.y * localLook.y + rightAxis.y * localLook.x + upAxis.y * localLook.z,
                               sightAxis.z * localLook.y + rightAxis.z * localLook.x + upAxis.z * localLook.z};
    const f32 invLength =
        1.0f / std::sqrt((worldLook.y * worldLook.y + worldLook.x * worldLook.x) + worldLook.z * worldLook.z);

    command.look.direction({worldLook.x * invLength, worldLook.y * invLength, worldLook.z * invLength});
    command.look.exact = true;
    actor.commandSubmit(command);
    if (!puppet->actions().pending(vaultAction) && puppet->actions().notPlaying(vaultAction)) return kDone;

    return kRunning;
}

void BehaviourObstacle::exit(bool aborted) {
    // 0x100F9100: the obstacle's use over (vt+0xCC), its collision back, the head sphere on, the
    // weapon raised (with 0x48), the landing reactions still off (the next landing turns them on),
    // the soft collision's bits back
    PlayableActor& actor = *actor_;
    obstacle_->endUse(aborted);
    HumanPuppet* puppet = actor.puppet();
    if (puppet) {
        for (i32 i = 0; i < obstacle_->unColCount(); i++) puppet->unColRemove(obstacle_->unColObject(i));
        puppet->zdmOn(kHeadSphere);
    }

    actor.raiseWeapon(true);
    actor.landingReactionsSet(false);
    if (puppet) puppet->softColGet()->excludedSet(0, kSoftColExcludedBits);  // vt+0xE0 -> 0x100130C0
}

namespace {

// The first-person puppet's kit actions (HumanFPSActionKit.ack)
constexpr i32 kLiftTakeOut = 0x78;  // 120 Backpack_Lift_TakeOut (FPS_FGH_W00_Bag_Select_In)
constexpr i32 kLiftWait = 0x79;  // 121 Backpack_Lift_Wait (FPS_WAIT_W00_Bag_Water)
constexpr i32 kLiftMove = 0x7A;  // 122 Backpack_Lift_Move (FPS_MOV_W00_Bag_N_Water_vr01 / 02)
constexpr i32 kLiftTakeIn = 0x7B;  // 123 Backpack_Lift_TakeIn (FPS_FGH_W00_Bag_Select_Out)
constexpr u32 kRightProp1 = 0x9820BF06;  // the bag's bone

// Deep water's numbers: the weapon's lowering speed (0x100E5A40(1.5)), the water depth under which the bag is put back
// (0x10273F90: 1.08 m) and the ground speed over which the bag is held walking (0.05 m/s)
constexpr f32 kDeepWaterLowerSpeed = 1.5f;
constexpr f32 kBagPutBackDepth = 1.08f;
constexpr f32 kBagWalkingSpeed = 0.05f;

// The actor's puppet of kind 0 (+0xBC vt+0x94(0); the actor's vt+0xA8(0), 0x100DF640)
Puppet* mainPuppet(PlayableActor& actor) { return actor.puppet() ? actor.puppet()->puppetOfKind(0) : nullptr; }

// 0x1025BF60: the actor's puppet's vt+0x128 (PlayAction) with the flags
void play(PlayableActor& actor, i32 action, bool b1, bool b2) {
    if (actor.puppet()) actor.puppet()->playAction(action, b1, b2, 0);
}

// The actor's 0x1025BE80 (its puppet's action not playing, 0x10273350; true without a puppet) and
// 0x1025BEC0 (its PlayAction pending, 0x10273500; false without)
bool notPlaying(PlayableActor& actor, i32 action) {
    return !actor.puppet() || actor.puppet()->actions().notPlaying(action);
}

bool pending(PlayableActor& actor, i32 action) { return actor.puppet() && actor.puppet()->actions().pending(action); }

// A reference that still holds its object (+8 > 0, +4)
OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void BehaviourDeepWater::enter(bool) {
    // 0x100F8AF0
    PlayableActor& actor = *actor_;
    puppet_ = mainPuppet(actor);  // vt+0xA8(0)
    if (puppet_) puppet_->deepWaterSet(true);  // 0x102722B0
    actor.lowerWeapon(kDeepWaterLowerSpeed);  // 0x100E5A40(1.5)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 BehaviourDeepWater::update(f32, bool abort) {
    // 0x10105900
    PlayableActor& actor = *actor_;
    i32 result = kRunning;
    switch (state_) {
        case 0:
            // The weapon away (0x100E6D30): the bag taken out (the lift's take-out), and the backpack
            // object (the puppet's vt+0x1B8, 0x10072380: m_BackpackTemplate's copy) rendered and
            // linked to RightProp1 (0x10272150, no offset), kept (+0xC) unless it already is
            if (actor.loweredOrNone()) {
                play(actor, kLiftTakeOut, true, false);
                state_ = 1;
                if (!resolve(bag_))
                    if (auto* human = dynamic_cast<HumanPuppet*>(puppet_))
                        if (OBJ* backpack = human->backpackObject()) {
                            g_AIFunctionTable->OBJ_ControlRenderSet(backpack, 1);
                            bagLink_ = puppet_->boneLink(backpack, kRightProp1, nullptr);
                            bag_ = g_AIFunctionTable->OBJ_ObjRefGet(backpack);
                        }
            }

            break;
        case 1:
            // The take-out played (the puppet of kind 0's 0x10273500 / 0x10273350)
            if (Puppet* kindZero = mainPuppet(actor);
                kindZero && !kindZero->actions().pending(kLiftTakeOut) && kindZero->actions().notPlaying(kLiftTakeOut))
                state_ = 2;

            break;
        case 2: {
            // No deeper than 1.08 m (0x10273F90 on the puppet of kind 0): the bag put back (the
            // take-in); else held, still (Wait) or, faster than 0.05 m/s on the ground (the actor's
            // vt+0x6C, vt+0xCC), walking (Move), asked again when another action plays or the one
            // it plays has ended
            Puppet* kindZero = mainPuppet(actor);
            if (!(kindZero && kindZero->waterDepthOver(kBagPutBackDepth))) {
                play(actor, kLiftTakeIn, true, false);
                state_ = 3;
                break;
            }

            const bool onGround = actor.puppet() && actor.puppet()->onGround();  // vt+0xCC (0x100542A0)
            const i32 wanted = (kBagWalkingSpeed < actor.speed() && onGround) ? kLiftMove : kLiftWait;
            const i32 current = actor.puppet() ? actor.puppet()->actions().action() : -1;  // +0xBC +0xE8

            if (current != wanted ||
                (notPlaying(actor, current) && !pending(actor, current) && notPlaying(actor, wanted)))
                play(actor, wanted, true, false);
            break;
        }
        case 3:
            if (Puppet* kindZero = mainPuppet(actor);
                kindZero && !kindZero->actions().pending(kLiftTakeIn) && kindZero->actions().notPlaying(kLiftTakeIn))
                result = kDone;
            break;
        default:
            break;
    }

    if (abort) result = kAborted;
    return result;
}

void BehaviourDeepWater::exit(bool) {
    // 0x100FA660
    PlayableActor& actor = *actor_;
    if (puppet_) {
        if (OBJ* backpack = resolve(bag_)) {
            g_AIFunctionTable->OBJ_ControlRenderSet(backpack, 0);
            if (bagLink_ != -1) puppet_->boneUnlink(bagLink_);  // 0x102722D0
            bag_ = nullptr;
        }

        puppet_->deepWaterSet(false);  // 0x102722C0
    }

    actor.raiseWeapon(true);  // 0x100E5870(1)
}

namespace {

// (kSnapBox1: the ladder's, above)

// The pull's actions (HumanFPSActionKit: 360 Interaction_Pull_Right_Begin, 361 _Loop (custom flags
// 0xF000: the magic box moves the body, 2 m to its left over 1.167 s), 362 _End; 363..365 the
// same _Left_ ones, to its right)
constexpr i32 kRightBegin = 0x168, kRightLoop = 0x169, kRightEnd = 0x16A;
constexpr i32 kLeftBegin = 0x16B, kLeftLoop = 0x16C, kLeftEnd = 0x16D;

// The commode's numbers: the lock type of a commode (rabbids::DoorBlocker type 5), the weapon's lowering speed
// (0x100E5A40 at 1.0), the sound kit's class (OBJ_MDFGet class 0x16) with its two items (GPE_Shelves_Wood_Move_Start
// and _Move_Lp: docs/gpe/commodes.md) and the view's pitch rate toward the callback's point (π rad/s)
constexpr i32 kLockTypeCommode = 5;
constexpr f32 kCommodeLowerSpeed = 1.0f;
constexpr i64 kSoundKitClass = 0x16;
constexpr i64 kSoundItemMoveStart = 1;
constexpr i64 kSoundItemMoveLoop = 2;
constexpr f32 kPitchRate = 3.1415927f;

// (nonNull: the ladder's, above, which the three files each had)

f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// The lock's door's AI (0x100A6800 on the lock's +0x3D8, 0x100F6650)
Door* doorOf(const DoorBlocker* lock) {
    OBJ* doorObject = lock->doorObject();
    return doorObject ? instanceOf<Door>(doorObject) : nullptr;
}

}  // namespace

OBJ* BehaviourCommode::commode() const {
    // 0x100F6570
    return lock_ && lock_->type() == kLockTypeCommode ? lock_->blocker() : nullptr;
}

bool BehaviourCommode::right() const {
    // (0x10101A60's choices: in place, side 1 the left ones; aside, side 1 the right ones)
    return lock_->on() ? lock_->commodeSide() != 1 : lock_->commodeSide() == 1;
}

void BehaviourCommode::enter(bool) {
    // 0x100F7E80: the weapon lowered (0x100E5A40 at 1.0), the commode's sound kit (OBJ_MDFGet class
    // 0x16), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0) -> 0x100130C0)
    PlayableActor& actor = *actor_;
    state_ = 0;
    actor.lowerWeapon(kCommodeLowerSpeed);
    kit_ = nullptr;
    loopSound_ = 0;
    if (OBJ* commodeObject = commode()) kit_ = g_AIFunctionTable->OBJ_MDFGet(commodeObject, kSoundKitClass, 0);
    if (HumanPuppet* puppet = actor.puppet()) puppet->softColGet()->excludedSet(kSoftColExcludedBits, 0);
    // ours (co-op, coop.md 12.57): the door held for the pull on every machine of the session
    if (Door* door = lock_ ? doorOf(lock_) : nullptr; door && CoopLink::active()) {
        door->pullSet(true);
        CoopLink::doorPullTell(*door, true);
        pullTold_ = true;
    }
}

i32 BehaviourCommode::update(f32 dt, bool abort) {
    // 0x10101A60: 3 whenever aborted. [I] Without its lock, callback or commode (the DLL
    // dereferences them): failed
    if (!lock_ || !callback_ || !commode() || !actor_->puppet()) return abort ? kAborted : kFailed;

    i32 result = kRunning;
    if (state_ == 0)
        result = approach(dt);
    else if (state_ == 1)
        result = pull();
    else if (state_ == 2)
        result = leave();
    if (abort) return kAborted;

    return result;
}

i32 BehaviourCommode::approach(f32 dt) {
    // State 0 (0x10101D76)
    PlayableActor& actor = *actor_;
    HumanPuppet& puppet = *actor.puppet();
    OBJ* commodeObject = commode();
    const bool noReach = !callback_->reachPosition();  // vt+0xA0 (1 on every commode)
    const i32 playing = puppet.actions().action();  // the puppet's +0xE8
    const f32 synchroOffset = lock_->commodeSynchroOffset();  // +0x64

    // The door's zombie damage cleared (D+0x644, D+0x640), every frame of the push
    Door* door = doorOf(lock_);
    if (door) door->damageClear();
    if (playing != kRightBegin && playing != kLeftBegin) {
        // Arrived (the actor's object within 0.316 m of the stand point: the callback's point 0.4 m
        // past the synchro offset back from the commode's sight, at the door's height) with the
        // last action over (the weapon's lowering): the begin and the Move_Start sound (item 1)
        if (puppet.actions().notPlaying(playing)) {  // 0x1025BE80
            const Gear::Vec3 point = callback_->point();  // vt+0x70
            const f32 doorZ = callback_->object->posGet().z;  // the template's object: the door
            const Gear::Vec3 sight = commodeObject->sightGet();
            const f32 backOff = synchroOffset + 0.4f;
            const Gear::Vec3 standPoint{point.x - sight.x * backOff, point.y - sight.y * backOff,
                                        doorZ - sight.z * backOff};
            const Gear::Vec3 actorPos = actor.object->posGet();
            const f32 dx = actorPos.x - standPoint.x;
            const f32 dy = actorPos.y - standPoint.y;
            const f32 dz = actorPos.z - standPoint.z;

            if ((dy * dy + dx * dx) + dz * dz < kArrivedDistanceSquared) {
                beginFrames_ = 0;
                puppet.playAction(right() ? kRightBegin : kLeftBegin, false, true, 0);  // 0x1025BF60(b, 0, 1)
                if (kit_) g_AIFunctionTable->SND_Play(kit_, kSoundItemMoveStart, commodeObject, 0);
            }
        }
    }

    if (noReach) return kRunning;
    if (playing == kRightBegin || playing == kLeftBegin) {
        begin();
        return kRunning;
    }

    // The walk to the stand point: the callback's point brought down by its height (vt+0x60), the
    // synchro offset and 0.4 m back from the commode's sight, facing that sight with the frame's up
    const f32 backOff = synchroOffset + 0.4f;
    const Gear::Vec3 sight = commodeObject->sightGet();
    Gear::Vec3 point = callback_->point();

    point.z = point.z - callback_->pointHeight();
    const Gear::Vec3 standPoint{point.x - backOff * sight.x, point.y - backOff * sight.y, point.z - backOff * sight.z};
    Gear::Vec3 sideAxis{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(sight.z) - 1.0f)) {
        const f32 negX = sight.x * -1.0f;
        const f32 invLength = 1.0f / std::sqrt(negX * negX + sight.y * sight.y);
        sideAxis = {invLength * sight.y, invLength * negX, invLength * 0.0f};
    }

    const Gear::Vec3 upAxis{sideAxis.y * sight.z - sideAxis.z * sight.y, sideAxis.z * sight.x - sideAxis.x * sight.z,
                            sideAxis.x * sight.y - sideAxis.y * sight.x};

    // The view pitches toward 0.2 m above the callback's point (from the eye) at most π rad/s, about
    // the actor's X
    const Gear::Vec3 callbackPoint = callback_->point();
    const Gear::Vec3 eye = actor.eye();  // vt+0x5C
    Gear::Vec3 toPoint{callbackPoint.x - eye.x, callbackPoint.y - eye.y, (callbackPoint.z + 0.2f) - eye.z};
    Gear::Vec3 currentLook = puppet.look();  // 0x10024220: the puppet's vt+0xFC

    if (nonNull(toPoint)) {
        const f32 wantedZ =
            toPoint.z / std::sqrt((toPoint.y * toPoint.y + toPoint.x * toPoint.x) + toPoint.z * toPoint.z);
        const f32 pitchDiff = std::asin(currentLook.z) - std::asin(wantedZ);

        if (1e-07f < std::fabs(pitchDiff)) {
            const Gear::Vec3 actorX = actor.object->xAxisGet();  // the actor object's vt+0x24
            currentLook = rotateCW(currentLook, moveToward0(pitchDiff, dt * kPitchRate), actorX);  // FUN_103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (0 on every commode; below 0 the current speed's), cruising at the maximum
    f32 arriveRatio = callback_->approachSpeedRatio();  // vt+0x64
    if (arriveRatio < 0.0f) arriveRatio = actor.maxSpeed() <= 0.0001f ? 0.0f : actor.speed() / actor.maxSpeed();

    EntityCommand command;
    CommandSpeed arrive;
    arrive.factor2(arriveRatio);
    command.goTo(standPoint, kGoToTolerance, arrive);  // 0x1025A420
    command.speed.factor2(1.0f);
    command.sight.direction(sight);
    command.sight.up = upAxis;  // 0x1025A4A0
    command.look.direction(currentLook);
    actor.commandSubmit(command);  // 0x1025B880

    return kRunning;
}

void BehaviourCommode::begin() {
    // State 0 while the begin plays (0x10102419): SnapBox1's world matrix kept the first two frames
    // (+0x14, not read again); from the third, the body placed every frame so that SnapBox1 lands
    // on the commode's matrix, less the synchro offset along its sight (a command to there and the
    // puppet's placement, vt+0xD8). Once the begin has played: the loop, the door closed fast when
    // the commode is to go in front of an open one, the Move_Lp sound (item 2), the follow hooked
    // on the puppet's update, the commode out of the puppet's collision, state 1.
    PlayableActor& actor = *actor_;
    HumanPuppet& puppet = *actor.puppet();
    OBJ* commodeObject = commode();
    const Gear::Mat4 bodyMatrix = puppet.matrix();  // vt+0x3C
    Gear::Mat4 commodeMatrix;

    commodeObject->matrixGetM44(&commodeMatrix);
    const Gear::Mat4 snapWorld = bodyMatrix * puppet.boneOrIdentity(kSnapBox1);  // 0x10273E90, then 0x10012790(B, Mp)
    if (beginFrames_ < 2) {
        snapStart_ = snapWorld;  // 0x10044650
    } else {
        // Mp · Sw⁻¹ · Ms in the DLL's rows (0x1005F560, 0x10012790 twice); the inverse is the
        // DLL's, inverseRows
        const Gear::Mat4 placed = commodeMatrix * inverseRows(snapWorld) * bodyMatrix;
        const f32 synchroOffset = lock_->commodeSynchroOffset();
        const Gear::Vec3 sight = commodeObject->sightGet();
        const Gear::Vec3 pos{placed.at(0, 3) - sight.x * synchroOffset, placed.at(1, 3) - sight.y * synchroOffset,
                             placed.at(2, 3) - sight.z * synchroOffset};
        const Gear::Vec3 sightAxis{placed.at(0, 1), placed.at(1, 1), placed.at(2, 1)};
        const Gear::Vec3 upAxis{placed.at(0, 2), placed.at(1, 2), placed.at(2, 2)};
        EntityCommand command;

        command.goToValue(pos, kGoToTolerance, 0.0f);  // 0x1025A460
        command.sight.direction(sightAxis);
        command.sight.up = upAxis;
        command.look.direction(sightAxis);
        actor.commandSubmit(command);

        // The placement's block (0x100909D0): the command's target (0x10259B90), sight, up and look
        SteeringTarget target;
        target.pos = command.targetPos;
        target.dir = sightAxis;
        target.up = upAxis;
        target.look = sightAxis;
        if (puppet.actions().notPlaying(puppet.actions().action())) {  // 0x10273350 on +0xE8
            puppet.playAction(right() ? kRightLoop : kLeftLoop, false, true, 0);
            if (!lock_->on()) {
                // 0x100A7580, 0x10155FE0(the actor's +0x328, 1)
                Door* door = doorOf(lock_);
                if (door && door->openOrHidden()) door->closeFast(true);
            }

            if (kit_) loopSound_ = g_AIFunctionTable->SND_Play(kit_, kSoundItemMoveLoop, commodeObject, 0);
            puppet.updateDelegateSet(this, &followThunk);  // 0x10090BA0(this, 0x10106CB0)
            puppet.unColAdd(commodeObject);  // 0x10272350
            target.f51 = true;  // placed, not moved
            state_ = 1;
        }

        puppet.place(target);  // vt+0xD8
    }

    beginFrames_++;
}

void BehaviourCommode::follow() {
    // 0x10106CB0 (the puppet's update delegate, first in its update: after its DYN's apply, before
    // its action kit's): while the loop plays, the commode's position SnapBox1's (its owner matrix
    // through the puppet's object's) moved by the synchro offset along the puppet's Y, the
    // commode's own height kept; its sight stays. The original reuses the point's world z for its
    // local z when it computes x and y (a register reused): reproduced (docs/known-bugs.md #39;
    // nothing with the body upright).
    HumanPuppet& puppet = *actor_->puppet();
    const i32 playing = puppet.actions().action();
    if (playing != kRightLoop && playing != kLeftLoop) return;

    OBJ* commodeObject = commode();
    if (!commodeObject) return;

    const Gear::Mat4 puppetMatrix = puppet.matrix();  // vt+0x3C
    const f32* P = puppetMatrix.m;
    const Gear::Mat4 bone = puppet.boneOrIdentity(kSnapBox1);
    const f32* B = bone.m;
    const f32 z = ((P[6] * B[13] + P[2] * B[12]) + P[10] * B[14]) + P[14];
    const f32 y13 = B[13] + lock_->commodeSynchroOffset();
    const f32 x = ((P[4] * y13 + P[0] * B[12]) + P[8] * z) + P[12];
    const f32 y = ((P[5] * y13 + P[1] * B[12]) + P[9] * z) + P[13];
    const Gear::Vec3 to{x, y, commodeObject->posGet().z};

    commodeObject->posSet(&to);  // vt+0x1C
}

i32 BehaviourCommode::pull() {
    // State 1 (0x10101AFC): the destination, aside (+0x424) for a commode in place, else the door's
    // interaction point (0x100F65B0), less the commode's sight (a unit vector taken from a point:
    // docs/known-bugs.md #40); done when the actor's object passed it across its own X the way the
    // loop goes (the right loop, 361, moves to its left)
    PlayableActor& actor = *actor_;
    HumanPuppet& puppet = *actor.puppet();
    Door* door = doorOf(lock_);

    if (!door) {
        state_ = 2;
        return kRunning;
    }

    door->damageClear();
    const Gear::Vec3 destination = lock_->on() ? lock_->offPosition() : door->callback().point();
    const f32 doorZ = callback_->object->posGet().z;
    const Gear::Vec3 sight = commode()->sightGet();
    const Gear::Vec3 target{destination.x - sight.x, destination.y - sight.y, doorZ - sight.z};
    const Gear::Vec3 actorX = actor.object->xAxisGet();
    const Gear::Vec3 actorPos = actor.object->posGet();
    const f32 side =
        ((target.y - actorPos.y) * actorX.y + (target.x - actorPos.x) * actorX.x) + (target.z - actorPos.z) * actorX.z;
    const i32 playing = puppet.actions().action();

    if ((side < 0.0f && playing == kLeftLoop) || (0.0f < side && playing == kRightLoop)) {
        puppet.playAction(right() ? kRightEnd : kLeftEnd, false, true, 0);
        if (loopSound_) {
            g_AIFunctionTable->SND_InstanceStop(loopSound_);
            loopSound_ = 0;
        }

        state_ = 2;
        return kRunning;
    }

    // A loop that played out starts again
    if (puppet.actions().notPlaying(playing)) puppet.playAction(right() ? kRightLoop : kLeftLoop, false, true, 0);
    return kRunning;
}

i32 BehaviourCommode::leave() {
    // State 2 (0x10101A8B): done once neither end is asked for nor playing; the lock used and
    // succeeded (+0x3E1, +0x3D5), which switches it once the use is over (0x1016C0C0)
    const PuppetActions& actions = actor_->puppet()->actions();
    if (actions.pending(kRightEnd) || !actions.notPlaying(kRightEnd)) return kRunning;  // 0x1025BEC0, 0x1025BE80
    if (actions.pending(kLeftEnd) || !actions.notPlaying(kLeftEnd)) return kRunning;
    lock_->pushDone();

    return kDone;
}

void BehaviourCommode::exit(bool aborted) {
    // 0x100F9E30: an aborted push's loop sound stopped; the follow unhooked (+0x220 = +0x228 = 0);
    // the commode in the puppet's collision again (0x102724B0); the weapon raised (0x100E5870(1));
    // the use over (vt+0xCC); the soft collision's bits back (vt+0xE0(0, 6))
    PlayableActor& actor = *actor_;
    HumanPuppet* puppet = actor.puppet();
    if (aborted && loopSound_) {
        g_AIFunctionTable->SND_InstanceStop(loopSound_);
        loopSound_ = 0;
    }

    if (puppet) {
        puppet->updateDelegateSet(nullptr, nullptr);
        if (lock_) puppet->unColRemove(commode());
    }

    actor.raiseWeapon(true);
    if (callback_) callback_->endUse(aborted);
    if (puppet) puppet->softColGet()->excludedSet(0, kSoftColExcludedBits);
    if (Door* door = pullTold_ && lock_ ? doorOf(lock_) : nullptr) {  // ours (co-op): and let go
        door->pullSet(false);
        CoopLink::doorPullTell(*door, false);
    }
    pullTold_ = false;
}

}  // namespace Rabbids
