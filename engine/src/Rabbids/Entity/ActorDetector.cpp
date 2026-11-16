#include "Rabbids/Entity/ActorDetector.h"

#include <cmath>

#include "Rabbids/Math/Curves.h"
#include "Rabbids/Zombies/interest_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Math/Vector.h"

// ActorDetector (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActorDetector.cpp                 (no class of its own)
//   ActorDetector.cpp      (no class of its own)

namespace Rabbids {

namespace {
// 0x102DB660 (PlayerManager, max 4): the slots with a player whose state (+0x18) is 0 and that
// has an actor (0x1019A080), compacted
i32 validPlayers(Player* out[4]) {
    PlayerManager* pm = PlayerManager::instance();
    i32 n = 0;
    if (!pm) return 0;
    for (int i = 0; i < 4; i++)
        if (Player* p = pm->slot(i); p && p->state == 0 && p->actor) out[n++] = p;

    return n;
}

Entity* modelOf(OBJRef* ref) {
    // SCR_ObjRefResolve, OBJ_MDFGet(object, 0x45, 0), ai::EngineInterface vt+0x2C
    if (!ref) return nullptr;
    OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(ref);
    if (!o) return nullptr;
    MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);

    return m ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(m)) : nullptr;
}
}  // namespace

ActorDetector::ActorDetector(const reflx::View& values, const char* className)
    : Actor(values.base("rabbids::Actor"), className) {
    // 0x102579E0: the reflected fields (0x102594A0)
    m_DetectorType = values.i32Field("m_DetectorType").value_or(0);
    m_detectionDistance = values.f32Field("m_detectionDistance").value_or(0.0f);
    m_detectionHeight = values.f32Field("m_detectionHeight").value_or(0.0f);
    m_DistancebyDotProductCurve = curveGet(values.keyField("m_DistancebyDotProductCurve").value_or(0));
    m_SightAngle = values.f32Field("m_SightAngle").value_or(0.0f);
    m_targetLifeTime = values.f32Field("m_targetLifeTime").value_or(0.0f);
    m_detectFlashLight_Radius = values.f32Field("m_detectFlashLight_Radius").value_or(0.0f);
    m_VisualDetection_Min[0] = values.f32Field("m_VisualDetection_MinDuration").value_or(0.0f);
    m_VisualDetection_Min[1] = values.f32Field("m_VisualDetection_MaxDuration").value_or(0.0f);
    m_SoundDetection_Min[0] = values.f32Field("m_SoundDetection_MinDuration").value_or(0.0f);
    m_SoundDetection_Min[1] = values.f32Field("m_SoundDetection_MaxDuration").value_or(0.0f);
    m_SmellDetection_Min[0] = values.f32Field("m_SmellDetection_MinDuration").value_or(0.0f);
    m_SmellDetection_Min[1] = values.f32Field("m_SmellDetection_MaxDuration").value_or(0.0f);
    m_DisplayDetectionZone = values.boolField("m_DisplayDetectionZone").value_or(false);
    perceptionCapacity_ = values.u32Field("m_PerceptionCapacity").value_or(0);
    capacity_ = perceptionCapacity_;
}

void ActorDetector::detectorReset() {
    // 0x10259420, after the Actor's reset
    savedType_ = m_DetectorType;
    savedDistance_ = m_detectionDistance;
    savedCapacity_ = capacity_;
    savedLifeTime_ = m_targetLifeTime;
    recheck_ = 0.0f;
    hasMemory_ = detectAllPending_ = false;  // (+0x460 / +0x461 as a word)
    forceTorch_ = waitFlag_ = false;         // (+0x464 / +0x465 as a word)
    omniscientCalled_ = false;
}

void ActorDetector::capacitySet(u32 capacity, bool keep) {
    // 0x10258BC0
    if (keep) capacity &= savedCapacity_;
    capacity_ = capacity;
}

void ActorDetector::omniscientSet(i32 mode, f32 duration) {
    // 0x10257E80, then 0x10258AA0
    omniscientCalled_ = true;
    omniscient_ = mode;
    bool detect = false;
    if (mode == 1) {
        if (0.0f < duration) {
            omniTimer_ = duration;
            timedSavedType_ = m_DetectorType;
        }

        m_DetectorType = 2;
        capacity_ = 0x113113;
        detect = true;
    } else if (mode != 2) {
        m_DetectorType = savedType_;
        capacity_ = savedCapacity_ & 0x113113u;
    } else {
        m_DetectorType = -1;
        capacity_ = 0;
    }

    playersDetect(detect);
}

