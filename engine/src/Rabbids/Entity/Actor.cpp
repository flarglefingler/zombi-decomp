#include "Rabbids/Entity/Actor.h"

#include <cmath>
#include <algorithm>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Puppet/Puppet.h"

// Actor (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   actor.cpp                          (no class of its own)
//   Actor.cpp          (no class of its own)

namespace Rabbids {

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
    const char* level[3] = {"Light", "Medium", "Heavy"};
    for (int i = 0; i < 3; i++) {
        const std::string l = level[i];
        comboThreshold_[i] = values.f32Field("m_DamageCombo_" + l + "HitThreshold").value_or(0.0f);
        comboNumber_[i] = values.u32Field("m_DamageCombo_" + l + "HitNumber").value_or(0);
        comboTimer_[i] = values.f32Field("m_DamageCombo_" + l + "HitTimer").value_or(0.0f);
        comboNoAnimTimer_[i] = values.f32Field("m_DamageCombo_" + l + "HitNoAnimTimer").value_or(0.0f);
    }
}

u32 Actor::pathLinkTypes() const {
    // 0x10255110
    u32 r = 0;
    for (u32 t : pathLinkTypes_) r |= t;
    return r;
}

u8 Actor::pathAreaMask() const {
    // 0x102550E0
    u8 r = 0;
    for (u8 m : pathAreaMasks_) r |= m;
    return r;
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
    std::erase_if(deathCallbacks_, [&](const DeathDelegate& d) { return d.owner == owner && d.callback == callback; });
}

void Actor::deathCallbacksRun() {
    // 0x10254210 copies the list, invokes it in order, then clears the actor's list.
    const auto callbacks = deathCallbacks_;
    for (const DeathDelegate& d : callbacks)
        if (d.callback) d.callback(d.owner);
    deathCallbacks_.clear();
}

void Actor::healthSet(f32 value, bool head, bool notify) {
    // 0x10255280. A playable actor (vt+0x12C) is clamped first: in the protected state
    // (0x101242B0: the Universe's m_CheatMode_God, +0x106B, off in retail, or player 0's
    // first-person puppet ignoring pafs, 0x10273FC0) not below the current value; else at least 1
    // with the Universe's m_CheatMode_Buddha (+0x106C, off in retail). With `notify` the hurt
    // feedback (0x10255328: the playable's 0x102558A0 -> 0x102BE6B0, the pad's m_Rumble_Hit),
    // before the health is written; nothing for an actor that isn't one.
    if (Entity* p = playableGet()) {
        const Puppet* pp = p->puppet();
        if (cheatProtected(pp)) {
            const f32 current = healthOf(head);
            if (value - current < 0.0f) value = current;
        } else if (cheatBuddha() && value - 1.0f < 0.0f) {
            value = 1.0f;
        }

        if (notify) static_cast<PlayableActor*>(p)->rumbleHit();
    }

    // +0x1B8 with `head` and m_UseHeadHealth, else +0x1B4; never below 0
    f32& h = head && m_UseHeadHealth ? m_HeadHealth : m_Health;
    h = value < 0.0f ? 0.0f : value;
}

void Actor::behavioursInit(const BehaviourTable& table, u32 mask) {
    // 0x100E00A0 / 0x10097960: +0x324 = the table, then 0x1025DE10(mask)
    table_ = &table;
    behaviours_.maskSet(mask);
}

bool Actor::canDo(i32 id, bool force) const {
    // 0x10255190
    const BehaviourSlot* s = table_->slot(id);
    if (!s) return false;
    return behaviours_.canDo(s->priority, s->channels, s->blocked, force);
}

namespace {
const BehaviourSlot* slotOf(const Behaviour& b) {
    const Actor* a = b.owner();
    return (a ? a->behaviourTable() : playerBehaviourTable()).slot(b.id());
}
}  // namespace

i32 Behaviour::priority() const {
    const BehaviourSlot* s = slotOf(*this);
    return s ? s->priority : 0;
}

u32 Behaviour::channels() const {
    const BehaviourSlot* s = slotOf(*this);
    return s ? s->channels : 0;
}

u32 Behaviour::blocked() const {
    const BehaviourSlot* s = slotOf(*this);
    return s ? s->blocked : 0;
}

