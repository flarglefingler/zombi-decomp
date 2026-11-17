#include "Rabbids/Weapons/Projectiles/Effect_Base.h"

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
#include "Rabbids/Effects/sfx_manager.h"

// Effect_Base (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   effect_base.cpp                               (no class of its own)
//   effect_zone.cpp                               (no class of its own)
//   Effect_BulletImpact.cpp                       (no class of its own)

namespace Rabbids {

Effect_Base::Effect_Base(const reflx::View& values, const char* className) {
    // The fields 0x1003BED0 registers.
    (void)className;
    Tuning t(values, kClassName);
    m_EffectBase_SFX_Template = t.key("m_EffectBase_SFX_Template");
    m_Effect_OrientationPositionFromProjectile = t.b("m_Effect_OrientationPositionFromProjectile");
    m_EffectType_WithBase = t.i("m_EffectType_WithBase");
    for (size_t i = 0; i < values.arraySize("m_EffectsType"); ++i) {
        Tuning e(values.element("m_EffectsType", i), "rabbids::Effect_Type");
        m_EffectsType.push_back({u32(e.i("m_EffectType_Type")), e.key("m_EffectType_SFX"), e.f("m_EffectType_Damage")});
    }

    for (size_t i = 0, n = values.arraySize("m_ListStimulus_Effect"); i < n; i++) {
        Tuning s(values.element("m_ListStimulus_Effect", i), "rabbids::InterestPoint_Stimuli");
        Stimulus st;
        st.type = s.i("m_Stimili_Type");
        st.timer = s.f("m_Stimuli_Timer");
        st.radius = s.f("m_Stimuli_Radius");
        st.priority = s.i("m_Stimuli_Prio");
        st.pathfindRadius = s.f("m_Stimuli_PathfindRadius");
        m_ListStimulus_Effect.push_back(st);
    }
}

Effect_Base::~Effect_Base() {
    // 0x1003B810
    if (!autoDelete_) return;
    OBJ* o = g_AIFunctionTable->SCR_ObjRefResolve(projectile_);
    if (!o) return;
    if (Projectile_Ray* p = instanceOf<Projectile_Ray>(o)) p->end();  // class 0xC0A42534, vt+0x84
}

void Effect_Base::apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                        i32 weaponType, OBJ* projectile, i32 a9, bool a10) {
    applyBase(offset, record, autoDelete, owner, weaponType, projectile, a9, a10);
}

void Effect_Base::applyBase(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                            i32 weaponType, OBJ* projectile, i32 a9, bool a10) {
    // 0x1003BA50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    offset_ = offset;
    if (projectile) {
        const Projectile_Base* p = instanceOf<Projectile_Base>(projectile);  // 0x1003B4F0
        if (p && p->desactivateAtSpawnEffect()) {
            ai.OBJ_ControlApplySet(projectile, 0);
            ai.OBJ_ControlRenderSet(projectile, 0);
        }

        if (m_Effect_OrientationPositionFromProjectile) {
            Gear::Mat4 m;
            projectile->matrixGetM44(&m);  // vt+0x3C
            object->matrixSetM44(&m);      // vt+0x40
            const Gear::Vec3 p0 = object->posGet();
            object->posSet(&p0);           // (vt+0x18, vt+0x1C)
        }
    }

    owner_ = owner;
    autoDelete_ = autoDelete && a10;
    a80_ = a9;
    weaponType_ = weaponType;
    if (projectile) projectile_ = ai.OBJ_ObjRefGet(projectile);
    ai.OBJ_ControlApplySet(object, 1);
    ai.OBJ_ControlRenderSet(object, 1);

    // m_ListStimulus_Effect: each emitted at its position (0x10295490: not following, no emitter)
    if (InterestManager* im = InterestManager::instance())
        for (const Stimulus& s : m_ListStimulus_Effect)
            im->emit(object->posGet(), s.timer, s.radius, s.pathfindRadius, s.priority, false, nullptr, u32(s.type),
                     nullptr);
    record_ = record;  // 0x1003BDE0
    effectsMake();     // vt+0x54
}

void Effect_Base::effectsApply(u32* type, f32* damage) const {
    // 0x1003B9E0: the zero check happens once, before iterating the entries.
    if (*damage == 0.0f) return;
    if (m_EffectType_WithBase == 0) {
        for (const auto& effect : m_EffectsType) {
            *type |= effect.type;
            *damage += effect.damage;
        }
    } else if (m_EffectType_WithBase == 2)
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
    if (m_EffectType_WithBase == 0 && base)
        sfxCopy_ = copy(base);
    else if (m_EffectType_WithBase == 2) {
        for (const auto& effect : m_EffectsType) {
            OBJ* model = effect.sfx ? g_ai_EngineInterface->objectGet(effect.sfx) : nullptr;
            if (model && model != base) copy(model);
        }
    }
}

