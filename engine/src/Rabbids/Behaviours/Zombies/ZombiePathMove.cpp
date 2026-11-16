// ZombiePathMove: the zombies' path follower, BehaviourPathMove (slot 0x11, kBehaviourPathMove; the chase 0x1D and the
// move-and-play 0x17 of ZombiePursuit derive from it). This file holds the path itself: asking navigation for a path
// to the command's target (request), the next waypoint (fetch, advance), the turn on the spot from a standstill
// (turnStart, turnUpdate), the command it submits each frame (command), the arrival and stuck checks (follow) and the
// update that runs them. The navigation links on the path (a link's claim, its crossing, the door's bash) are in
// ZombiePathMoveLinks.cpp, the same class's second source.
// Was: behaviour_path_move.h / behaviour_path_move.cpp.
// Specified by: docs/gameplay/zombies.md 6.2, 6.3; docs/known-bugs.md #42; docs/deviations.md T72.
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"

#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Vector.h"

namespace Rabbids {

namespace {

// The target types of an EntityCommand (+0x10) this follower tests (Rabbids/Entity/EntityCommand.h)
constexpr i32 kTargetGoTo = 1;    // a point to go to
constexpr i32 kTargetEntity = 3;  // an entity: its position

// The command's sight type "a direction" (CommandOrientation +0)
constexpr i32 kSightDirection = 1;

// The puppet's default category whose entering action differs (vt+0x124)
constexpr i32 kCategoryWithSecondGeneric = 4;  // [I] the default category whose entering action is generic 1, not 0

// The generic actions (0x1025BCF0 looks them up in the puppet's map)
constexpr i32 kGenericTurnBase = 0x6000000;  // the turn on the spot: + the side (0x100972A0)
constexpr i32 kGenericEnterCategory = 0;     // played to reach the default category
constexpr i32 kGenericEnterCategoryAlt = 1;  // the same for the category kCategoryWithSecondGeneric

// The two cost entries of a path request (0x100A6E50: any link with state bit 8, then bit 4, cost 1000)
constexpr u32 kFilterKindLinkState = 0;      // the entry's kind: a link state (Abi/Navigation.h)
constexpr u32 kFilterAnyLink = 0xFFFFFFFFu;  // the entry's id: every link
constexpr u16 kLinkStateBitFirst = 8;        // [I] the state bit of the first entry (its meaning isn't traced)
constexpr u16 kLinkStateBitSecond = 4;       // [I] the state bit of the second entry
constexpr f32 kLinkStateCost = 1000.0f;

// The tolerances and rates of the path follower (the DLL's immediates)
constexpr f32 kSkipPointDistance = 0.3f;         // fetch (0x100A76B0): points closer than this to the current one go
constexpr f32 kStandstillDot = 0.3f;             // turnStart (0x100A8820): the velocity off the way by this dot
constexpr f32 kTurnScalePerMetre = 0.33333334f;  // turnStart: the turn's time scale is 1 at 3 m (1 / 3 per metre)
constexpr f32 kTurnRate = 3.1415927f;            // turnUpdate (0x100A8A60): pi radians per second
constexpr f32 kWaypointRadius = 0.3f;            // command (0x100A8BA0): the arrival radius of a waypoint
constexpr f32 kNetNodeRadius = 0.05f;            // command: the arrival radius of a NET's node
constexpr f32 kLastWaypointRadius = 0.01f;       // command: the arrival radius of the last point
constexpr f32 kFacingTolerance = 0.008726646f;   // follow (0x100A9B60): 0.5 degrees, in radians
constexpr f32 kStraightFinishDistance = 1.5f;    // follow: within this of the target, the last stretch is straight
constexpr f32 kStuckSpeedFraction = 0.2f;        // follow: under this share of the maximum speed counts as stuck
constexpr f32 kStuckGiveUpTime = 2.0f;           // follow: stuck for this long, the move is aborted
constexpr f32 kRecomputeDelay = 1.0f;            // follow: the target off its radius for this long, a new path
constexpr f32 kBlendNearDistance = 3.0f;         // follow: the steering's share is raised within this of a point
constexpr f32 kWaypointBlendShare = 0.7f;        // follow: the share's cap for a waypoint (1 for a go-to's target)

// A point as the DLL makes a fresh one (0x100A6C30, the request's local_80): zero but the up's
// +0x10 (1) and "rides no actor" (+0x34, 1)
navigation::PathPoint freshPoint(Gear::Vec3 pos) {
    navigation::PathPoint point;
    point.pos = pos;
    point.up = {0, 1, 0};
    point.kind = 0;
    point.isLink = 0;
    point.linkTypeHigh = 0;
    point.linkClientId = 0;
    point.index = 0;
    point.noActor = 1;

    return point;
}

bool same(Gear::Vec3 first, Gear::Vec3 second, f32 tolerance) {
    return std::fabs(first.x - second.x) <= tolerance && std::fabs(first.y - second.y) <= tolerance &&
           std::fabs(first.z - second.z) <= tolerance;
}

}  // namespace

BehaviourPathMove::~BehaviourPathMove() {
    if (path_) path_->release();
}

Actor& BehaviourPathMove::actor() const { return *owner_; }

BaseEnemy_Puppet* BehaviourPathMove::puppet() const {
    // the actor's vt+0xA4
    return owner_ ? dynamic_cast<BaseEnemy_Puppet*>(owner_->puppet()) : nullptr;
}

void BehaviourPathMove::configure(const EntityCommand& command, i32 speedCategory, bool run) {
    // 0x100A7E00
    command_.reset();
    command_.merge(command);
    speedCategory_ = speedCategory;
    run_ = run;
}

void BehaviourPathMove::enter(bool) {
    // 0x100A77E0
    if (BaseEnemy_Puppet* enemyPuppet = puppet()) {
        enemyPuppet->speedCategorySet(speedCategory_);  // 0x100D01D0
        enemyPuppet->steeringMutable().running = run_;  // +0x4BE: the steering's +0x20E
        enemyPuppet->playAction(-1, true, false, 0);    // vt+0x128
    }

    action_ = -1;  // (+0x2F0 −1, +0x2F8 0)
    outcome_ = kRunning;

    // (an actor whose AI is class 0xCC86324C gets +0xF22 = 0: not a zombie's)
    request();  // 0x100A6E50
}

void BehaviourPathMove::exit(bool) {
    // 0x100A78A0
    Actor& ownerActor = actor();
    ownerActor.crossingSet(false, false);  // 0x102559D0(0, 0)
    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (enemyPuppet) enemyPuppet->commandedSet(false);  // +0x1F0
    release();                                          // 0x100A7D10: the link let go
    if (path_) {
        path_->release();
        path_ = nullptr;
    }

    if (-1 < action_) {
        if (enemyPuppet) enemyPuppet->stopAction(action_);  // 0x1025BFC0
        action_ = -1;
    }

    netAction_ = -1;  // 0x100A78A0 stops +0x2F4 only, not the copy at +0x2EC
    if (enemyPuppet && enemyPuppet->category(kCategoryClimbing)) {
        enemyPuppet->categorySet(kCategoryGround);  // a climbing puppet back to 2 (vt+0x120)
    }
}

void BehaviourPathMove::request() {
    // 0x100A6E50
#pragma clang fp contract(off)
    Actor& ownerActor = actor();
    submittedCommand_.reset();
    submittedCommand_.merge(command_);
    const Gear::Vec3 start = ownerActor.object->posGet();
    pathRequest_.start = start;  // +0x1A4
    if (command_.targetType == kTargetEntity) {
        // The command resolved from the actor (0x1025A5E0: its position, sight, eye and look,
        // its maximum speed); an entity that is a playable actor would give its approach point
        // (vt+0x1C8, 0x100DF400): its position, or near its ladder's ends while on one ([I] the
        // ladder case isn't mirrored, so the point is the position and nothing changes)
        const Gear::Vec3 sight = ownerActor.object->sightGet();
        const Gear::Vec3 look = ownerActor.puppet() ? ownerActor.puppet()->look() : sight;
        submittedCommand_.resolve(start, sight, ownerActor.eye(), look, ownerActor.maxSpeed());
    }

    pathRequest_.dest = submittedCommand_.targetPosition();                 // +0x1BC (0x10259B90 on +0xD0)
    pathRequest_.layer = ownerActor.pathFindLayer();                        // +0x1DD: m_PathFindLayer
    pathRequest_.areaMask = ownerActor.pathAreaMask();                      // +0x1DC: vt+0xF4
    pathRequest_.partial = 0;                                               // +0x1DE
    pathRequest_.linkTypeLow = ownerActor.pathLinkTypes() | kLinkTypeWalk;  // +0x1E4: vt+0xF0 | 1

    // The two cost entries (+0x1F0: any link with state bit 8, then 4, cost 1000)
    linkCostFilter_[0] = {kFilterKindLinkState, kFilterAnyLink, kLinkStateBitFirst, kLinkStateCost};
    linkCostFilter_[1] = {kFilterKindLinkState, kFilterAnyLink, kLinkStateBitSecond, kLinkStateCost};
    pathRequest_.filter = linkCostFilter_.data();
    pathRequest_.filterCount = 2;
    hasNextPoint_ = false;
    currentPoint_ = freshPoint(start);
    waypoint_ = previousWaypoint_ = start;
    previousIsLink_ = currentIsLink_ = false;
    release();  // 0x100A7D10
    if (!path_ && g_navigation_Interface) path_ = g_navigation_Interface->pathNew();  // vt+0xC
    complete_ = false;

    if (path_) {
        pathRequest_.radius = 0.5f;  // +0x1D4
        const i32 result = path_->compute(&pathRequest_);
        hasNextPoint_ = path_->hasPath() && path_->pointFirst(&nextPoint_);
        complete_ = hasNextPoint_ && result == 0;
        if (!complete_) {
            // Again, partial, with the full distance as the ends' radius
            pathRequest_.partial = 1;
            const f32 dy = pathRequest_.dest.y - start.y;
            const f32 dx = pathRequest_.dest.x - start.x;
            const f32 dz = pathRequest_.dest.z - start.z;

            pathRequest_.radius = std::sqrt(dy * dy + dx * dx + dz * dz);
            path_->compute(&pathRequest_);
            hasNextPoint_ = path_->hasPath() && path_->pointFirst(&nextPoint_);
        }
    }

    // No point: straight at the destination
    if (!hasNextPoint_) nextPoint_ = freshPoint(pathRequest_.dest);
    if (same(start, pathRequest_.dest, 1e-07f)) outcome_ = kDone;
    morePoints_ = true;
    crossingState_ = kCrossingFollow;
    action_ = -1;
    netAction_ = -1;  // +0x2EC; the NET's list, +0x298 and +0x2A0 cleared, +0x2D0 = 1: no NET
    linkStep_ = 0;
    linkType_ = -1;
    netNodes_.clear();
    netCurrent_ = netNext_ = nullptr;
    advance();
    if (morePoints_ && currentPoint_.isLink != 1) {
        advance();
        turnStart();
    }
}

void BehaviourPathMove::fetch() {
    // 0x100A76B0: the next point, skipping those within 0.3 m of the current one (no links)
#pragma clang fp contract(off)
    if (hasNextPoint_) {
        do {
            hasNextPoint_ = path_ && path_->hasPath() && path_->pointNext(&nextPoint_);
            if (!hasNextPoint_ || currentPoint_.isLink != 0 || nextPoint_.isLink != 0) break;
            const f32 dy = nextPoint_.pos.y - currentPoint_.pos.y;
            const f32 dx = nextPoint_.pos.x - currentPoint_.pos.x;
            const f32 dz = nextPoint_.pos.z - currentPoint_.pos.z;

            if (!(std::sqrt(dy * dy + dx * dx + dz * dz) < kSkipPointDistance)) break;
        } while (true);
    }

    morePoints_ = hasNextPoint_;
}

void BehaviourPathMove::advance() {
    // 0x100A7E40: a NET's node object at +0x298 takes priority over the next path point.
    atLinkStart_ = false;  // +0x2BC
    if (netCurrent_) {
        if (currentPoint_.isLink == 1 && !claim()) {
            outcome_ = kFailed;
            return;
        }

        netAdvance();
        command();
        return;
    }

    if (crossingState_ == kCrossingFollow) {
        // At a point that starts a link: claimed, else failed; then crossed (ZombiePathMoveLinks.cpp)
        if (currentPoint_.isLink == 1) {
            if (!claim()) {  // 0x100A8720
                outcome_ = kFailed;
                return;
            }

            linkStart();
        }

        if (crossingState_ == kCrossingFollow) {
            previousWaypoint_ = waypoint_;
            previousIsLink_ = currentIsLink_;
            currentPoint_ = nextPoint_;
            fetch();
            currentIsLink_ = currentPoint_.isLink == 1;
            if (currentPoint_.isLink == 1) linkSkipOpen();
        }
    }

    if (!netNodes_.empty()) netAdvance();
    command();  // 0x100A8BA0
}

void BehaviourPathMove::turnStart() {
    // 0x100A8820: from a standstill (the velocity off the way to the waypoint, dot < 0.3), a turn
    // on the spot (crossing state 2)
#pragma clang fp contract(off)
    Actor& ownerActor = actor();
    const Gear::Vec3 pos = ownerActor.object->posGet();
    const f32 dx = waypoint_.x - pos.x;
    const f32 dy = waypoint_.y - pos.y;
    Gear::Vec3 direction{dx, dy, 0.0f};

    if (kEpsilon < std::fabs(dx) || kEpsilon < std::fabs(dy)) {
        const f32 length = std::sqrt(dx * dx + dy * dy);
        const f32 inverseLength = 1.0f / length;
        f32 scale = length * kTurnScalePerMetre;

        direction = {inverseLength * dx, inverseLength * dy, inverseLength * 0.0f};
        if (1.0f - scale < 0.0f) scale = 1.0f;
        turnScale_ = scale;
    } else {
        direction = ownerActor.object->sightGet();
        turnScale_ = 0.0f;
    }

    const Gear::Vec3 velocity = ownerActor.velocity();  // vt+0x70
    if (!(direction.y * velocity.y + velocity.x * direction.x + velocity.z * direction.z < kStandstillDot)) return;
    crossingState_ = kCrossingTurn;
    i32 generic = kGenericTurnBase;
    turnTotal_ = 0.0f;
    turnLeft_ = 0.0f;
    turnBlend_ = 1.0f;
    auto* bunny = dynamic_cast<BunnyActor*>(&ownerActor);
    if (0 < speedCategory_ || (bunny && bunny->runningRage()) || ownerActor.blocked(true, false, false)) {
        generic = bunny ? bunny->turnGeneric(direction, false, &turnTotal_, &turnLeft_) : -1;  // 0x100972A0
        if (turnTotal_ == 0.0f) {
            turnBlend_ = 1.0f;
        } else {
            const f32 angle = turnLeft_;
            turnLeft_ = 0.0f;
            turnBlend_ = angle / turnTotal_;
        }
    }

    BaseEnemy_Puppet* enemyPuppet = puppet();
    action_ = enemyPuppet ? enemyPuppet->genericLookup(generic) : -1;  // 0x1025BCF0
    if (action_ == -1) {
        turnLeft_ = 0.0f;
        return;
    }

    enemyPuppet->playAction(action_, false, false, 0);  // 0x1025BF60
}

void BehaviourPathMove::turnUpdate(f32 dt) {
    // 0x100A8A60: over once the turn's action has ended or left its first item (0x1025BD70), and
    // the angle left is turned
#pragma clang fp contract(off)
    BaseEnemy_Puppet* enemyPuppet = puppet();
    bool done = true;
    if (enemyPuppet && !enemyPuppet->actions().notPlaying(action_)) {
        // 0x1025BD70: the current item of the puppet's kit action, −1 when it has none
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        MDF* kit = enemyPuppet->actions().kit();
        const i64 kitAction = enemyPuppet->actions().kitAction();
        i64 item = -1;

        if (kit && ai.ACT_ActionExists(kit, kitAction) && 0 < ai.ACT_ActionItemsNbGet(kit, kitAction)) {
            item = ai.ACT_ItemCurGet(kit);
        }

        done = item != 0;
    }

    if (enemyPuppet) {
        if (turnLeft_ == 0.0f) {
            if (turnBlend_ != 1.0f) enemyPuppet->steeringMutable().mbTurnBlendSet(turnBlend_);  // vt+0xD4 +0x234
        } else {
            const f32 angleLeft = turnLeft_;
            f32 step = dt * kTurnRate;
            if (std::fabs(angleLeft) - dt * kTurnRate < 0.0f) step = std::fabs(angleLeft);
            const f32 sign = angleLeft < 0.0f ? -1.0f : 1.0f;
            turnLeft_ = angleLeft - sign * step;
            enemyPuppet->pendingTurnSet(sign * step);  // +0xE0
            if (turnLeft_ != 0.0f) done = false;
        }

        enemyPuppet->steeringMutable().mbTimeScaleSet(turnScale_);  // vt+0xD4 +0x238
    }

    if (done) {
        crossingState_ = kCrossingFollow;
        action_ = -1;
    }
}

void BehaviourPathMove::command() {
    // 0x100A8BA0 without a link
#pragma clang fp contract(off)
    if (command_.targetType == kTargetEntity && !command_.targetEntity()) return;
    Actor& ownerActor = actor();
    submittedCommand_.reset();
    submittedCommand_.merge(command_);
    const Gear::Vec3 pos = ownerActor.object->posGet();
    const Gear::Vec3 sight = ownerActor.object->sightGet();
    if (command_.targetType == kTargetEntity) {
        const Gear::Vec3 look = ownerActor.puppet() ? ownerActor.puppet()->look() : sight;
        submittedCommand_.resolve(pos, sight, ownerActor.eye(), look, ownerActor.maxSpeed());
    }

    if (!morePoints_ && netNodes_.empty() && command_.targetType == kTargetEntity) {
        commandStraightAtEntity(pos, sight);
    } else {
        commandRefreshWaypoints(pos);
        commandGoToWaypoint();
        commandSight(pos, sight);
    }

    commandSide(pos);
}

void BehaviourPathMove::commandStraightAtEntity(const Gear::Vec3& pos, const Gear::Vec3& sight) {
    // 0x100A8BA0, no more points: straight at the entity, facing it with m_IsAlwaysLookingAtTarget
#pragma clang fp contract(off)
    waypoint_ = command_.targetPosition();
    if (actor().alwaysLookingAtTarget()) {
        Gear::Vec3 toTarget{waypoint_.x - pos.x, waypoint_.y - pos.y, waypoint_.z - pos.z};
        if (std::fabs(toTarget.x) <= kEpsilon && std::fabs(toTarget.y) <= kEpsilon &&
            std::fabs(toTarget.z) <= kEpsilon) {
            toTarget = sight;
        }

        const f32 inverseLength =
            1.0f / std::sqrt(toTarget.y * toTarget.y + toTarget.x * toTarget.x + toTarget.z * toTarget.z);
        submittedCommand_.sight.direction(
            {inverseLength * toTarget.x, inverseLength * toTarget.y, inverseLength * toTarget.z});
    }

    nextWaypoint_ = waypoint_;
}

void BehaviourPathMove::commandRefreshWaypoints(const Gear::Vec3& pos) {
    // 0x100A8BA0: the points again from the path when its navmesh rides an actor (+0x234 / +0x26C
    // clear), the waypoints from them (or from the NET's nodes), a NET action's offset on the current one
#pragma clang fp contract(off)
    if (path_ && path_->hasPath()) {
        if (!currentPoint_.noActor) path_->pointGet(currentPoint_.index, &currentPoint_);
        if (!nextPoint_.noActor) path_->pointGet(nextPoint_.index, &nextPoint_);
    }

    waypoint_ = netCurrent_ ? netCurrent_->posGet() : currentPoint_.pos;
    nextWaypoint_ = netNext_ ? netNext_->posGet() : nextPoint_.pos;
    if (netCurrent_ && netAction_ >= 0) commandNetOffset(pos);
}

void BehaviourPathMove::commandNetOffset(const Gear::Vec3& pos) {
    // 0x100A8BA0: a NET action's MagicBox end offsets the target while its
    // entry/exit animation moves the actor. Steps 1/2 back away from the
    // link; the other steps back along the incoming waypoint segment.
#pragma clang fp contract(off)
    Gear::Vec3 magicBoxEnd{};
    if (BaseEnemy_Puppet* enemyPuppet = puppet()) {
        if (MDF* kit = enemyPuppet->actions().kit()) {
            g_AIFunctionTable->ACT_MBFinalPosGet(kit, netAction_, 0, &magicBoxEnd);
        }
    }

    if (linkStep_ == kNetStepEnterUp || linkStep_ == kNetStepEnterDown) {
        const Gear::Vec3 linkDirection = linkDir();  // 0x100A75A0
        waypoint_ = {waypoint_.x - linkDirection.x * magicBoxEnd.y, waypoint_.y - linkDirection.y * magicBoxEnd.y,
                     waypoint_.z - linkDirection.z * magicBoxEnd.y};
    } else {
        const Gear::Vec3 back{previousWaypoint_.x - waypoint_.x, previousWaypoint_.y - waypoint_.y,
                              previousWaypoint_.z - waypoint_.z};
        const f32 length = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);

        if (length > kEpsilon) {
            const Gear::Vec3 backDirection{back.x / length, back.y / length, back.z / length};
            const Gear::Vec3 fromNode{pos.x - waypoint_.x, pos.y - waypoint_.y, pos.z - waypoint_.z};
            const f32 projected = std::fmax(0.0f, fromNode.x * backDirection.x + fromNode.y * backDirection.y +
                                                      fromNode.z * backDirection.z);
            const f32 limit = linkType_ == kLinkTypeLadderB ? magicBoxEnd.z : magicBoxEnd.y;
            const f32 distance = std::fmin(std::fmin(limit, projected), length);  // 0x100A68A0

            waypoint_ = {waypoint_.x + backDirection.x * distance, waypoint_.y + backDirection.y * distance,
                         waypoint_.z + backDirection.z * distance};
        }
    }
}

