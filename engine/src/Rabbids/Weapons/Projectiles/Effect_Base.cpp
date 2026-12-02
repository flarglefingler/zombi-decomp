#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Weapons/Projectiles/ProjectileKinds.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Math/Vector.h"
#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"

// The code of the impact effects (Effect_Base.h):
//   Effect_Base           the apply a projectile's impact calls: the stimuli emitted, the effect objects copied;
//                         the destructor ends the projectile with m_AutoDeleteByEffect
//   Effect_Zone           the zone effect's machine (states 6 to 9) and its zone; the states do nothing here
//   Effect_BulletImpact   the bullet's impact: the damage with the order's reduction, the impulse and the paf
// Was: effect_base.cpp, effect_zone.cpp, Effect_BulletImpact.cpp.
// Specified by docs/gameplay/firearms.md 4.4, 5 and docs/gameplay/zombie_types.md 5.3, 6.3.

namespace Rabbids {

namespace {

// m_EffectType_WithBase: what the effect objects are made from (0x1003BBE0, 0x1003B9E0)
constexpr i32 kWithBaseCopyBase = 0;    // a copy of m_EffectBase_SFX_Template; the damage bonuses are added
constexpr i32 kWithBaseCopyOthers = 2;  // a copy of each m_EffectsType object but the base; the damage is zeroed

// OBJ_MDFGet classes (0x1003D690, 0x10010600)
constexpr i32 kZoneClass = 0x13;    // the object's .zde
constexpr i32 kMotionClass = 0x44;  // the MOTION component of a body part

// The paf's type words (+0x68): 0x101 for a pistol (docs/gameplay/firearms.md 5); [I] 0x104 for weapon type 2
constexpr u32 kPafTypeShot = 0x101;
constexpr u32 kPafTypeWeaponType2 = 0x104;

// The ray that finds the target when the record has no entity (0x1003C2E0): from 0.6 m before the point along
// the offset to 2 m past it, mask 0x50801 (the owner's puppet's object ignored)
constexpr f32 kRayStartBefore = 0.6f;
constexpr f32 kRayLengthPast = 2.0f;
constexpr u32 kRayQueryMask = 0x50801;

// Effect_Zone's machine (0x1003D6F0): the root state, the start, then the states 7 to 9 the root's events lead to
constexpr i32 kZoneRootState = 5;
constexpr i32 kZoneStartState = 6;
constexpr i32 kZoneState7 = 7;
constexpr i32 kZoneState8 = 8;
constexpr i32 kZoneState9 = 9;
constexpr i32 kZoneEventTo7 = 6;
constexpr i32 kZoneEventTo8 = 7;
constexpr i32 kZoneEventTo9 = 8;

}  // namespace

Effect_Base::Effect_Base(const reflx::View& values, const char* className) {
    // The fields 0x1003BED0 registers.
    (void)className;
    Tuning tuning(values, kClassName);
    m_EffectBase_SFX_Template = tuning.readKey("m_EffectBase_SFX_Template");
    m_Effect_OrientationPositionFromProjectile = tuning.readBool("m_Effect_OrientationPositionFromProjectile");
    m_EffectType_WithBase = tuning.readInt("m_EffectType_WithBase");
    for (size_t i = 0; i < values.arraySize("m_EffectsType"); ++i) {
        Tuning effectTuning(values.element("m_EffectsType", i), "rabbids::Effect_Type");
        m_EffectsType.push_back({u32(effectTuning.readInt("m_EffectType_Type")),
                                 effectTuning.readKey("m_EffectType_SFX"),
                                 effectTuning.readFloat("m_EffectType_Damage")});
    }

    for (size_t i = 0, stimulusCount = values.arraySize("m_ListStimulus_Effect"); i < stimulusCount; i++) {
        Tuning stimulusTuning(values.element("m_ListStimulus_Effect", i), "rabbids::InterestPoint_Stimuli");
        Stimulus stimulus;
        stimulus.type = stimulusTuning.readInt("m_Stimili_Type");
        stimulus.timer = stimulusTuning.readFloat("m_Stimuli_Timer");
        stimulus.radius = stimulusTuning.readFloat("m_Stimuli_Radius");
        stimulus.priority = stimulusTuning.readInt("m_Stimuli_Prio");
        stimulus.pathfindRadius = stimulusTuning.readFloat("m_Stimuli_PathfindRadius");
        m_ListStimulus_Effect.push_back(stimulus);
    }
}

Effect_Base::~Effect_Base() {
    // 0x1003B810
    if (!autoDelete_) return;
    OBJ* projectileObject = g_AIFunctionTable->SCR_ObjRefResolve(projectile_);
    if (!projectileObject) return;
    if (Projectile_Ray* ray = instanceOf<Projectile_Ray>(projectileObject)) ray->end();  // class 0xC0A42534, vt+0x84
}

void Effect_Base::apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                        i32 weaponType, OBJ* projectile, i32 value80, bool autoDeleteAllowed) {
    // Ours (co-op, docs/after-finishing/coop.md 12.23): a guest's own explosion is not made (the host's is replayed there): its copy goes
    if (CoopLink::explosionDropped(*this)) {
        g_AIFunctionTable->OBJ_DestroyRequest(object);
        return;
    }
    applyBase(offset, record, autoDelete, owner, weaponType, projectile, value80, autoDeleteAllowed);
}

