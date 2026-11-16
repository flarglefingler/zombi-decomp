// ZombiePathMoveLinks: the navigation links of the path follower (BehaviourPathMove, 0x100A68F0's class; its second
// source, the path itself is in ZombiePathMove.cpp). A point that starts a link is claimed (its
// rabbids::Crossable_Gen by the point's client id: claim, release), then crossed by the link type's steps (the
// zombie's vt+0xF8 actions: a climb's up, fall and landing; linkStart, linkPlay, linkUpdate), through a NET's nodes
// (linkSkipOpen, netAdvance) or, a closed door, bashed until it gives way (doorBash).
// Was: behaviour_path_move_links.cpp (its class header is ZombiePathMove.h).
// Specified by: docs/gameplay/zombies.md 6.2, 6.3.
#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Traversal/Crossable_Gen.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids {

namespace {

// The door link state's bit 0: the door is open
constexpr u16 kDoorStateOpenBit = 1;

// linkSkipOpen (0x100A7E40): the last point is skipped when it lies within this of the line through the link
constexpr f32 kLinkLineDistance = 0.5f;

// 0x100A6C00: a link's info as the follower asks for it (type 1, enabled, layer 0)
navigation::LinkInfo freshInfo() {
    navigation::LinkInfo info;
    info.id = 0;
    info.unknown8 = 0;
    info.type = BehaviourPathMove::kLinkTypeWalk;
    info.flag10 = 0;
    info.enabled = 1;
    info.layer = 0;

    return info;
}

// 0x100A77A0: a link walked on as it is: the default type, or a door that's open (its state's
// bit 0)
bool walkable(u32 type, u16 state) {
    return type == BehaviourPathMove::kLinkTypeWalk ||
           (type == BehaviourPathMove::kLinkTypeDoor && (state & kDoorStateOpenBit) != 0);
}

// 0x100A6800: the object's first AI that is a rabbids::Door (OBJ_MDFGet(object, 0x45, i), the class
// test 0xFB973B9B)
Door* doorOf(OBJ* object) { return object ? instanceOf<Door>(object) : nullptr; }

}  // namespace

bool BehaviourPathMove::claim() {
    // 0x100A8720: the link already claimed, or claimed now: its object (+0x2A8) and its door
    // (+0x2B0) kept, unless the door is out of bounds for the zombies (+0x688) or another object
    // crosses it; then it's ours (0x1014C780)
    OBJ* held = linkObject_;
    if (held) return true;
    link_ = Crossable_Gen::byClientId(currentPoint_.linkClientId);  // 0x1014C170 (+0x2AC)
    if (link_) {
        linkObject_ = link_->object;  // (0x1000B810: its handle)
        door_ = doorOf(linkObject_);
        if ((!door_ || !door_->zombiesHeldOff()) && link_->crosser(nullptr)) {  // 0x1014C670(0)
            link_->crosserSet(actor().object);
            return true;
        }
    }

    link_ = nullptr;
    linkObject_ = nullptr;
    door_ = nullptr;
    return false;
}

void BehaviourPathMove::release() {
    // 0x100A7D10: let go of the link when we cross it
    if (linkObject_ && link_ && link_->crosser(actor().object)) link_->crosserSet(nullptr);
    linkObject_ = nullptr;
    link_ = nullptr;
    door_ = nullptr;
}

bool BehaviourPathMove::linkPlay() {
    // 0x100A7C70: the link type's next step that has an action, played; the actor's crossing flags
    // with it (the second unless it's a door's step 0 or 1)
    Actor& ownerActor = actor();
    auto* bunny = dynamic_cast<BunnyActor*>(&ownerActor);
    BaseEnemy_Puppet* enemyPuppet = puppet();
    bool played = false;
    while (u32(linkStep_) < kLinkStepCount && !played) {
        action_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;  // vt+0xF8 ([I] the other actors')
        if (action_ < 0) {
            linkStep_++;
        } else {
            if (enemyPuppet) enemyPuppet->playAction(action_, false, true, 0);  // 0x1025BF60(a, 0, 1)
            played = true;
        }
    }

    ownerActor.crossingSet(played, linkType_ != kLinkTypeDoor || linkStep_ == kDoorStepGaveWay);  // 0x102559D0
    return played;
}

void BehaviourPathMove::linkUpdate(f32) {
    // 0x100A9860 (crossing state 3): the next step once the action has ended, or ended early (the
    // actor's vt+0xFC: a fall that has landed); with none left, the path asked for again
    BaseEnemy_Puppet* enemyPuppet = puppet();
    auto* bunny = dynamic_cast<BunnyActor*>(&actor());
    const bool ended = !enemyPuppet || enemyPuppet->actions().notPlaying(action_);  // 0x1025BE80

    if (!ended && !(bunny && bunny->linkActionDone())) return;
    if (enemyPuppet) enemyPuppet->stopAction(action_);  // 0x1025BFC0
    linkStep_++;
    action_ = -1;
    if (linkPlay()) return;
    linkType_ = -1;
    action_ = -1;
    linkStep_ = 0;
    request();  // 0x100A6E50
}

