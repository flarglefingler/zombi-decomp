// The path follower's navigation links (zd_BehaviourPathMove, 0x100A68F0's class): a point that
// starts a link is claimed (its rabbids::Crossable_Gen by the point's client id), then crossed by
// the link type's steps (the zombie's vt+0xF8 actions: a climb's up, fall and landing), or, a
// closed door, bashed until it gives way. docs/gameplay/zombies.md 6.2, 6.3.
#include <cmath>

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/behaviours/bunny/behaviour_path_move.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/crossable_gen.h"
#include "rabbids/gpe/door.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {

// 0x100A6C00: a link's info as the follower asks for it (type 1, enabled, layer 0)
navigation::zd_LinkInfo freshInfo() {
    navigation::zd_LinkInfo info;
    info.id = 0;
    info.unknown8 = 0;
    info.type = 1;
    info.flag10 = 0;
    info.enabled = 1;
    info.layer = 0;
    return info;
}

// 0x100A77A0: a link walked on as it is: the default type, or a door that's open (its state's
// bit 0)
bool walkable(u32 type, u16 state) { return type == 1 || (type == 0x200 && (state & 1) != 0); }

// 0x100A6800: the object's first AI that is a rabbids::Door (OBJ_MDFGet(object, 0x45, i), the class
// test 0xFB973B9B)
Door* doorOf(zd_OBJ* object) { return object ? instanceOf<Door>(object) : nullptr; }

}  // namespace