void ActorDetector::playersDetect(bool detect) {
    // 0x10258AA0: every valid player detected (alive and not yet, its horizontal distance), or
    // forgotten; forgetting also drops this actor's last-known-position stimulus (the interest
    // manager's 0x10295E80) and the controller's point (its vt+0xC)
    Player* players[4];
    const i32 n = validPlayers(players);
    const Gear::Vec3 p0 = object->posGet();

    for (i32 i = 0; i < n; i++) {
        Slot& s = slots_[i];
        if (!detect) {
            s.flags &= ~8u;
            continue;
        }

        Actor* a = players[i]->actor;
        if (!a->alive() || (s.flags & 8)) continue;
        const Gear::Vec3 pp = a->object->posGet();  // 0x1019A150
        const f32 dy = pp.y - p0.y, dx = pp.x - p0.x;
        s.flags = (s.flags & ~4u) | 8u;
        s.timer = 0.0f;
        s.distance = std::sqrt(dy * dy + dx * dx);
    }

    if (!detect) {
        if (InterestManager* im = InterestManager::instance()) im->remove(object, 0x2000);  // 0x10295E80
        controllerForget();
    }
}

void ActorDetector::perceptionReset() {
    // 0x102584A0
    const f32 half = m_targetLifeTime * 0.5f;
    run_ = false;
    forceTorch_ = false;
    hasMemory_ = 0.0f <= m_targetLifeTime;
    recheck_ = half - 1.0f < 0.0f ? half : 1.0f;
    attacker_ = nullptr;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
    omniTimer_ = -1.0f;
    for (Slot& s : slots_) {
        s.flags &= ~0xCu;
        s.distance = 0.0f;
        s.timer = 0.0f;
    }

    if (detectAllPending_) {
        detectAllPending_ = false;
        playersDetect(true);  // 0x10258AA0(1)
    }
}

void ActorDetector::perceptionForget() {
    // 0x102589B0
    for (Slot& s : slots_) {
        s.flags &= ~0xCu;
        s.distance = 0.0f;
        s.timer = 0.0f;
    }

    attacker_ = nullptr;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
}

Entity* ActorDetector::bestTarget(bool playersOnly, bool playersFirst) const {
    // 0x10258260
    Entity* best = nullptr;
    for (int i = 0; i < 4; i++) {
        if ((slots_[i].flags & 8) && !(slots_[i].flags & 4)) {
            // 0x102DBCF0(i): the player slot's +0x44
            PlayerManager* pm = PlayerManager::instance();
            Player* p = pm ? pm->slot(i) : nullptr;
            best = p ? p->actor : nullptr;

            break;
        }
    }

    if (!playersOnly && (!playersFirst || !best))
        if (Entity* a = modelOf(attacker_)) best = a;
    if (!best)
        if (Entity* e = modelOf(stimulusEntity_); e && (!playersOnly || e->type() == 0x15)) best = e;
    if ((heard_ || roamValid_) && 4 < priority_) best = nullptr;

    return best;
}

bool ActorDetector::hasTarget(bool playersOnly) const {
    // 0x102583B0
    for (const Slot& s : slots_)
        if (s.flags & 8) return true;
    if (!playersOnly && modelOf(attacker_)) return true;

    return modelOf(stimulusEntity_) != nullptr;
}

bool ActorDetector::pointGet(Gear::Vec3* out) const {
    // 0x100B0390
    const bool r = heard_ || roamValid_;
    if (heard_)
        *out = stimulusPos_;
    else if (roamValid_)
        *out = roamPoint_;

    return r;
}

void ActorDetector::chaseFlagSet(const Entity* target, bool on) {
    // 0x10258C20: a player's slot (by the player's own index, *(PA+0x328)+0x1C: [I] slot 0, the
    // single player)
    if (!target || target->type() != 0x15) return;
    Slot& s = slots_[0];
    s.flags = (s.flags & ~0x10u) | (on ? 0x10u : 0u);
}

// rabbids::ActorDetector's perception (Rabbids/Entity/ActorDetector.h): its update (vt+0x204,
// 0x10258C60), the line of sight (0x10258600), the torch (0x10257F20) and the habituation
// (0x10257CA0, 0x102592E0, 0x10295BF0). docs/gameplay/zombies.md 5.2 to 5.4.
// (validPlayers, 0x102DB660, is the one at the top of this file: the perception's copy was the same)

void ActorDetector::stimulusEntitySet(const Entity* e, u32 type) {
    // 0x10258A50
    perceived_ = type;
    stimulusEntity_ = e ? g_AIFunctionTable->OBJ_ObjRefGet(e->object) : nullptr;
}

