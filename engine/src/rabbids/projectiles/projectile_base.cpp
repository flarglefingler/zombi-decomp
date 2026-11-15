#include "rabbids/projectiles/projectile_base.h"

#include <cmath>
#include <string_view>
#include <utility>

#include "rabbids/class_registration.h"
#include "rabbids/curves.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/projectiles/effect_base.h"
#include "rabbids/projectiles/effect_explosion.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {

// The machine's states and events (0x10044AD0)
enum : i32 { kRoot = 5, kLaunch = 6, kFlight = 7, kImpact = 8 };

std::vector<Projectile_Base::zd_Event>& events() {
    static std::vector<Projectile_Base::zd_Event> e;
    return e;
}

}  // namespace

Projectile_Base::Projectile_Base(const reflx::View& values, const char* className) {
    // The fields 0x10045C80 registers; only the hand-thrown class consumes the impact list.
    (void)className;
    Tuning t(values, kClassName);
    speedByLifeTime_ = curveGet(t.key("m_ProjectileSpeed_ByLifeTime"));
    visual_ = t.key("m_ProjectileVisual");
    desactivateAtSpawnEffect_ = t.b("m_AutomaticDesactivateAtSpawnEffect");
    autoDeleteByEffect_ = t.b("m_AutoDeleteByEffect");
    for (size_t i = 0; i < values.arraySize("m_ListStimulus_Impact"); i++) {
        Tuning s(values.element("m_ListStimulus_Impact", i), "rabbids::InterestPoint_Stimuli");
        impactStimuli_.push_back({s.i("m_Stimili_Type"), s.f("m_Stimuli_Timer"), s.f("m_Stimuli_Radius"),
                                  s.i("m_Stimuli_Prio"), s.f("m_Stimuli_PathfindRadius")});
    }

    // vt+0x54 (0x10044AD0): the machine. [I] Where the engine builds it isn't traced: here, at the
    // instance's creation (as the weapons'). The thunks 0x1003D5A3, 0x100C6A20 / 0x100447C3,
    // 0x1003D59E / 0x100C6A1B reach vt+0x74, vt+0x6C / +0x70, vt+0x64 / +0x68 (nothing)
    machine_.stateAdd(kRoot, -1);
    machine_.stateAdd(kLaunch, kRoot, [this](f32) { launchEnter(); });
    machine_.stateAdd(kFlight, kRoot, [this](f32) { flightEnter(); }, {}, [this](f32 dt) { flightUpdate(dt); });
    machine_.stateAdd(kImpact, kRoot, [this](f32) { impactEnter(); });
    machine_.transitionAdd(kRoot, kFlight, kLaunch);  // 0x10013F90(6, 7): event 6 → 7
    machine_.transitionAdd(kRoot, kImpact, kFlight);  // event 7 → 8
}

void Projectile_Base::zd_Start() {
    // 0x10045BC0 -> 0x100143D0
    machine_.start();
}

void Projectile_Base::zd_Update(f32 dt) {
    // 0x10251910: vt+0x48 (0x1019F8A0: nothing), vt+0x4C (0x100447D0: the machine's tick,
    // 0x10014800), vt+0x50 (nothing)
    machine_.tick(dt);
}

