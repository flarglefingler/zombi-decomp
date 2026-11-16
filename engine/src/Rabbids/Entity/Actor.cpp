// rabbids::Actor (source, hash 0xF3DCCF95; see Actor.h for the class): the base of the player's and the zombies'
// actors, an entity that moves through behaviours. This file holds the part of the class that is not damage (the
// damage is in ActorDamage.cpp): the constructor that reads the reflected fields, the health, the behaviour table and
// the starts of the behaviours, the "reached / facing" tests of the path following, the death callbacks, and the
// ground material check (0x10255B50: the surface above, under and against the actor, and the damage it does).
// It also defines four members of rabbids::Behaviour that read the actor's table (priority, channels, blocked, actor).
// Was: actor.cpp, actor_ground_material.cpp
// Specs: docs/player.md (The actor's behaviours), docs/gameplay/zombies.md 5.10 (the ground material).
#include "Rabbids/Entity/Actor.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Weapons/DamageInfo.h"

namespace Rabbids {

namespace {

// Two points are "the same" along a path when every component differs by at most this (0x102564B0).
constexpr f32 kPathSegmentEpsilon = 0.0001f;

// The channels of the behaviours killed when the puppet is placed with `full` (0x10255A20: channel 2, 0x1025DB70).
constexpr u32 kPuppetPlaceKillChannels = 2;

// The ground material check (0x10255B50).
constexpr u32 kSurfaceDamageType = 0x4000;  // 0x10254FF0's paf type, behaviour 0xD (0x10254890)
constexpr i32 kHumanType = 0x15;            // m_type 0x15: the player's actor (a human)

// DYN_ReportGetI: the wall reports (type mask 1), the newest, and its fields 201 (the layer-0
// material id) and 206 (the COB's modifier)
constexpr i64 kWallReports = 1;
constexpr i64 kReportMaterial = 201;
constexpr i64 kReportCob = 206;

}  // namespace

Actor::Actor(const reflx::View& values, const char* className)
    : Entity(values.base("rabbids::Entity"), className), table_(&playerBehaviourTable()) {
    // 0x10256C10: the reflected fields this code reads
    m_Health = values.f32Field("m_Health").value_or(0.0f);
    ignoreImpactDuration_ = values.f32Field("IGNORE_IMPACT_TIMER").value_or(0);
    minFallSpeed_ = values.f32Field("MIN_FALL_SPEED").value_or(0);
    m_HeadHealth = values.f32Field("m_HeadHealth").value_or(0.0f);
    m_UseHeadHealth = values.boolField("m_UseHeadHealth").value_or(false);
    pathFindRecomputeCoef_ = curveGet(values.keyField("m_PathFindRecomputeCoef").value_or(0));
    pathFindLayer_ = values.i32Field("m_PathFindLayer").value_or(0);
    alwaysLookingAtTarget_ = values.boolField("m_IsAlwaysLookingAtTarget").value_or(false);
    m_DeathDuration = values.f32Field("m_DeathDuration").value_or(0.0f);
    m_AutoDeathTimer = values.f32Field("m_AutoDeathTimer").value_or(0.0f);
    m_KeepCadaver = values.boolField("m_KeepCadaver").value_or(false);
    m_GMat_Check = values.boolField("m_GMat_Check").value_or(false);
    m_BurnDurationAfterDeath = values.f32Field("m_BurnDurationAfterDeath").value_or(0.0f);
    m_BurnDamageTimer = values.f32Field("m_BurnDamageTimer").value_or(0.0f);
    m_BurnDuration = values.f32Field("m_BurnDuration").value_or(0.0f);

    m_BurnDamageAmount = values.f32Field("m_BurnDamageAmount").value_or(0.0f);
    m_Damage_HeadshotMultiplier = values.f32Field("m_Damage_HeadshotMultiplier").value_or(0.0f);
    m_DamageHitLegFallProbability = values.f32Field("m_DamageHitLegFallProbability").value_or(0.0f);
    m_DamageCoefFromDotDir = curveGet(values.keyField("m_DamageCoefFromDotDir").value_or(0));
    m_DamageExplosion_EjectionThresholdMin[0] =
        values.f32Field("m_DamageExplosion_EjectionThresholdMin").value_or(0.0f);
    m_DamageExplosion_EjectionThresholdMin[1] =
        values.f32Field("m_DamageExplosion_EjectionThresholdMax").value_or(0.0f);
    m_DamageExplosion_DismemberedLimbThresholdMin[0] =
        values.f32Field("m_DamageExplosion_DismemberedLimbThresholdMin").value_or(0.0f);
    m_DamageExplosion_DismemberedLimbThresholdMin[1] =
        values.f32Field("m_DamageExplosion_DismemberedLimbThresholdMax").value_or(0.0f);
    m_DamageExplosion_BurningProbability = values.f32Field("m_DamageExplosion_BurningProbability").value_or(0.0f);

    // The combo meter's three levels: m_DamageCombo_{Light,Medium,Heavy}Hit{Threshold,Number,Timer,NoAnimTimer}
    // (the array keeps the name `level`: a local constant's symbol name shows in the compiled comparison)
    const char* level[3] = {"Light", "Medium", "Heavy"};
    for (int i = 0; i < 3; i++) {
        const std::string levelName = level[i];
        comboThreshold_[i] = values.f32Field("m_DamageCombo_" + levelName + "HitThreshold").value_or(0.0f);
        comboNumber_[i] = values.u32Field("m_DamageCombo_" + levelName + "HitNumber").value_or(0);
        comboTimer_[i] = values.f32Field("m_DamageCombo_" + levelName + "HitTimer").value_or(0.0f);
        comboNoAnimTimer_[i] = values.f32Field("m_DamageCombo_" + levelName + "HitNoAnimTimer").value_or(0.0f);
    }
}

u32 Actor::pathLinkTypes() const {
    // 0x10255110
    u32 linkTypes = 0;
    for (u32 linkType : pathLinkTypes_) linkTypes |= linkType;

    return linkTypes;
}

u8 Actor::pathAreaMask() const {
    // 0x102550E0
    u8 areaMask = 0;
    for (u8 area : pathAreaMasks_) areaMask |= area;

    return areaMask;
}

Gear::Vec3 Actor::velocity() const {
    // 0x10053A50 -> the puppet's vt+0xB0 (BunnyPuppet's 0x1008D710: the steering's measured
    // velocity, +0x1D4 × +0x1FC)
    return puppet_ ? puppet_->steeringVelocity() : Gear::Vec3{};
}

void Actor::actorReset() {
    // 0x10256AC0, after the Entity's reset: the controller and the behaviour manager made again
    // (the manager's lists emptied: a fresh actor's are empty), +0x2C0 = m_Health, +0x2BC = the head
    // health (with m_UseHeadHealth) or m_Health, +0x2F4 / +0x300 / +0x304 = 0, +0x2C5, +0x2C8 and
    // +0x310 (under a water curtain) cleared
    maxHealth_ = m_Health;
    fallReference_ = 0;
    ignoreImpactTimer_ = 0;
    timeDead_ = 0;
    released_ = false;
    cheap_ = false;
    underWaterCurtain_ = false;
}

void Actor::deathCallbackAdd(ai::Model* owner, DeathCallback callback) {
    // 0x102378E0 appends the delegate.
    deathCallbacks_.push_back({owner, callback});
}

void Actor::deathCallbackRemove(ai::Model* owner, DeathCallback callback) {
    // 0x10255A60 removes the matching delegate.
    std::erase_if(deathCallbacks_, [&](const DeathDelegate& delegate) {
        return delegate.owner == owner && delegate.callback == callback;
    });
}

void Actor::deathCallbacksRun() {
    // 0x10254210 copies the list, invokes it in order, then clears the actor's list.
    const auto callbacks = deathCallbacks_;
    for (const DeathDelegate& delegate : callbacks)
        if (delegate.callback) delegate.callback(delegate.owner);

    deathCallbacks_.clear();
}

void Actor::healthSet(f32 value, bool head, bool notify) {
    // 0x10255280. A playable actor (vt+0x12C) is clamped first: in the protected state
    // (0x101242B0: the Universe's m_CheatMode_God, +0x106B, off in retail, or player 0's
    // first-person puppet ignoring pafs, 0x10273FC0) not below the current value; else at least 1
    // with the Universe's m_CheatMode_Buddha (+0x106C, off in retail). With `notify` the hurt
    // feedback (0x10255328: the playable's 0x102558A0 -> 0x102BE6B0, the pad's m_Rumble_Hit),
    // before the health is written; nothing for an actor that isn't one.
    if (Entity* playable = playableGet()) {
        const Puppet* playablePuppet = playable->puppet();
        if (cheatProtected(playablePuppet)) {
            const f32 current = healthOf(head);
            if (value - current < 0.0f) value = current;
        } else if (cheatBuddha() && value - 1.0f < 0.0f) {
            value = 1.0f;
        }

        if (notify) static_cast<PlayableActor*>(playable)->rumbleHit();
    }

    // +0x1B8 with `head` and m_UseHeadHealth, else +0x1B4; never below 0
    f32& healthSlot = head && m_UseHeadHealth ? m_HeadHealth : m_Health;
    healthSlot = value < 0.0f ? 0.0f : value;
}

void Actor::behavioursInit(const BehaviourTable& table, u32 mask) {
    // 0x100E00A0 / 0x10097960: +0x324 = the table, then 0x1025DE10(mask)
    table_ = &table;
    behaviours_.maskSet(mask);
}

bool Actor::canDo(i32 id, bool force) const {
    // 0x10255190
    const BehaviourSlot* slot = table_->slot(id);
    if (!slot) return false;

    return behaviours_.canDo(slot->priority, slot->channels, slot->blocked, force);
}

namespace {

// The table slot of a behaviour: its actor's table, the player's until it has an actor.
const BehaviourSlot* slotOf(const Behaviour& behaviour) {
    const Actor* actor = behaviour.owner();

    return (actor ? actor->behaviourTable() : playerBehaviourTable()).slot(behaviour.id());
}

}  // namespace

i32 Behaviour::priority() const {
    const BehaviourSlot* slot = slotOf(*this);

    return slot ? slot->priority : 0;
}

u32 Behaviour::channels() const {
    const BehaviourSlot* slot = slotOf(*this);

    return slot ? slot->channels : 0;
}

u32 Behaviour::blocked() const {
    const BehaviourSlot* slot = slotOf(*this);

    return slot ? slot->blocked : 0;
}

void Behaviour::actorSet(Actor* actor) {
    // 0x10262460
    owner_ = actor;
    actor_ = actor ? static_cast<PlayableActor*>(actor->playableGet()) : nullptr;
}

void Actor::startDirect(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour) {
    // 0x10253F60
    if (!behaviour || !table_->slot(behaviour->id())) {
        handle.release();  // (the behaviour deleted)
        return;
    }

    behaviour->actorSet(this);  // vt+0x30
    behaviours_.schedule(handle, std::move(behaviour), false);
}

void Actor::startResumable(BehaviourHandle& handle, i32 id) {
    // 0x10253DA0. (Its gate, +0x18's vt+8, and the rewrite of the request by +0x18's vt+0x48: [I]
    // +0x18 is null here.) The table's factory makes the behaviour that's scheduled.
    std::unique_ptr<Behaviour> behaviour = table_->slot(id) ? table_->create(id) : nullptr;
    if (!behaviour) {
        handle.release();
        return;
    }

    behaviour->actorSet(this);
    behaviours_.schedule(handle, std::move(behaviour), true);
}

void Actor::startResumable(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour) {
    // 0x10253DA0 (the gate and rewrite through +0x18: [I] +0x18 is null here)
    const BehaviourSlot* slot = behaviour ? table_->slot(behaviour->id()) : nullptr;
    if (!slot || !slot->factory) {
        handle.release();
        return;
    }

    behaviour->actorSet(this);
    behaviours_.schedule(handle, std::move(behaviour), true);
}

bool Actor::reached(Gear::Vec3 pos, Gear::Vec3 up, f32 tolerance) const {
    // vt+0xE8 (0x10256320): the actor object's position, then the puppet's
    auto isWithinTolerance = [&](Gear::Vec3 point) {
        const Gear::Vec3 offset{pos.x - point.x, pos.y - point.y, pos.z - point.z};

        // what's along `up` left out of the offset
        const f32 alongUp = up.x * offset.x + up.y * offset.y + up.z * offset.z;
        const f32 sideX = offset.x - up.x * alongUp;
        const f32 sideY = offset.y - up.y * alongUp;
        const f32 sideZ = offset.z - up.z * alongUp;

        return !(tolerance * tolerance < std::fabs(sideY * sideY + sideX * sideX + sideZ * sideZ));
    };

    if (!isWithinTolerance(object->posGet())) return false;
    if (puppet_ && !isWithinTolerance(puppet_->position())) return false;

    return true;
}

bool Actor::reachedOnPath(Gear::Vec3 prev, Gear::Vec3 cur, Gear::Vec3 next, Gear::Vec3 up, f32 tolerance) const {
    // 0x102564B0
    const Gear::Vec3 incoming{cur.x - prev.x, cur.y - prev.y, cur.z - prev.z};
    const Gear::Vec3 outgoing{next.x - cur.x, next.y - cur.y, next.z - cur.z};

    if (std::fabs(incoming.x) <= kPathSegmentEpsilon && std::fabs(incoming.y) <= kPathSegmentEpsilon &&
        std::fabs(incoming.z) <= kPathSegmentEpsilon)
        return true;

    bool result = reached(cur, up, tolerance);
    if (!result && (kPathSegmentEpsilon < std::fabs(outgoing.x) || kPathSegmentEpsilon < std::fabs(outgoing.y) ||
                    kPathSegmentEpsilon < std::fabs(outgoing.z))) {
        // Past `cur`: the actor's side of the plane through it, normal to the path's mean direction
        const f32 incomingScale =
            1.0f / std::sqrt(incoming.x * incoming.x + incoming.y * incoming.y + incoming.z * incoming.z);
        const f32 outgoingScale =
            1.0f / std::sqrt(outgoing.y * outgoing.y + outgoing.x * outgoing.x + outgoing.z * outgoing.z);
        const Gear::Vec3 position = object->posGet();

        result = 0.0f <= (position.y - cur.y) * (outgoingScale * outgoing.y + incomingScale * incoming.y) +
                             (position.x - cur.x) * (outgoingScale * outgoing.x + incomingScale * incoming.x) +
                             (position.z - cur.z) * (outgoingScale * outgoing.z + incomingScale * incoming.z);
    }

    return result;
}

bool Actor::facing(Gear::Vec3 dir, f32 angle) const {
    // vt+0xEC (0x102566B0): the actor object's sight, then the puppet's
    const f32 cosine = std::cos(angle);

    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);

