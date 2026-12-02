// ActorDetector.cpp: what a zombie perceives. rabbids::ActorDetector (the base of rabbids::BunnyActor) holds
// the detector's reflected fields and its run-time state, and this file the rest: the omniscience switch
// (vt+0x150), the perception's reset and update (vt+0x204: the stimuli, the line of sight, the torch, the memory
// of a detected player), the habituation list (what it learns to ignore) and the attackers it learns.
// Was: actor_detector.cpp, actor_detector_perception.cpp (ActorDetector.h was already named).
// Specified in docs/gameplay/zombies.md 5 (5.2 to 5.4 the perception, 5.6 what the brain reads),
// docs/known-bugs.md #43 and #61.

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Gear/Logging/Trace.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"

namespace Rabbids {

namespace {

// How many players the game has at most (PlayerManager's max, 0x102DB660) and so how many slots a detector keeps.
constexpr i32 kMaxPlayers = 4;

// The detector's types (m_DetectorType, tested by the update 0x10258C60), and the blind one the omniscience sets.
constexpr i32 kDetectorTypeRadius = 0;           // the horizontal distance under m_detectionDistance, and the height
constexpr i32 kDetectorTypeCurve = 1;            // the distance under m_detectionDistance scaled by the look's curve
constexpr i32 kDetectorTypeOmniscient = 2;       // sees every player
constexpr i32 kDetectorTypeRadiusAndSight = 3;   // the radius test and a clear line of sight in the half angle
constexpr i32 kDetectorTypeSight = 4;            // a clear line of sight in the half angle only
constexpr i32 kDetectorTypeBlind = -1;           // sees nobody (the omniscience's mode 2)

// The omniscience switch's modes (vt+0x150, 0x10257E80): any other mode restores the saved type and capacity.
constexpr i32 kOmniscientAll = 1;    // every live player detected
constexpr i32 kOmniscientBlind = 2;  // blind and deaf

// The capacity bits (the perception's capacity, +0x3B8) the update tests: the stimulus' types it perceives.
constexpr u32 kCapacitySight = 0x100;  // the zombie sees (the perceived type 0x100: seen)
constexpr u32 kCapacityTorch = 2;      // the torch lights it (the perceived type 2)

// The capacity the omniscience gives, and the bits a restore keeps of the saved capacity (0x10257E80).
// [I] The meaning of its other bits (the senses of the interest manager's types) isn't traced.
constexpr u32 kCapacityOmniscient = 0x113113;

// A slot's flags (see ActorDetector::Slot): detected, cleared on detection, the chase's.
constexpr u32 kSlotDetected = 8;
constexpr u32 kSlotCleared = 4;
constexpr u32 kSlotChase = 0x10;
constexpr u32 kSlotDetectedAndCleared = kSlotDetected | kSlotCleared;  // 0xC, what the forgetting clears

// The perceived-stimulus type of a last-known-position stimulus (the interest manager's emit at the memory's end,
// removed by 0x10295E80 when the players are forgotten).
constexpr u32 kStimulusLastKnownPosition = 0x2000;

// The entity type (Entity::type, +0x54 m_type) of the player.
constexpr i32 kEntityTypePlayer = 0x15;

// The model modifier of an object (OBJ_MDFGet(object, 0x45, 0): the component class of its entity).
constexpr i64 kModelModifierType = 0x45;

// The last-known-position stimulus a lost player leaves (the memory's end): life, priority.
constexpr f32 kLastKnownPositionLife = 5.0f;
constexpr i32 kLastKnownPositionPriority = 1;

// The scales the interest manager's selection divides the smell and the hearing by (0x102955A0's arguments).
// [I] Named by what the update passes: 0.9 for smell, 1.0 for audition.
constexpr f32 kSmellScale = 0.9f;
constexpr f32 kAuditionScale = 1.0f;

// A perceived stimulus or a roaming point of a priority above this one blocks the best target (0x10258260).
constexpr i32 kBlockingPriority = 4;

// The line of sight (0x10258600): the ray's ends are 1 m above the feet; the ray's collision mask; π (no test).
constexpr f32 kSightHeight = 1.0f;
constexpr u32 kSightRayMask = 0x801;
constexpr f32 kPi = 3.1415927f;
constexpr f32 kDegreesToRadians = 0.017453292f;

// The torch's cone (0x10300CD0): its half angle, 15 degrees.
constexpr f32 kTorchConeHalfAngle = 0.2618f;

// Ours (co-op, coop.md 12.23): how much nearer another player must be before a zombie leaves the one it chases. [I]
constexpr f32 kCoopSwitchMargin = 2.0f;

// 0x102DB660 (PlayerManager, max 4): the slots with a player whose state (+0x18) is 0 and that
// has an actor (0x1019A080), compacted
i32 validPlayers(Player* out[kMaxPlayers]) {
    PlayerManager* playerManager = PlayerManager::instance();
    i32 count = 0;
    if (!playerManager) return 0;

    for (int i = 0; i < kMaxPlayers; i++) {
        if (Player* player = playerManager->slot(i); player && player->state == 0 && player->actor) {
            out[count++] = player;
        }
    }

    return count;
}

Entity* modelOf(OBJRef* ref) {
    // SCR_ObjRefResolve, OBJ_MDFGet(object, 0x45, 0), ai::EngineInterface vt+0x2C
    if (!ref) return nullptr;

    OBJ* object = g_AIFunctionTable->SCR_ObjRefResolve(ref);
    if (!object) return nullptr;

    MDF* model = g_AIFunctionTable->OBJ_MDFGet(object, kModelModifierType, 0);

    return model ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(model)) : nullptr;
}

// A player seen (or lit by the torch): its slot detected, its horizontal distance and the timer 0.
void slotDetect(ActorDetector::Slot& slot, f32 distance) {
    slot.distance = distance;
    slot.flags = (slot.flags & ~kSlotCleared) | kSlotDetected;
    slot.timer = 0.0f;
}
}  // namespace