void BehaviourPathMove::doorBash(f32 dt) {
    // 0x100A9900 (crossing state 5): DOOR_LOOP_1 while the door holds, DOOR_LOOP_2 past its first
    // part (m_breaking1PartTime with the locks' strength), DOOR_LOOP_END once it gave way (broken,
    // open or hidden); each frame the door takes the zombie's hits (0x101524B0, the rate × dt, with
    // the hit window of the puppet's signal list 1001); failed once there's no path or the door
    // holds the zombies off (+0x688)
    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (!linkObject_ || !door_) {
        if (-1 < action_ && enemyPuppet) enemyPuppet->stopAction(action_);
        linkType_ = -1;
        action_ = -1;
        linkStep_ = 0;
        request();

        return;
    }

    Door& door = *door_;
    bool nextStep = false;
    door.damageExtraSet(0.0f);  // +0x658
    const f32 needed = door.damageNeeded();  // 0x10152ED0
    bool gaveWay = false;
    if (0.0f <= needed) {
        door.damageExtraSet(needed);
        gaveWay = door.breaking1() + needed + door.breaking2() < door.damage();
    }

    if (gaveWay || (door.flags() & Door::kFlagOpen) != 0 || !door.displayVisual()) {
        if (linkStep_ != kDoorStepBreaking) {
            if (linkStep_ == kDoorStepGaveWay && !(enemyPuppet && enemyPuppet->actions().notPlaying(action_))) return;
            if (-1 < action_ && enemyPuppet) enemyPuppet->stopAction(action_);
            linkType_ = -1;
            action_ = -1;
            linkStep_ = 0;
            request();

            return;
        }

        linkStep_ = kDoorStepGaveWay;
    } else {
        door.storedOpenerSet(actor().object->posGet());  // +0x64C
        const bool hit = enemyPuppet && enemyPuppet->hitSignal();  // the puppet's +0x144
        auto* bunny = dynamic_cast<BunnyActor*>(&actor());
        const f32 rate = bunny ? bunny->doorBreakRate() : 1.0f;  // vt+0xE4 ([I] the other actors')

        door.zombieHit(rate * dt, hit);  // 0x101524B0
        if (linkStep_ == kDoorStepHolding && door.damageExtra() + door.breaking1() < door.damage()) {
            linkStep_ = kDoorStepBreaking;
            nextStep = true;
        }

        if (!(path_ && path_->hasPath()) || door.zombiesHeldOff()) outcome_ = kFailed;
        if (!nextStep) return;
    }

    if (enemyPuppet) enemyPuppet->stopAction(action_);
    action_ = -1;
    if (linkPlay()) return;
    linkType_ = -1;
    action_ = -1;
    linkStep_ = 0;
    request();
}