    // the sight is the matrix's second row (m[4..6])
    const Gear::Vec3 sight{matrix.m[4], matrix.m[5], matrix.m[6]};
    if (1.0f - cosine < std::fabs(1.0f - (sight.y * dir.y + sight.x * dir.x + sight.z * dir.z))) return false;

    if (puppet_) {
        const Gear::Vec3 puppetSight = puppet_->sight();
        if (1.0f - cosine < std::fabs(1.0f - (puppetSight.y * dir.y + dir.x * puppetSight.x + puppetSight.z * dir.z)))
            return false;
    }

    return true;
}

void Actor::puppetPlace(bool full, bool still, bool cut) {
    // 0x10255A20
    puppetAt(full, still, cut);  // 0x1025C910
    if (full) behaviours_.kill(kPuppetPlaceKillChannels);  // 0x1025DB70 on +0x320
    fallReference_ = object->posGet().z;  // +0x304
}

// ---------------------------------------------------------------------------------------------------------------
// The ground material check (0x10255B50, docs/gameplay/zombies.md 5.10): the game
// material above, under and against an actor with m_GMat_Check (only PC_Actor's, the player's),
// the damage a surface does to it, and what the player's noise reads. The GMatManager's records
// (m_Materials) give the damage by material and the seconds to the next sample.