// What one run of the perception knows from its start (0x10258C60): the frame's time, the capacity the
// interest manager's inhibition zones left, and the zombie's position, detection distance and height read once.
struct ActorDetector::PerceptionFrame {
    f32 dt;
    u32 bits;
    Gear::Vec3 position;
    f32 detectionDistance;
    f32 detectionHeight;
};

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
    if (mode == kOmniscientAll) {
        if (0.0f < duration) {
            omniTimer_ = duration;
            timedSavedType_ = m_DetectorType;
        }

        m_DetectorType = kDetectorTypeOmniscient;
        capacity_ = kCapacityOmniscient;
        detect = true;
    } else if (mode != kOmniscientBlind) {
        m_DetectorType = savedType_;
        capacity_ = savedCapacity_ & kCapacityOmniscient;
    } else {
        m_DetectorType = kDetectorTypeBlind;
        capacity_ = 0;
    }

    playersDetect(detect);
}

void ActorDetector::playersDetect(bool detect) {
    // 0x10258AA0: every valid player detected (alive and not yet, its horizontal distance), or
    // forgotten; forgetting also drops this actor's last-known-position stimulus (the interest
    // manager's 0x10295E80) and the controller's point (its vt+0xC)
    Player* players[kMaxPlayers];
    const i32 count = validPlayers(players);
    const Gear::Vec3 zombiePosition = object->posGet();

    for (i32 i = 0; i < count; i++) {
        Slot& slot = slots_[i];
        if (!detect) {
            slot.flags &= ~kSlotDetected;
            continue;
        }

        Actor* actor = players[i]->actor;
        if (!actor->alive() || (slot.flags & kSlotDetected)) continue;

        const Gear::Vec3 playerPosition = actor->object->posGet();  // 0x1019A150
        const f32 dy = playerPosition.y - zombiePosition.y;
        const f32 dx = playerPosition.x - zombiePosition.x;

        slot.flags = (slot.flags & ~kSlotCleared) | kSlotDetected;
        slot.timer = 0.0f;
        slot.distance = std::sqrt(dy * dy + dx * dx);
    }

    if (!detect) {
        if (InterestManager* interestManager = InterestManager::instance()) {
            interestManager->remove(object, kStimulusLastKnownPosition);  // 0x10295E80
        }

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
    for (Slot& slot : slots_) {
        slot.flags &= ~kSlotDetectedAndCleared;
        slot.distance = 0.0f;
        slot.timer = 0.0f;
    }

    if (detectAllPending_) {
        detectAllPending_ = false;
        playersDetect(true);  // 0x10258AA0(1)
    }
}

void ActorDetector::perceptionForget() {
    // 0x102589B0
    for (Slot& slot : slots_) {
        slot.flags &= ~kSlotDetectedAndCleared;
        slot.distance = 0.0f;
        slot.timer = 0.0f;
    }

    attacker_ = nullptr;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
}

Entity* ActorDetector::bestTarget(bool playersOnly, bool playersFirst) const {
    // 0x10258260
    Entity* best = nullptr;
    if (CoopLink::host()) {
        best = coopNearestPlayer();  // ours (co-op, coop.md 12.23)
    } else {
        // The DLL takes the first detected slot
        for (int i = 0; i < kMaxPlayers; i++) {
            if (!((slots_[i].flags & kSlotDetected) && !(slots_[i].flags & kSlotCleared))) continue;

            // 0x102DBCF0(i): the player slot's +0x44
            PlayerManager* playerManager = PlayerManager::instance();
            Player* player = playerManager ? playerManager->slot(i) : nullptr;
            best = player ? player->actor : nullptr;
            break;
        }
    }

    if (!playersOnly && (!playersFirst || !best)) {
        if (Entity* attackerEntity = modelOf(attacker_)) best = attackerEntity;
    }

    if (!best) {
        if (Entity* stimulusModel = modelOf(stimulusEntity_);
            stimulusModel && (!playersOnly || stimulusModel->type() == kEntityTypePlayer)) {
            best = stimulusModel;
        }
    }

    if ((heard_ || roamValid_) && kBlockingPriority < priority_) best = nullptr;

    return best;
}

Entity* ActorDetector::coopNearestPlayer() const {
    // Ours (co-op, coop.md 12.23; the DLL has one player and takes the first detected slot). The slots follow the valid
    // players' compacted list (playersDetect, playersPerceive), so each is read with its own player; of the detected
    // ones the nearest now (the horizontal distance, as the slots measure it, but live: a slot's distance is written
    // only when it is detected) is taken, and the one chased is kept until another is nearer by kCoopSwitchMargin
    Player* players[kMaxPlayers];
    const i32 count = validPlayers(players);
    const Gear::Vec3 zombiePosition = object->posGet();
    Player* nearest = nullptr;
    f32 nearestDistance = 0.0f;
    f32 keptDistance = -1.0f;
    for (i32 i = 0; i < count; i++) {
        if (!((slots_[i].flags & kSlotDetected) && !(slots_[i].flags & kSlotCleared)) || !players[i]->actor) continue;

        const Gear::Vec3 playerPosition = players[i]->actor->object->posGet();
        const f32 dx = playerPosition.x - zombiePosition.x;
        const f32 dy = playerPosition.y - zombiePosition.y;
        const f32 distance = std::sqrt(dx * dx + dy * dy);
        if (players[i]->actor == coopTarget_) keptDistance = distance;
        if (!nearest || distance < nearestDistance) {
            nearest = players[i];
            nearestDistance = distance;
        }
    }

    if (!nearest) return nullptr;

    if (0.0f <= keptDistance && keptDistance <= nearestDistance + kCoopSwitchMargin) return coopTarget_;

    if (coopTarget_ != nearest->actor) {
        // (the one chased before: its distance now, -1 when it is no longer a detected player)
        Gear::trace(Gear::Channel::Coop,
                    "coop zombie %p at %.2f,%.2f,%.2f targets player %d at %.2f m, the one before at %.2f m\n",
                    static_cast<const void*>(object), double(zombiePosition.x), double(zombiePosition.y),
                    double(zombiePosition.z), int(nearest->index), double(nearestDistance), double(keptDistance));
    }

    coopTarget_ = nearest->actor;
    return coopTarget_;
}

bool ActorDetector::hasTarget(bool playersOnly) const {
    // 0x102583B0
    for (const Slot& slot : slots_) {
        if (slot.flags & kSlotDetected) return true;
    }

    if (!playersOnly && modelOf(attacker_)) return true;

    return modelOf(stimulusEntity_) != nullptr;
}

bool ActorDetector::pointGet(Gear::Vec3* out) const {
    // 0x100B0390
    const bool hasPoint = heard_ || roamValid_;
    if (heard_) {
        *out = stimulusPos_;
    } else if (roamValid_) {
        *out = roamPoint_;
    }

    return hasPoint;
}

void ActorDetector::chaseFlagSet(const Entity* target, bool on) {
    // 0x10258C20: a player's slot (by the player's own index, *(PA+0x328)+0x1C: [I] slot 0, the
    // single player)
    if (!target || target->type() != kEntityTypePlayer) return;

    Slot& slot = slots_[0];
    slot.flags = (slot.flags & ~kSlotChase) | (on ? kSlotChase : 0u);
}

// rabbids::ActorDetector's perception (Rabbids/Entity/ActorDetector.h): its update (vt+0x204,
// 0x10258C60), the line of sight (0x10258600), the torch (0x10257F20) and the habituation
// (0x10257CA0, 0x102592E0, 0x10295BF0). docs/gameplay/zombies.md 5.2 to 5.4.
// (validPlayers, 0x102DB660, is the one at the top of this file: the perception's copy was the same)

void ActorDetector::stimulusEntitySet(const Entity* entity, u32 type) {
    // 0x10258A50
    perceived_ = type;
    stimulusEntity_ = entity ? g_AIFunctionTable->OBJ_ObjRefGet(entity->object) : nullptr;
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
    for (const Ignore& entry : ignore_) {
        if (entry.emitter != emitter || entry.type != type) continue;
        if (!(entry.probability < g_zd_RandomTable.next())) return true;
    }

    return false;
}

void ActorDetector::ignoreAdd(OBJRef* emitter, u32 type, f32 rate, f32 duration) {
    // 0x10257CA0: an entry of that emitter and type renewed, else added
    for (Ignore& entry : ignore_) {
        if (entry.emitter == emitter && entry.type == type) {
            entry.rate = rate;
            entry.timer = 0.0f;
            entry.probability = 1.0f;
            entry.duration = duration;

            return;
        }
    }

    ignore_.push_back({emitter, type, 0.0f, duration, 1.0f, rate});
}

void ActorDetector::ignoreDecay(f32 dt) {
    // 0x102592E0: the probability 1 for the duration, then down by the rate, the entry dropped at 0
#pragma clang fp contract(off)
    for (size_t i = 0; i < ignore_.size();) {
        Ignore& entry = ignore_[i];
        const f32 t = entry.timer;
        entry.timer = t + dt;
        if (t + dt < entry.duration) {
            entry.probability = 1.0f;
            i++;
            continue;
        }

        const f32 probability = entry.probability - entry.rate * dt;
        entry.probability = probability;
        if (0.0f < probability) {
            i++;
        } else {
            ignore_.erase(ignore_.begin() + i);
        }
    }
}

bool ActorDetector::lineOfSight(const Actor& target, f32 halfAngle) const {
    // 0x10258600: from 1 m above the feet to 1 m above the target's, within the half angle of the
    // look (the puppet's vt+0xFC, the object's sight without one; not tested at π), a ray of mask
    // 0x801 with the target's first puppet's bodies left out
#pragma clang fp contract(off)
    const Gear::Vec3 targetPosition = target.object->posGet();
    const f32 targetHeadZ = targetPosition.z + kSightHeight;
    const Gear::Vec3 position = object->posGet();
    const Gear::Vec3 from{position.x, position.y, position.z + kSightHeight};
    const Gear::Vec3 delta{targetPosition.x - from.x, targetPosition.y - from.y, targetHeadZ - from.z};

    if (halfAngle != kPi) {
        const Gear::Vec3 look = puppet_ ? puppet_->look() : object->sightGet();
        if (halfAngle < vecAngleUnsigned(delta, look)) return false;  // 0x1006EA50
    }

    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* query = physics.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physics.rayNew();                    // vt+0xBC

    ray->set(&from, &delta);
    query->queryMaskSet(kSightRayMask, 0);
    if (const Puppet* targetPuppet = target.puppet()) query->ignoreObject(targetPuppet->object);  // (its vt+0x94(0))

    physics::World* world = physics.worldGet(0);
    ray->commit();
    query->commit();
    physics::Result* result = physics.castRayWorld(0, world, ray, 0, query);  // vt+0x84
    physics.queriesRun(0);                                                    // vt+0xFC(0)
    const bool visible = !(result && result->hasHit());                       // vt+0x10
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(query);
    physics.rayRelease(ray);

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

    const Gear::Vec3 torchPosition = light->posGet();  // vt+0x18
    Gear::Vec3 axis = light->sightGet();               // vt+0x2C
    const Gear::Vec3 eyePosition = eye();
    const Gear::Vec3 toEye{eyePosition.x - torchPosition.x, eyePosition.y - torchPosition.y,
                           eyePosition.z - torchPosition.z};

    // 0x10300CD0's test: inside the cone when cos(0.2618) < (d · axis) / |d| (the axis normalised)
    const f32 axisLength = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
    if (axisLength == 0.0f) {
        axis = {};
    } else {
        const f32 inverseLength = 1.0f / axisLength;
        axis = {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
    }

    const f32 toEyeLength = std::sqrt(toEye.x * toEye.x + toEye.y * toEye.y + toEye.z * toEye.z);
    if (!(std::cos(kTorchConeHalfAngle) < (toEye.x * axis.x + toEye.y * axis.y + toEye.z * axis.z) / toEyeLength)) {
        return false;
    }

    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* query = physics.queryParamsNew();  // 0x1003C1C0 (mask 0x52801)
    physics::Ray* ray = physics.rayNew();

    ray->set(&torchPosition, &toEye);
    if (puppet_) query->ignoreObject(puppet_->object);

    // (the player's puppet's vt+0x94(1) and (2), the arms' third-person bodies: [I] none here)
    ray->commit();
    query->commit();
    physics::Result* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, query);  // 0x1003CAA0(1, 0)
    physics.queriesRun(0);
    const bool clear = !result || result->countGet() == 0;
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(query);
    physics.rayRelease(ray);

    return clear;
}

void ActorDetector::perceptionUpdate(f32 dt) {
    // vt+0x204 (0x10258C60)
#pragma clang fp contract(off)
    omniscienceTimerTick(dt);

    const u32 bits = stimulusSelect();

    Player* players[kMaxPlayers];
    const i32 count = validPlayers(players);
    if (!(bits & kCapacitySight) && !(bits & kCapacityTorch)) {
        // Blind: everyone forgotten
        playersBlind(count);
    } else {
        playersPerceive(players, count, bits, dt);
        // (m_DisplayDetectionZone's drawing, 0x10257D50: a debug display)
    }

    attackerForgetIfDying();

    if (perceived_ != 0) roamValid_ = false;
}

void ActorDetector::omniscienceTimerTick(f32 dt) {
    // 0x10258C60, its first part: the timed omniscience's end
    if (0.0f < omniTimer_) {
        omniTimer_ = omniTimer_ - dt;
        if (omniTimer_ <= 0.0f) m_DetectorType = timedSavedType_;  // only the type: known-bugs.md #43
    }
}

u32 ActorDetector::stimulusSelect() {
    // 0x10258C60, its second part: the perceived stimulus cleared, then (while the zombie lives) the interest
    // manager's selection through the inhibition zones; returns the capacity bits that are left
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    u32 bits = capacity_;
    heard_ = false;
    perceived_ = 0;
    stimulusEntity_ = nullptr;
    if (ai.OBJ_IsDying(object) == 0) {
        if (InterestManager* interestManager = InterestManager::instance()) {
            const Gear::Vec3 position = object->posGet();
            bits = interestManager->inhibitionMask(capacity_, position);  // 0x10295AD0
            interestManager->select(bits, ai.OBJ_ObjRefGet(object), *this, object->posGet(), kSmellScale,
                                    kAuditionScale);  // 0x102955A0
        }
    }

    return bits;
}

void ActorDetector::playersBlind(i32 count) {
    // 0x10258C60, the blind case (no sight and no torch in the capacity): the players' memory lost
    for (i32 i = 0; i < count; i++) {
        slots_[i].timer = 0.0f;
        slots_[i].flags &= ~kSlotDetected;
    }
}

void ActorDetector::playersPerceive(Player* const* players, i32 count, u32 bits, f32 dt) {
    // 0x10258C60, the main case: each valid player's slot in turn
    const PerceptionFrame frame{dt, bits, object->posGet(), m_detectionDistance, m_detectionHeight};

    for (i32 i = 0; i < count; i++) {
        playerPerceive(slots_[i], players[i]->actor, frame);
    }
}

void ActorDetector::playerPerceive(Slot& slot, PlayableActor* player, const PerceptionFrame& frame) {
    // One player: the memory of a detected one, then an undetected one seen by the detector's type or lit by the torch
    if (slot.flags & kSlotDetected) {
        detectedPlayerMemory(slot, player, frame);
        perceived_ = (frame.bits & kCapacitySight) ? kCapacitySight : kCapacityTorch;
    }

    if (!player->alive() || (slot.flags & kSlotDetected)) return;

    const Gear::Vec3 playerPosition = player->object->posGet();  // 0x1019A150
    const f32 dx = playerPosition.x - frame.position.x;
    const f32 dy = playerPosition.y - frame.position.y;
    const f32 dz = std::fabs(playerPosition.z - frame.position.z);
    const f32 distance = std::sqrt(dy * dy + dx * dx);
    bool seen = false;

    if (frame.bits & kCapacitySight) seen = sightDetects(*player, frame, dx, dy, dz, distance);

    if (seen) {
        slotDetect(slot, distance);
        perceived_ = kCapacitySight;
    }

    if (!(slot.flags & kSlotDetected) && (frame.bits & kCapacityTorch)) {
        if (forceTorch_ || torchSees(distance, player)) {
            slotDetect(slot, distance);
            perceived_ = kCapacityTorch;
            forceTorch_ = false;
        }
    }
}

void ActorDetector::detectedPlayerMemory(Slot& slot, PlayableActor* player, const PerceptionFrame& frame) {
    // 0x10258C60: a detected player's memory: forgotten when dead; else (with a memory) its timer runs, renewed by
    // the detector's type once past the recheck delay, and lost after m_targetLifeTime
    if (!player->alive()) {
        slot.flags &= ~kSlotDetected;
    } else if (hasMemory_) {
        const f32 timer = slot.timer + frame.dt;
        slot.timer = timer;
        if (timer < m_targetLifeTime || timer == m_targetLifeTime) {
            if (recheck_ < timer && timer != recheck_) {
                if (m_DetectorType <= kDetectorTypeOmniscient && kDetectorTypeRadius <= m_DetectorType) {
                    slot.timer = 0.0f;
                } else if ((m_DetectorType == kDetectorTypeRadiusAndSight || m_DetectorType == kDetectorTypeSight) &&
                           lineOfSight(*player, kPi)) {
                    slot.timer = 0.0f;  // 0x10097AB0
                }
            }
        } else {
            // Lost: a last-known-position stimulus at the player's position now, for
            // this zombie only (5 s, priority 1)
            slot.timer = 0.0f;
            slot.flags &= ~kSlotDetected;
            if (InterestManager* interestManager = InterestManager::instance()) {
                interestManager->emit(player->object->posGet(), kLastKnownPositionLife, 0.0f, 0.0f,
                                      kLastKnownPositionPriority, false, object, kStimulusLastKnownPosition, object);
            }
        }
    }
}

bool ActorDetector::sightDetects(PlayableActor& player, const PerceptionFrame& frame, f32 dx, f32 dy, f32 dz,
                                 f32 distance) const {
    // 0x10258C60: whether the detector's type sees the player (its horizontal distance and offsets from the zombie)
    const f32 detectionDistance = frame.detectionDistance;
    const f32 detectionHeight = frame.detectionHeight;
    bool seen = false;

    switch (m_DetectorType) {
        case kDetectorTypeRadius:
            seen = distance < detectionDistance && dz < detectionHeight;
            break;
        case kDetectorTypeCurve: {
            const Gear::Vec3 look = puppet_ ? puppet_->look() : object->sightGet();  // 0x10024220
            Gear::Vec3 direction = look;
            if (distance != 0.0f) {
                const f32 inverseDistance = 1.0f / distance;
                direction = {dx * inverseDistance, dy * inverseDistance, inverseDistance * 0.0f};
            }

            const f32 curveValue = evalCurve(m_DistancebyDotProductCurve,
                                             direction.y * look.y + direction.x * look.x + direction.z * look.z, 0.0f);
            seen = distance < curveValue * detectionDistance;
            break;
        }
        case kDetectorTypeOmniscient:
            seen = true;
            break;
        case kDetectorTypeRadiusAndSight:
            seen = distance < detectionDistance && dz < detectionHeight &&
                   lineOfSight(player, m_SightAngle * kDegreesToRadians);
            break;
        case kDetectorTypeSight:
            seen = lineOfSight(player, m_SightAngle * kDegreesToRadians);
            break;
        default:
            break;
    }

    return seen;
}

void ActorDetector::attackerForgetIfDying() {
    // 0x10258C60, its end: an attacker whose object is dying is forgotten
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (OBJ* attackerObject = attacker_ ? ai.SCR_ObjRefResolve(attacker_) : nullptr) {
        MDF* model = ai.OBJ_MDFGet(attackerObject, kModelModifierType, 0);
        if (auto* entity = model ? dynamic_cast<Entity*>(g_ai_EngineInterface->modelGet(model)) : nullptr) {
            if (ai.OBJ_IsDying(entity->object)) attacker_ = nullptr;
        }
    }
}

void ActorDetector::attackerLearn(const DamageInfo& paf) {
    // 0x10258810 after 0x10255510
#pragma clang fp contract(off)
    Entity* sender = paf.sender.get();  // 0x1025C1C0
    if (!hasTarget(true)) {
        // a rabbids::Actor (0xF3DCCF95) with a player record (+0x328), alive (0x1019A350): its slot
        // (the record's +0x1C; [I] slot 0, the single player)
        auto* playerActor = dynamic_cast<PlayableActor*>(sender);
        if (!playerActor || !playerActor->player() || !playerActor->alive()) return;

        const Gear::Vec3 playerPosition = playerActor->object->posGet();  // 0x1019A150
        const Gear::Vec3 zombiePosition = object->posGet();
        Slot& slot = slots_[0];

        slot.flags = (slot.flags & ~kSlotCleared) | kSlotDetected;
        slot.timer = 0.0f;
        const f32 negatedZ = -zombiePosition.z;
        slot.distance = std::sqrt((playerPosition.y - zombiePosition.y) * (playerPosition.y - zombiePosition.y) +
                                  (playerPosition.x - zombiePosition.x) * (playerPosition.x - zombiePosition.x) +
                                  negatedZ * negatedZ);

        return;
    }

    if (sender && sender->type() != kEntityTypePlayer) attacker_ = g_AIFunctionTable->OBJ_ObjRefGet(sender->object);
}

}  // namespace Rabbids
