#include "Rabbids/Entity/actor_detector.h"

#include <cmath>

#include "Rabbids/Math/curves.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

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
    const core::Vec3 p0 = object->posGet();

    for (i32 i = 0; i < n; i++) {
        Slot& s = slots_[i];
        if (!detect) {
            s.flags &= ~8u;
            continue;
        }

        Actor* a = players[i]->actor;
        if (!a->alive() || (s.flags & 8)) continue;
        const core::Vec3 pp = a->object->posGet();  // 0x1019A150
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

bool ActorDetector::pointGet(core::Vec3* out) const {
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

}  // namespace rabbids