void Projectile_Base::launch(Weapon_Entity& weapon, const zd_WeaponPafRecord& record) {
    // 0x10045260
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const AttackType& attack = weapon.shotAttack();  // WE+0x570
    weaponType_ = weapon.weaponType();               // +0x1F4, +0x14C
    owner_ = weapon.owner();                         // +0x190
    damageCurve_ = attack.damageCoefByDistance;      // +0x19C
    projectileType_ = weapon.projectileType();       // +0x194
    distanceMax_ = damageCurve_ ? ai.MTH_FloatCurveMaxXGet(damageCurve_) : 1.0f;  // +0x148

    // +0x210 = the attack's +0x40 (the press's critical, WE+0x1F0, for the primary attack) + its
    // m_Damage_Normal; +0x214 its m_Damage_PenetrationPercentReductionAfterFirst; +0x218 = +0x210;
    // +0x21C its m_PhysicsImpulse
    damage_ = weapon.criticalBonus() + attack.damageNormal;
    reduction_ = attack.penetrationReduction;
    damage2_ = damage_;
    impulse_ = attack.physicsImpulse;
    ignored_ = weapon.holderObject();  // (WE+0x4D0's reference, kept)
    launchDir_ = weapon.bulletDir();   // +0x114 = WE+0x5BC
    velocity_ = weapon.projectileVelocity();  // +0x138: WE vt+0x124, disposable 0x1006B3F0
    dir_ = launchDir_;                 // +0x120

    // The impact effect: its own, else the weapon's m_Effect_Obj (+0x104)
    if (!effect_) effect_ = weapon.effectTemplate();
    start_ = object->zd_PosGet();      // +0x12C

    // (the weapon's list at +0x5B0, copied with its first entry into +0x1FC: empty, only the
    // weapon's constructor and copy write it)
    weapon.object->zd_MatrixGetM44(&weaponMatrix_);  // +0x150: the entity object's vt+0x3C
    life_ = 0.0f;                      // +0x110
    if (speedByLifeTime_) {
        lifeMax_ = ai.MTH_FloatCurveMaxXGet(speedByLifeTime_);    // +0x10C
        speed_ = ai.MTH_FloatCurve(speedByLifeTime_, life_);       // +0x108
    }

    dir_ = launchDir_;
    record_ = record;                  // +0x1A4 (0x1003BDE0)
    zd_Event e{false, object, start_, dir_, speed_, life_, record.order};
    e.velocity = velocity_;
    zd_EventRecord(e);
}

void Projectile_Base::launchBy(core::Vec3 dir, const core::Mat4& matrix, f32 range, const zd_ProjectileAttack& attack,
                               zd_OBJ* effect, core::Vec3 velocity, Entity* actor) {
    // 0x10045570
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!actor) {
        weaponType_ = -1;  // +0x1F4, +0x14C
        ignored_ = nullptr;
    } else {
        weaponType_ = 10;

        // +0x220: the reference of its puppet's object (vt+0x94(0) on +0xBC)
        ignored_ = actor->puppet() ? actor->puppet()->object : nullptr;
    }

    owner_ = actor;                      // +0x190
    projectileType_ = 0;                 // +0x194
    damageCurve_ = attack.damageCurve;   // +0x19C
    attackF20_ = attack.f20;             // +0x1A0
    distanceMax_ = range;                // +0x148
    reduction_ = attack.reduction;       // +0x214
    impulse_ = attack.impulse;           // +0x21C
    launchDir_ = dir;                    // +0x114
    damage_ = attack.damage + attack.damageBonus;  // +0x210
    damage2_ = attack.damage + attack.damageBonus;  // +0x218
    velocity_ = velocity;                // +0x138
    {
        const f32 x = launchDir_.x, y = launchDir_.y, z = launchDir_.z;
        const f32 inv = 1.0f / std::sqrt(x * x + y * y + z * z);
        launchDir_ = {inv * x, inv * y, inv * z};
    }

    dir_ = launchDir_;                   // +0x120
    if (!effect_) effect_ = effect;      // +0x104
    start_ = {matrix.m[12], matrix.m[13], matrix.m[14]};  // +0x12C
    weaponMatrix_ = matrix;              // +0x150
    life_ = 0.0f;                        // +0x110
    if (speedByLifeTime_) {
        lifeMax_ = ai.MTH_FloatCurveMaxXGet(speedByLifeTime_);  // +0x10C
        speed_ = ai.MTH_FloatCurve(speedByLifeTime_, life_);     // +0x108
    }

    dir_ = launchDir_;

    // The ray of the range along the direction from the start (ray vt+0xC: [I] set here as vt+8's
    // delta, the direction × the range), its puppet left out, world 0, one hit
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* q = phys.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* r = phys.zd_RayNew();                  // vt+0xBC
    const core::Vec3 delta{launchDir_.x * distanceMax_, launchDir_.y * distanceMax_, launchDir_.z * distanceMax_};

    r->zd_Set(&start_, &delta);
    if (ignored_) q->zd_IgnoreObject(ignored_);
    r->zd_Commit();
    q->zd_Commit();
    physics::zd_Result* res = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), r, 1, q);  // vt+0x84
    phys.zd_QueriesRun(0);                                                            // vt+0xFC
    if (res && res->zd_CountGet() != 0) {
        const physics::zd_CastHit* h = res->zd_HitGet(0);

        // 0x10045570: every hit supplies the world point, normal and surface, including
        // a wall without an Entity. Entity hits also keep the body part and object reference;
        // Effect_BulletImpact::apply (0x1003C820) refuses an expired/missing reference.
        record_.position = h->position;
        record_.normal = h->normal;
        record_.material = h->zd_MaterialGet();
        zd_OBJ* hitObject = h->zd_ObjectGet();
        if (Entity* entity = zd_HitEntity(hitObject)) {
            const u8 kind = h->zd_BodyKindGet();
            const u8 part = h->zd_ShapePartGet();
            core::Vec3 bodyPosition = h->position;

            if (zd_MDF* motion = ai.OBJ_MDFGet(hitObject, 0x44, kind))
                if (physics::zd_Entity* bodies = phys.zd_EntityGet(motion))
                    if (physics::zd_Body* body = bodies->zd_BodyGet(part)) body->zd_PositionGet(&bodyPosition);
            record_.part.flags = zd_PafBodyPart::flagsOf(kind, part, true);
            record_.part.position = {};
            record_.part.normal = h->position - bodyPosition;
            record_.part.material = record_.material;
            record_.part.count = 1;
            record_.entity = entity;

            // 0x10006150 -> 0x100451F0: keep the entity object's reference, not the hit puppet's.
            record_.objectRef = ai.OBJ_ObjRefGet(entity->object);
        }
    }

    if (res) phys.zd_ResultRelease(res);  // vt+0xB8
    phys.zd_QueryParamsRelease(q);        // vt+0xF8
    phys.zd_RayRelease(r);                // vt+0xC0
    zd_EventRecord({false, object, start_, dir_, speed_, life_, record_.order});
}