void Behaviour::actorSet(Actor* actor) {
    // 0x10262460
    owner_ = actor;
    actor_ = actor ? static_cast<PlayableActor*>(actor->playableGet()) : nullptr;
}

void Actor::startDirect(BehaviourHandle& h, std::unique_ptr<Behaviour> b) {
    // 0x10253F60
    if (!b || !table_->slot(b->id())) {
        h.release();  // (the behaviour deleted)
        return;
    }

    b->actorSet(this);  // vt+0x30
    behaviours_.schedule(h, std::move(b), false);
}

void Actor::startResumable(BehaviourHandle& h, i32 id) {
    // 0x10253DA0. (Its gate, +0x18's vt+8, and the rewrite of the request by +0x18's vt+0x48: [I]
    // +0x18 is null here.) The table's factory makes the behaviour that's scheduled.
    std::unique_ptr<Behaviour> b = table_->slot(id) ? table_->create(id) : nullptr;
    if (!b) {
        h.release();
        return;
    }

    b->actorSet(this);
    behaviours_.schedule(h, std::move(b), true);
}

void Actor::startResumable(BehaviourHandle& h, std::unique_ptr<Behaviour> b) {
    // 0x10253DA0 (the gate and rewrite through +0x18: [I] +0x18 is null here)
    const BehaviourSlot* s = b ? table_->slot(b->id()) : nullptr;
    if (!s || !s->factory) {
        h.release();
        return;
    }

    b->actorSet(this);
    behaviours_.schedule(h, std::move(b), true);
}

bool Actor::reached(Gear::Vec3 pos, Gear::Vec3 up, f32 tolerance) const {
    // vt+0xE8 (0x10256320): the actor object's position, then the puppet's
    auto near = [&](Gear::Vec3 p) {
        const Gear::Vec3 d{pos.x - p.x, pos.y - p.y, pos.z - p.z};
        const f32 k = up.x * d.x + up.y * d.y + up.z * d.z;
        const f32 a = d.x - up.x * k, b = d.y - up.y * k, c = d.z - up.z * k;

        return !(tolerance * tolerance < std::fabs(b * b + a * a + c * c));
    };

    if (!near(object->posGet())) return false;
    if (puppet_ && !near(puppet_->position())) return false;
    return true;
}

bool Actor::reachedOnPath(Gear::Vec3 prev, Gear::Vec3 cur, Gear::Vec3 next, Gear::Vec3 up, f32 tolerance) const {
    // 0x102564B0
    const Gear::Vec3 a{cur.x - prev.x, cur.y - prev.y, cur.z - prev.z};
    const Gear::Vec3 b{next.x - cur.x, next.y - cur.y, next.z - cur.z};
    if (std::fabs(a.x) <= 0.0001f && std::fabs(a.y) <= 0.0001f && std::fabs(a.z) <= 0.0001f) return true;
    bool r = reached(cur, up, tolerance);
    if (!r && (0.0001f < std::fabs(b.x) || 0.0001f < std::fabs(b.y) || 0.0001f < std::fabs(b.z))) {
        // Past `cur`: the actor's side of the plane through it, normal to the path's mean direction
        const f32 ia = 1.0f / std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
        const f32 ib = 1.0f / std::sqrt(b.y * b.y + b.x * b.x + b.z * b.z);
        const Gear::Vec3 p = object->posGet();

        r = 0.0f <= (p.y - cur.y) * (ib * b.y + ia * a.y) + (p.x - cur.x) * (ib * b.x + ia * a.x) +
                        (p.z - cur.z) * (ib * b.z + ia * a.z);
    }

    return r;
}

bool Actor::facing(Gear::Vec3 dir, f32 angle) const {
    // vt+0xEC (0x102566B0): the actor object's sight, then the puppet's
    const f32 c = std::cos(angle);
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    const Gear::Vec3 s{m.m[4], m.m[5], m.m[6]};
    if (1.0f - c < std::fabs(1.0f - (s.y * dir.y + s.x * dir.x + s.z * dir.z))) return false;
    if (puppet_) {
        const Gear::Vec3 ps = puppet_->sight();
        if (1.0f - c < std::fabs(1.0f - (ps.y * dir.y + dir.x * ps.x + ps.z * dir.z))) return false;
    }

    return true;
}