void BehaviourPathMove::commandGoToWaypoint() {
    // 0x100A8BA0: to the waypoint within 0.3 arriving at the cruise speed, the last within 0.01 stopping
#pragma clang fp contract(off)
    f32 radius = kLastWaypointRadius;
    f32 arriveSpeed = 0.0f;
    if ((morePoints_ || netCurrent_) && (currentPoint_.isLink != 1 || crossingState_ == kCrossingNet)) {
        radius = netCurrent_ ? kNetNodeRadius : kWaypointRadius;
        CommandSpeed cruiseSpeed = command_.speed;  // 0x10259FC0, 0x10259E90
        cruiseSpeed.resolve(actor().maxSpeed());    // 0x1025AA20
        arriveSpeed = cruiseSpeed.value;
    }

    submittedCommand_.goToValue(waypoint_, radius, arriveSpeed);  // 0x1025A460
}

void BehaviourPathMove::commandSight(const Gear::Vec3& pos, const Gear::Vec3& sight) {
    // 0x100A8BA0: the sight, halfway between the way in and the way out (0x10300CA0)
#pragma clang fp contract(off)
    Gear::Vec3 directionIn{waypoint_.x - previousWaypoint_.x, waypoint_.y - previousWaypoint_.y,
                           waypoint_.z - previousWaypoint_.z};
    if (std::fabs(directionIn.x) <= kEpsilon && std::fabs(directionIn.y) <= kEpsilon &&
        std::fabs(directionIn.z) <= kEpsilon) {
        directionIn = sight;
    }

    f32 inverseLength =
        1.0f / std::sqrt(directionIn.y * directionIn.y + directionIn.x * directionIn.x + directionIn.z * directionIn.z);
    directionIn = {directionIn.x * inverseLength, directionIn.y * inverseLength, directionIn.z * inverseLength};
    Gear::Vec3 directionOut{nextWaypoint_.x - waypoint_.x, nextWaypoint_.y - waypoint_.y,
                            nextWaypoint_.z - waypoint_.z};
    if (std::fabs(directionOut.x) <= kEpsilon && std::fabs(directionOut.y) <= kEpsilon &&
        std::fabs(directionOut.z) <= kEpsilon) {
        directionOut = directionIn;
    }

    inverseLength = 1.0f / std::sqrt(directionOut.y * directionOut.y + directionOut.x * directionOut.x +
                                     directionOut.z * directionOut.z);
    directionOut = {directionOut.x * inverseLength, directionOut.y * inverseLength, directionOut.z * inverseLength};
    Gear::Vec3 sightDirection = vecSlerp(directionIn, directionOut, 0.5f, true);
    Gear::Vec3 sightUp{0, 0, 1};  // DAT_1035C0E8

    if (crossingState_ == kCrossingNet && netNodes_.size() >= 2) {
        // 0x100A8BA0: wall and ladder NETs exchange which axis follows the incoming
        // segment. The direction bit was set by the entry leg (0x100A84D1 / 0x100A84E9).
        const bool ascending = netNodes_[1]->posGet().z > netNodes_[0]->posGet().z;
        const Gear::Vec3 planar = netDirection_;
        if (linkType_ == kLinkTypeLadderA) {
            sightDirection = directionIn;
            sightUp = planar * (ascending ? -1.0f : 1.0f);
        } else {
            const f32 sign = ascending ? 1.0f : -1.0f;
            sightDirection = planar * sign;
            sightUp = directionIn * sign;
        }
    } else if (currentPoint_.isLink == 1) {
        // At a link's start: along the link, in the plane (0x100A75A0)
        const Gear::Vec3 linkDirection = linkDir();
        sightDirection = {linkDirection.x, linkDirection.y, 0.0f};
    } else if (actor().alwaysLookingAtTarget() && command_.targetType == kTargetEntity) {
        if (const Entity* targetEntity = command_.targetEntity()) {
            const Gear::Vec3 entityPos = targetEntity->object->posGet();
            const f32 x = entityPos.x - pos.x;
            const f32 y = entityPos.y - pos.y;
            const f32 z = entityPos.z - pos.z;

            if (kEpsilon < std::fabs(x) || kEpsilon < std::fabs(y) || kEpsilon < std::fabs(z)) {
                const f32 inverseToEntity = 1.0f / std::sqrt(y * y + x * x + z * z);
                sightDirection = {x * inverseToEntity, y * inverseToEntity, z * inverseToEntity};
            }
        }
    }

    if (morePoints_ || command_.sight.type != kSightDirection) {
        submittedCommand_.sight.direction(sightDirection);  // 0x1025A4C0
        submittedCommand_.sight.up = sightUp;               // 0x1025A4A0
        submittedCommand_.sight.exact = false;
    }
}