void Effect_Base::applyBase(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                            i32 weaponType, OBJ* projectile, i32 value80, bool autoDeleteAllowed) {
    // 0x1003BA50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    offset_ = offset;
    if (projectile) {
        const Projectile_Base* projectileBase = instanceOf<Projectile_Base>(projectile);  // 0x1003B4F0
        if (projectileBase && projectileBase->desactivateAtSpawnEffect()) {
            ai.OBJ_ControlApplySet(projectile, 0);
            ai.OBJ_ControlRenderSet(projectile, 0);
        }

        if (m_Effect_OrientationPositionFromProjectile) {
            Gear::Mat4 matrix;
            projectile->matrixGetM44(&matrix);  // vt+0x3C
            object->matrixSetM44(&matrix);      // vt+0x40
            const Gear::Vec3 position = object->posGet();
            object->posSet(&position);  // (vt+0x18, vt+0x1C)
        }
    }

    owner_ = owner;
    autoDelete_ = autoDelete && autoDeleteAllowed;
    value80_ = value80;
    weaponType_ = weaponType;
    if (projectile) projectile_ = ai.OBJ_ObjRefGet(projectile);
    ai.OBJ_ControlApplySet(object, 1);
    ai.OBJ_ControlRenderSet(object, 1);

    // m_ListStimulus_Effect: each emitted at its position (0x10295490: not following, no emitter)
    if (InterestManager* interestManager = InterestManager::instance())
        for (const Stimulus& stimulus : m_ListStimulus_Effect)
            interestManager->emit(object->posGet(), stimulus.timer, stimulus.radius, stimulus.pathfindRadius,
                                  stimulus.priority, false, nullptr, u32(stimulus.type), nullptr);
    record_ = record;  // 0x1003BDE0
    effectsMake();     // vt+0x54
}

void Effect_Base::effectsApply(u32* type, f32* damage) const {
    // 0x1003B9E0: the zero check happens once, before iterating the entries.
    if (*damage == 0.0f) return;
    if (m_EffectType_WithBase == kWithBaseCopyBase) {
        for (const auto& effect : m_EffectsType) {
            *type |= effect.type;
            *damage += effect.damage;
        }
    } else if (m_EffectType_WithBase == kWithBaseCopyOthers)
        *damage = 0.0f;
}

