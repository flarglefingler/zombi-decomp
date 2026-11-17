#include "Rabbids/Weapons/Projectiles/Projectile_SentFromHand.h"

#include <cmath>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"

namespace Rabbids {

namespace {
constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
}

Projectile_SentFromHand::Projectile_SentFromHand(const reflx::View& values)
    : Projectile_Throwing(values.base("rabbids::Projectile_Throwing"), kClassName) {
    // 0x10049600, the fields 0x1004AAC0 registers
    Tuning tuning(values, kClassName);
    m_IdleFx_Template = tuning.readKey("m_IdleFx_Template");
    m_IdleFx_offset = tuning.readVec3("m_IdleFx_offset");
    m_Trajectory_Curve = tuning.readKey("m_Trajectory_Curve");
    m_AngularVelocity_AxePercentBanking = tuning.readFloat("m_AngularVelocity_AxePercentBanking");
    m_AngularVelocity_Speed = tuning.readFloat("m_AngularVelocity_Speed");
    m_CollReaction = tuning.readInt("m_CollReaction");
    m_CollReact_TimerBeforeEffect = tuning.readFloat("m_CollReact_TimerBeforeEffect");
    m_LinearDamping = tuning.readFloat("m_LinearDamping");
    m_AngularDamping = tuning.readFloat("m_AngularDamping");
    m_DeadIfShooting = tuning.readBool("m_DeadIfShooting");
    m_Effect = tuning.readKey("m_Effect");
    m_SoundImpact_DelayBetweenTwoPlay = tuning.readFloat("m_SoundImpact_DelayBetweenTwoPlay");
    m_SoundImpact_MinSpeedbyLinearVelocity = tuning.readFloat("m_SoundImpact_MinSpeedbyLinearVelocity");
    m_SoundRoll_MinSpeedbyAngularVelocity = tuning.readFloat("m_SoundRoll_MinSpeedbyAngularVelocity");
}

Projectile_SentFromHand::~Projectile_SentFromHand() {
    // [I] The listener's record dropped with the instance (its destructor, 0x10049880, isn't traced)
    if (listening_)
        if (MDF* m = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0)) pafListenerRemove(m, this, &projectileIsPaffed);
}

void Projectile_SentFromHand::reset() {
    // 0x1004AA20
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    throwingReset();  // 0x1004B280
    collTimer_ = 0.0f;                   // +0x320
    startPosition_ = object->posGet();  // +0x304
    ai.OBJ_CustomBitsSet(object, 4, 0);
    if (m_DeadIfShooting && !listening_) {
        if (MDF* m = ai.OBJ_MdfByRankGet(object, 0)) {
            pafListenerAdd(m, this, &projectileIsPaffed);  // 0x100106E0, "ProjectileIsPaffed_CB"
            listening_ = true;
        }
    }
}

void Projectile_SentFromHand::init() {
    // 0x1004A7D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    touchedObject_ = nullptr;  // +0x344
    if (OBJ* e = m_Effect ? g_ai_EngineInterface->objectGet(m_Effect) : nullptr) effect_ = e;  // 0x1002F9A0
    motion_ = ai.OBJ_MDFGet(object, 0x44, 0);  // +0x334
    if (motion_) entity_ = g_physics_Interface->entityGet(motion_);  // +0x340

    // (+0x33C: the interest manager, InterestManager::instance())
    soundTimer_ = 0.0f;  // +0x2F8
    if (ai.OBJ_IsDuplicated(object) != 0) {
        if (OBJ* tpl = m_IdleFx_Template ? g_ai_EngineInterface->objectGet(m_IdleFx_Template) : nullptr) {
            Gear::Vec3 p = object->posGet();
            idleFx_ = ai.OBJ_DuplicatePosSet(tpl, &p);
            p = {m_IdleFx_offset.x + p.x, m_IdleFx_offset.y + p.y, m_IdleFx_offset.z + p.z};
            idleFx_->posSet(&p);  // vt+0x1C
            ai.OBJ_HieSetFather(idleFx_, object);
            ai.OBJ_ControlRenderSet(idleFx_, 1);
            ai.OBJ_ControlApplySet(idleFx_, 1);
        }
    }
}

void Projectile_SentFromHand::launchEnter() {
    // 0x1004B1F0: [I] statistics 0x14 / 0x15 / 0x16 for weapon types 0x55 / 0x51 / 0x52
    // remain unmirrored (deviations.md T200).
    machine_.dispatch(6);
}