Gear::Vec3 BehaviourPathMove::linkDir() const {
    // 0x100A75A0: the way from the current point to the next in the plane, (0, 1, 0) when they're
    // one above the other (DAT_1035C0DC)
#pragma clang fp contract(off)
    Gear::Vec3 direction{nextPoint_.pos.x - currentPoint_.pos.x, nextPoint_.pos.y - currentPoint_.pos.y, 0.0f};
    if (std::fabs(direction.x) <= kEpsilon && std::fabs(direction.y) <= kEpsilon) direction = {0.0f, 1.0f, 0.0f};
    const f32 inverseLength =
        1.0f / std::sqrt((direction.y * direction.y + direction.x * direction.x) + direction.z * direction.z);

    return {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
}

void BehaviourPathMove::linkStart() {
    // 0x100A7E40, at a point that starts a link: its info; unless it's walked on, a door's bash
    // (state 5) or a climb's steps (state 3, the puppet climbing: category 3), from step 0
    navigation::LinkInfo info = freshInfo();
    if (!g_navigation_Interface || !g_navigation_Interface->linkInfoGet(currentPoint_.linkClientId, &info)) return;
    u16 state = 0;
    if (info.type == kLinkTypeDoor) g_navigation_Interface->linkStateGet(currentPoint_.linkClientId, &state);
    if (walkable(info.type, state)) return;
    const u32 type = info.type;

    if (type == kLinkTypeDoor) {
        linkType_ = kLinkTypeDoor;
        linkStep_ = 0;
        if (linkPlay()) {
            crossingState_ = kCrossingDoorBash;
            return;
        }
    } else if (type == kLinkTypeClimb02 || type == kLinkTypeClimb04 || type == kLinkTypeClimb08 ||
               type == kLinkTypeClimb40 || type == kLinkTypeClimb80) {
        // (0x100A7780: the ladder-like 0x10 / 0x20 aren't among these)
        linkType_ = i32(type);
        linkStep_ = 0;
        if (linkPlay()) {
            crossingState_ = kCrossingLinkActions;
            if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->categorySet(kCategoryClimbing);  // vt+0x120(3)
            return;
        }
    } else {
        return;
    }

    linkStep_ = 0;
    action_ = -1;
    linkType_ = -1;
}

void BehaviourPathMove::linkSkipOpen() {
    // 0x100A7E40, the new current point starting a link: one walked on (the default type, an open
    // door) is a plain point, and skipped too when the way in runs along it (the last point within
    // 0.5 m of the line through the link); another is a link to cross when reached (+0x2BC).
    // A two-node NET contributes its route through 0x1014C3D0.
#pragma clang fp contract(off)
    navigation::LinkInfo info = freshInfo();
    if (!g_navigation_Interface || !g_navigation_Interface->linkInfoGet(currentPoint_.linkClientId, &info)) return;
    u16 state = 0;
    if (info.type == kLinkTypeDoor) g_navigation_Interface->linkStateGet(currentPoint_.linkClientId, &state);
    if (!walkable(info.type, state)) {
        if (Crossable_Gen* crossing = Crossable_Gen::byClientId(currentPoint_.linkClientId)) {
            netNodes_ = crossing->nodePath(currentPoint_.pos, nextPoint_.pos);  // 0x1014C3D0
        }

        if (!netNodes_.empty()) {
            linkType_ = i32(info.type);
            netDirection_ = linkDir();
        }

        atLinkStart_ = true;
        return;
    }

    currentIsLink_ = false;
    currentPoint_.isLink = 0;
    f32 dx = nextPoint_.pos.x - currentPoint_.pos.x;
    f32 dy = nextPoint_.pos.y - currentPoint_.pos.y;
    f32 dz = nextPoint_.pos.z - currentPoint_.pos.z;
    const f32 vz = currentPoint_.pos.z - previousWaypoint_.z;

    if (kEpsilon < std::fabs(dx) || kEpsilon < std::fabs(dy) || kEpsilon < std::fabs(dz)) {
        const f32 inverseLength = 1.0f / std::sqrt((dy * dy + dx * dx) + dz * dz);
        dx = dx * inverseLength;
        dy = dy * inverseLength;
        dz = dz * inverseLength;
    }

    const f32 crossXSquared = (dz * (currentPoint_.pos.y - previousWaypoint_.y) - dy * vz) *
                              (dz * (currentPoint_.pos.y - previousWaypoint_.y) - dy * vz);
    const f32 crossY = dx * vz - dz * (currentPoint_.pos.x - previousWaypoint_.x);
    const f32 crossZ =
        dy * (currentPoint_.pos.x - previousWaypoint_.x) - dx * (currentPoint_.pos.y - previousWaypoint_.y);

    if (std::sqrt((crossY * crossY + crossXSquared) + crossZ * crossZ) < kLinkLineDistance) {
        currentPoint_ = nextPoint_;
        fetch();
    }
}

void BehaviourPathMove::netAdvance() {
    // 0x100A7E40 plays the action queued for the node it leaves (+0x2EC
    // copied into +0x2F4). It then installs the next node and chooses that
    // node's action, whose MagicBox displacement is used by 0x100A8BA0.
    if (netNodes_.size() < 2) return;
    auto* bunny = dynamic_cast<BunnyActor*>(&actor());
    const bool ascending = netNodes_[1]->posGet().z > netNodes_[0]->posGet().z;
    if (!netCurrent_) {
        netCurrent_ = netNodes_[0];
        netNext_ = netNodes_[1];
        linkStep_ = ascending ? kNetStepEnterUp : kNetStepEnterDown;
        netAction_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;

        return;
    }

    BaseEnemy_Puppet* enemyPuppet = puppet();
    action_ = netAction_;
    if (enemyPuppet && action_ >= 0) enemyPuppet->playAction(action_, false, false, 0);
    actor().crossingSet(true, true);
    if (netNext_) {
        if (enemyPuppet) enemyPuppet->categorySet(kCategoryClimbing);
        previousWaypoint_ = netCurrent_->posGet();  // 0x100A831E–0x100A8359
        netCurrent_ = netNext_;
        netNext_ = nullptr;
        crossingState_ = kCrossingNet;
        atLinkStart_ = true;
        linkStep_ = ascending ? kNetStepExitUp : kNetStepExitDown;
        netAction_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;

        return;
    }

    // Leaving the last NET node clears crossing state 4 and resumes the
    // regular waypoints. 0x100A9B60 asks for a new path after the exit action.
    previousWaypoint_ = waypoint_;
    previousIsLink_ = currentIsLink_;
    currentPoint_ = nextPoint_;
    fetch();
    currentIsLink_ = currentPoint_.isLink == 1;
    netCurrent_ = nullptr;
    netNodes_.clear();
    netAction_ = -1;
    crossingState_ = kCrossingFollow;
}

}  // namespace Rabbids