void Effect_Base::effectsMake() {
    // 0x1003BBE0: type 0 copies the base; type 2 copies each other effect model.
    const auto& ai = *g_AIFunctionTable;
    OBJ* base = m_EffectBase_SFX_Template ? g_ai_EngineInterface->objectGet(m_EffectBase_SFX_Template) : nullptr;
    auto copy = [&](OBJ* model) -> OBJ* {
        if (!model) return nullptr;
        OBJ* result = ai.OBJ_Duplicate(model);
        if (!result) return nullptr;
        Gear::Mat4 matrix;
        object->matrixGetM44(&matrix);
        result->matrixSetM44(&matrix);
        ai.OBJ_ControlApplySet(result, 1);
        ai.OBJ_ControlRenderSet(result, 1);
        return result;
    };

    if (m_EffectType_WithBase == kWithBaseCopyBase && base)
        sfxCopy_ = copy(base);
    else if (m_EffectType_WithBase == kWithBaseCopyOthers) {
        for (const auto& effect : m_EffectsType) {
            OBJ* model = effect.sfx ? g_ai_EngineInterface->objectGet(effect.sfx) : nullptr;
            if (model && model != base) copy(model);
        }
    }
}

Effect_Zone::Effect_Zone(const reflx::View& values, const char* className)
    : Effect_Base(values.base("rabbids::Effect_Base"), className) {
    // The fields 0x1003DAF0 registers
    Tuning tuning(values, kClassName);
    m_Zone_DamageByDistance = curveGet(tuning.readKey("m_Zone_DamageByDistance"));
    m_Zone_DamageByDistancePC = curveGet(tuning.readKey("m_Zone_DamageByDistancePC"));
    m_Zone_DamageByDistanceTurret = curveGet(tuning.readKey("m_Zone_DamageByDistanceTurret"));

    // vt+0xC (0x1003D6E0 -> 0x1003D6F0): the machine. [I] Where the engine calls vt+0xC isn't
    // traced: here, at the instance's creation (as Projectile_Base's). The thunks reach the
    // states' vtable slots
    machine_.stateAdd(kZoneRootState, -1);
    machine_.stateAdd(kZoneStartState, kZoneRootState, {}, {}, [this](f32 dt) { state6Update(dt); });
    machine_.stateAdd(
        kZoneState7, kZoneRootState, [this](f32) { state7Enter(); }, {}, [this](f32 dt) { state7Update(dt); });
    machine_.stateAdd(
        kZoneState8, kZoneRootState, [this](f32) { state8Enter(); }, {}, [this](f32 dt) { state8Update(dt); });
    machine_.stateAdd(
        kZoneState9, kZoneRootState, [this](f32) { state9Enter(); }, {}, [this](f32 dt) { state9Update(dt); });
    machine_.transitionAdd(kZoneRootState, kZoneState7, kZoneEventTo7);  // 0x10013F90(6, 7)
    machine_.transitionAdd(kZoneRootState, kZoneState8, kZoneEventTo8);  // (7, 8)
    machine_.transitionAdd(kZoneRootState, kZoneState9, kZoneEventTo9);  // (8, 9)
}

void Effect_Zone::reset() {
    // 0x1003D9D0
    machine_.start();
    zoneGet();  // vt+0x5C
}

void Effect_Zone::tick(f32 dt) {
    // 0x1003D630: (the machine's definition +0xFC: its +0x10's +0x24, set once started)
    machine_.tick(dt);
}

void Effect_Zone::zoneGet() {
    // 0x1003D690
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zone_ = ai.OBJ_MDFGet(object, kZoneClass, 0);
    if (zone_) zoneSize_ = ai.ZDE_SizeGet(zone_);
}