Effect_Zone::Effect_Zone(const reflx::View& values, const char* className)
    : Effect_Base(values.base("rabbids::Effect_Base"), className) {
    // The fields 0x1003DAF0 registers
    Tuning t(values, kClassName);
    m_Zone_DamageByDistance = curveGet(t.key("m_Zone_DamageByDistance"));
    m_Zone_DamageByDistancePC = curveGet(t.key("m_Zone_DamageByDistancePC"));
    m_Zone_DamageByDistanceTurret = curveGet(t.key("m_Zone_DamageByDistanceTurret"));

    // vt+0xC (0x1003D6E0 -> 0x1003D6F0): the machine. [I] Where the engine calls vt+0xC isn't
    // traced: here, at the instance's creation (as Projectile_Base's). The thunks reach the
    // states' vtable slots
    machine_.stateAdd(5, -1);
    machine_.stateAdd(6, 5, {}, {}, [this](f32 dt) { state6Update(dt); });
    machine_.stateAdd(7, 5, [this](f32) { state7Enter(); }, {}, [this](f32 dt) { state7Update(dt); });
    machine_.stateAdd(8, 5, [this](f32) { state8Enter(); }, {}, [this](f32 dt) { state8Update(dt); });
    machine_.stateAdd(9, 5, [this](f32) { state9Enter(); }, {}, [this](f32 dt) { state9Update(dt); });
    machine_.transitionAdd(5, 7, 6);  // 0x10013F90(6, 7)
    machine_.transitionAdd(5, 8, 7);  // (7, 8)
    machine_.transitionAdd(5, 9, 8);  // (8, 9)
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
    zone_ = ai.OBJ_MDFGet(object, 0x13, 0);
    if (zone_) zoneSize_ = ai.ZDE_SizeGet(zone_);
}

void Effect_Zone::destroy() {
    // 0x1003D670
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

Effect_BulletImpact::Effect_BulletImpact(const reflx::View& values)
    : Effect_Base(values.base("rabbids::Effect_Base"), kClassName) {
    Tuning t(values, kClassName);
    m_BulletImpact_LifeTimeMax = t.f("m_BulletImpact_LifeTimeMax");
    m_Effect_ShootImpulse = t.f("m_Effect_ShootImpulse");
}

void Effect_BulletImpact::update(f32 dt) {
    // 0x10251910 -> vt+0x4C (0x1003C290): destroyed once its life time is past
    // m_BulletImpact_LifeTimeMax (strictly); then the life time + dt
    if (m_BulletImpact_LifeTimeMax <= life_ && life_ != m_BulletImpact_LifeTimeMax)
        g_AIFunctionTable->OBJ_DestroyRequest(object);
    life_ = dt + life_;
}

void Effect_BulletImpact::apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner,
                                i32 weaponType, OBJ* projectile, i32 a9, bool a10) {
    // 0x1003C820
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Projectile_Base* b = projectile ? instanceOf<Projectile_Base>(projectile) : nullptr;  // 0x1003B4F0
    if (!b) return;  // ([I] the DLL reads the projectile's instance without a test)
    owner_ = owner;  // +0x78
    applyBase(offset, record, autoDelete, owner, weaponType, projectile, a9, a10);  // 0x1003BA50

    // The damage less the penetration's reduction per object met before (the record's order, an
    // unsigned count): damage − reduction × damage × n, for both copies
    const f32 n = f32(u32(record.order));
    damage_ = b->damage() - b->damageAfterFirst() * b->damage() * n;      // +0x11C
    damage2_ = b->damage2() - b->damageAfterFirst() * b->damage2() * n;   // +0x120

    // (+0x128 = the projectile's +0x1F8: no reader here, not kept)
    weaponType2_ = b->weaponType();                                       // +0x12C (its +0x1F4)
    factor_ = b->damageFactor(record.distance);                           // +0x124 (0x100447F0)
    pafType_ = (weaponType == 1 || weaponType != 2) ? 0x101 : 0x104;      // +0x68
    life_ = 0.0f;                                                         // +0xE8

    // The object hit: with an entity, its record's reference (+0x4C) resolved (none: nothing more
    // happens, no impact and no paf), then the entity's object unless dying, its owner's when it
    // has one (OBJ_OwnerGet); without one, none
    OBJ* hit = nullptr;
    if (Entity* e = record_.entity) {
        if (!ai.SCR_ObjRefResolve(record_.objectRef)) return;
        hit = e->object;
        if (!hit || ai.OBJ_IsDying(hit) != 0) {
            hit = nullptr;
        } else if (OBJ* o = ai.OBJ_OwnerGet(hit)) {
            hit = o;
        }
    }

    // The impact's visual and sound: the SFX manager (0x1028E1F0) with the object, the point (+0xB0),
    // the record's normal (+0x3C) and material (+4), the weapon type (+0x12C)
    if (SFXManager* sfx = SFXManager::instance())
        sfx->impact(hit, record_.position, record_.normal, i32(record_.material), weaponType2_);
    target(offset, b->impulse());  // 0x1003C2E0 with the projectile's +0x21C
}

