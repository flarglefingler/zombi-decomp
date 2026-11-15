#include "rabbids/projectiles/projectile_sent_from_hand.h"

#include <cmath>

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/interest_manager.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/tuning.h"
#include "rabbids/vfx/sfx_particule_auto_destroy.h"

namespace rabbids {

namespace {
constexpr core::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8
}

Projectile_SentFromHand::Projectile_SentFromHand(const reflx::View& values)
    : Projectile_Throwing(values.base("rabbids::Projectile_Throwing"), kClassName) {
    // 0x10049600, the fields 0x1004AAC0 registers
    Tuning t(values, kClassName);
    idleFxTemplate_ = t.key("m_IdleFx_Template");
    idleFxOffset_ = t.v("m_IdleFx_offset");
    trajectoryCurve_ = t.key("m_Trajectory_Curve");
    angularBanking_ = t.f("m_AngularVelocity_AxePercentBanking");
    angularSpeed_ = t.f("m_AngularVelocity_Speed");
    collReaction_ = t.i("m_CollReaction");
    collReactTimer_ = t.f("m_CollReact_TimerBeforeEffect");
    linearDamping_ = t.f("m_LinearDamping");
    angularDamping_ = t.f("m_AngularDamping");
    deadIfShooting_ = t.b("m_DeadIfShooting");
    effectKey_ = t.key("m_Effect");
    soundImpactDelay_ = t.f("m_SoundImpact_DelayBetweenTwoPlay");
    soundImpactMinSpeed_ = t.f("m_SoundImpact_MinSpeedbyLinearVelocity");
    soundRollMinSpeed_ = t.f("m_SoundRoll_MinSpeedbyAngularVelocity");
}

Projectile_SentFromHand::~Projectile_SentFromHand() {
    // [I] The listener's record dropped with the instance (its destructor, 0x10049880, isn't traced)
    if (listening_)
        if (zd_MDF* m = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0)) zd_PafListenerRemove(m, this, &projectileIsPaffed);
}

void Projectile_SentFromHand::zd_Reset() {
    // 0x1004AA20
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    throwingReset();  // 0x1004B280
    collTimer_ = 0.0f;                   // +0x320
    startPosition_ = object->zd_PosGet();  // +0x304
    ai.OBJ_CustomBitsSet(object, 4, 0);
    if (deadIfShooting_ && !listening_) {
        if (zd_MDF* m = ai.OBJ_MdfByRankGet(object, 0)) {
            zd_PafListenerAdd(m, this, &projectileIsPaffed);  // 0x100106E0, "ProjectileIsPaffed_CB"
            listening_ = true;
        }
    }
}