void Actor::groundMaterialUpdate(f32 dt) {
    // 0x10255B50. The surface above (0x10255CC0), under and against the actor (0x10255D80), each
    // sampled when its timer has run out, and the timers counted down otherwise
    if (!m_GMat_Check) return;

    GMatManager* gmat = GMatManager::instance();  // (DAT_1038D7B4 + 0x70)
    if (!puppet_) return;

    const Gear::Vec3 up{0.0f, 0.0f, 1.0f};       // DAT_1035C0E8
    const Gear::Vec3 down{-0.0f, -0.0f, -1.0f};  // the same, negated

    // The ray's start is the puppet's object's position (vt+0x18), the puppet's object ignored
    // (0x10272B50); the record is the list's, else the default one (0x102A8EB0)
    auto sample = [&](const Gear::Vec3& direction, OBJ*& hitObject) -> const GMatManager::Damage* {
        hitObject = nullptr;
        if (!gmat) return nullptr;

        const i32 material = gmat->materialRay(puppet_->object->posGet(), direction, puppet_->object, &hitObject);

        return gmat->damageRecord(material);
    };

    // The damage to this kind of actor: a human's (m_type 0x15), else a freak's
    auto damageOf = [&](const GMatManager::Damage& record) {
        return type() == kHumanType ? record.humans : record.freaks;
    };

    if (0.0f < gmatUpTimer_) {
        gmatUpTimer_ = gmatUpTimer_ - dt;
    } else {
        // 0x10255CC0: the ray up
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* record = sample(up, hitObject)) {
            gmatDamage_ = damageOf(*record);
            gmatUpTimer_ = record->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatUp_ = record->id;
        } else {
            gmatUp_ = -1;
        }
    }

    if (0.0f < gmatDownTimer_) {
        gmatDownTimer_ = gmatDownTimer_ - dt;
    } else {
        // The ray down: the surface under the actor, which the player's noise reads (+0x2B8)
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* record = sample(down, hitObject)) {
            gmatDamage_ = damageOf(*record);
            gmatDownTimer_ = record->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatDown_ = record->id;
        } else {
            gmatDown_ = -1;
        }
    }

    if (0.0f < gmatContactTimer_) {
        gmatContactTimer_ = gmatContactTimer_ - dt;
    } else {
        // 0x10255D80: the material of the DYN's newest wall report (0x10272AD0: DYN_ReportGetI
        // fields 201 and 206, the object of the COB's modifier) in the list only (0x102A8F30)
        const ai::AIFunctionTable& aiFunctions = *g_AIFunctionTable;
        OBJ* hitObject = nullptr;
        i32 material = 0;

        if (puppet_->dyn()) {
            material = i32(aiFunctions.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportMaterial));
            if (MDF* cob =
                    reinterpret_cast<MDF*>(aiFunctions.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportCob)))
                hitObject = aiFunctions.MDF_OwnerGet(cob);
        }

        if (const GMatManager::Damage* record = gmat ? gmat->damageRecordListed(material) : nullptr) {
            gmatDamage_ = damageOf(*record);
            gmatContactTimer_ = record->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatContact_ = record->id;
        } else {
            gmatContact_ = -1;
        }
    }
}

void Actor::surfaceDamage(OBJ* hitObject) {
    // 0x10254FF0: a paf of type 0x4000 with the sample's damage (+0x2AC), no direction or impulse,
    // from the entity of the object the sample hit (0x1001AF10, none for an object without one), at
    // the actor's position, weapon type -1 and an empty body-part record, to the rank-0 modifier of
    // the puppet's object (+0xBC): the actor's own Callback_Paf queues it (0x10254000)
    Entity* sender = hitObject ? instanceOf<Entity>(hitObject) : nullptr;
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0);
    pafMessageSend(target, kSurfaceDamageType, {0.0f, 0.0f, 0.0f}, gmatDamage_, 0.0f, sender, object->posGet(), -1, 0,
                   0, DamageInfoBodyPart{}, nullptr);
}

}  // namespace Rabbids
