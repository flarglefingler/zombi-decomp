#include "rabbids/behaviours/bunny/behaviour_path_move.h"

#include <cmath>

#include "rabbids/entity/actor.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/curves.h"
#include "rabbids/managers/enemy_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
// A point as the DLL makes a fresh one (0x100A6C30, the request's local_80): zero but the up's
// +0x10 (1) and "rides no actor" (+0x34, 1)
navigation::zd_PathPoint freshPoint(core::Vec3 pos) {
    navigation::zd_PathPoint p;
    p.pos = pos;
    p.up = {0, 1, 0};
    p.kind = 0;
    p.isLink = 0;
    p.linkTypeHigh = 0;
    p.linkClientId = 0;
    p.index = 0;
    p.noActor = 1;

    return p;
}

bool same(core::Vec3 a, core::Vec3 b, f32 e) {
    return std::fabs(a.x - b.x) <= e && std::fabs(a.y - b.y) <= e && std::fabs(a.z - b.z) <= e;
}
}  // namespace

zd_BehaviourPathMove::~zd_BehaviourPathMove() {
    if (path_) path_->zd_Release();
}

Actor& zd_BehaviourPathMove::actor() const { return *owner_; }

BaseEnemy_Puppet* zd_BehaviourPathMove::puppet() const {
    // the actor's vt+0xA4
    return owner_ ? dynamic_cast<BaseEnemy_Puppet*>(owner_->puppet()) : nullptr;
}

void zd_BehaviourPathMove::configure(const zd_EntityCommand& command, i32 speedCategory, bool run) {
    // 0x100A7E00
    command_.reset();
    command_.merge(command);
    speedCategory_ = speedCategory;
    run_ = run;
}

void zd_BehaviourPathMove::enter(bool) {
    // 0x100A77E0
    if (BaseEnemy_Puppet* p = puppet()) {
        p->speedCategorySet(speedCategory_);       // 0x100D01D0
        p->steeringMutable().running = run_;       // +0x4BE: the steering's +0x20E
        p->playAction(-1, true, false, 0);         // vt+0x128
    }

    action_ = -1;  // (+0x2F0 −1, +0x2F8 0)
    state_ = 0;

    // (an actor whose AI is class 0xCC86324C gets +0xF22 = 0: not a zombie's)
    request();  // 0x100A6E50
}

void zd_BehaviourPathMove::exit(bool) {
    // 0x100A78A0
    Actor& a = actor();
    a.crossingSet(false, false);  // 0x102559D0(0, 0)
    BaseEnemy_Puppet* p = puppet();
    if (p) p->commandedSet(false);  // +0x1F0
    release();  // 0x100A7D10: the link let go
    if (path_) {
        path_->zd_Release();
        path_ = nullptr;
    }

    if (-1 < action_) {
        if (p) p->stopAction(action_);  // 0x1025BFC0
        action_ = -1;
    }

    netAction_ = -1;  // 0x100A78A0 stops +0x2F4 only, not the copy at +0x2EC
    if (p && p->category(3)) p->categorySet(2);  // a climbing puppet back to 2 (vt+0x120)
}

