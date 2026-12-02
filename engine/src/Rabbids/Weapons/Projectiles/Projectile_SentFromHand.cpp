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

// The machine's events (0x10044AD0: event 6 takes the launch to the flight, event 7 the flight to the impact)
constexpr i32 kLaunchedEvent = 6;
constexpr i32 kFlightEndedEvent = 7;

// The modifier class OBJ_MDFGet asks for: the MOTION component (the projectile's body, the owner's ragdoll)
constexpr i32 kMotionClass = 0x44;

// OBJ_CustomBitsSet bit of the projectile (0x1004AA20)
constexpr i32 kSentFromHandCustomBit = 4;

// The weapon types the floating zone puts out (0x100498B0): the molotov and the flare (item types 82 and 85)
constexpr i32 kWeaponTypeMolotov = 0x52;
constexpr i32 kWeaponTypeFlare = 0x55;

// The paf the spit sends to a human puppet: the message type (docs/gameplay/zombie_types.md 5.3, type 0x10001)
constexpr u32 kSpitDamageMessage = 0x10001;

// The sounds (0x100498B0): the items played on the kit, the sound parameter the roll's speed goes to
// (0x10039E00), the play flags (every bit: the DLL's -1 widened)
constexpr i32 kImpactSoundItem = 9;
constexpr i32 kRollSoundItem = 2;
constexpr u32 kRollSpeedParameter = 0x6F;
constexpr i64 kSoundFlagsAll = i64(0xFFFFFFFFu);

// Distances and speeds
constexpr f32 kStoppedSpeedSquared = 0.15f;  // m_CollReaction 2: the body nearly stopped (0x100498B0)
constexpr f32 kDropRayLength = 3.0f;         // the idle effect's drop ray, down (0x10049E70)
constexpr f32 kDropRayBackStep = 0.1f;       // the drop ray starts this far back along the launch velocity

}  // namespace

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
    if (listening_) {
        if (MDF* modifier = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0)) {
            pafListenerRemove(modifier, this, &projectileIsPaffed);
        }
    }
}

void Projectile_SentFromHand::reset() {
    // 0x1004AA20
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    throwingReset();  // 0x1004B280
    collTimer_ = 0.0f;                  // +0x320
    startPosition_ = object->posGet();  // +0x304
    functions.OBJ_CustomBitsSet(object, kSentFromHandCustomBit, 0);
    if (m_DeadIfShooting && !listening_) {
        if (MDF* modifier = functions.OBJ_MdfByRankGet(object, 0)) {
            pafListenerAdd(modifier, this, &projectileIsPaffed);  // 0x100106E0, "ProjectileIsPaffed_CB"
            listening_ = true;
        }
    }
}

void Projectile_SentFromHand::init() {
    // 0x1004A7D0
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    touchedObject_ = nullptr;  // +0x344
    if (OBJ* impactEffect = m_Effect ? g_ai_EngineInterface->objectGet(m_Effect) : nullptr) {
        effect_ = impactEffect;  // 0x1002F9A0
    }

    motion_ = functions.OBJ_MDFGet(object, kMotionClass, 0);  // +0x334
    if (motion_) entity_ = g_physics_Interface->entityGet(motion_);  // +0x340

    // (+0x33C: the interest manager, InterestManager::instance())
    soundTimer_ = 0.0f;  // +0x2F8
    if (functions.OBJ_IsDuplicated(object) != 0) {
        if (OBJ* idleFxTemplate = m_IdleFx_Template ? g_ai_EngineInterface->objectGet(m_IdleFx_Template) : nullptr) {
            Gear::Vec3 position = object->posGet();
            idleFx_ = functions.OBJ_DuplicatePosSet(idleFxTemplate, &position);
            position = {m_IdleFx_offset.x + position.x, m_IdleFx_offset.y + position.y, m_IdleFx_offset.z + position.z};
            idleFx_->posSet(&position);  // vt+0x1C
            functions.OBJ_HieSetFather(idleFx_, object);
            functions.OBJ_ControlRenderSet(idleFx_, 1);
            functions.OBJ_ControlApplySet(idleFx_, 1);
        }
    }
}