void ActorDetector::stimulusSet(Gear::Vec3 position, u32 type, i32 priority) {
    // 0x102955A0's end
    stimulusPos_ = position;
    heard_ = true;
    perceived_ = type;
    priority_ = priority;
}

bool ActorDetector::ignored(OBJRef* emitter, u32 type) const {
    // 0x10295BF0: a matching entry (emitter and type) ignores it when a draw of the random table
    // isn't over its probability; each matching entry draws
    for (const Ignore& e : ignore_) {
        if (e.emitter != emitter || e.type != type) continue;
        if (!(e.probability < g_zd_RandomTable.next())) return true;
    }

    return false;
}

void ActorDetector::ignoreAdd(OBJRef* emitter, u32 type, f32 rate, f32 duration) {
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
    const Gear::Vec3 tp = target.object->posGet();
    const f32 tz = tp.z + 1.0f;
    const Gear::Vec3 p = object->posGet();
    const Gear::Vec3 from{p.x, p.y, p.z + 1.0f};
    const Gear::Vec3 delta{tp.x - from.x, tp.y - from.y, tz - from.z};

    if (halfAngle != 3.1415927f) {
        const Gear::Vec3 look = puppet_ ? puppet_->look() : object->sightGet();
        if (halfAngle < vecAngleUnsigned(delta, look)) return false;  // 0x1006EA50
    }

    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* q = phys.queryParamsNew();  // vt+0xF4
    physics::Ray* r = phys.rayNew();                  // vt+0xBC

    r->set(&from, &delta);
    q->queryMaskSet(0x801, 0);
    if (const Puppet* tpup = target.puppet()) q->ignoreObject(tpup->object);  // (its vt+0x94(0))
    physics::World* w = phys.worldGet(0);
    r->commit();
    q->commit();
    physics::Result* res = phys.castRayWorld(0, w, r, 0, q);  // vt+0x84
    phys.queriesRun(0);                                          // vt+0xFC(0)
    const bool visible = !(res && res->hasHit());  // vt+0x10
    if (res) phys.resultRelease(res);
    phys.queryParamsRelease(q);
    phys.rayRelease(r);

    return visible;
}

bool ActorDetector::torchSees(f32 distance, const PlayableActor* player) const {
    // 0x10257F20: within m_detectFlashLight_Radius (horizontally), the torch's high beam lit, the
    // eye (vt+0x5C) in its 15° cone (0x10300CD0) and a clear ray from the torch (one hit, the
    // zombie's puppet and the player's arms left out)
#pragma clang fp contract(off)
    if (m_detectFlashLight_Radius <= distance || !player) return false;
    OBJ* light = player->flashLightObject();  // PA+0xE68
    if (!light || !player->flashLightHighLit()) return false;  // 0x10180670
    const Gear::Vec3 tp = light->posGet();    // vt+0x18
    Gear::Vec3 ax = light->sightGet();         // vt+0x2C
    const Gear::Vec3 e = eye();
    const Gear::Vec3 d{e.x - tp.x, e.y - tp.y, e.z - tp.z};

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
    physics::QueryParams* q = phys.queryParamsNew();  // 0x1003C1C0 (mask 0x52801)
    physics::Ray* r = phys.rayNew();

    r->set(&tp, &d);
    if (puppet_) q->ignoreObject(puppet_->object);

    // (the player's puppet's vt+0x94(1) and (2), the arms' third-person bodies: [I] none here)
    r->commit();
    q->commit();
    physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
    phys.queriesRun(0);
    const bool clear = !res || res->countGet() == 0;
    if (res) phys.resultRelease(res);
    phys.queryParamsRelease(q);
    phys.rayRelease(r);

    return clear;
}