void BehaviourPathMove::commandSide(const Gear::Vec3& pos) {
    // 0x100A8BA0: the side of the way the actor is on: +0x194 (the command's +0xC4, the obstacle avoidance's
    // k) = ± half its distance to the line through the two waypoints, at most 1, positive on its
    // right (its X)
#pragma clang fp contract(off)
    const Gear::Vec3 closest = projectOnLine(pos, previousWaypoint_, waypoint_);  // 0x10300F50
    const Gear::Vec3 offset{pos.x - closest.x, pos.y - closest.y, pos.z - closest.z};
    f32 sideDistance = std::sqrt(offset.y * offset.y + offset.x * offset.x + offset.z * offset.z) * 0.5f;

    if (1.0f - sideDistance < 0.0f) sideDistance = 1.0f;
    const Gear::Vec3 xAxis = actor().object->xAxisGet();  // vt+0x24
    submittedCommand_.fC4 = xAxis.y * offset.y + offset.x * xAxis.x + xAxis.z * offset.z < 0.0f ? sideDistance * -1.0f
                                                                                                : sideDistance * 1.0f;
}

void BehaviourPathMove::follow(f32 dt, bool playing, f32* blend) {
    // 0x100A9B60 without a link
#pragma clang fp contract(off)
    if (!playing && followArrival()) return;

    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (!enemyPuppet) return;
    if (enemyPuppet->category(kCategoryClimbing)) {
        followClimbing();
        return;
    }

    if (playing) return;

    if (followStuck(dt)) return;

    const Gear::Vec3 target = command_.targetPosition();
    const Gear::Vec3 puppetPos = enemyPuppet->position();
    const f32 distance = std::sqrt((target.y - puppetPos.y) * (target.y - puppetPos.y) +
                                   (target.x - puppetPos.x) * (target.x - puppetPos.x));
    const f32 movedY = target.y - pathRequest_.dest.y;
    const f32 movedX = target.x - pathRequest_.dest.x;
    const f32 moved = std::sqrt(movedY * movedY + movedX * movedX);
    EnemyManager* enemyManager = EnemyManager::instance();  // 0x1002FC90

    if (!previousIsLink_) followRecompute(dt, distance, moved);

    // Near a go-to's target or the next waypoint, when no other enemy is nearer to it: the
    // steering's share of the move against the root motion's (the submitted command's +0xC0; the
    // root motion 0x10280320 keeps it of the steering's speed, capped at the category's maximum)
    // up to 1 (0.7 for a waypoint)
    if (command_.targetType == kTargetGoTo) followBlendToTarget(target, distance, enemyManager, blend);

    if (*blend < 1.0f && morePoints_ && !same(previousWaypoint_, waypoint_, 1e-07f) &&
        submittedCommand_.targetType == kTargetGoTo) {
        followBlendToWaypoint(puppetPos, enemyManager, blend);
    }
}