void Projectile_SentFromHand::launchEnter() {
    // 0x1004B1F0: [I] statistics 0x14 / 0x15 / 0x16 for weapon types 0x55 / 0x51 / 0x52
    // remain unmirrored (deviations.md T200).
    machine_.dispatch(kLaunchedEvent);
}

void Projectile_SentFromHand::flightEnter() {
    // 0x1004A1B0
#pragma clang fp contract(off)
    Projectile_Base::flightEnter();  // 0x10044970
    impactPlayed_ = false;           // +0x2FC
    stimuli_ = false;                // +0x324
    touched_ = false;                // +0x325
    rolling_ = false;                // +0x2F4
    rollPlaying_ = false;            // +0x2F5
    damped_ = false;                 // +0x338
    physics::Body* body = entity_ ? entity_->bodyGet(0) : nullptr;
    if (!body) return;
    body->linearVelocitySet(&velocity_, true);  // vt+0x20(+0x138, 1)
    Gear::Vec3 box[2];
    body->boxGet(box);
    boxCentre_ = {(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f, (box[0].z + box[1].z) * 0.5f};

    // The spin: normalize(banking × m_AngularVelocity_AxePercentBanking − X) × m_AngularVelocity_Speed
    const Gear::Vec3 banking = object->bankingGet();
    const f32 bankingPercent = m_AngularVelocity_AxePercentBanking;
    const f32 bankingY = banking.y * bankingPercent;
    const f32 bankingZ = banking.z * bankingPercent;
    const Gear::Vec3 xAxis = object->xAxisGet();
    const f32 axisX = -xAxis.x + banking.x * bankingPercent;
    const f32 axisY = -xAxis.y + bankingY;
    const f32 axisZ = -xAxis.z + bankingZ;
    const f32 inverseLength = 1.0f / std::sqrt(axisY * axisY + axisX * axisX + axisZ * axisZ);
    const f32 spinSpeed = m_AngularVelocity_Speed;
    const Gear::Vec3 spin{inverseLength * axisX * spinSpeed, inverseLength * axisY * spinSpeed,
                          inverseLength * axisZ * spinSpeed};

    body->angularVelocitySet(&spin, true);  // vt+0x28(.., 1)

    // No collision with the owner's ragdoll (its puppet's MOTION component 1, world vt+0x10)
    if (owner_ && owner_->puppet() && owner_->puppet()->object) {
        MDF* ragdollModifier = g_AIFunctionTable->OBJ_MDFGet(owner_->puppet()->object, kMotionClass, 1);
        physics::Entity* ragdollEntity = ragdollModifier ? g_physics_Interface->entityGet(ragdollModifier) : nullptr;
        if (ragdollEntity) {
            g_physics_Interface->worldBodyCollisionsOff(g_physics_Interface->worldGet(0), body, ragdollEntity, false);
        }
    }
}

void Projectile_SentFromHand::flightUpdate(f32 dt) {
    // 0x100498B0
#pragma clang fp contract(off)
    physics::Body* body = entity_ ? entity_->bodyGet(0) : nullptr;
    if (!body) return;
    bool impact = false;
    OBJ* last = nullptr;  // the last contact's object (local_14)
    if (!touched_) {
        Gear::Vec3 box[2];
        body->boxGet(box);
        const Gear::Vec3 centre{(box[0].x + box[1].x) * 0.5f, (box[0].y + box[1].y) * 0.5f,
                                (box[0].z + box[1].z) * 0.5f};
        for (u32 i = 0; i < body->contactCountGet(); i++) {
            if (const physics::Contact* contact = body->contactGet(i)) {
                touched_ = true;
                last = contact->otherObjectGet();  // vt+0x28, its reference (0x1000B810)
            }
        }

        // 0x100498B0: the first body's floating zone extinguishes a flare/molotov.
        // Destruction is deferred; the original continues the collision processing.
        if ((weaponType_ == kWeaponTypeFlare || weaponType_ == kWeaponTypeMolotov) && body->floatingZoneGet()) {
            if (idleFx_) g_AIFunctionTable->OBJ_ControlRenderSet(idleFx_, 0);
            g_AIFunctionTable->OBJ_DestroyRequest(object);
        }

        boxCentre_ = centre;  // +0x328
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
        Gear::Vec3 linearVelocity;
        body->linearVelocityGet(&linearVelocity);
        impact = std::fabs(linearVelocity.x * linearVelocity.x + linearVelocity.y * linearVelocity.y +
                           linearVelocity.z * linearVelocity.z) <= kStoppedSpeedSquared;
    }

    bool moved = false;  // local_5
    if (touched_) {
        if (!damped_) {
            body->angularDampingSet(m_AngularDamping);  // vt+0x70
            body->linearDampingSet(m_LinearDamping);    // vt+0x68
            damped_ = true;
        }

        if (!stimuli_) {
            if (InterestManager* interest = InterestManager::instance()) {
                // 0x100498B0: once after first contact, following this projectile.
                for (const ImpactStimulus& stimulus : impactStimuli_) {
                    interest->emit(object->posGet(), stimulus.timer, stimulus.radius, stimulus.pathRadius,
                                   stimulus.priority, true, object, u32(stimulus.type), nullptr);
                }

                stimuli_ = true;
            }
        }

        Gear::Vec3 linearVelocity;
        body->linearVelocityGet(&linearVelocity);
        if (m_SoundImpact_MinSpeedbyLinearVelocity * m_SoundImpact_MinSpeedbyLinearVelocity <
                linearVelocity.x * linearVelocity.x + linearVelocity.y * linearVelocity.y +
                    linearVelocity.z * linearVelocity.z &&
            m_SoundImpact_DelayBetweenTwoPlay <= soundTimer_ && !rollPlaying_) {
            sounds_.play(impacts_, kImpactSoundItem, object, 0, false, kSoundFlagsAll, -1, -1, 0);  // (silent: no bank)
            soundTimer_ = 0.0f;
            impactPlayed_ = true;
        }

        moved = true;
    }

    if (m_SoundImpact_DelayBetweenTwoPlay <= soundTimer_) impactPlayed_ = false;
    soundTimer_ = soundTimer_ + dt;
    Gear::Vec3 linearVelocity;
    body->linearVelocityGet(&linearVelocity);
    soundListParamSet(roll_, kRollSpeedParameter,
                      std::sqrt(linearVelocity.x * linearVelocity.x + linearVelocity.y * linearVelocity.y +
                                linearVelocity.z * linearVelocity.z));  // 0x10039E00
    Gear::Vec3 angularVelocity;
    body->angularVelocityGet(&angularVelocity);  // vt+0x2C
    const f32 angularSpeedSquared = angularVelocity.x * angularVelocity.x + angularVelocity.y * angularVelocity.y +
                                    angularVelocity.z * angularVelocity.z;
    const f32 rollMinSpeedSquared = m_SoundRoll_MinSpeedbyAngularVelocity * m_SoundRoll_MinSpeedbyAngularVelocity;

    if (!rolling_ || !moved || rollPlaying_ || angularSpeedSquared <= rollMinSpeedSquared || impactPlayed_) {
        if (angularSpeedSquared <= rollMinSpeedSquared) {
            soundListStop(roll_);  // 0x1003A440
            rollPlaying_ = false;
        }
    } else {
        sounds_.play(roll_, kRollSoundItem, object, 0, false, kSoundFlagsAll, -1, -1, 0);  // (silent: no bank)
        rollPlaying_ = true;
    }

    rolling_ = moved;
    if (impact) machine_.dispatch(kFlightEndedEvent);  // 0x100144F0
}

void Projectile_SentFromHand::impactEnter() {
    // 0x10049E70
#pragma clang fp contract(off)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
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
                physics::Interface& physicsInterface = *g_physics_Interface;
                physics::QueryParams* query = physicsInterface.queryParamsNew();  // 0x1003C1C0
                physics::Ray* ray = physicsInterface.rayNew();
                const Gear::Vec3 delta{-kUp.x * kDropRayLength, -kUp.y * kDropRayLength, -kUp.z * kDropRayLength};
                const Gear::Vec3 position = object->posGet();
                const Gear::Vec3 from{position.x - velocity_.x * kDropRayBackStep,
                                      position.y - velocity_.y * kDropRayBackStep,
                                      position.z - velocity_.z * kDropRayBackStep};

                ray->set(&from, &delta);
                query->ignoreObject(object);
                query->queryMaskSet(1, 0);
                ray->commit();
                query->commit();
                physics::Result* result =
                    physicsInterface.castRayWorld(0, physicsInterface.worldGet(0), ray, 1, query);  // 0x1003CAA0(1, 0)
                physicsInterface.queriesRun(0);
                if (!result || result->countGet() == 0) {
                    drop = true;
                } else {
                    idleFx_->posSet(&result->hitGet(0)->position);  // vt+0x1C (0x1003CB20(0)'s +0x1C)
                }

                if (result) physicsInterface.resultRelease(result);
                physicsInterface.queryParamsRelease(query);  // 0x1003C1F0
                physicsInterface.rayRelease(ray);
            }
        }

        // A human puppet touched (0x10049530): the paf in its face
        if (instanceOf<HumanPuppet>(touchedObject_)) {
            if (MDF* modifier = functions.OBJ_MdfByRankGet(touchedObject_, 0)) {
                pafMessageSend(modifier, kSpitDamageMessage, object->sightGet(), spitter->spitDamage(), 0.0f, owner_,
                               object->posGet(), -1, 0, 0, DamageInfoBodyPart{},
                               nullptr);  // 0x10010780 (the part 0x1001D380(0))
            }
        }
    }

    soundListStop(roll_);  // 0x1003A440 on +0x270
    if (idleFx_) {
        if (SFX_ParticuleAutoDestroy* autoDestroy = instanceOf<SFX_ParticuleAutoDestroy>(idleFx_);
            autoDestroy && !drop) {
            autoDestroy->canBeDestroyedSet(true, true);  // 0x1011FDF0(1, 1): it dies out where it lies
            return;
        }

        functions.OBJ_DestroyRequest(idleFx_);
    }
}