void ActorDetector::perceptionUpdate(f32 dt) {
    // vt+0x204 (0x10258C60)
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (0.0f < omniTimer_) {
        omniTimer_ = omniTimer_ - dt;
        if (omniTimer_ <= 0.0f) m_DetectorType = timedSavedType_;  // only the type: known-bugs.md #43
    }

    u32 bits = capacity_;
    heard_ = false;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
    if (ai.OBJ_IsDying(object) == 0) {
        if (InterestManager* im = InterestManager::instance()) {
            const Gear::Vec3 p = object->posGet();
            bits = im->inhibitionMask(capacity_, p);                                   // 0x10295AD0
            im->select(bits, ai.OBJ_ObjRefGet(object), *this, object->posGet(), 0.9f, 1.0f);  // 0x102955A0
        }
    }

    Player* players[4];
    const i32 n = validPlayers(players);
    if (!(bits & 0x100) && !(bits & 2)) {
        // Blind: everyone forgotten
        for (i32 i = 0; i < n; i++) {
            slots_[i].timer = 0.0f;
            slots_[i].flags &= ~8u;
        }
    } else {
        const Gear::Vec3 p0 = object->posGet();
        const f32 D = m_detectionDistance, H = m_detectionHeight;
        for (i32 i = 0; i < n; i++) {
            Slot& s = slots_[i];
            PlayableActor* pa = players[i]->actor;
            if (s.flags & 8) {
                if (!pa->alive()) {
                    s.flags &= ~8u;
                } else if (hasMemory_) {
                    const f32 t = s.timer + dt;
                    s.timer = t;
                    if (t < m_targetLifeTime || t == m_targetLifeTime) {
                        if (recheck_ < t && t != recheck_) {
                            if (m_DetectorType <= 2 && 0 <= m_DetectorType)
                                s.timer = 0.0f;
                            else if ((m_DetectorType == 3 || m_DetectorType == 4) && lineOfSight(*pa, 3.1415927f))
                                s.timer = 0.0f;  // 0x10097AB0
                        }
                    } else {
                        // Lost: a last-known-position stimulus at the player's position now, for
                        // this zombie only (5 s, priority 1)
                        s.timer = 0.0f;
                        s.flags &= ~8u;
                        if (InterestManager* im = InterestManager::instance())
                            im->emit(pa->object->posGet(), 5.0f, 0.0f, 0.0f, 1, false, object, 0x2000, object);
                    }
                }

                perceived_ = (bits & 0x100) ? 0x100 : 2;
            }

            if (!pa->alive() || (s.flags & 8)) continue;
            const Gear::Vec3 pp = pa->object->posGet();  // 0x1019A150
            const f32 dx = pp.x - p0.x, dy = pp.y - p0.y;
            const f32 dz = std::fabs(pp.z - p0.z);
            const f32 d = std::sqrt(dy * dy + dx * dx);
            bool seen = false;

            if (bits & 0x100) {
                switch (m_DetectorType) {
                    case 0:
                        seen = d < D && dz < H;
                        break;
                    case 1: {
                        const Gear::Vec3 look = puppet_ ? puppet_->look() : object->sightGet();  // 0x10024220
                        Gear::Vec3 dir = look;
                        if (d != 0.0f) {
                            const f32 k = 1.0f / d;
                            dir = {dx * k, dy * k, k * 0.0f};
                        }

                        const f32 c = evalCurve(m_DistancebyDotProductCurve,
                                                dir.y * look.y + dir.x * look.x + dir.z * look.z, 0.0f);
                        seen = d < c * D;
                        break;
                    }
                    case 2:
                        seen = true;
                        break;
                    case 3:
                        seen = d < D && dz < H && lineOfSight(*pa, m_SightAngle * 0.017453292f);
                        break;
                    case 4:
                        seen = lineOfSight(*pa, m_SightAngle * 0.017453292f);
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
    if (OBJ* a = attacker_ ? ai.SCR_ObjRefResolve(attacker_) : nullptr) {
        MDF* m = ai.OBJ_MDFGet(a, 0x45, 0);
        if (auto* e = m ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(m)) : nullptr)
            if (ai.OBJ_IsDying(e->object)) attacker_ = nullptr;
    }

    if (perceived_ != 0) roamValid_ = false;
}

void ActorDetector::attackerLearn(const DamageInfo& paf) {
    // 0x10258810 after 0x10255510
#pragma clang fp contract(off)
    Entity* sender = paf.sender.get();  // 0x1025C1C0
    if (!hasTarget(true)) {
        // a rabbids::Actor (0xF3DCCF95) with a player record (+0x328), alive (0x1019A350): its slot
        // (the record's +0x1C; [I] slot 0, the single player)
        auto* pa = dynamic_cast<PlayableActor*>(sender);
        if (!pa || !pa->player() || !pa->alive()) return;
        const Gear::Vec3 pp = pa->object->posGet();  // 0x1019A150
        const Gear::Vec3 zp = object->posGet();
        Slot& s = slots_[0];

        s.flags = (s.flags & ~4u) | 8u;
        s.timer = 0.0f;
        const f32 z = -zp.z;
        s.distance = std::sqrt((pp.y - zp.y) * (pp.y - zp.y) + (pp.x - zp.x) * (pp.x - zp.x) + z * z);

        return;
    }

    if (sender && sender->type() != 0x15) attacker_ = g_AIFunctionTable->OBJ_ObjRefGet(sender->object);
}

}  // namespace Rabbids
