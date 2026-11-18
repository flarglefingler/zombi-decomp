#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"

#include <cmath>
#include <string_view>
#include <utility>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

namespace {

// The machine's states and events (0x10044AD0)
enum : i32 { kRoot = 5, kLaunch = 6, kFlight = 7, kImpact = 8 };

// The modifier classes OBJ_MDFGet asks for
constexpr i32 kMotionClass = 0x44;    // the MOTION component (the hit's body, the projectile's own bodies)
constexpr i32 kAiClass = 0x45;        // the AI modifiers (the effect model's classes, 0x10044F30)
constexpr i32 kSoundKitClass = 0x16;  // the sound kit (0x10044970)

// The weapon types the water test is asked for (0x10044F30: the molotov and the flare put out in water)
constexpr i32 kWeaponTypeMolotov = 0x52;  // the item type 82 (docs/gameplay/firearms.md)
constexpr i32 kWeaponTypeFlare = 0x55;    // the item type 85

// The water test's ray (0x10044CC0): the floating zones' query mask, the surfaces that count as water
constexpr u32 kWaterQueryMask = 0x40000;   // only the floating zones' boxes answer it (docs/gameplay/water.md)
constexpr u32 kSurfaceWaterMedium = 0x12;  // GMat_Sound 18
constexpr u32 kSurfaceWaterPuddle = 0x13;  // GMat_Sound 19
constexpr u32 kSurfaceMud = 0x14;          // GMat_Sound 20

// The sound helper's play flags: every bit (the DLL's -1 widened), and the flight loop's item
constexpr i64 kSoundFlagsAll = i64(0xFFFFFFFFu);
constexpr i32 kFlightLoopItem = 1;

// The tools' log of launches and impacts (eventsTake)
std::vector<Projectile_Base::Event>& eventLog() {
    static std::vector<Projectile_Base::Event> log;
    return log;
}

}  // namespace