bool BehaviourPathMove::followArrival() {
    // 0x100A9B60, the action over (or none): a NET's crossing over asks the path again; at the waypoint, the
    // next one, the end of a complete path, or the end of a partial one. True: follow has done.
#pragma clang fp contract(off)
    Actor& ownerActor = actor();
    if (action_ != -1) {
        if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->stopAction(action_);
        action_ = -1;
    }

    // After a NET's crossing (+0x2F8 3 or 4) the path asked for again
    if (crossingState_ == kCrossingFollow && (linkStep_ == kNetStepExitUp || linkStep_ == kNetStepExitDown)) {
        if (BaseEnemy_Puppet* enemyPuppet = puppet(); enemyPuppet && enemyPuppet->category(kCategoryClimbing)) {
            enemyPuppet->categorySet(kCategoryGround);
        }

        request();
        return true;
    }

    const f32 arrivalRadius = submittedCommand_.radius();
    const Gear::Vec3 up = crossingState_ != kCrossingNet ? Gear::Vec3{0, 0, 1} : Gear::Vec3{};
    bool reached = ownerActor.reachedOnPath(previousWaypoint_, waypoint_, atLinkStart_ ? waypoint_ : nextWaypoint_, up,
                                            arrivalRadius);  // 0x102564B0

    // At a link's start, also facing the way of the command's sight within 0.5° (vt+0xEC,
    // 0x102566B0: the object's sight and the puppet's)
    if (reached && atLinkStart_) reached = ownerActor.facing(submittedCommand_.sight.dir, kFacingTolerance);
    if (!reached) return false;

    if (netCurrent_ || morePoints_) {
        advance();
        return true;
    }

    if (complete_) {
        outcome_ = kDone;
        return true;
    }

    followPartialPathEnd();
    return true;
}