void zd_BehaviourPathMove::request() {
    // 0x100A6E50
#pragma clang fp contract(off)
    Actor& a = actor();
    work_.reset();
    work_.merge(command_);
    const core::Vec3 start = a.object->zd_PosGet();
    request_.start = start;  // +0x1A4
    if (command_.targetType == 3) {
        // The command resolved from the actor (0x1025A5E0: its position, sight, eye and look,
        // its maximum speed); an entity that is a playable actor would give its approach point
        // (vt+0x1C8, 0x100DF400): its position, or near its ladder's ends while on one ([I] the
        // ladder case isn't mirrored, so the point is the position and nothing changes)
        const core::Vec3 sight = a.object->zd_SightGet();
        const core::Vec3 look = a.puppet() ? a.puppet()->look() : sight;
        work_.resolve(start, sight, a.eye(), look, a.maxSpeed());
    }

    request_.dest = work_.targetPosition();  // +0x1BC (0x10259B90 on +0xD0)
    request_.layer = a.pathFindLayer();       // +0x1DD: m_PathFindLayer
    request_.areaMask = a.pathAreaMask();     // +0x1DC: vt+0xF4
    request_.partial = 0;                     // +0x1DE
    request_.linkTypeLow = a.pathLinkTypes() | 1u;  // +0x1E4: vt+0xF0 | 1

    // The two cost entries (+0x1F0: any link with state bit 8, then 4, cost 1000)
    filter_[0] = {0, 0xFFFFFFFFu, 8, 1000.0f};
    filter_[1] = {0, 0xFFFFFFFFu, 4, 1000.0f};
    request_.filter = filter_.data();
    request_.filterCount = 2;
    hasPoint_ = false;
    cur_ = freshPoint(start);
    w_ = p0_ = start;
    prevLink_ = curLink_ = false;
    release();  // 0x100A7D10
    if (!path_ && g_navigation_Interface) path_ = g_navigation_Interface->zd_PathNew();  // vt+0xC
    complete_ = false;

    if (path_) {
        request_.radius = 0.5f;  // +0x1D4
        const i32 r = path_->zd_Compute(&request_);
        hasPoint_ = path_->zd_HasPath() && path_->zd_PointFirst(&next_);
        complete_ = hasPoint_ && r == 0;
        if (!complete_) {
            // Again, partial, with the full distance as the ends' radius
            request_.partial = 1;
            const f32 dy = request_.dest.y - start.y, dx = request_.dest.x - start.x, dz = request_.dest.z - start.z;
            request_.radius = std::sqrt(dy * dy + dx * dx + dz * dz);
            path_->zd_Compute(&request_);
            hasPoint_ = path_->zd_HasPath() && path_->zd_PointFirst(&next_);
        }
    }

    // No point: straight at the destination
    if (!hasPoint_) next_ = freshPoint(request_.dest);
    if (same(start, request_.dest, 1e-07f)) state_ = 1;
    more_ = true;
    crossing_ = 0;
    action_ = -1;
    netAction_ = -1;  // +0x2EC; the NET's list, +0x298 and +0x2A0 cleared, +0x2D0 = 1: no NET
    linkStep_ = 0;
    linkType_ = -1;
    netNodes_.clear();
    netCurrent_ = netNext_ = nullptr;
    advance();
    if (more_ && cur_.isLink != 1) {
        advance();
        turnStart();
    }
}

void zd_BehaviourPathMove::fetch() {
    // 0x100A76B0: the next point, skipping those within 0.3 m of the current one (no links)
#pragma clang fp contract(off)
    if (hasPoint_) {
        do {
            hasPoint_ = path_ && path_->zd_HasPath() && path_->zd_PointNext(&next_);
            if (!hasPoint_ || cur_.isLink != 0 || next_.isLink != 0) break;
            const f32 dy = next_.pos.y - cur_.pos.y, dx = next_.pos.x - cur_.pos.x, dz = next_.pos.z - cur_.pos.z;
            if (!(std::sqrt(dy * dy + dx * dx + dz * dz) < 0.3f)) break;
        } while (true);
    }

    more_ = hasPoint_;
}

void zd_BehaviourPathMove::advance() {
    // 0x100A7E40: a NET's node object at +0x298 takes priority over the next path point.
    atLink_ = false;  // +0x2BC
    if (netCurrent_) {
        if (cur_.isLink == 1 && !claim()) {
            state_ = 2;
            return;
        }

        netAdvance();
        command();
        return;
    }

    if (crossing_ == 0) {
        // At a point that starts a link: claimed, else failed; then crossed (behaviour_path_move_
        // links.cpp)
        if (cur_.isLink == 1) {
            if (!claim()) {  // 0x100A8720
                state_ = 2;
                return;
            }

            linkStart();
        }

        if (crossing_ == 0) {
            p0_ = w_;
            prevLink_ = curLink_;
            cur_ = next_;
            fetch();
            curLink_ = cur_.isLink == 1;
            if (cur_.isLink == 1) linkSkipOpen();
        }
    }

    if (!netNodes_.empty()) netAdvance();
    command();  // 0x100A8BA0
}