void Projectile_SentFromHand::flightEnter() {
    // 0x1004A1B0
#pragma clang fp contract(off)
    Projectile_Base::flightEnter();  // 0x10044970
    impactPlayed_ = false;  // +0x2FC
    stimuli_ = false;  // +0x324
    touched_ = false;  // +0x325
    rolling_ = false;  // +0x2F4
    rollPlaying_ = false;  // +0x2F5
    damped_ = false;  // +0x338
    physics::Body* b = entity_ ? entity_->bodyGet(0) : nullptr;
    if (!b) return;
    b->linearVelocitySet(&velocity_, true);  // vt+0x20(+0x138, 1)
    Gear::Vec3 box[2];
    b->boxGet(box);
    boxCentre_ = {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};

    // The spin: normalize(banking × m_AngularVelocity_AxePercentBanking − X) × m_AngularVelocity_Speed
    const Gear::Vec3 bk = object->bankingGet();
    const f32 k = m_AngularVelocity_AxePercentBanking;
    const f32 by = bk.y * k, bz = bk.z * k;
    const Gear::Vec3 x = object->xAxisGet();
    const f32 wx = -x.x + bk.x * k, wy = -x.y + by, wz = -x.z + bz;
    const f32 inv = 1.0f / std::sqrt(wy * wy + wx * wx + wz * wz);
    const f32 s = m_AngularVelocity_Speed;
    const Gear::Vec3 w{inv * wx * s, inv * wy * s, inv * wz * s};

    b->angularVelocitySet(&w, true);  // vt+0x28(.., 1)

    // No collision with the owner's ragdoll (its puppet's MOTION component 1, world vt+0x10)
    if (owner_ && owner_->puppet() && owner_->puppet()->object) {
        MDF* rag = g_AIFunctionTable->OBJ_MDFGet(owner_->puppet()->object, 0x44, 1);
        physics::Entity* e = rag ? g_physics_Interface->entityGet(rag) : nullptr;
        if (e) g_physics_Interface->worldBodyCollisionsOff(g_physics_Interface->worldGet(0), b, e, false);
    }
}

