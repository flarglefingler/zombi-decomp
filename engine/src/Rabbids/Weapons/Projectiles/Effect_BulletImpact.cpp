#include "Rabbids/Weapons/Projectiles/Effect_BulletImpact.h"

#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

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