void zd_BehaviourPathMove::turnStart() {
    // 0x100A8820: from a standstill (the velocity off the way to the waypoint, dot < 0.3), a turn
    // on the spot (crossing state 2)
#pragma clang fp contract(off)
    Actor& a = actor();
    const core::Vec3 pos = a.object->zd_PosGet();
    const f32 dx = w_.x - pos.x, dy = w_.y - pos.y;
    core::Vec3 dir{dx, dy, 0.0f};

    if (0.0001f < std::fabs(dx) || 0.0001f < std::fabs(dy)) {
        const f32 len = std::sqrt(dx * dx + dy * dy);
        const f32 inv = 1.0f / len;
        f32 k = len * 0.33333334f;

        dir = {inv * dx, inv * dy, inv * 0.0f};
        if (1.0f - k < 0.0f) k = 1.0f;
        turnScale_ = k;
    } else {
        dir = a.object->zd_SightGet();
        turnScale_ = 0.0f;
    }

    const core::Vec3 v = a.velocity();  // vt+0x70
    if (!(dir.y * v.y + v.x * dir.x + v.z * dir.z < 0.3f)) return;
    crossing_ = 2;
    i32 generic = 0x6000000;
    turnTotal_ = 0.0f;
    turnLeft_ = 0.0f;
    turnBlend_ = 1.0f;
    auto* bunny = dynamic_cast<BunnyActor*>(&a);
    if (0 < speedCategory_ || (bunny && bunny->runningRage()) || a.blocked(true, false, false)) {
        generic = bunny ? bunny->turnGeneric(dir, false, &turnTotal_, &turnLeft_) : -1;  // 0x100972A0
        if (turnTotal_ == 0.0f) {
            turnBlend_ = 1.0f;
        } else {
            const f32 angle = turnLeft_;
            turnLeft_ = 0.0f;
            turnBlend_ = angle / turnTotal_;
        }
    }

    BaseEnemy_Puppet* p = puppet();
    action_ = p ? p->genericLookup(generic) : -1;  // 0x1025BCF0
    if (action_ == -1) {
        turnLeft_ = 0.0f;
        return;
    }

    p->playAction(action_, false, false, 0);  // 0x1025BF60
}

void zd_BehaviourPathMove::turnUpdate(f32 dt) {
    // 0x100A8A60: over once the turn's action has ended or left its first item (0x1025BD70), and
    // the angle left is turned
#pragma clang fp contract(off)
    BaseEnemy_Puppet* p = puppet();
    bool done = true;
    if (p && !p->actions().zd_NotPlaying(action_)) {
        // 0x1025BD70: the current item of the puppet's kit action, −1 when it has none
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        zd_MDF* kit = p->actions().kit();
        const i64 ka = p->actions().kitAction();
        i64 item = -1;

        if (kit && ai.ACT_ActionExists(kit, ka) && 0 < ai.ACT_ActionItemsNbGet(kit, ka)) item = ai.ACT_ItemCurGet(kit);
        done = item != 0;
    }

    if (p) {
        if (turnLeft_ == 0.0f) {
            if (turnBlend_ != 1.0f) p->steeringMutable().mbTurnBlendSet(turnBlend_);  // vt+0xD4 +0x234
        } else {
            const f32 a = turnLeft_;
            f32 step = dt * 3.1415927f;
            if (std::fabs(a) - dt * 3.1415927f < 0.0f) step = std::fabs(a);
            const f32 sign = a < 0.0f ? -1.0f : 1.0f;
            turnLeft_ = a - sign * step;
            p->pendingTurnSet(sign * step);  // +0xE0
            if (turnLeft_ != 0.0f) done = false;
        }

        p->steeringMutable().mbTimeScaleSet(turnScale_);  // vt+0xD4 +0x238
    }

    if (done) {
        crossing_ = 0;
        action_ = -1;
    }
}