Projectile_Base::Projectile_Base(const reflx::View& values, const char* className) {
    // The fields 0x10045C80 registers; only the hand-thrown class consumes the impact list.
    (void)className;
    Tuning tuning(values, kClassName);
    m_ProjectileSpeed_ByLifeTime = curveGet(tuning.readKey("m_ProjectileSpeed_ByLifeTime"));
    m_ProjectileVisual = tuning.readKey("m_ProjectileVisual");
    m_AutomaticDesactivateAtSpawnEffect = tuning.readBool("m_AutomaticDesactivateAtSpawnEffect");
    m_AutoDeleteByEffect = tuning.readBool("m_AutoDeleteByEffect");
    for (size_t i = 0; i < values.arraySize("m_ListStimulus_Impact"); i++) {
        Tuning stimulusTuning(values.element("m_ListStimulus_Impact", i), "rabbids::InterestPoint_Stimuli");
        impactStimuli_.push_back({stimulusTuning.readInt("m_Stimili_Type"), stimulusTuning.readFloat("m_Stimuli_Timer"),
                                  stimulusTuning.readFloat("m_Stimuli_Radius"),
                                  stimulusTuning.readInt("m_Stimuli_Prio"),
                                  stimulusTuning.readFloat("m_Stimuli_PathfindRadius")});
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

void Projectile_Base::start() {
    // 0x10045BC0 -> 0x100143D0
    machine_.start();
}

void Projectile_Base::update(f32 dt) {
    // 0x10251910: vt+0x48 (0x1019F8A0: nothing), vt+0x4C (0x100447D0: the machine's tick,
    // 0x10014800), vt+0x50 (nothing)
    machine_.tick(dt);
}

void Projectile_Base::launch(Weapon_Entity& weapon, const WeaponPafRecord& record) {
    // 0x10045260
#pragma clang fp contract(off)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    const AttackType& attack = weapon.shotAttack();  // WE+0x570
    weaponType_ = weapon.weaponType();               // +0x1F4, +0x14C
    owner_ = weapon.owner();                         // +0x190
    damageCurve_ = attack.damageCoefByDistance;      // +0x19C
    projectileType_ = weapon.projectileType();       // +0x194
    distanceMax_ = damageCurve_ ? functions.MTH_FloatCurveMaxXGet(damageCurve_) : 1.0f;  // +0x148

    // +0x210 = the attack's +0x40 (the press's critical, WE+0x1F0, for the primary attack) + its
    // m_Damage_Normal; +0x214 its m_Damage_PenetrationPercentReductionAfterFirst; +0x218 = +0x210;
    // +0x21C its m_PhysicsImpulse
    damage_ = weapon.criticalBonus() + attack.damageNormal;
    reduction_ = attack.penetrationReduction;
    damage2_ = damage_;
    impulse_ = attack.physicsImpulse;
    ignored_ = weapon.holderObject();         // (WE+0x4D0's reference, kept)
    launchDir_ = weapon.bulletDir();          // +0x114 = WE+0x5BC
    velocity_ = weapon.projectileVelocity();  // +0x138: WE vt+0x124, disposable 0x1006B3F0
    dir_ = launchDir_;                        // +0x120

    // The impact effect: its own, else the weapon's m_Effect_Obj (+0x104)
    if (!effect_) effect_ = weapon.effectTemplate();
    start_ = object->posGet();  // +0x12C

    // (the weapon's list at +0x5B0, copied with its first entry into +0x1FC: empty, only the
    // weapon's constructor and copy write it)
    weapon.object->matrixGetM44(&weaponMatrix_);  // +0x150: the entity object's vt+0x3C
    life_ = 0.0f;                                 // +0x110
    if (m_ProjectileSpeed_ByLifeTime) {
        lifeMax_ = functions.MTH_FloatCurveMaxXGet(m_ProjectileSpeed_ByLifeTime);  // +0x10C
        speed_ = functions.MTH_FloatCurve(m_ProjectileSpeed_ByLifeTime, life_);    // +0x108
    }

    dir_ = launchDir_;
    record_ = record;  // +0x1A4 (0x1003BDE0)
    Event launchEvent{false, object, start_, dir_, speed_, life_, record.order};
    launchEvent.velocity = velocity_;
    eventRecord(launchEvent);
}

void Projectile_Base::launchBy(Gear::Vec3 dir, const Gear::Mat4& matrix, f32 range, const ProjectileAttack& attack,
                               OBJ* effect, Gear::Vec3 velocity, Entity* actor) {
    // 0x10045570
#pragma clang fp contract(off)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (!actor) {
        weaponType_ = -1;  // +0x1F4, +0x14C
        ignored_ = nullptr;
    } else {
        weaponType_ = 10;

        // +0x220: the reference of its puppet's object (vt+0x94(0) on +0xBC)
        ignored_ = actor->puppet() ? actor->puppet()->object : nullptr;
    }

    owner_ = actor;                                 // +0x190
    projectileType_ = 0;                            // +0x194
    damageCurve_ = attack.damageCurve;              // +0x19C
    attackF20_ = attack.f20;                        // +0x1A0
    distanceMax_ = range;                           // +0x148
    reduction_ = attack.reduction;                  // +0x214
    impulse_ = attack.impulse;                      // +0x21C
    launchDir_ = dir;                               // +0x114
    damage_ = attack.damage + attack.damageBonus;   // +0x210
    damage2_ = attack.damage + attack.damageBonus;  // +0x218
    velocity_ = velocity;                           // +0x138
    {
        const f32 x = launchDir_.x;
        const f32 y = launchDir_.y;
        const f32 z = launchDir_.z;
        const f32 inverseLength = 1.0f / std::sqrt(x * x + y * y + z * z);

        launchDir_ = {inverseLength * x, inverseLength * y, inverseLength * z};
    }

    dir_ = launchDir_;                                    // +0x120
    if (!effect_) effect_ = effect;                       // +0x104
    start_ = {matrix.m[12], matrix.m[13], matrix.m[14]};  // +0x12C
    weaponMatrix_ = matrix;                               // +0x150
    life_ = 0.0f;                                         // +0x110
    if (m_ProjectileSpeed_ByLifeTime) {
        lifeMax_ = functions.MTH_FloatCurveMaxXGet(m_ProjectileSpeed_ByLifeTime);  // +0x10C
        speed_ = functions.MTH_FloatCurve(m_ProjectileSpeed_ByLifeTime, life_);    // +0x108
    }

    dir_ = launchDir_;

    // The ray of the range along the direction from the start (ray vt+0xC: [I] set here as vt+8's
    // delta, the direction × the range), its puppet left out, world 0, one hit
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* query = physicsInterface.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physicsInterface.rayNew();                    // vt+0xBC
    const Gear::Vec3 delta{launchDir_.x * distanceMax_, launchDir_.y * distanceMax_, launchDir_.z * distanceMax_};

    ray->set(&start_, &delta);
    if (ignored_) query->ignoreObject(ignored_);
    ray->commit();
    query->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, physicsInterface.worldGet(0), ray, 1, query);  // vt+0x84
    physicsInterface.queriesRun(0);  // vt+0xFC
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);

        // 0x10045570: every hit supplies the world point, normal and surface, including
        // a wall without an Entity. Entity hits also keep the body part and object reference;
        // Effect_BulletImpact::apply (0x1003C820) refuses an expired/missing reference.
        record_.position = hit->position;
        record_.normal = hit->normal;
        record_.material = hit->materialGet();
        OBJ* hitObject = hit->objectGet();
        if (Entity* entity = hitEntity(hitObject)) {
            const u8 kind = hit->bodyKindGet();
            const u8 part = hit->shapePartGet();
            Gear::Vec3 bodyPosition = hit->position;

            if (MDF* motion = functions.OBJ_MDFGet(hitObject, kMotionClass, kind)) {
                if (physics::Entity* bodies = physicsInterface.entityGet(motion)) {
                    if (physics::Body* body = bodies->bodyGet(part)) body->positionGet(&bodyPosition);
                }
            }

            record_.part.flags = DamageInfoBodyPart::flagsOf(kind, part, true);
            record_.part.position = {};
            record_.part.normal = hit->position - bodyPosition;
            record_.part.material = record_.material;
            record_.part.count = 1;
            record_.entity = entity;

            // 0x10006150 -> 0x100451F0: keep the entity object's reference, not the hit puppet's.
            record_.objectRef = functions.OBJ_ObjRefGet(entity->object);
        }
    }

    if (result) physicsInterface.resultRelease(result);  // vt+0xB8
    physicsInterface.queryParamsRelease(query);  // vt+0xF8
    physicsInterface.rayRelease(ray);  // vt+0xC0
    eventRecord({false, object, start_, dir_, speed_, life_, record_.order});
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
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    physics::Interface& physicsInterface = *g_physics_Interface;
    if (MDF* motion = functions.OBJ_MDFGet(object, kMotionClass, 0)) {
        if (physics::Entity* entity = physicsInterface.entityGet(motion)) {
            if (!entity->bodyCountGet()) return false;
            physics::Body* body = entity->bodyGet(0);
            return body && body->floatingZoneGet() != nullptr;
        }
    }

    physics::QueryParams* query = physicsInterface.queryParamsNew();
    physics::Ray* ray = physicsInterface.rayNew();
    Gear::Vec3 from = object->posGet();

    from.z += 2.0f;
    const Gear::Vec3 delta{0, 0, -4.0f};
    ray->set(&from, &delta);
    query->ignoreObject(object);
    query->queryMaskSet(kWaterQueryMask, 0);
    ray->commit();
    query->commit();
    physics::Result* result = physicsInterface.castRayWorld(0, physicsInterface.worldGet(0), ray, 1, query);
    physicsInterface.queriesRun(0);
    const u32 surface = result && result->countGet() ? result->hitGet(0)->materialGet() : 0;
    const bool water = surface == kSurfaceMud || surface == kSurfaceWaterMedium || surface == kSurfaceWaterPuddle;
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(query);
    physicsInterface.rayRelease(ray);

    return water;
}