void BehaviourPathMove::followPartialPathEnd() {
    // 0x100A9B60: a partial path's end: failed when the target is on the navmesh; within 1.5 m of it,
    // the last stretch straight
#pragma clang fp contract(off)
    Actor& ownerActor = actor();
    const Gear::Vec3 target = submittedCommand_.targetPosition();
    navigation::ProjectionRequest projection;  // 0x100A6BC0

    projection.pos = target;
    projection.surface = -1;
    projection.layer = pathRequest_.layer;
    projection.areaMask = pathRequest_.areaMask;
    Gear::Vec3 projected{};
    if (path_ && path_->project(&projection, &projected) && same(projected, target, kEpsilon)) {
        outcome_ = kFailed;
        return;
    }

    const Gear::Vec3 pos = ownerActor.object->posGet();
    const f32 dx = target.x - pos.x;
    const f32 dxSquared = dx * dx;

    if (std::sqrt((target.y - pos.y) * (target.y - pos.y) + dxSquared + (target.z - pos.z) * (target.z - pos.z)) <
        kStraightFinishDistance) {
        nextPoint_ = freshPoint(target);  // 0x100A6C30
        morePoints_ = true;
        advance();
        return;
    }

    outcome_ = kFailed;
}

void BehaviourPathMove::followClimbing() {
    // 0x100A9B60, a climbing puppet: failed when the current point's link is a ladder-like one that's off
    navigation::LinkInfo info;
    info.type = kLinkTypeWalk;
    info.enabled = 1;
    if (g_navigation_Interface && g_navigation_Interface->linkInfoGet(currentPoint_.linkClientId, &info) &&
        (info.type == kLinkTypeLadderA || info.type == kLinkTypeLadderB) && info.enabled == 0) {
        outcome_ = kFailed;
    }
}

