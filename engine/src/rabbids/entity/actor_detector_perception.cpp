#include <cmath>

#include "rabbids/entity/actor_detector.h"
#include "rabbids/curves.h"
#include "rabbids/managers/interest_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/random.h"
#include "rabbids/vector.h"

// rabbids::ActorDetector's perception (rabbids/entity/actor_detector.h): its update (vt+0x204,
// 0x10258C60), the line of sight (0x10258600), the torch (0x10257F20) and the habituation
// (0x10257CA0, 0x102592E0, 0x10295BF0). docs/gameplay/zombies.md 5.2 to 5.4.
namespace rabbids {

namespace {
i32 validPlayers(zd_Player* out[4]) {
    // 0x102DB660
    PlayerManager* pm = PlayerManager::instance();
    i32 n = 0;
    if (!pm) return 0;
    for (int i = 0; i < 4; i++)
        if (zd_Player* p = pm->slot(i); p && p->state == 0 && p->actor) out[n++] = p;

    return n;
}
}  // namespace

void ActorDetector::stimulusEntitySet(const Entity* e, u32 type) {
    // 0x10258A50
    perceived_ = type;
    stimulusEntity_ = e ? g_AIFunctionTable->OBJ_ObjRefGet(e->object) : nullptr;
}

void ActorDetector::stimulusSet(core::Vec3 position, u32 type, i32 priority) {
    // 0x102955A0's end
    stimulusPos_ = position;
    heard_ = true;
    perceived_ = type;
    priority_ = priority;
}

bool ActorDetector::ignored(zd_OBJRef* emitter, u32 type) const {
    // 0x10295BF0: a matching entry (emitter and type) ignores it when a draw of the random table
    // isn't over its probability; each matching entry draws
    for (const Ignore& e : ignore_) {
        if (e.emitter != emitter || e.type != type) continue;
        if (!(e.probability < g_zd_RandomTable.next())) return true;
    }

    return false;
}

void ActorDetector::ignoreAdd(zd_OBJRef* emitter, u32 type, f32 rate, f32 duration) {
    // 0x10257CA0: an entry of that emitter and type renewed, else added
    for (Ignore& e : ignore_)
        if (e.emitter == emitter && e.type == type) {
            e.rate = rate;
            e.timer = 0.0f;
            e.probability = 1.0f;
            e.duration = duration;

            return;
        }
    ignore_.push_back({emitter, type, 0.0f, duration, 1.0f, rate});
}

void ActorDetector::ignoreDecay(f32 dt) {
    // 0x102592E0: the probability 1 for the duration, then down by the rate, the entry dropped at 0
#pragma clang fp contract(off)
    for (size_t i = 0; i < ignore_.size();) {
        Ignore& e = ignore_[i];
        const f32 t = e.timer;
        e.timer = t + dt;
        if (t + dt < e.duration) {
            e.probability = 1.0f;
            i++;
            continue;
        }

        const f32 p = e.probability - e.rate * dt;
        e.probability = p;
        if (0.0f < p)
            i++;
        else
            ignore_.erase(ignore_.begin() + i);
    }
}

bool ActorDetector::lineOfSight(const Actor& target, f32 halfAngle) const {
    // 0x10258600: from 1 m above the feet to 1 m above the target's, within the half angle of the
    // look (the puppet's vt+0xFC, the object's sight without one; not tested at π), a ray of mask
    // 0x801 with the target's first puppet's bodies left out
#pragma clang fp contract(off)
    const core::Vec3 tp = target.object->zd_PosGet();
    const f32 tz = tp.z + 1.0f;
    const core::Vec3 p = object->zd_PosGet();
    const core::Vec3 from{p.x, p.y, p.z + 1.0f};
    const core::Vec3 delta{tp.x - from.x, tp.y - from.y, tz - from.z};

    if (halfAngle != 3.1415927f) {
        const core::Vec3 look = puppet_ ? puppet_->look() : object->zd_SightGet();
        if (halfAngle < vecAngleUnsigned(delta, look)) return false;  // 0x1006EA50
    }

    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* q = phys.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* r = phys.zd_RayNew();                  // vt+0xBC

    r->zd_Set(&from, &delta);
    q->zd_QueryMaskSet(0x801, 0);
    if (const Puppet* tpup = target.puppet()) q->zd_IgnoreObject(tpup->object);  // (its vt+0x94(0))
    physics::zd_World* w = phys.zd_WorldGet(0);
    r->zd_Commit();
    q->zd_Commit();
    physics::zd_Result* res = phys.zd_CastRayWorld(0, w, r, 0, q);  // vt+0x84
    phys.zd_QueriesRun(0);                                          // vt+0xFC(0)
    const bool visible = !(res && res->zd_HasHit());  // vt+0x10
    if (res) phys.zd_ResultRelease(res);
    phys.zd_QueryParamsRelease(q);
    phys.zd_RayRelease(r);

    return visible;
}

bool ActorDetector::torchSees(f32 distance, const PlayableActor* player) const {
    // 0x10257F20: within m_detectFlashLight_Radius (horizontally), the torch's high beam lit, the
    // eye (vt+0x5C) in its 15° cone (0x10300CD0) and a clear ray from the torch (one hit, the
    // zombie's puppet and the player's arms left out)
#pragma clang fp contract(off)
    if (flashLightRadius_ <= distance || !player) return false;
    zd_OBJ* light = player->flashLightObject();  // PA+0xE68
    if (!light || !player->flashLightHighLit()) return false;  // 0x10180670
    const core::Vec3 tp = light->zd_PosGet();    // vt+0x18
    core::Vec3 ax = light->zd_SightGet();         // vt+0x2C
    const core::Vec3 e = eye();
    const core::Vec3 d{e.x - tp.x, e.y - tp.y, e.z - tp.z};

    // 0x10300CD0's test: inside the cone when cos(0.2618) < (d · axis) / |d| (the axis normalised)
    const f32 al = std::sqrt(ax.x * ax.x + ax.y * ax.y + ax.z * ax.z);
    if (al == 0.0f) {
        ax = {};
    } else {
        const f32 k = 1.0f / al;
        ax = {k * ax.x, k * ax.y, k * ax.z};
    }

    const f32 dl = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (!(std::cos(0.2618f) < (d.x * ax.x + d.y * ax.y + d.z * ax.z) / dl)) return false;
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* q = phys.zd_QueryParamsNew();  // 0x1003C1C0 (mask 0x52801)
    physics::zd_Ray* r = phys.zd_RayNew();

    r->zd_Set(&tp, &d);
    if (puppet_) q->zd_IgnoreObject(puppet_->object);

    // (the player's puppet's vt+0x94(1) and (2), the arms' third-person bodies: [I] none here)
    r->zd_Commit();
    q->zd_Commit();
    physics::zd_Result* res = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
    phys.zd_QueriesRun(0);
    const bool clear = !res || res->zd_CountGet() == 0;
    if (res) phys.zd_ResultRelease(res);
    phys.zd_QueryParamsRelease(q);
    phys.zd_RayRelease(r);

    return clear;
}

void ActorDetector::perceptionUpdate(f32 dt) {
    // vt+0x204 (0x10258C60)
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (0.0f < omniTimer_) {
        omniTimer_ = omniTimer_ - dt;
        if (omniTimer_ <= 0.0f) detectorType_ = timedSavedType_;  // only the type: known-bugs.md #43
    }

    u32 bits = capacity_;
    heard_ = false;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
    if (ai.OBJ_IsDying(object) == 0) {
        if (InterestManager* im = InterestManager::instance()) {
            const core::Vec3 p = object->zd_PosGet();
            bits = im->inhibitionMask(capacity_, p);                                   // 0x10295AD0
            im->select(bits, ai.OBJ_ObjRefGet(object), *this, object->zd_PosGet(), 0.9f, 1.0f);  // 0x102955A0
        }
    }

    zd_Player* players[4];
    const i32 n = validPlayers(players);
    if (!(bits & 0x100) && !(bits & 2)) {
        // Blind: everyone forgotten
        for (i32 i = 0; i < n; i++) {
            slots_[i].timer = 0.0f;
            slots_[i].flags &= ~8u;
        }
    } else {
        const core::Vec3 p0 = object->zd_PosGet();
        const f32 D = detectionDistance_, H = detectionHeight_;
        for (i32 i = 0; i < n; i++) {
            Slot& s = slots_[i];
            PlayableActor* pa = players[i]->actor;
            if (s.flags & 8) {
                if (!pa->alive()) {
                    s.flags &= ~8u;
                } else if (hasMemory_) {
                    const f32 t = s.timer + dt;
                    s.timer = t;
                    if (t < targetLifeTime_ || t == targetLifeTime_) {
                        if (recheck_ < t && t != recheck_) {
                            if (detectorType_ <= 2 && 0 <= detectorType_)
                                s.timer = 0.0f;
                            else if ((detectorType_ == 3 || detectorType_ == 4) && lineOfSight(*pa, 3.1415927f))
                                s.timer = 0.0f;  // 0x10097AB0
                        }
                    } else {
                        // Lost: a last-known-position stimulus at the player's position now, for
                        // this zombie only (5 s, priority 1)
                        s.timer = 0.0f;
                        s.flags &= ~8u;
                        if (InterestManager* im = InterestManager::instance())
                            im->emit(pa->object->zd_PosGet(), 5.0f, 0.0f, 0.0f, 1, false, object, 0x2000, object);
                    }
                }

                perceived_ = (bits & 0x100) ? 0x100 : 2;
            }

            if (!pa->alive() || (s.flags & 8)) continue;
            const core::Vec3 pp = pa->object->zd_PosGet();  // 0x1019A150
            const f32 dx = pp.x - p0.x, dy = pp.y - p0.y;
            const f32 dz = std::fabs(pp.z - p0.z);
            const f32 d = std::sqrt(dy * dy + dx * dx);
            bool seen = false;

            if (bits & 0x100) {
                switch (detectorType_) {
                    case 0:
                        seen = d < D && dz < H;
                        break;
                    case 1: {
                        const core::Vec3 look = puppet_ ? puppet_->look() : object->zd_SightGet();  // 0x10024220
                        core::Vec3 dir = look;
                        if (d != 0.0f) {
                            const f32 k = 1.0f / d;
                            dir = {dx * k, dy * k, k * 0.0f};
                        }

                        const f32 c =
                            evalCurve(distanceByDotCurve_, dir.y * look.y + dir.x * look.x + dir.z * look.z, 0.0f);
                        seen = d < c * D;
                        break;
                    }
                    case 2:
                        seen = true;
                        break;
                    case 3:
                        seen = d < D && dz < H && lineOfSight(*pa, sightAngle_ * 0.017453292f);
                        break;
                    case 4:
                        seen = lineOfSight(*pa, sightAngle_ * 0.017453292f);
                        break;
                    default:
                        break;
                }
            }

            if (seen) {
                s.distance = d;
                s.flags = (s.flags & ~4u) | 8u;
                s.timer = 0.0f;
                perceived_ = 0x100;
            }

            if (!(s.flags & 8) && (bits & 2)) {
                if (forceTorch_ || torchSees(d, pa)) {
                    s.distance = d;
                    s.flags = (s.flags & ~4u) | 8u;
                    s.timer = 0.0f;
                    perceived_ = 2;
                    forceTorch_ = false;
                }
            }
        }
        // (m_DisplayDetectionZone's drawing, 0x10257D50: a debug display)
    }

    // An attacker whose object is dying is forgotten
    if (zd_OBJ* a = attacker_ ? ai.SCR_ObjRefResolve(attacker_) : nullptr) {
        zd_MDF* m = ai.OBJ_MDFGet(a, 0x45, 0);
        if (auto* e = m ? dynamic_cast<Entity*>(g_ai_EngineInterface->zd_ModelGet(m)) : nullptr)
            if (ai.OBJ_IsDying(e->object)) attacker_ = nullptr;
    }

    if (perceived_ != 0) roamValid_ = false;
}

void ActorDetector::attackerLearn(const zd_Paf& paf) {
    // 0x10258810 after 0x10255510
#pragma clang fp contract(off)
    Entity* sender = paf.sender.get();  // 0x1025C1C0
    if (!hasTarget(true)) {
        // a rabbids::Actor (0xF3DCCF95) with a player record (+0x328), alive (0x1019A350): its slot
        // (the record's +0x1C; [I] slot 0, the single player)
        auto* pa = dynamic_cast<PlayableActor*>(sender);
        if (!pa || !pa->player() || !pa->alive()) return;
        const core::Vec3 pp = pa->object->zd_PosGet();  // 0x1019A150
        const core::Vec3 zp = object->zd_PosGet();
        Slot& s = slots_[0];

        s.flags = (s.flags & ~4u) | 8u;
        s.timer = 0.0f;
        const f32 z = -zp.z;
        s.distance = std::sqrt((pp.y - zp.y) * (pp.y - zp.y) + (pp.x - zp.x) * (pp.x - zp.x) + z * z);

        return;
    }

    if (sender && sender->type() != 0x15) attacker_ = g_AIFunctionTable->OBJ_ObjRefGet(sender->object);
}

}  // namespace rabbids