void zd_BehaviourPathMove::command() {
    // 0x100A8BA0 without a link
#pragma clang fp contract(off)
    if (command_.targetType == 3 && !command_.targetEntity()) return;
    Actor& a = actor();
    work_.reset();
    work_.merge(command_);
    const core::Vec3 pos = a.object->zd_PosGet();
    const core::Vec3 sight = a.object->zd_SightGet();
    if (command_.targetType == 3) {
        const core::Vec3 look = a.puppet() ? a.puppet()->look() : sight;
        work_.resolve(pos, sight, a.eye(), look, a.maxSpeed());
    }

    if (!more_ && netNodes_.empty() && command_.targetType == 3) {
        // No more points: straight at the entity, facing it with m_IsAlwaysLookingAtTarget
        w_ = command_.targetPosition();
        if (a.alwaysLookingAtTarget()) {
            core::Vec3 d{w_.x - pos.x, w_.y - pos.y, w_.z - pos.z};
            if (std::fabs(d.x) <= 0.0001f && std::fabs(d.y) <= 0.0001f && std::fabs(d.z) <= 0.0001f) d = sight;
            const f32 inv = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
            work_.sight.direction({inv * d.x, inv * d.y, inv * d.z});
        }

        n_ = w_;
    } else {
        // The points again from the path when its navmesh rides an actor (+0x234 / +0x26C clear)
        if (path_ && path_->zd_HasPath()) {
            if (!cur_.noActor) path_->zd_PointGet(cur_.index, &cur_);
            if (!next_.noActor) path_->zd_PointGet(next_.index, &next_);
        }

        w_ = netCurrent_ ? netCurrent_->zd_PosGet() : cur_.pos;
        n_ = netNext_ ? netNext_->zd_PosGet() : next_.pos;
        if (netCurrent_ && netAction_ >= 0) {
            // 0x100A8BA0: a NET action's MagicBox end offsets the target while its
            // entry/exit animation moves the actor. Steps 1/2 back away from the
            // link; the other steps back along the incoming waypoint segment.
            core::Vec3 final{};
            if (BaseEnemy_Puppet* p = puppet()) {
                if (zd_MDF* kit = p->actions().kit()) g_AIFunctionTable->ACT_MBFinalPosGet(kit, netAction_, 0, &final);
            }

            if (linkStep_ == 1 || linkStep_ == 2) {
                const core::Vec3 dir = linkDir();  // 0x100A75A0
                w_ = {w_.x - dir.x * final.y, w_.y - dir.y * final.y, w_.z - dir.z * final.y};
            } else {
                const core::Vec3 back{p0_.x - w_.x, p0_.y - w_.y, p0_.z - w_.z};
                const f32 length = std::sqrt(back.x * back.x + back.y * back.y + back.z * back.z);
                if (length > 0.0001f) {
                    const core::Vec3 dir{back.x / length, back.y / length, back.z / length};
                    const core::Vec3 fromNode{pos.x - w_.x, pos.y - w_.y, pos.z - w_.z};
                    const f32 projected = std::fmax(0.0f, fromNode.x * dir.x + fromNode.y * dir.y + fromNode.z * dir.z);
                    const f32 limit = linkType_ == 0x20 ? final.z : final.y;
                    const f32 distance = std::fmin(std::fmin(limit, projected), length);  // 0x100A68A0

                    w_ = {w_.x + dir.x * distance, w_.y + dir.y * distance, w_.z + dir.z * distance};
                }
            }
        }

        // To the waypoint within 0.3 arriving at the cruise speed, the last within 0.01 stopping
        f32 radius = 0.01f, arrive = 0.0f;
        if ((more_ || netCurrent_) && (cur_.isLink != 1 || crossing_ == 4)) {
            radius = netCurrent_ ? 0.05f : 0.3f;
            zd_CommandSpeed s = command_.speed;  // 0x10259FC0, 0x10259E90
            s.resolve(a.maxSpeed());             // 0x1025AA20
            arrive = s.value;
        }

        work_.goToValue(w_, radius, arrive);  // 0x1025A460

        // The sight: halfway between the way in and the way out (0x10300CA0)
        core::Vec3 in{w_.x - p0_.x, w_.y - p0_.y, w_.z - p0_.z};
        if (std::fabs(in.x) <= 0.0001f && std::fabs(in.y) <= 0.0001f && std::fabs(in.z) <= 0.0001f) in = sight;
        f32 k = 1.0f / std::sqrt(in.y * in.y + in.x * in.x + in.z * in.z);
        in = {in.x * k, in.y * k, in.z * k};
        core::Vec3 out{n_.x - w_.x, n_.y - w_.y, n_.z - w_.z};
        if (std::fabs(out.x) <= 0.0001f && std::fabs(out.y) <= 0.0001f && std::fabs(out.z) <= 0.0001f) out = in;
        k = 1.0f / std::sqrt(out.y * out.y + out.x * out.x + out.z * out.z);
        out = {out.x * k, out.y * k, out.z * k};
        core::Vec3 s = vecSlerp(in, out, 0.5f, true);
        core::Vec3 up{0, 0, 1};  // DAT_1035C0E8

        if (crossing_ == 4 && netNodes_.size() >= 2) {
            // 0x100A8BA0: wall and ladder NETs exchange which axis follows the incoming
            // segment. The direction bit was set by the entry leg (0x100A84D1 / 0x100A84E9).
            const bool ascending = netNodes_[1]->zd_PosGet().z > netNodes_[0]->zd_PosGet().z;
            const core::Vec3 planar = netDirection_;
            if (linkType_ == 0x10) {
                s = in;
                up = planar * (ascending ? -1.0f : 1.0f);
            } else {
                const f32 sign = ascending ? 1.0f : -1.0f;
                s = planar * sign;
                up = in * sign;
            }
        } else if (cur_.isLink == 1) {
            // At a link's start: along the link, in the plane (0x100A75A0)
            const core::Vec3 d = linkDir();
            s = {d.x, d.y, 0.0f};
        } else if (a.alwaysLookingAtTarget() && command_.targetType == 3) {
            if (const Entity* e = command_.targetEntity()) {
                const core::Vec3 ep = e->object->zd_PosGet();
                const f32 x = ep.x - pos.x, y = ep.y - pos.y, z = ep.z - pos.z;
                if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
                    const f32 inv = 1.0f / std::sqrt(y * y + x * x + z * z);
                    s = {x * inv, y * inv, z * inv};
                }
            }
        }

        if (more_ || command_.sight.type != 1) {
            work_.sight.direction(s);  // 0x1025A4C0
            work_.sight.up = up;       // 0x1025A4A0
            work_.sight.exact = false;
        }
    }

    // The side of the way the actor is on: +0x194 (the command's +0xC4, the obstacle avoidance's
    // k) = ± half its distance to the line through the two waypoints, at most 1, positive on its
    // right (its X)
    const core::Vec3 c = projectOnLine(pos, p0_, w_);  // 0x10300F50
    const core::Vec3 d{pos.x - c.x, pos.y - c.y, pos.z - c.z};
    f32 k = std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z) * 0.5f;

    if (1.0f - k < 0.0f) k = 1.0f;
    const core::Vec3 x = a.object->zd_XAxisGet();  // vt+0x24
    work_.fC4 = x.y * d.y + d.x * x.x + x.z * d.z < 0.0f ? k * -1.0f : k * 1.0f;
}