void Projectile_SentFromHand::flightUpdate(f32 dt) {
    // 0x100498B0
#pragma clang fp contract(off)
    physics::Body* b = entity_ ? entity_->bodyGet(0) : nullptr;
    if (!b) return;
    bool impact = false;
    OBJ* last = nullptr;  // the last contact's object (local_14)
    if (!touched_) {
        Gear::Vec3 box[2];
        b->boxGet(box);
        const Gear::Vec3 c{(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
        for (u32 i = 0; i < b->contactCountGet(); i++) {
            if (const physics::Contact* k = b->contactGet(i)) {
                touched_ = true;
                last = k->otherObjectGet();  // vt+0x28, its reference (0x1000B810)
            }
        }

        // 0x100498B0: the first body's floating zone extinguishes a flare/molotov.
        // Destruction is deferred; the original continues the collision processing.
        if ((weaponType_ == 0x55 || weaponType_ == 0x52) && b->floatingZoneGet()) {
            if (idleFx_) g_AIFunctionTable->OBJ_ControlRenderSet(idleFx_, 0);
            g_AIFunctionTable->OBJ_DestroyRequest(object);
        }

        boxCentre_ = c;  // +0x328
    }

    if (m_CollReaction == 1) {
        collTimer_ = collTimer_ + dt;
        if (m_CollReact_TimerBeforeEffect <= collTimer_) impact = true;
    } else if (m_CollReaction == 0) {
        if (touched_) {
            impact = true;
            touchedObject_ = last;  // +0x344
        }
    } else if (m_CollReaction == 2) {
        Gear::Vec3 v;
        b->linearVelocityGet(&v);
        impact = std::fabs(v.x * v.x + v.y * v.y + v.z * v.z) <= 0.15f;
    }

    bool moved = false;  // local_5
    if (touched_) {
        if (!damped_) {
            b->angularDampingSet(m_AngularDamping);  // vt+0x70
            b->linearDampingSet(m_LinearDamping);  // vt+0x68
            damped_ = true;
        }

        if (!stimuli_)
            if (InterestManager* interest = InterestManager::instance()) {
                // 0x100498B0: once after first contact, following this projectile.
                for (const ImpactStimulus& s : impactStimuli_)
                    interest->emit(object->posGet(), s.timer, s.radius, s.pathRadius, s.priority, true, object,
                                   u32(s.type), nullptr);
                stimuli_ = true;
            }
        Gear::Vec3 v;
        b->linearVelocityGet(&v);
        if (m_SoundImpact_MinSpeedbyLinearVelocity * m_SoundImpact_MinSpeedbyLinearVelocity <
                v.x * v.x + v.y * v.y + v.z * v.z &&
            m_SoundImpact_DelayBetweenTwoPlay <= soundTimer_ && !rollPlaying_) {
            sounds_.play(impacts_, 9, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // (silent: no bank)
            soundTimer_ = 0.0f;
            impactPlayed_ = true;
        }

        moved = true;
    }

    if (m_SoundImpact_DelayBetweenTwoPlay <= soundTimer_) impactPlayed_ = false;
    soundTimer_ = soundTimer_ + dt;
    Gear::Vec3 v;
    b->linearVelocityGet(&v);
    soundListParamSet(roll_, 0x6F, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));  // 0x10039E00
    Gear::Vec3 w;
    b->angularVelocityGet(&w);  // vt+0x2C
    const f32 w2 = w.x * w.x + w.y * w.y + w.z * w.z;
    const f32 min2 = m_SoundRoll_MinSpeedbyAngularVelocity * m_SoundRoll_MinSpeedbyAngularVelocity;
    if (!rolling_ || !moved || rollPlaying_ || w2 <= min2 || impactPlayed_) {
        if (w2 <= min2) {
            soundListStop(roll_);  // 0x1003A440
            rollPlaying_ = false;
        }
    } else {
        sounds_.play(roll_, 2, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // (silent: no bank)
        rollPlaying_ = true;
    }

    rolling_ = moved;
    if (impact) machine_.dispatch(7);  // 0x100144F0
}

void Projectile_SentFromHand::impactEnter() {
    // 0x10049E70
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Projectile_Base::impactEnter();  // 0x10044910: the impact effect, the projectile destroyed
    bool drop = false;  // bVar4: the idle effect goes

    // 0x10049490
    const BunnyActor* spitter = owner_ && owner_->object ? instanceOf<BunnyActor>(owner_->object) : nullptr;
    if (touchedObject_ && spitter && spitter->spitter()) {
        if (idleFx_) {
            // The idle effect dropped to the ground: a ray from 0.1 × the launch velocity back,
            // 3 m down (mask 1, the projectile left out); nothing found, or no velocity: it goes
            if (velocity_.x == 0.0f && velocity_.y == 0.0f && velocity_.z == 0.0f) {
                drop = true;
            } else {
                physics::Interface& phys = *g_physics_Interface;
                physics::QueryParams* q = phys.queryParamsNew();  // 0x1003C1C0
                physics::Ray* r = phys.rayNew();
                const Gear::Vec3 delta{-kUp.x * 3.0f, -kUp.y * 3.0f, -kUp.z * 3.0f};
                const Gear::Vec3 p = object->posGet();
                const Gear::Vec3 from{p.x - velocity_.x * 0.1f, p.y - velocity_.y * 0.1f, p.z - velocity_.z * 0.1f};

                r->set(&from, &delta);
                q->ignoreObject(object);
                q->queryMaskSet(1, 0);
                r->commit();
                q->commit();
                physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
                phys.queriesRun(0);
                if (!res || res->countGet() == 0)
                    drop = true;
                else
                    idleFx_->posSet(&res->hitGet(0)->position);  // vt+0x1C (0x1003CB20(0)'s +0x1C)
                if (res) phys.resultRelease(res);
                phys.queryParamsRelease(q);  // 0x1003C1F0
                phys.rayRelease(r);
            }
        }

        // A human puppet touched (0x10049530): the paf in its face
        if (instanceOf<HumanPuppet>(touchedObject_)) {
            if (MDF* m = ai.OBJ_MdfByRankGet(touchedObject_, 0))
                pafMessageSend(m, 0x10001, object->sightGet(), spitter->spitDamage(), 0.0f, owner_, object->posGet(),
                               -1, 0, 0, DamageInfoBodyPart{}, nullptr);  // 0x10010780 (the part 0x1001D380(0))
        }
    }

    soundListStop(roll_);  // 0x1003A440 on +0x270
    if (idleFx_) {
        if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(idleFx_); fx && !drop) {
            fx->canBeDestroyedSet(true, true);  // 0x1011FDF0(1, 1): it dies out where it lies
            return;
        }

        ai.OBJ_DestroyRequest(idleFx_);
    }
}

void Projectile_SentFromHand::projectileIsPaffed(ai::Model* instance, const DamageInfo& paf) {
    // 0x100495D0 -> 0x1004A410: with a target, event 7 queued
    if (!paf.target) return;
    if (auto* p = dynamic_cast<Projectile_SentFromHand*>(instance)) p->machine_.post(7);
}

}  // namespace Rabbids