void Projectile_SentFromHand::projectileIsPaffed(ai::Model* instance, const DamageInfo& paf) {
    // 0x100495D0 -> 0x1004A410: with a target, event 7 queued
    if (!paf.target) return;
    if (auto* projectile = dynamic_cast<Projectile_SentFromHand*>(instance)) {
        projectile->machine_.post(kFlightEndedEvent);
    }
}

bool Projectile_SentFromHand::coopMotion(Gear::Vec3& linear, Gear::Vec3& angular) const {
    const physics::Body* body = entity_ ? entity_->bodyGet(0) : nullptr;
    if (!body) return false;

    body->linearVelocityGet(&linear);
    body->angularVelocityGet(&angular);
    return true;
}

void Projectile_SentFromHand::coopPlace(const Gear::Mat4& matrix, const Gear::Vec3& linear, const Gear::Vec3& angular) {
    const Gear::Vec3 position{matrix.m[12], matrix.m[13], matrix.m[14]};
    object->matrixSetM44(&matrix);
    g_AIFunctionTable->OBJ_PosSetCut(object, &position);
    if (!entity_) return;

    entity_->resetBodiesToTargets();
    if (physics::Body* body = entity_->bodyGet(0)) {
        body->linearVelocitySet(&linear, true);
        body->angularVelocitySet(&angular, true);
    }
}

}  // namespace Rabbids