bool BehaviourPathMove::followStuck(f32 dt) {
    // 0x100A9B60: stuck: under a fifth of the maximum speed or held by an actor right ahead. True: aborted.
#pragma clang fp contract(off)
    Actor& ownerActor = actor();
    const f32 speed = ownerActor.speed();        // vt+0x6C
    const f32 maxSpeed = ownerActor.maxSpeed();  // vt+0x64

    if (speed < maxSpeed * kStuckSpeedFraction || ownerActor.blocked(false, true, true)) {
        stuckTimer_ = stuckTimer_ + dt;
    } else {
        f32 relaxed = stuckTimer_ - dt;
        if (relaxed < 0.0f) relaxed = 0.0f;
        stuckTimer_ = relaxed;
    }

    if (ownerActor.blocked(true, false, true)) outcome_ = kFailed;  // facing a wall both rays hit
    if (kStuckGiveUpTime < stuckTimer_) {
        outcome_ = kAborted;
        return true;
    }

    return false;
}

void BehaviourPathMove::followRecompute(f32 dt, f32 distance, f32 moved) {
    // 0x100A9B60: the path asked for again once the target has moved off the arrival radius for 1 s
#pragma clang fp contract(off)
    const f32 arrivalRadius = command_.radius();
    f32 threshold = kEpsilon;
    if (kEpsilon - arrivalRadius < 0.0f) threshold = arrivalRadius;
    if (threshold < moved || 0.0f < stuckTimer_) {
        recomputeTimer_ = recomputeTimer_ + dt;
    } else {
        recomputeTimer_ = 0.0f;
    }

    if (stuckTimer_ == 0.0f && actor().pathFindRecomputeCoef()) {
        // m_PathFindRecomputeCoef(dist) evaluated and dropped (docs/known-bugs.md #42)
        (void)g_AIFunctionTable->MTH_FloatCurve(actor().pathFindRecomputeCoef(), distance);
    }

    if (kRecomputeDelay < recomputeTimer_) {
        request();
        recomputeTimer_ = 0.0f;
    }
}