void zd_BehaviourPathMove::follow(f32 dt, bool playing, f32* blend) {
    // 0x100A9B60 without a link
#pragma clang fp contract(off)
    Actor& a = actor();
    if (!playing) {
        if (action_ != -1) {
            if (BaseEnemy_Puppet* p = puppet()) p->stopAction(action_);
            action_ = -1;
        }

        // After a NET's crossing (+0x2F8 3 or 4) the path asked for again
        if (crossing_ == 0 && (linkStep_ == 3 || linkStep_ == 4)) {
            if (BaseEnemy_Puppet* p = puppet(); p && p->category(3)) p->categorySet(2);
            request();
            return;
        }

        const f32 r = work_.radius();
        const core::Vec3 up = crossing_ != 4 ? core::Vec3{0, 0, 1} : core::Vec3{};
        bool reached = a.reachedOnPath(p0_, w_, atLink_ ? w_ : n_, up, r);  // 0x102564B0

        // At a link's start, also facing the way of the command's sight within 0.5° (vt+0xEC,
        // 0x102566B0: the object's sight and the puppet's)
        if (reached && atLink_) reached = a.facing(work_.sight.dir, 0.008726646f);
        if (reached) {
            if (netCurrent_ || more_) {
                advance();
                return;
            }

            if (complete_) {
                state_ = 1;
                return;
            }

            // A partial path's end: failed when the target is on the navmesh; within 1.5 m of it,
            // the last stretch straight
            const core::Vec3 t = work_.targetPosition();
            navigation::zd_ProjectionRequest pr;  // 0x100A6BC0
            pr.pos = t;
            pr.surface = -1;
            pr.layer = request_.layer;
            pr.areaMask = request_.areaMask;
            core::Vec3 on{};
            if (path_ && path_->zd_Project(&pr, &on) && same(on, t, 0.0001f)) {
                state_ = 2;
                return;
            }

            const core::Vec3 pos = a.object->zd_PosGet();
            const f32 dx = t.x - pos.x;
            const f32 x2 = dx * dx;

            if (std::sqrt((t.y - pos.y) * (t.y - pos.y) + x2 + (t.z - pos.z) * (t.z - pos.z)) < 1.5f) {
                next_ = freshPoint(t);  // 0x100A6C30
                more_ = true;
                advance();
                return;
            }

            state_ = 2;
            return;
        }
    }

    BaseEnemy_Puppet* p = puppet();
    if (!p) return;
    if (p->category(3)) {
        // Climbing: failed when the current point's link is a ladder-like one that's off
        navigation::zd_LinkInfo info;
        info.type = 1;
        info.enabled = 1;
        if (g_navigation_Interface && g_navigation_Interface->zd_LinkInfoGet(cur_.linkClientId, &info) &&
            (info.type == 0x10 || info.type == 0x20) && info.enabled == 0)
            state_ = 2;

        return;
    }

    if (playing) return;

    // Stuck: under a fifth of the maximum speed or held by an actor right ahead
    const f32 sp = a.speed();      // vt+0x6C
    const f32 mx = a.maxSpeed();   // vt+0x64
    if (sp < mx * 0.2f || a.blocked(false, true, true)) {
        stuck_ = stuck_ + dt;
    } else {
        f32 s = stuck_ - dt;
        if (s < 0.0f) s = 0.0f;
        stuck_ = s;
    }

    if (a.blocked(true, false, true)) state_ = 2;  // facing a wall both rays hit
    if (2.0f < stuck_) {
        state_ = 3;
        return;
    }

    const core::Vec3 t = command_.targetPosition();
    const core::Vec3 pp = p->position();
    const f32 dist = std::sqrt((t.y - pp.y) * (t.y - pp.y) + (t.x - pp.x) * (t.x - pp.x));
    const f32 my = t.y - request_.dest.y, mxd = t.x - request_.dest.x;
    const f32 moved = std::sqrt(my * my + mxd * mxd);
    EnemyManager* em = EnemyManager::instance();  // 0x1002FC90

    if (!prevLink_) {
        const f32 r = command_.radius();
        f32 thr = 0.0001f;
        if (0.0001f - r < 0.0f) thr = r;
        if (thr < moved || 0.0f < stuck_)
            recompute_ = recompute_ + dt;
        else
            recompute_ = 0.0f;
        if (stuck_ == 0.0f && a.pathFindRecomputeCoef()) {
            // m_PathFindRecomputeCoef(dist) evaluated and dropped (docs/known-bugs.md #42)
            (void)g_AIFunctionTable->MTH_FloatCurve(a.pathFindRecomputeCoef(), dist);
        }

        if (1.0f < recompute_) {
            request();
            recompute_ = 0.0f;
        }
    }

    // Near a go-to's target or the next waypoint, when no other enemy is nearer to it: the
    // steering's share of the move against the root motion's (the submitted command's +0xC0; the
    // root motion 0x10280320 keeps it of the steering's speed, capped at the category's maximum)
    // up to 1 (0.7 for a waypoint)
    if (command_.targetType == 1) {
        const f32 r = command_.radius();
        if (r < 1.0f && dist < 3.0f && em) {
            f32 nd = 0.0f;
            if (em->nearest(t, &nd, true) == &a) {
                const f32 f = 1.0f - (dist - 1.0f) * 0.5f;
                f32 v = f;
                if (f < 0.0f) v = 0.0f;
                if (1.0f - f < 0.0f) v = 1.0f;
                *blend = v;
            }
        }
    }

    if (*blend < 1.0f && more_ && !same(p0_, w_, 1e-07f) && work_.targetType == 1) {
        const f32 r = work_.radius();
        if (r < 1.0f) {
            const f32 wy = w_.y - pp.y, wx = w_.x - pp.x;
            const f32 x2 = wx * wx;
            const f32 d2 = std::sqrt(wy * wy + x2);

            if (d2 < 3.0f) {
                if (cur_.isLink == 1) {
                    // A link's start: claimed on the way, else failed (0x100A8720)
                    if (!claim()) {
                        state_ = 2;
                        return;
                    }
                } else {
                    f32 nd = 0.0f;
                    if (!em || em->nearest(w_, &nd, true) != &a) return;
                }

                const f32 f = 1.0f - (d2 - 1.0f) * 0.5f;
                f32 v = 0.0f;
                if (0.0f <= f) v = f;
                if (1.0f - f < 0.0f) v = 1.0f;
                *blend = v;
                if (cur_.isLink != 1) *blend = v * 0.7f;
            }
        }
    }
}