void Effect_Zone::destroy() {
    // 0x1003D670
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

Effect_BulletImpact::Effect_BulletImpact(const reflx::View& values)
    : Effect_Base(values.base("rabbids::Effect_Base"), kClassName) {
    Tuning tuning(values, kClassName);
    m_BulletImpact_LifeTimeMax = tuning.readFloat("m_BulletImpact_LifeTimeMax");
    m_Effect_ShootImpulse = tuning.readFloat("m_Effect_ShootImpulse");
}

void Effect_BulletImpact::update(f32 dt) {
    // 0x10251910 -> vt+0x4C (0x1003C290): destroyed once its life time is past
    // m_BulletImpact_LifeTimeMax (strictly); then the life time + dt
    if (m_BulletImpact_LifeTimeMax <= life_ && life_ != m_BulletImpact_LifeTimeMax)
        g_AIFunctionTable->OBJ_DestroyRequest(object);
    life_ = dt + life_;
}

void Effect_BulletImpact::apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                                i32 weaponType, OBJ* projectile, i32 value80, bool autoDeleteAllowed) {
    // 0x1003C820
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Projectile_Base* projectileBase =
        projectile ? instanceOf<Projectile_Base>(projectile) : nullptr;  // 0x1003B4F0

    if (!projectileBase) return;  // ([I] the DLL reads the projectile's instance without a test)
    owner_ = owner;               // +0x78
    applyBase(offset, record, autoDelete, owner, weaponType, projectile, value80, autoDeleteAllowed);  // 0x1003BA50

    // The damage less the penetration's reduction per object met before (the record's order, an
    // unsigned count): damage − reduction × damage × n, for both copies
    const f32 metBefore = f32(u32(record.order));
    damage_ = projectileBase->damage() - projectileBase->damageAfterFirst() * projectileBase->damage() * metBefore;
    damage2_ = projectileBase->damage2() - projectileBase->damageAfterFirst() * projectileBase->damage2() * metBefore;
    // (damage_ is +0x11C, damage2_ is +0x120)

    // (+0x128 = the projectile's +0x1F8: no reader here, not kept)
    impactWeaponType_ = projectileBase->weaponType();                 // +0x12C (its +0x1F4)
    distanceFactor_ = projectileBase->damageFactor(record.distance);  // +0x124 (0x100447F0)
    pafType_ = (weaponType == 1 || weaponType != 2) ? kPafTypeShot : kPafTypeWeaponType2;  // +0x68
    life_ = 0.0f;                                                     // +0xE8

    // The object hit: with an entity, its record's reference (+0x4C) resolved (none: nothing more
    // happens, no impact and no paf), then the entity's object unless dying, its owner's when it
    // has one (OBJ_OwnerGet); without one, none
    OBJ* hit = nullptr;
    if (Entity* hitEntity = record_.entity) {
        if (!ai.SCR_ObjRefResolve(record_.objectRef)) return;
        hit = hitEntity->object;
        if (!hit || ai.OBJ_IsDying(hit) != 0) {
            hit = nullptr;
        } else if (OBJ* ownerObject = ai.OBJ_OwnerGet(hit)) {
            hit = ownerObject;
        }
    }

    // The impact's visual and sound: the SFX manager (0x1028E1F0) with the object, the point (+0xB0),
    // the record's normal (+0x3C) and material (+4), the weapon type (+0x12C)
    if (SFXManager* sfx = SFXManager::instance())
        sfx->impact(hit, record_.position, record_.normal, i32(record_.material), impactWeaponType_);

    // Ours (co-op, docs/after-finishing/coop.md 12.14): a bullet of another machine's player's body shows its impact and does nothing
    // more here; its owner's machine applied the hit (a guest's hits go to the host, the host's are the host's own)
    const auto* shooter = owner ? dynamic_cast<const PlayableActor*>(owner->playableGet()) : nullptr;
    if (shooter && shooter->remoteBody()) return;

    target(offset, projectileBase->impulse());  // 0x1003C2E0 with the projectile's +0x21C
}