void Projectile_Base::impactEnter() {
    // 0x10044910
    impactEffectSpawn();
    if (soundKit_) soundListStop(flightLoop_);  // +0xDC, 0x1003A440
    if (visualObject_) g_AIFunctionTable->OBJ_DestroyRequest(visualObject_);
    g_AIFunctionTable->OBJ_DestroyRequest(object);
}

bool Projectile_Base::inWater() const {
    // 0x10044CC0: the shipped flare and molotov have MOTION bodies. The original
    // returns whether body 0 has a floating zone; no ray is used for those bodies.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    if (zd_MDF* motion = ai.OBJ_MDFGet(object, 0x44, 0))
        if (physics::zd_Entity* entity = phys.zd_EntityGet(motion)) {
            if (!entity->zd_BodyCountGet()) return false;
            physics::zd_Body* body = entity->zd_BodyGet(0);
            return body && body->zd_FloatingZoneGet() != nullptr;
        }
    physics::zd_QueryParams* q = phys.zd_QueryParamsNew();
    physics::zd_Ray* ray = phys.zd_RayNew();
    core::Vec3 from = object->zd_PosGet();

    from.z += 2.0f;
    const core::Vec3 delta{0, 0, -4.0f};
    ray->zd_Set(&from, &delta);
    q->zd_IgnoreObject(object);
    q->zd_QueryMaskSet(0x40000, 0);
    ray->zd_Commit();
    q->zd_Commit();
    physics::zd_Result* result = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), ray, 1, q);
    phys.zd_QueriesRun(0);
    const u32 surface = result && result->zd_CountGet() ? result->zd_HitGet(0)->zd_MaterialGet() : 0;
    const bool water = surface == 0x14 || surface == 0x12 || surface == 0x13;
    if (result) phys.zd_ResultRelease(result);
    phys.zd_QueryParamsRelease(q);
    phys.zd_RayRelease(ray);

    return water;
}