void Actor::puppetPlace(bool full, bool still, bool cut) {
    // 0x10255A20
    puppetAt(full, still, cut);                   // 0x1025C910
    if (full) behaviours_.kill(2);                // 0x1025DB70 on +0x320
    fallReference_ = object->posGet().z;       // +0x304
}

}  // namespace Rabbids

// rabbids::Actor's ground material check (0x10255B50, docs/gameplay/zombies.md 5.10): the game
// material above, under and against an actor with m_GMat_Check (only PC_Actor's, the player's),
// the damage a surface does to it, and what the player's noise reads. The GMatManager's records
// (m_Materials) give the damage by material and the seconds to the next sample.
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

namespace {
constexpr u32 kSurfaceDamageType = 0x4000;  // 0x10254FF0's paf type, behaviour 0xD (0x10254890)
constexpr i32 kHumanType = 0x15;            // m_type 0x15: the player's actor (a human)

// DYN_ReportGetI: the wall reports (type mask 1), the newest, and its fields 201 (the layer-0
// material id) and 206 (the COB's modifier)
constexpr i64 kWallReports = 1, kReportMaterial = 201, kReportCob = 206;
}  // namespace

void Actor::groundMaterialUpdate(f32 dt) {
    // 0x10255B50. The surface above (0x10255CC0), under and against the actor (0x10255D80), each
    // sampled when its timer has run out, and the timers counted down otherwise
    if (!m_GMat_Check) return;
    GMatManager* gmat = GMatManager::instance();  // (DAT_1038D7B4 + 0x70)
    if (!puppet_) return;
    const Gear::Vec3 up{0.0f, 0.0f, 1.0f};              // DAT_1035C0E8
    const Gear::Vec3 down{-0.0f, -0.0f, -1.0f};         // the same, negated

    // The ray's start is the puppet's object's position (vt+0x18), the puppet's object ignored
    // (0x10272B50); the record is the list's, else the default one (0x102A8EB0)
    auto sample = [&](const Gear::Vec3& dir, OBJ*& hitObject) -> const GMatManager::Damage* {
        hitObject = nullptr;
        if (!gmat) return nullptr;
        const i32 material = gmat->materialRay(puppet_->object->posGet(), dir, puppet_->object, &hitObject);
        return gmat->damageRecord(material);
    };

    // The damage to this kind of actor: a human's (m_type 0x15), else a freak's
    auto damageOf = [&](const GMatManager::Damage& d) { return type() == kHumanType ? d.humans : d.freaks; };

    if (0.0f < gmatUpTimer_) {
        gmatUpTimer_ = gmatUpTimer_ - dt;
    } else {
        // 0x10255CC0: the ray up
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* d = sample(up, hitObject)) {
            gmatDamage_ = damageOf(*d);
            gmatUpTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatUp_ = d->id;
        } else {
            gmatUp_ = -1;
        }
    }

    if (0.0f < gmatDownTimer_) {
        gmatDownTimer_ = gmatDownTimer_ - dt;
    } else {
        // The ray down: the surface under the actor, which the player's noise reads (+0x2B8)
        OBJ* hitObject = nullptr;
        if (const GMatManager::Damage* d = sample(down, hitObject)) {
            gmatDamage_ = damageOf(*d);
            gmatDownTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatDown_ = d->id;
        } else {
            gmatDown_ = -1;
        }
    }

    if (0.0f < gmatContactTimer_) {
        gmatContactTimer_ = gmatContactTimer_ - dt;
    } else {
        // 0x10255D80: the material of the DYN's newest wall report (0x10272AD0: DYN_ReportGetI
        // fields 201 and 206, the object of the COB's modifier) in the list only (0x102A8F30)
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        OBJ* hitObject = nullptr;
        i32 material = 0;

        if (puppet_->dyn()) {
            material = i32(ai.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportMaterial));
            if (MDF* cob = reinterpret_cast<MDF*>(ai.DYN_ReportGetI(puppet_->dyn(), 0, kWallReports, kReportCob)))
                hitObject = ai.MDF_OwnerGet(cob);
        }

        if (const GMatManager::Damage* d = gmat ? gmat->damageRecordListed(material) : nullptr) {
            gmatDamage_ = damageOf(*d);
            gmatContactTimer_ = d->timer;
            if (0.0f < gmatDamage_) surfaceDamage(hitObject);
            gmatContact_ = d->id;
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

namespace Rabbids {}  // namespace Rabbids