bool zd_BehaviourPathMove::claim() {
    // 0x100A8720: the link already claimed, or claimed now: its object (+0x2A8) and its door
    // (+0x2B0) kept, unless the door is out of bounds for the zombies (+0x688) or another object
    // crosses it; then it's ours (0x1014C780)
    zd_OBJ* held = linkObject_;
    if (held) return true;
    link_ = Crossable_Gen::byClientId(cur_.linkClientId);  // 0x1014C170 (+0x2AC)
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

void zd_BehaviourPathMove::release() {
    // 0x100A7D10: let go of the link when we cross it
    if (linkObject_ && link_ && link_->crosser(actor().object)) link_->crosserSet(nullptr);
    linkObject_ = nullptr;
    link_ = nullptr;
    door_ = nullptr;
}

bool zd_BehaviourPathMove::linkPlay() {
    // 0x100A7C70: the link type's next step that has an action, played; the actor's crossing flags
    // with it (the second unless it's a door's step 0 or 1)
    Actor& a = actor();
    auto* bunny = dynamic_cast<BunnyActor*>(&a);
    BaseEnemy_Puppet* p = puppet();
    bool played = false;
    while (u32(linkStep_) < 3 && !played) {
        action_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;  // vt+0xF8 ([I] the other actors')
        if (action_ < 0) {
            linkStep_++;
        } else {
            if (p) p->playAction(action_, false, true, 0);  // 0x1025BF60(a, 0, 1)
            played = true;
        }
    }
    a.crossingSet(played, linkType_ != 0x200 || linkStep_ == 2);  // 0x102559D0
    return played;
}

void zd_BehaviourPathMove::linkUpdate(f32) {
    // 0x100A9860 (crossing state 3): the next step once the action has ended, or ended early (the
    // actor's vt+0xFC: a fall that has landed); with none left, the path asked for again
    BaseEnemy_Puppet* p = puppet();
    auto* bunny = dynamic_cast<BunnyActor*>(&actor());
    const bool ended = !p || p->actions().zd_NotPlaying(action_);  // 0x1025BE80
    if (!ended && !(bunny && bunny->linkActionDone())) return;
    if (p) p->stopAction(action_);  // 0x1025BFC0
    linkStep_++;
    action_ = -1;
    if (linkPlay()) return;
    linkType_ = -1;
    action_ = -1;
    linkStep_ = 0;
    request();  // 0x100A6E50
}

void zd_BehaviourPathMove::doorBash(f32 dt) {
    // 0x100A9900 (crossing state 5): DOOR_LOOP_1 while the door holds, DOOR_LOOP_2 past its first
    // part (m_breaking1PartTime with the locks' strength), DOOR_LOOP_END once it gave way (broken,
    // open or hidden); each frame the door takes the zombie's hits (0x101524B0, the rate × dt, with
    // the hit window of the puppet's signal list 1001); failed once there's no path or the door
    // holds the zombies off (+0x688)
    BaseEnemy_Puppet* p = puppet();
    if (!linkObject_ || !door_) {
        if (-1 < action_ && p) p->stopAction(action_);
        linkType_ = -1;
        action_ = -1;
        linkStep_ = 0;
        request();
        return;
    }
    Door& d = *door_;
    bool next = false;
    d.damageExtraSet(0.0f);  // +0x658
    const f32 needed = d.damageNeeded();  // 0x10152ED0
    bool gaveWay = false;
    if (0.0f <= needed) {
        d.damageExtraSet(needed);
        gaveWay = d.breaking1() + needed + d.breaking2() < d.damage();
    }
    if (gaveWay || (d.flags() & Door::kFlagOpen) != 0 || !d.displayVisual()) {
        if (linkStep_ != 1) {
            if (linkStep_ == 2 && !(p && p->actions().zd_NotPlaying(action_))) return;
            if (-1 < action_ && p) p->stopAction(action_);
            linkType_ = -1;
            action_ = -1;
            linkStep_ = 0;
            request();
            return;
        }
        linkStep_ = 2;
    } else {
        d.storedOpenerSet(actor().object->zd_PosGet());  // +0x64C
        const bool hit = p && p->hitSignal();            // the puppet's +0x144
        auto* bunny = dynamic_cast<BunnyActor*>(&actor());
        const f32 rate = bunny ? bunny->doorBreakRate() : 1.0f;  // vt+0xE4 ([I] the other actors')
        d.zombieHit(rate * dt, hit);  // 0x101524B0
        if (linkStep_ == 0 && d.damageExtra() + d.breaking1() < d.damage()) {
            linkStep_ = 1;
            next = true;
        }
        if (!(path_ && path_->zd_HasPath()) || d.zombiesHeldOff()) state_ = 2;
        if (!next) return;
    }
    if (p) p->stopAction(action_);
    action_ = -1;
    if (linkPlay()) return;
    linkType_ = -1;
    action_ = -1;
    linkStep_ = 0;
    request();
}

core::Vec3 zd_BehaviourPathMove::linkDir() const {
    // 0x100A75A0: the way from the current point to the next in the plane, (0, 1, 0) when they're
    // one above the other (DAT_1035C0DC)
#pragma clang fp contract(off)
    core::Vec3 d{next_.pos.x - cur_.pos.x, next_.pos.y - cur_.pos.y, 0.0f};
    if (std::fabs(d.x) <= 0.0001f && std::fabs(d.y) <= 0.0001f) d = {0.0f, 1.0f, 0.0f};
    const f32 inv = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
    return {inv * d.x, inv * d.y, inv * d.z};
}

void zd_BehaviourPathMove::linkStart() {
    // 0x100A7E40, at a point that starts a link: its info; unless it's walked on, a door's bash
    // (state 5) or a climb's steps (state 3, the puppet climbing: category 3), from step 0
    navigation::zd_LinkInfo info = freshInfo();
    if (!g_navigation_Interface || !g_navigation_Interface->zd_LinkInfoGet(cur_.linkClientId, &info)) return;
    u16 state = 0;
    if (info.type == 0x200) g_navigation_Interface->zd_LinkStateGet(cur_.linkClientId, &state);
    if (walkable(info.type, state)) return;
    const u32 t = info.type;
    if (t == 0x200) {
        linkType_ = 0x200;
        linkStep_ = 0;
        if (linkPlay()) {
            crossing_ = 5;
            return;
        }
    } else if (t == 2 || t == 4 || t == 8 || t == 0x40 || t == 0x80) {
        // (0x100A7780: the ladder-like 0x10 / 0x20 aren't among these)
        linkType_ = i32(t);
        linkStep_ = 0;
        if (linkPlay()) {
            crossing_ = 3;
            if (BaseEnemy_Puppet* p = puppet()) p->categorySet(3);  // vt+0x120(3)
            return;
        }
    } else {
        return;
    }
    linkStep_ = 0;
    action_ = -1;
    linkType_ = -1;
}

void zd_BehaviourPathMove::linkSkipOpen() {
    // 0x100A7E40, the new current point starting a link: one walked on (the default type, an open
    // door) is a plain point, and skipped too when the way in runs along it (the last point within
    // 0.5 m of the line through the link); another is a link to cross when reached (+0x2BC).
    // A two-node NET contributes its route through 0x1014C3D0.
#pragma clang fp contract(off)
    navigation::zd_LinkInfo info = freshInfo();
    if (!g_navigation_Interface || !g_navigation_Interface->zd_LinkInfoGet(cur_.linkClientId, &info)) return;
    u16 state = 0;
    if (info.type == 0x200) g_navigation_Interface->zd_LinkStateGet(cur_.linkClientId, &state);
    if (!walkable(info.type, state)) {
        if (Crossable_Gen* crossing = Crossable_Gen::byClientId(cur_.linkClientId))
            netNodes_ = crossing->nodePath(cur_.pos, next_.pos);  // 0x1014C3D0
        if (!netNodes_.empty()) {
            linkType_ = i32(info.type);
            netDirection_ = linkDir();
        }
        atLink_ = true;
        return;
    }
    curLink_ = false;
    cur_.isLink = 0;
    f32 dx = next_.pos.x - cur_.pos.x, dy = next_.pos.y - cur_.pos.y, dz = next_.pos.z - cur_.pos.z;
    const f32 vz = cur_.pos.z - p0_.z;
    if (0.0001f < std::fabs(dx) || 0.0001f < std::fabs(dy) || 0.0001f < std::fabs(dz)) {
        const f32 inv = 1.0f / std::sqrt((dy * dy + dx * dx) + dz * dz);
        dx = dx * inv;
        dy = dy * inv;
        dz = dz * inv;
    }
    const f32 cx2 = (dz * (cur_.pos.y - p0_.y) - dy * vz) * (dz * (cur_.pos.y - p0_.y) - dy * vz);
    const f32 cy = dx * vz - dz * (cur_.pos.x - p0_.x);
    const f32 cz = dy * (cur_.pos.x - p0_.x) - dx * (cur_.pos.y - p0_.y);
    if (std::sqrt((cy * cy + cx2) + cz * cz) < 0.5f) {
        cur_ = next_;
        fetch();
    }
}

void zd_BehaviourPathMove::netAdvance() {
    // 0x100A7E40: the NET's node objects (+0x2C0) become +0x298/+0x2A0; the
    // first upward leg plays step 1, traversing a leg uses step 5/7 (no action),
    // and its upper end plays step 3. State 4 keeps the go-to active between nodes.
    // T72: the phase counter covers the 39 two-node ladder NETs. The three
    // multi-node NETs are left untraversed until their action timing is traced.
    if (netNodes_.size() < 2) return;
    BaseEnemy_Puppet* p = puppet();
    auto* bunny = dynamic_cast<BunnyActor*>(&actor());
    if (netPhase_ == 0) {
        netCurrent_ = netNodes_[0];
        netNext_ = netNodes_[1];
        linkStep_ = netNext_->zd_PosGet().z > netCurrent_->zd_PosGet().z ? 1 : 2;
        netAction_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;
        action_ = netAction_;  // 0x100A7E40 copies +0x2EC to the active +0x2F4
        if (p) {
            p->categorySet(3);
            if (netAction_ >= 0) p->playAction(netAction_, false, false, 0);
        }
        actor().crossingSet(netAction_ >= 0, true);
        netPhase_ = 1;
        return;
    }
    if (netPhase_ == 1) {
        if (p && netAction_ >= 0 && !p->actions().zd_NotPlaying(netAction_)) return;
        if (p && netAction_ >= 0) p->stopAction(netAction_);
        netAction_ = -1;
        action_ = -1;
        // 0x100A831E–0x100A8359: keep the old node as the incoming waypoint before
        // advancing. The approach waypoint is outside the ladder and tilts its climb frame.
        p0_ = netCurrent_->zd_PosGet();
        netCurrent_ = netNext_;
        netNext_ = nullptr;
        linkStep_ = 5;
        crossing_ = 4;
        netPhase_ = 2;
        actor().crossingSet(true, true);
        return;
    }
    if (netPhase_ == 2) {
        linkStep_ = netNodes_[1]->zd_PosGet().z > netNodes_[0]->zd_PosGet().z ? 3 : 4;
        netAction_ = bunny ? bunny->linkAction(linkType_, linkStep_) : -1;
        action_ = netAction_;
        if (p && netAction_ >= 0) p->playAction(netAction_, false, false, 0);
        // 0x100A8BA0 still reads the current NET node while the exit action plays. Its
        // magic-box final position shifts the go-to point back from that node.
        netCurrent_ = netNodes_[1];
        netNext_ = nullptr;
        netPhase_ = 3;
        return;
    }
    if (p && netAction_ >= 0 && !p->actions().zd_NotPlaying(netAction_)) return;
    if (p && netAction_ >= 0) p->stopAction(netAction_);
    netAction_ = -1;
    action_ = -1;
    linkStep_ = 0;
    linkType_ = -1;
    netNodes_.clear();
    netPhase_ = 0;
    crossing_ = 0;
    actor().crossingSet(false, false);
    if (p) p->categorySet(2);
    release();
    request();
}

}  // namespace rabbids