void Projectile_SentFromHand::zd_Init() {
    // 0x1004A7D0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    touchedObject_ = nullptr;  // +0x344
    if (zd_OBJ* e = effectKey_ ? g_ai_EngineInterface->zd_ObjectGet(effectKey_) : nullptr) effect_ = e;  // 0x1002F9A0
    motion_ = ai.OBJ_MDFGet(object, 0x44, 0);                       // +0x334
    if (motion_) entity_ = g_physics_Interface->zd_EntityGet(motion_);  // +0x340
    // (+0x33C: the interest manager, InterestManager::instance())
    soundTimer_ = 0.0f;  // +0x2F8
    if (ai.OBJ_IsDuplicated(object) != 0) {
        if (zd_OBJ* tpl = idleFxTemplate_ ? g_ai_EngineInterface->zd_ObjectGet(idleFxTemplate_) : nullptr) {
            core::Vec3 p = object->zd_PosGet();
            idleFx_ = ai.OBJ_DuplicatePosSet(tpl, &p);
            p = {idleFxOffset_.x + p.x, idleFxOffset_.y + p.y, idleFxOffset_.z + p.z};
            idleFx_->zd_PosSet(&p);  // vt+0x1C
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
    impactPlayed_ = false;   // +0x2FC
    stimuli_ = false;        // +0x324
    touched_ = false;        // +0x325
    rolling_ = false;        // +0x2F4
    rollPlaying_ = false;    // +0x2F5
    damped_ = false;         // +0x338
    physics::zd_Body* b = entity_ ? entity_->zd_BodyGet(0) : nullptr;
    if (!b) return;
    b->zd_LinearVelocitySet(&velocity_, true);  // vt+0x20(+0x138, 1)
    core::Vec3 box[2];
    b->zd_BoxGet(box);
    boxCentre_ = {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
    // The spin: normalize(banking × m_AngularVelocity_AxePercentBanking − X) × m_AngularVelocity_Speed
    const core::Vec3 bk = object->zd_BankingGet();
    const f32 k = angularBanking_;
    const f32 by = bk.y * k, bz = bk.z * k;
    const core::Vec3 x = object->zd_XAxisGet();
    const f32 wx = -x.x + bk.x * k, wy = -x.y + by, wz = -x.z + bz;
    const f32 inv = 1.0f / std::sqrt(wy * wy + wx * wx + wz * wz);
    const f32 s = angularSpeed_;
    const core::Vec3 w{inv * wx * s, inv * wy * s, inv * wz * s};
    b->zd_AngularVelocitySet(&w, true);  // vt+0x28(.., 1)
    // No collision with the owner's ragdoll (its puppet's MOTION component 1, world vt+0x10)
    if (owner_ && owner_->puppet() && owner_->puppet()->object) {
        zd_MDF* rag = g_AIFunctionTable->OBJ_MDFGet(owner_->puppet()->object, 0x44, 1);
        physics::zd_Entity* e = rag ? g_physics_Interface->zd_EntityGet(rag) : nullptr;
        if (e) g_physics_Interface->zd_WorldBodyCollisionsOff(g_physics_Interface->zd_WorldGet(0), b, e, false);
    }
}

void Projectile_SentFromHand::flightUpdate(f32 dt) {
    // 0x100498B0
#pragma clang fp contract(off)
    physics::zd_Body* b = entity_ ? entity_->zd_BodyGet(0) : nullptr;
    if (!b) return;
    bool impact = false;
    zd_OBJ* last = nullptr;  // the last contact's object (local_14)
    if (!touched_) {
        core::Vec3 box[2];
        b->zd_BoxGet(box);
        const core::Vec3 c{(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};
        for (u32 i = 0; i < b->zd_ContactCountGet(); i++) {
            if (const physics::zd_Contact* k = b->zd_ContactGet(i)) {
                touched_ = true;
                last = k->zd_OtherObjectGet();  // vt+0x28, its reference (0x1000B810)
            }
        }
        // 0x100498B0: the first body's floating zone extinguishes a flare/molotov.
        // Destruction is deferred; the original continues the collision processing.
        if ((weaponType_ == 0x55 || weaponType_ == 0x52) && b->zd_FloatingZoneGet()) {
            if (idleFx_) g_AIFunctionTable->OBJ_ControlRenderSet(idleFx_, 0);
            g_AIFunctionTable->OBJ_DestroyRequest(object);
        }
        boxCentre_ = c;  // +0x328
    }
    if (collReaction_ == 1) {
        collTimer_ = collTimer_ + dt;
        if (collReactTimer_ <= collTimer_) impact = true;
    } else if (collReaction_ == 0) {
        if (touched_) {
            impact = true;
            touchedObject_ = last;  // +0x344
        }
    } else if (collReaction_ == 2) {
        core::Vec3 v;
        b->zd_LinearVelocityGet(&v);
        impact = std::fabs(v.x * v.x + v.y * v.y + v.z * v.z) <= 0.15f;
    }
    bool moved = false;  // local_5
    if (touched_) {
        if (!damped_) {
            b->zd_AngularDampingSet(angularDamping_);  // vt+0x70
            b->zd_LinearDampingSet(linearDamping_);    // vt+0x68
            damped_ = true;
        }
        if (!stimuli_)
            if (InterestManager* interest = InterestManager::instance()) {
                // 0x100498B0: once after first contact, following this projectile.
                for (const zd_ImpactStimulus& s : impactStimuli_)
                    interest->emit(object->zd_PosGet(), s.timer, s.radius, s.pathRadius, s.priority,
                                   true, object, u32(s.type), nullptr);
                stimuli_ = true;
            }
        core::Vec3 v;
        b->zd_LinearVelocityGet(&v);
        if (soundImpactMinSpeed_ * soundImpactMinSpeed_ < v.x * v.x + v.y * v.y + v.z * v.z &&
            soundImpactDelay_ <= soundTimer_ && !rollPlaying_) {
            sounds_.play(impacts_, 9, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);  // (silent: no bank)
            soundTimer_ = 0.0f;
            impactPlayed_ = true;
        }
        moved = true;
    }
    if (soundImpactDelay_ <= soundTimer_) impactPlayed_ = false;
    soundTimer_ = soundTimer_ + dt;
    core::Vec3 v;
    b->zd_LinearVelocityGet(&v);
    soundListParamSet(roll_, 0x6F, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));  // 0x10039E00
    core::Vec3 w;
    b->zd_AngularVelocityGet(&w);  // vt+0x2C
    const f32 w2 = w.x * w.x + w.y * w.y + w.z * w.z;
    const f32 min2 = soundRollMinSpeed_ * soundRollMinSpeed_;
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
                physics::zd_QueryParams* q = phys.zd_QueryParamsNew();  // 0x1003C1C0
                physics::zd_Ray* r = phys.zd_RayNew();
                const core::Vec3 delta{-kUp.x * 3.0f, -kUp.y * 3.0f, -kUp.z * 3.0f};
                const core::Vec3 p = object->zd_PosGet();
                const core::Vec3 from{p.x - velocity_.x * 0.1f, p.y - velocity_.y * 0.1f, p.z - velocity_.z * 0.1f};
                r->zd_Set(&from, &delta);
                q->zd_IgnoreObject(object);
                q->zd_QueryMaskSet(1, 0);
                r->zd_Commit();
                q->zd_Commit();
                physics::zd_Result* res = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
                phys.zd_QueriesRun(0);
                if (!res || res->zd_CountGet() == 0)
                    drop = true;
                else
                    idleFx_->zd_PosSet(&res->zd_HitGet(0)->position);  // vt+0x1C (0x1003CB20(0)'s +0x1C)
                if (res) phys.zd_ResultRelease(res);
                phys.zd_QueryParamsRelease(q);  // 0x1003C1F0
                phys.zd_RayRelease(r);
            }
        }
        // A human puppet touched (0x10049530): the paf in its face
        if (instanceOf<HumanPuppet>(touchedObject_)) {
            if (zd_MDF* m = ai.OBJ_MdfByRankGet(touchedObject_, 0))
                zd_PafSend(m, 0x10001, object->zd_SightGet(), spitter->spitDamage(), 0.0f, owner_, object->zd_PosGet(), -1, 0,
                           0, zd_PafBodyPart{}, nullptr);  // 0x10010780 (the part 0x1001D380(0))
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

void Projectile_SentFromHand::projectileIsPaffed(ai::Model* instance, const zd_Paf& paf) {
    // 0x100495D0 -> 0x1004A410: with a target, event 7 queued
    if (!paf.target) return;
    if (auto* p = dynamic_cast<Projectile_SentFromHand*>(instance)) p->machine_.post(7);
}

}  // namespace rabbids