void BehaviourPathMove::followBlendToTarget(const Gear::Vec3& target, f32 distance, EnemyManager* enemyManager,
                                            f32* blend) {
    // 0x100A9B60: near a go-to's target, when no other enemy is nearer to it
#pragma clang fp contract(off)
    const f32 arrivalRadius = command_.radius();
    if (arrivalRadius < 1.0f && distance < kBlendNearDistance && enemyManager) {
        f32 nearestDistance = 0.0f;
        if (enemyManager->nearest(target, &nearestDistance, true) == &actor()) {
            const f32 share = 1.0f - (distance - 1.0f) * 0.5f;
            f32 clamped = share;
            if (share < 0.0f) clamped = 0.0f;
            if (1.0f - share < 0.0f) clamped = 1.0f;
            *blend = clamped;
        }
    }
}

void BehaviourPathMove::followBlendToWaypoint(const Gear::Vec3& puppetPos, EnemyManager* enemyManager, f32* blend) {
    // 0x100A9B60: near the waypoint (a link's start claimed on the way), when no other enemy is nearer to it
#pragma clang fp contract(off)
    const f32 arrivalRadius = submittedCommand_.radius();
    if (arrivalRadius < 1.0f) {
        const f32 waypointY = waypoint_.y - puppetPos.y;
        const f32 waypointX = waypoint_.x - puppetPos.x;
        const f32 waypointXSquared = waypointX * waypointX;
        const f32 waypointDistance = std::sqrt(waypointY * waypointY + waypointXSquared);

        if (waypointDistance < kBlendNearDistance) {
            if (currentPoint_.isLink == 1) {
                // A link's start: claimed on the way, else failed (0x100A8720)
                if (!claim()) {
                    outcome_ = kFailed;
                    return;
                }
            } else {
                f32 nearestDistance = 0.0f;
                if (!enemyManager || enemyManager->nearest(waypoint_, &nearestDistance, true) != &actor()) return;
            }

            const f32 share = 1.0f - (waypointDistance - 1.0f) * 0.5f;
            f32 clamped = 0.0f;
            if (0.0f <= share) clamped = share;
            if (1.0f - share < 0.0f) clamped = 1.0f;
            *blend = clamped;
            if (currentPoint_.isLink != 1) *blend = clamped * kWaypointBlendShare;
        }
    }
}