i32 zd_BehaviourPathMove::update(f32 dt, bool abort) {
    // 0x100A7970
    f32 blend = 0.0f;
    if (state_ == 1 || state_ == 2) return state_;
    command();
    BaseEnemy_Puppet* p = puppet();
    if (p) p->commandedSet(false);  // +0x1F0
    const bool ended = !p || p->actions().zd_NotPlaying(action_);  // 0x1025BE80
    const bool playing = !ended;
    const bool timed = p && 0.0f < p->actions().timer();  // 0x1025BCD0: +0xF8

    if (abort && (ended || crossing_ == 2 || timed) && crossing_ != 4) {
        state_ = 3;
        return state_;
    }

    Actor& a = actor();
    if (crossing_ == 1) {
        if (ended) {
            if (p) p->stopAction(action_);
            a.crossingSet(false, false);
            action_ = -1;
            crossing_ = 0;
        }

        return state_;
    }

    if (crossing_ == 3) {
        linkUpdate(dt);  // 0x100A9860
        return state_;
    }

    if (crossing_ == 5) {
        doorBash(dt);  // 0x100A9900
        return state_;
    }

    if (crossing_ == 2) {
        turnUpdate(dt);
        return state_;
    }

    if (crossing_ != 0 && crossing_ != 4) return state_;
    if (ended && a.crossing(false)) a.crossingSet(false, false);
    follow(dt, playing, &blend);
    if (state_ != 0) return state_;
    if (command_.targetType == 3 && !command_.targetEntity()) return state_;  // 0x100A77C0
    if (!p) return state_;

    // Out of its default category (vt+0x124): its generic 0 (or 1 for 4) played first, locked
    const i32 cat = p->categoryDefault();
    if (crossing_ == 0 && !p->category(3) && !p->category(cat)) {
        action_ = p->genericLookup(cat == 4 ? 1 : 0);  // 0x1025BCF0
        p->playAction(action_, false, false, 0);       // 0x1025BF60
        a.crossingSet(true, true);
        crossing_ = 1;

        return state_;
    }

    work_.blend = blend;    // +0x190
    a.commandSubmit(work_);  // 0x1025B880
    p->commandedSet(p->actions().zd_NotPlaying(action_));
    return state_;
}

}  // namespace rabbids