void Projectile_Base::impactEffectSpawn() {
    // 0x10044F30
#pragma clang fp contract(off)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (!effect_) return;
    eventRecord({true, object, object->posGet(), dir_, speed_, life_, record_.order});

    // The effect model's first AI instance that is an Effect_Base (0x10043F50), and the class test
    // on it (0xAFDED677). [I] A model has no instance here (docs/deviations.md T11): its AI
    // modifiers' classes are read instead, Effect_Base's mirrored classes
    const char* effectClass = nullptr;
    for (i64 i = 0; MDF* modifier = functions.OBJ_MDFGet(effect_, kAiClass, i); i++) {
        const char* modifierClass = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (!modifierClass) continue;
        const std::string_view modifierClassName(modifierClass);
        if (modifierClassName == Effect_Base::kClassName || modifierClassName == Effect_Zone::kClassName ||
            modifierClassName == Effect_Explosion::kClassName || modifierClassName == "rabbids::Effect_BulletImpact") {
            effectClass = modifierClass;
            break;
        }
    }

    if (effectClass) {
        const bool notWaterBound =
            (weaponType_ != kWeaponTypeMolotov && weaponType_ != kWeaponTypeFlare) || !inWater();  // 0x10044CC0
        const bool explosion = std::string_view(effectClass) == Effect_Explosion::kClassName;  // class 0xAFDED677

        if ((lifeMax_ == 0.0f || (life_ <= lifeMax_ && lifeMax_ != life_)) && explosion && notWaterBound) {
            const Gear::Vec3 position = object->posGet();
            OBJ* copy = functions.OBJ_DuplicatePosSet(effect_, &position);
            const Gear::Vec3 banking = object->bankingGet();  // vt+0x34
            const Gear::Vec3 sight = object->sightGet();  // vt+0x2C

            copy->sightBankingSet(&sight, &banking);  // vt+0x30
            Effect_Base* effectBase = instanceOf<Effect_Base>(copy);  // 0x1006E130(copy, 0)
            if (!effectBase) return;
            Gear::Vec3 offset = dir_;  // +0x120
            if (owner_) {
                const Gear::Vec3 ownerPosition = owner_->object->posGet();
                offset = {ownerPosition.x - record_.position.x, ownerPosition.y - record_.position.y,
                          ownerPosition.z - record_.position.z};
            }

            effectBase->apply(offset, record_, m_AutoDeleteByEffect, owner_, weaponType_, object, 0, true);  // vt+0x58
            effectBase->effectStart();  // vt+0x7C
        }

        return;
    }

    Gear::Mat4 matrix;
    object->matrixGetM44(&matrix);  // vt+0x3C
    const Gear::Vec3 position{matrix.m[12], matrix.m[13], matrix.m[14]};
    OBJ* copy = functions.OBJ_DuplicatePosSet(effect_, &position);
    copy->matrixSetM44(&matrix);  // vt+0x40
    functions.OBJ_ControlApplySet(copy, 1);
    functions.OBJ_ControlRenderSet(copy, 1);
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
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    if (OBJ* visualTemplate = m_ProjectileVisual ? g_ai_EngineInterface->objectGet(m_ProjectileVisual) : nullptr) {
        const Gear::Vec3 position = object->posGet();
        visualObject_ = functions.OBJ_DuplicatePosSet(visualTemplate, &position);
        functions.OBJ_ControlApplySet(visualObject_, 1);
        functions.OBJ_ControlRenderSet(visualObject_, 1);
    }

    soundKit_ = functions.OBJ_MDFGet(object, kSoundKitClass, 0);
    if (soundKit_) {
        flightSounds_.init(object);
        flightSounds_.play(flightLoop_, kFlightLoopItem, object, 0, false, kSoundFlagsAll, -1, -1, 0);
    }
}

void Projectile_Base::flightUpdate(f32 dt) {
    // 0x10044860: the life time and the speed at it; past the speed curve's last x, event 7 queued
    // (0x100144C0); the visual (+0x68's copy) at the projectile (its vt+0x1C)
    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    life_ = dt + life_;
    speed_ = functions.MTH_FloatCurve(m_ProjectileSpeed_ByLifeTime, life_);
    if (0.0f < lifeMax_ && lifeMax_ < life_) machine_.post(kFlight);
    if (visualObject_) {
        const Gear::Vec3 position = object->posGet();
        visualObject_->posSet(&position);
    }
}

void Projectile_Base::end() {
    // vt+0x84 (0x10044840). [I] Not mirrored: the projectiles mirrored override it
}

void Projectile_Base::eventRecord(const Event& event) { eventLog().push_back(event); }

std::vector<Projectile_Base::Event> Projectile_Base::eventsTake() {
    std::vector<Event> taken = std::move(eventLog());
    eventLog().clear();
    return taken;
}

}  // namespace Rabbids