i32 BehaviourPathMove::update(f32 dt, bool abort) {
    // 0x100A7970
    f32 blend = 0.0f;
    if (outcome_ == kDone || outcome_ == kFailed) return outcome_;
    command();
    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (enemyPuppet) enemyPuppet->commandedSet(false);  // +0x1F0
    const bool ended = !enemyPuppet || enemyPuppet->actions().notPlaying(action_);  // 0x1025BE80
    const bool playing = !ended;
    const bool timed = enemyPuppet && 0.0f < enemyPuppet->actions().timer();  // 0x1025BCD0: +0xF8

    if (abort && (ended || crossingState_ == kCrossingTurn || timed) && crossingState_ != kCrossingNet) {
        outcome_ = kAborted;
        return outcome_;
    }

    Actor& ownerActor = actor();
    if (crossingState_ == kCrossingEnterCategory) {
        if (ended) {
            if (enemyPuppet) enemyPuppet->stopAction(action_);
            ownerActor.crossingSet(false, false);
            action_ = -1;
            crossingState_ = kCrossingFollow;
        }

        return outcome_;
    }

    if (crossingState_ == kCrossingLinkActions) {
        linkUpdate(dt);  // 0x100A9860
        return outcome_;
    }

    if (crossingState_ == kCrossingDoorBash) {
        doorBash(dt);  // 0x100A9900
        return outcome_;
    }

    if (crossingState_ == kCrossingTurn) {
        turnUpdate(dt);
        return outcome_;
    }

    if (crossingState_ != kCrossingFollow && crossingState_ != kCrossingNet) return outcome_;
    if (ended && ownerActor.crossing(false)) ownerActor.crossingSet(false, false);
    follow(dt, playing, &blend);
    if (outcome_ != kRunning) return outcome_;
    if (command_.targetType == kTargetEntity && !command_.targetEntity()) return outcome_;  // 0x100A77C0
    if (!enemyPuppet) return outcome_;

    // Out of its default category (vt+0x124): its generic 0 (or 1 for 4) played first, locked
    const i32 defaultCategory = enemyPuppet->categoryDefault();
    if (crossingState_ == kCrossingFollow && !enemyPuppet->category(kCategoryClimbing) &&
        !enemyPuppet->category(defaultCategory)) {
        action_ = enemyPuppet->genericLookup(defaultCategory == kCategoryWithSecondGeneric
                                                 ? kGenericEnterCategoryAlt
                                                 : kGenericEnterCategory);  // 0x1025BCF0
        enemyPuppet->playAction(action_, false, false, 0);  // 0x1025BF60
        ownerActor.crossingSet(true, true);
        crossingState_ = kCrossingEnterCategory;

        return outcome_;
    }

    submittedCommand_.blend = blend;               // +0x190
    ownerActor.commandSubmit(submittedCommand_);  // 0x1025B880
    enemyPuppet->commandedSet(enemyPuppet->actions().notPlaying(action_));
    return outcome_;
}

}  // namespace Rabbids