void Projectile_Base::impactEffectSpawn() {
    // 0x10044F30
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!effect_) return;
    zd_EventRecord({true, object, object->zd_PosGet(), dir_, speed_, life_, record_.order});

    // The effect model's first AI instance that is an Effect_Base (0x10043F50), and the class test
    // on it (0xAFDED677). [I] A model has no instance here (docs/deviations.md T11): its AI
    // modifiers' classes are read instead, Effect_Base's mirrored classes
    const char* cls = nullptr;
    for (i64 i = 0; zd_MDF* m = ai.OBJ_MDFGet(effect_, 0x45, i); i++) {
        const char* c = g_ai_EngineInterface->zd_ModelClassNameGet(m);
        if (!c) continue;
        const std::string_view n(c);
        if (n == Effect_Base::kClassName || n == Effect_Zone::kClassName || n == Effect_Explosion::kClassName ||
            n == "rabbids::Effect_BulletImpact") {
            cls = c;
            break;
        }
    }

    if (cls) {
        const bool ok = (weaponType_ != 0x52 && weaponType_ != 0x55) || !inWater();  // 0x10044CC0
        const bool explosion = std::string_view(cls) == Effect_Explosion::kClassName;  // class 0xAFDED677
        if ((lifeMax_ == 0.0f || (life_ <= lifeMax_ && lifeMax_ != life_)) && explosion && ok) {
            const core::Vec3 p = object->zd_PosGet();
            zd_OBJ* copy = ai.OBJ_DuplicatePosSet(effect_, &p);
            const core::Vec3 banking = object->zd_BankingGet();  // vt+0x34
            const core::Vec3 sight = object->zd_SightGet();      // vt+0x2C

            copy->zd_SightBankingSet(&sight, &banking);          // vt+0x30
            Effect_Base* e = instanceOf<Effect_Base>(copy);      // 0x1006E130(copy, 0)
            if (!e) return;
            core::Vec3 offset = dir_;  // +0x120
            if (owner_) {
                const core::Vec3 o = owner_->object->zd_PosGet();
                offset = {o.x - record_.position.x, o.y - record_.position.y, o.z - record_.position.z};
            }

            e->apply(offset, record_, autoDeleteByEffect_, owner_, weaponType_, object, 0, true);  // vt+0x58
            e->start();  // vt+0x7C
        }

        return;
    }

    core::Mat4 m;
    object->zd_MatrixGetM44(&m);  // vt+0x3C
    const core::Vec3 p{m.m[12], m.m[13], m.m[14]};
    zd_OBJ* copy = ai.OBJ_DuplicatePosSet(effect_, &p);
    copy->zd_MatrixSetM44(&m);  // vt+0x40
    ai.OBJ_ControlApplySet(copy, 1);
    ai.OBJ_ControlRenderSet(copy, 1);
}

f32 Projectile_Base::damageFactor(f32 distance) const {
    // 0x100447F0
    if (distance == -1.0f) distance = travelled2_;
    if (damageCurve_) return g_AIFunctionTable->MTH_FloatCurve(damageCurve_, distance);
    return 1.0f;
}

void Projectile_Base::flightEnter() {
    // 0x10044970: m_ProjectileVisual duplicated at the projectile (OBJ_DuplicatePosSet, its
    // reference kept), applied and rendered; the sound kit (class 0x16, +0x94) and its helper's
    // play of its item 1, tracked until impact.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (zd_OBJ* tpl = visual_ ? g_ai_EngineInterface->zd_ObjectGet(visual_) : nullptr) {
        const core::Vec3 p = object->zd_PosGet();
        visualObject_ = ai.OBJ_DuplicatePosSet(tpl, &p);
        ai.OBJ_ControlApplySet(visualObject_, 1);
        ai.OBJ_ControlRenderSet(visualObject_, 1);
    }

    soundKit_ = ai.OBJ_MDFGet(object, 0x16, 0);
    if (soundKit_) {
        flightSounds_.init(object);
        flightSounds_.play(flightLoop_, 1, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    }
}

void Projectile_Base::flightUpdate(f32 dt) {
    // 0x10044860: the life time and the speed at it; past the speed curve's last x, event 7 queued
    // (0x100144C0); the visual (+0x68's copy) at the projectile (its vt+0x1C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    life_ = dt + life_;
    speed_ = ai.MTH_FloatCurve(speedByLifeTime_, life_);
    if (0.0f < lifeMax_ && lifeMax_ < life_) machine_.post(kFlight);
    if (visualObject_) {
        const core::Vec3 p = object->zd_PosGet();
        visualObject_->zd_PosSet(&p);
    }
}

void Projectile_Base::end() {
    // vt+0x84 (0x10044840). [I] Not mirrored: the projectiles mirrored override it
}

void Projectile_Base::zd_EventRecord(const zd_Event& e) { events().push_back(e); }

std::vector<Projectile_Base::zd_Event> Projectile_Base::zd_EventsTake() {
    std::vector<zd_Event> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