void Effect_BulletImpact::target(Gear::Vec3 offset, f32 impulse) {
    // 0x1003C2E0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    const Gear::Vec3 pos = record_.position;  // +0xB0
    MDF* mdf = nullptr;                       // the paf's target, the object's rank-0 modifier
    physics::Body* body = nullptr;

    auto bodyOf = [&](OBJ* targetObject) -> physics::Body* {
        // The record's body part's kind and part (0x10010600 of +0x8C): its MOTION component and
        // body (physics::Interface vt+0x2C, vt+0x28)
        MDF* motion = ai.OBJ_MDFGet(targetObject, kMotionClass, record_.part.kind());
        physics::Entity* physicsEntity = motion ? phys.entityGet(motion) : nullptr;
        return physicsEntity ? physicsEntity->bodyGet(u32(record_.part.part())) : nullptr;
    };

    if (Entity* hitEntity = record_.entity) {
        // The entity's object, its puppet's (vt+0x94(0)) when it has one, its owner's when it has one
        OBJ* targetObject = hitEntity->object;
        if (hitEntity->puppet())
            if (Puppet* puppet = hitEntity->puppet()->puppetOfKind(0)) targetObject = puppet->object;
        if (OBJ* ownerObject = ai.OBJ_OwnerGet(targetObject)) targetObject = ownerObject;
        mdf = ai.OBJ_MdfByRankGet(targetObject, 0);
        body = bodyOf(targetObject);
    } else {
        // No entity: a ray from 0.6 m before the point along the offset to 2 m past it (mask
        // 0x50801, the owner's puppet's object ignored), one hit: its object (or its owner), its
        // rank-0 modifier and its body
        const f32 inverseLength = 1.0f / std::sqrt(offset.y * offset.y + offset.x * offset.x + offset.z * offset.z);
        const Gear::Vec3 from{pos.x - inverseLength * offset.x * kRayStartBefore,
                              pos.y - inverseLength * offset.y * kRayStartBefore,
                              pos.z - inverseLength * offset.z * kRayStartBefore};
        const Gear::Vec3 delta{inverseLength * offset.x * kRayLengthPast, inverseLength * offset.y * kRayLengthPast,
                               inverseLength * offset.z * kRayLengthPast};
        physics::QueryParams* params = phys.queryParamsNew();
        physics::Ray* ray = phys.rayNew();

        ray->set(&from, &delta);
        params->queryMaskSet(kRayQueryMask, 0);
        if (owner_ && owner_->puppet())
            if (Puppet* puppet = owner_->puppet()->puppetOfKind(0)) params->ignoreObject(puppet->object);
        ray->commit();
        params->commit();
        physics::Result* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
        phys.queriesRun(0);
        if (result && result->countGet() != 0) {
            OBJ* targetObject = result->hitGet(0)->objectGet();
            if (OBJ* ownerObject = targetObject ? ai.OBJ_OwnerGet(targetObject) : nullptr) targetObject = ownerObject;
            if (targetObject) {
                mdf = ai.OBJ_MdfByRankGet(targetObject, 0);
                body = bodyOf(targetObject);
            }
        }

        if (result) phys.resultRelease(result);
        phys.queryParamsRelease(params);
        phys.rayRelease(ray);
    }

    u32 type = pafType_;                     // +0x68
    f32 damage = distanceFactor_ * damage_;  // +0x124 × +0x11C
    effectsApply(&type, &damage);            // 0x1003B9E0

    // A body that isn't static (its vt+0xC), unless the record's entity is a zombie (a
    // rabbids::BunnyActor, class 0xDDE20F06): an impulse along the offset normalised, × the
    // impulse, at the point (its vt+0x34, as a shot's, the point moved toward the centre of mass,
    // waking it); +0xE4 the impulse
    if (body && !body->staticIs() && !(record_.entity && dynamic_cast<const BunnyActor*>(record_.entity))) {
        const f32 inverseLength = 1.0f / std::sqrt((offset.y * offset.y + offset.x * offset.x) + offset.z * offset.z);
        const Gear::Vec3 impulseVector{(offset.x * inverseLength) * impulse, (offset.y * inverseLength) * impulse,
                                       (offset.z * inverseLength) * impulse};

        m_Effect_ShootImpulse = impulse;
        body->impulseApplyAt(&impulseVector, &pos, true, true, true);
    }

    // The paf (0x10010780): the record's body part, the offset as its direction (not normalised),
    // the impulse, the owner, the point, the weapon type (+0x60), +0x74
    // 0x1003C787 passes Effect_Base+0x6C, the shot's projectile reference. CharacterVFX uses
    // it to attach a crossbow arrow to the zombie's hit bone (0x10260BAF -> 0x10269250).
    pafMessageSend(mdf, type, offset, damage, impulse, owner_, pos, weaponType_, pafFlag2C, 0, record_.part,
                   projectile_);
}

}  // namespace Rabbids