void Effect_BulletImpact::target(Gear::Vec3 offset, f32 impulse) {
    // 0x1003C2E0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    const Gear::Vec3 pos = record_.position;  // +0xB0
    MDF* mdf = nullptr;                    // the paf's target, the object's rank-0 modifier
    physics::Body* body = nullptr;

    auto bodyOf = [&](OBJ* o) -> physics::Body* {
        // The record's body part's kind and part (0x10010600 of +0x8C): its MOTION component and
        // body (physics::Interface vt+0x2C, vt+0x28)
        MDF* motion = ai.OBJ_MDFGet(o, 0x44, record_.part.kind());
        physics::Entity* e = motion ? phys.entityGet(motion) : nullptr;
        return e ? e->bodyGet(u32(record_.part.part())) : nullptr;
    };
    if (Entity* e = record_.entity) {
        // The entity's object, its puppet's (vt+0x94(0)) when it has one, its owner's when it has one
        OBJ* o = e->object;
        if (e->puppet())
            if (Puppet* p = e->puppet()->puppetOfKind(0)) o = p->object;
        if (OBJ* w = ai.OBJ_OwnerGet(o)) o = w;
        mdf = ai.OBJ_MdfByRankGet(o, 0);
        body = bodyOf(o);
    } else {
        // No entity: a ray from 0.6 m before the point along the offset to 2 m past it (mask
        // 0x50801, the owner's puppet's object ignored), one hit: its object (or its owner), its
        // rank-0 modifier and its body
        const f32 inv = 1.0f / std::sqrt(offset.y * offset.y + offset.x * offset.x + offset.z * offset.z);
        const Gear::Vec3 from{pos.x - inv * offset.x * 0.6f, pos.y - inv * offset.y * 0.6f,
                              pos.z - inv * offset.z * 0.6f};
        const Gear::Vec3 delta{inv * offset.x * 2.0f, inv * offset.y * 2.0f, inv * offset.z * 2.0f};
        physics::QueryParams* params = phys.queryParamsNew();
        physics::Ray* ray = phys.rayNew();

        ray->set(&from, &delta);
        params->queryMaskSet(0x50801, 0);
        if (owner_ && owner_->puppet())
            if (Puppet* p = owner_->puppet()->puppetOfKind(0)) params->ignoreObject(p->object);
        ray->commit();
        params->commit();
        physics::Result* r = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
        phys.queriesRun(0);
        if (r && r->countGet() != 0) {
            OBJ* o = r->hitGet(0)->objectGet();
            if (OBJ* w = o ? ai.OBJ_OwnerGet(o) : nullptr) o = w;
            if (o) {
                mdf = ai.OBJ_MdfByRankGet(o, 0);
                body = bodyOf(o);
            }
        }

        if (r) phys.resultRelease(r);
        phys.queryParamsRelease(params);
        phys.rayRelease(ray);
    }

    u32 type = pafType_;                 // +0x68
    f32 damage = factor_ * damage_;      // +0x124 × +0x11C
    effectsApply(&type, &damage);        // 0x1003B9E0

    // A body that isn't static (its vt+0xC), unless the record's entity is a zombie (a
    // rabbids::BunnyActor, class 0xDDE20F06): an impulse along the offset normalised, × the
    // impulse, at the point (its vt+0x34, as a shot's, the point moved toward the centre of mass,
    // waking it); +0xE4 the impulse
    if (body && !body->staticIs() && !(record_.entity && dynamic_cast<const BunnyActor*>(record_.entity))) {
        const f32 k = 1.0f / std::sqrt((offset.y * offset.y + offset.x * offset.x) + offset.z * offset.z);
        const Gear::Vec3 j{(offset.x * k) * impulse, (offset.y * k) * impulse, (offset.z * k) * impulse};
        m_Effect_ShootImpulse = impulse;
        body->impulseApplyAt(&j, &pos, true, true, true);
    }

    // The paf (0x10010780): the record's body part, the offset as its direction (not normalised),
    // the impulse, the owner, the point, the weapon type (+0x60), +0x74
    // 0x1003C787 passes Effect_Base+0x6C, the shot's projectile reference. CharacterVFX uses
    // it to attach a crossbow arrow to the zombie's hit bone (0x10260BAF -> 0x10269250).
    pafMessageSend(mdf, type, offset, damage, impulse, owner_, pos, weaponType_, pafFlag2C, 0, record_.part,
                   projectile_);
}

}  // namespace Rabbids
