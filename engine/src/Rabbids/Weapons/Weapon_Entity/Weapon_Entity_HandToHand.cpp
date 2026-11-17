#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Abi/Physics.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Puppet/Puppet.h"

// Weapon_Entity_HandToHand (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   weapon_entity_hand_to_hand.cpp                (no class of its own)
//   weapon_entity_hand_to_hand_sweeps.cpp         (no class of its own)

namespace Rabbids {

namespace {
constexpr i64 kVisual = 3, kZone = 0x13;
constexpr i32 kStrike = 0x28, kStrikeWin = 0x29, kStrikeFront = 0x37, kStrikeFrontWin = 0x38;
}  // namespace

Weapon_Entity_HandToHand::Weapon_Entity_HandToHand(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x10065740 (the sphere cast's and the debug fields aren't read: the sphere sweep isn't mirrored)
    Tuning t(values, kClassName);
    m_Paf_MaxTargets = t.i("m_Paf_MaxTargets");
    m_Effect_PafImpulse = t.f("m_Effect_PafImpulse");
    m_CapsuleCast_Radius = t.f("m_CapsuleCast_Radius");
    m_CapsuleCast_Length = t.f("m_CapsuleCast_Length");
    for (size_t i = 0; i < 2 && i < values.arraySize("m_Strain_AnimSpeedRatioCurve"); i++)
        m_Strain_AnimSpeedRatioCurve[i] = curveGet(values.keyElement("m_Strain_AnimSpeedRatioCurve", i).value_or(0));
    m_Strain_AnimStaminaFactorCurve = curveGet(t.key("m_Strain_AnimStaminaFactorCurve"));
    m_Attack_Push = AttackType(values.structField("m_Attack_Push"));
}

void Weapon_Entity_HandToHand::init() {
    // 0x100683F0
    Weapon_Entity::init();  // 0x10059B80
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zone_ = ai.OBJ_MDFGet(object, kZone, 0);  // +0x740
    if (zone_) ai.MDF_ControlApplySet(zone_, 1);
    lastMatrix_ = Gear::Mat4::identity();  // +0x744..+0x780 (FUN_10048FB0's)
    lastValid_ = false;                    // +0x784 = 0, +0x785 = 1
    missAllowed_ = true;
    wallAllowed_ = true;                   // +0x786

    // The visual variant: the bat's (type 6) the online unlock's (0x102DC9D0(1)), [I] 0; the others
    // 0. Of the weapon puppet's object's visuals (else the entity's), only that one renders
    variant_ = 0;
    Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    OBJ* o = p ? p->object : object;
    for (i64 i = 0; i < ai.OBJ_MdfCountGet(o); i++)
        if (MDF* v = ai.OBJ_MDFGet(o, kVisual, i)) ai.MDF_ControlRenderSet(v, i == variant_ ? 1 : 0);
}

void Weapon_Entity_HandToHand::armedBy(Entity* owner) {
    // 0x10065A90
    owner_ = owner;
    machine_.dispatch(7);
    holder_ = owner;
}

void Weapon_Entity_HandToHand::disarmed() {
    // 0x10065AC0
    machine_.dispatch(8);
    owner_ = nullptr;
    holder_ = nullptr;
}

void Weapon_Entity_HandToHand::attachTo(Puppet* holder) {
    // 0x10068360
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!holder) {
        ai.OBJ_HieResetFather(object);
        followModeSet(0);  // vt+0xD4 (0x1006D420: 0)
        return;
    }

    Entity* actor = holder->entity();  // the holder's +0xBC
    if (!actor) {
        followModeSet(2);
        return;
    }

    ai.OBJ_RejoinAndOrient(object, actor->object);
    ai.OBJ_HieSetFather(object, actor->object);
    followModeSet(3);
}

const AttackType& Weapon_Entity_HandToHand::attack(i32 index) const {
    // 0x10065EE0
    if (index == 1) return m_Attack_Push;
    return Weapon_Entity::attack(index);
}

i32 Weapon_Entity_HandToHand::shootAction(i32 index) {
    // 0x10065F00
    if (index != 0) return -1;
    if (!owner_) return kStrike;
    Puppet* p = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!p) return kStrike;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The view's pitch (vt+0x104: the first person's 0x10076680, +0x6A0; the third person's
    // 0x1007EE90, +0x6EC; another puppet's 0x1005E860, 0)
    const auto* human = dynamic_cast<const HumanPuppet*>(p);
    if (!((human ? human->pitch() : 0.0f) < -0.5f)) return kStrike;
    ai.SCR_AddFilter(0x10000, 0x13, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
    ai.SCR_AddFilter(0xA0000, i64(reinterpret_cast<intptr_t>(object)), i64(reinterpret_cast<intptr_t>(p->object)), 0,
                     0);
    OBJ* found[5] = {};
    const i64 n = zone_ ? ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, 5) : 0;
    for (i64 i = 0; i < n; i++) {
        const BunnyPuppet* z = instanceOf<BunnyPuppet>(found[i]);  // 0x1002DCE0
        if (z && !z->category(0)) return kStrikeFront;
    }

    return kStrike;
}

f32 Weapon_Entity_HandToHand::actionSpeed(i32 action, f32 ratio, f32 strain) {
    // 0x10068270
    i32 k;
    if (action == kStrike || action == kStrikeWin)
        k = 0;
    else if (action == kStrikeFront || action == kStrikeFrontWin)
        k = 1;
    else
        return -1.0f;
    MathCurve* c = m_Strain_AnimSpeedRatioCurve[k];
    if (!c) return -1.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 s = ai.MTH_FloatCurve(c, ratio);
    if (m_Strain_AnimStaminaFactorCurve)
        return ai.MTH_FloatCurve(m_Strain_AnimStaminaFactorCurve, strain) * (s - 1.0f) + 1.0f;

    return (s - 1.0f) * strain + 1.0f;
}

void Weapon_Entity_HandToHand::shootingEnter(f32 dt) {
    // 0x100660D0
    Weapon_Entity::shootingEnter(dt);  // 0x10055620
    missAllowed_ = true;
    wallAllowed_ = true;
    entitiesThisShot_ = 0;
}

bool Weapon_Entity_HandToHand::shotHits(WeaponHits& hits) {
    // 0x100676D0
    if (attackIndex_ != 1) return capsuleHits(hits);
    return pushHits(hits);
}

bool Weapon_Entity_HandToHand::pafSend(const WeaponPafRecord& record) {
    // 0x10065AF0: the paf's origin (+0x554): the entity's object's position, 1.2 m along its banking
    // (vt+0x34)
    const Gear::Vec3 here = object->posGet(), up = object->bankingGet();
    shotPos_ = {here.x + up.x * 1.2f, here.y + up.y * 1.2f, here.z + up.z * 1.2f};
    Entity* target = record.entity;
    if (!target) {
        // A miss on the environment: once a shot (+0x785), the impact's effect and sound (0x1028E1F0
        // on the AI manager's +0x4C, the SFX manager: no object, the record's position, normal and
        // material, the weapon's type +0x278; docs/gameplay/gore.md 6.2)
        if (missAllowed_) {
            if (SFXManager* sfx = SFXManager::instance())
                sfx->impact(nullptr, record.position, record.normal, i32(record.material), m_WeaponType);
            missAllowed_ = false;
        }

        return true;
    }

    // The target's modifier: its puppet's object's (vt+0x94(0)), else its own, rank 0
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Puppet* p0 = target->puppet() ? target->puppet()->puppetOfKind(0) : nullptr;
    MDF* mdf = ai.OBJ_MdfByRankGet(p0 ? p0->object : target->object, 0);
    f32 damage = attack_->damageNormal;

    if (attack_->damageCoefByDistance) {
        const f32 dx = record.position.x - shotPos_.x, dy = record.position.y - shotPos_.y,
                  dz = record.position.z - shotPos_.z;
        damage = ai.MTH_FloatCurve(attack_->damageCoefByDistance, std::sqrt(dx * dx + dy * dy + dz * dz)) * damage;
    }

    DamageInfoBodyPart part = record.part;  // FUN_10010600
    Entity* actor = target->actorGet();  // vt+0xAC
    const bool zombie = actor && actor->enemyPuppet();  // vt+0xA4

    if (attackIndex_ == 0) {
        if (zombie) {
            // The head, always (body part 6)
            part.flags = u16((part.flags & 7) | 0x30);

            // Unless a special zombie (0x10054120 on the actor, 0x10065CB2): the critical
            // (0x10053AA0) into a bonus of 0 added
            const auto* z = dynamic_cast<const BunnyActor*>(actor);
            if (!(z && z->special())) {
                f32 bonus = 0.0f;
                critical(record.position, &bonus);
                damage = bonus + damage;
            }
        }
    } else if (zombie && (part.flags & 0xFFF8) == 0x30) {
        part.flags = u16(part.flags & 7);
    }

    // 0x10010780: the projectile type, the owner's sight (its object's vt+0x2C), the damage, the
    // primary attack's impulse (+0x1E0), the owner, where, the weapon type
    const Gear::Vec3 dir = owner_ ? owner_->object->sightGet() : Gear::Vec3{};
    pafMessageSend(mdf, m_Projectile_Type, dir, damage, attackPrimary_.physicsImpulse, owner_, record.position,
                   m_WeaponType, 0, 0, part, nullptr);

    return true;
}

// rabbids::Weapon_Entity_HandToHand's hit tests, its shooting updates' vt+0x148 (0x100676D0): the
// bat's capsule along its bone (0x10066970) and the push's from the zone (0x100676F0), both
// through physics::Interface's capsule sweep (vt+0xCC, vt+0x94; docs/deviations.md T37 for the
// stand-in that answers them). docs/gameplay/melee.md 4.2, 4.3.
namespace {

Gear::Vec3 add(Gear::Vec3 a, Gear::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Gear::Vec3 sub(Gear::Vec3 a, Gear::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Gear::Vec3 mul(Gear::Vec3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
f32 dotOf(Gear::Vec3 a, Gear::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 len(Gear::Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
Gear::Vec3 row(const Gear::Mat4& m, int r) { return {m.m[r * 4], m.m[r * 4 + 1], m.m[r * 4 + 2]}; }

// 0x102FF9F0: a frame from a direction (its Z) and a second one (its Y, made orthogonal): Y the
// second normalised, Z the first normalised, X = Y × Z normalised (Y.x + 1 first when they're
// parallel), Y = Z × X
void frameOf(Gear::Vec3 z0, Gear::Vec3 y0, Gear::Vec3& x, Gear::Vec3& y, Gear::Vec3& z) {
    f32 l = len(y0);
    y = l == 0.0f ? Gear::Vec3{} : mul(y0, 1.0f / l);
    l = len(z0);
    z = l == 0.0f ? Gear::Vec3{} : mul(z0, 1.0f / l);
    x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        y.x = y.x + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    l = len(x);
    x = l == 0.0f ? Gear::Vec3{} : mul(x, 1.0f / l);
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};
}

// vt+0xD0 with the melee types (6, 0x15, 0x16): every class here answers true (0x10201320)
bool hittableByMelee(const Entity& e) { return e.hittableBy(6) && e.hittableBy(0x15) && e.hittableBy(0x16); }

// 0x1004EA90: class 0xE6D23CD1 is GPE_Raven (registration 0x10182C70),
// not GPE_Destructible.
bool destructible(OBJ* object) { return instanceOf<GPE_Raven>(object) != nullptr; }

}  // namespace

bool Weapon_Entity_HandToHand::lineOfSight(Gear::Vec3 from, Gear::Vec3 to, Entity& entity, u32 mask) const {
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();
    const Gear::Vec3 delta = sub(to, from);

    ray->set(&from, &delta);
    if (Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr) params->ignoreObject(p->object);
    if (owner_ && owner_->puppet())
        if (Puppet* p = owner_->puppet()->puppetOfKind(0)) params->ignoreObject(p->object);
    if (entity.puppet())
        if (Puppet* p = entity.puppet()->puppetOfKind(0)) params->ignoreObject(p->object);
    params->queryMaskSet(mask, 0);

    // 0x1003CAA0(1): world 0, one hit
    ray->commit();
    params->commit();
    physics::Result* r = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    const bool clear = !r || r->countGet() == 0;
    if (r) phys.resultRelease(r);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);

    return clear;
}

void Weapon_Entity_HandToHand::animalHit(OBJ* animal, const physics::CastHit& hit) {
    // 0x100673F2..0x100674AC: an object whose AI is a GPE_Raven (0x1004EA90) isn't an entity: the swing
    // sends its rank-0 modifier a paf at once, no line of sight, no count, no wall. Type 0 (the third
    // argument pushed is a literal zero), the direction the hit's normal reversed, 100 damage, the
    // primary attack's impulse (+0x1E0), the weapon itself as the sender (EDI), the hit's position, the
    // weapon type (+0x278), the other fields and the body part zero. The hit isn't counted (the
    // swing's found flag, local_5, stays as it was). The raven's paf receiver (0x101819C0) kills any
    // live animal whatever the paf's type.
    const Gear::Vec3 reversed{-hit.normal.x, -hit.normal.y, -hit.normal.z};
    MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(animal, 0);
    const f32 kAnimalDamage = 100.0f;  // 0x42C80000

    pafMessageSend(target, 0, reversed, kAnimalDamage, attackPrimary_.physicsImpulse, this, hit.position, m_WeaponType,
                   0, 0, DamageInfoBodyPart{}, nullptr);
}

bool Weapon_Entity_HandToHand::capsuleHits(WeaponHits& hits) {
    // 0x10066970. Without a weapon puppet: the last matrix forgotten (+0x784)
    bool found = false;
    if (!puppet_) {
        lastValid_ = false;
        return false;
    }

    Gear::Mat4 m;
    puppet_->object->matrixGetM44(&m);  // its object's vt+0x3C
    lastSweep_.valid = false;
    Puppet* holder = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;

    // While the holder's puppet's signal list 1001 is live this frame (vt+0x64 with 0x3E9), from
    // the last matrix
    if (lastValid_ && holder && holder->signalNow(0x3E9)) {
        const Gear::Vec3 z = row(m, 2), t = row(m, 3);
        const Gear::Vec3 zp = row(lastMatrix_, 2), tp = row(lastMatrix_, 3);

        // The bone's turn: Zprev × Z, none when it didn't turn
        const Gear::Vec3 c{zp.y * z.z - zp.z * z.y, zp.z * z.x - zp.x * z.z, zp.x * z.y - zp.y * z.x};
        if (1e-07f < std::fabs(c.x) || 1e-07f < std::fabs(c.y) || 1e-07f < std::fabs(c.z)) {
            const f32 inv = 1.0f / len(c);

            // The swing's tangent at the tip (ĉ × Z): the walls' impulse direction
            const Gear::Vec3 w{z.z * inv * c.y - z.y * inv * c.z, z.x * inv * c.z - z.z * inv * c.x,
                               z.y * inv * c.x - z.x * inv * c.y};
            const f32 l2 = m_CapsuleCast_Length * 2.0f;
            const Gear::Vec3 tip = add(t, mul(z, l2)), tipPrev = add(tp, mul(zp, l2));
            Gear::Vec3 d = sub(tip, tipPrev);
            const f32 dist = len(d);
            Gear::Vec3 f = sub(mul(add(t, tp), 0.5f), tipPrev);

            d = mul(d, 1.0f / dist);
            f = mul(f, 1.0f / len(f));
            Gear::Vec3 fx, fy, fz;
            frameOf(d, f, fx, fy, fz);
            const Gear::Vec3 centre = sub(add(tip, mul(fy, m_CapsuleCast_Length)), mul(fz, dist));
            physics::Interface& phys = *g_physics_Interface;

            // 0x10065710: the query's params and the capsule; its setter vt+0xC
            physics::QueryParams* params = phys.queryParamsNew();
            physics::CapsuleSweep* capsule = phys.capsuleSweepNew();
            capsule->set(&fy, m_CapsuleCast_Radius, m_CapsuleCast_Length, &centre, &fz, dist);
            lastSweep_ = {true, fy, centre, fz, m_CapsuleCast_Radius, m_CapsuleCast_Length, dist, 0};
            params->ignoreObject(puppet_->object);
            if (holder_ && holder_->puppet()) {
                if (Puppet* p = holder_->puppet()->puppetOfKind(1)) params->ignoreObject(p->object);
                if (Puppet* p = holder_->puppet()->puppetOfKind(2)) params->ignoreObject(p->object);
            }

            // 0x100685C0(4, 0): world 0, four hits at most, the default mask
            capsule->commit();
            params->commit();
            physics::Result* r = phys.castCapsuleSweepWorld(0, phys.worldGet(0), capsule, 4, params);
            phys.queriesRun(0);
            const i32 n = r ? r->countGet() : 0;
            lastSweep_.hits = n;
            std::vector<const void*> shapes;  // the hits' shapes seen (0x100656E0 / 0x10107270)
            for (i32 i = 0; i < n; i++) {
                const physics::CastHit* h = r->hitGet(i);
                const Gear::Vec3 ownerPos = owner_->object->posGet(), sight = owner_->object->sightGet();
                if (dotOf(sub(h->position, ownerPos), sight) < 0.0f) continue;  // behind the holder
                if (std::find(shapes.begin(), shapes.end(), h->shapeGet()) != shapes.end()) continue;
                shapes.push_back(h->shapeGet());
                const u8 kind = h->bodyKindGet(), part = h->shapePartGet();
                const u32 material = h->materialGet();
                OBJ* o = h->objectGet();
                Entity* e = hitEntity(o);

                if (!e || !hittableByMelee(*e)) {
                    if (destructible(o)) {
                        animalHit(o, *h);
                        continue;
                    }

                    if (!wallAllowed_) continue;

                    // The first wall a shot: its environment record (0x10050700), then its body's
                    // impulse (0x100675AC): the hit's body (+8) when it isn't static (its vt+0xC),
                    // m_Effect_PafImpulse (+0x6C4) along (w.x, w.y, 0) normalised, through its
                    // centre as a shot's, waking it (vt+0x30(1, 1)); none for a w within 1e−7 of
                    // zero (0x10012A20)
                    WeaponHit hit;
                    hit.environment.push_back({u8(material), h->position, h->normal, 1});
                    hits.push_back(hit);
                    physics::Body* body = h->bodyGet();
                    if (body && !body->staticIs() &&
                        !(std::fabs(w.x) <= 1e-07f && std::fabs(w.y) <= 1e-07f && std::fabs(w.z) <= 1e-07f)) {
                        const f32 k = 1.0f / std::sqrt(w.y * w.y + w.x * w.x);
                        const Gear::Vec3 j{(k * w.x) * m_Effect_PafImpulse, (k * w.y) * m_Effect_PafImpulse,
                                           (k * 0.0f) * m_Effect_PafImpulse};

                        body->impulseApply(&j, true, true);
                    }

                    found = true;
                    wallAllowed_ = false;
                    continue;
                }

                if (2 <= entitiesThisShot_) continue;  // two entities a swing
                bool seen = false;
                for (const WeaponHit& x : hits)
                    if (x.entity.get() == e) seen = true;  // 0x1025C190
                if (seen) continue;

                // The line of sight, from the entity (1.5 m up its object, or its eye when that's
                // nearer the holder's eye on the ground plane, at least 0.1 m above the first) to
                // the holder's eye (vt+0x5C)
                const Gear::Vec3 epos = e->object->posGet();
                Gear::Vec3 from{epos.x, epos.y, epos.z + 1.5f};
                const Gear::Vec3 eeye = e->eye(), oeye = owner_->eye();
                const f32 de = (oeye.y - eeye.y) * (oeye.y - eeye.y) + (oeye.x - eeye.x) * (oeye.x - eeye.x);
                const f32 dp = (oeye.y - from.y) * (oeye.y - from.y) + (oeye.x - from.x) * (oeye.x - from.x);

                if (de < dp) {
                    const f32 z0 = from.z;
                    from = eeye;
                    if (eeye.z - z0 < 0.1f) from.z = eeye.z + 0.1f;
                }

                if (!lineOfSight(from, oeye, *e, 0x801)) continue;
                WeaponHit hit;
                hit.entity = e->handle();  // 0x1025C750
                DamageInfoBodyPart bp;         // 0x10050600(kind, part, material, normal, 1, 1, 0)
                bp.flags = DamageInfoBodyPart::flagsOf(kind, part, true);
                bp.normal = h->normal;
                bp.material = material;
                bp.count = 1;
                hit.parts.push_back(bp);
                hits.push_back(hit);
                entitiesThisShot_++;
                found = true;
            }

            if (r) phys.resultRelease(r);  // 0x10065940
            phys.queryParamsRelease(params);
            phys.capsuleSweepRelease(capsule);
        }
    }

    lastMatrix_ = m;
    lastValid_ = true;
    return found;
}

bool Weapon_Entity_HandToHand::pushHits(WeaponHits& hits) {
    // 0x100676F0: while the weapon puppet's signal list 1001 is live
    bool found = false;
    if (!puppet_ || !puppet_->signalNow(0x3E9) || !zone_) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The zone's box in the weapon's object's frame: its back face's middle, its half extents
    Gear::Vec3 lp, lo, hi;
    ai.ZDE_LocalPosGet(zone_, &lp);
    ai.ZDE_GetMin(zone_, &lo);
    ai.ZDE_GetMax(zone_, &hi);
    const Gear::Vec3 mid{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
    const f32 halfDepth = std::fabs(hi.y - mid.y), radius = std::fabs(hi.z - mid.z),
              halfWidth = std::fabs(hi.x - mid.x);
    const Gear::Vec3 local{mid.x + lp.x, (mid.y - halfDepth) + lp.y, mid.z + lp.z};
    Gear::Mat4 m;

    object->matrixGetM44(&m);
    Gear::Vec3 x = row(m, 0), y = row(m, 1), z = row(m, 2);
    const Gear::Vec3 t = row(m, 3);
    const Gear::Vec3 start{y.x * local.y + x.x * local.x + z.x * local.z + t.x,
                           y.y * local.y + x.y * local.x + z.y * local.z + t.y,
                           y.z * local.y + x.z * local.x + z.z * local.z + t.z};

    // Turned by 90° about Y (X and Z in double, as cos / sin of π/2 rounded to floats), then
    // pitched by the holder's view pitch clamped to ±0.4 about the new X (its puppet's kind 0's
    // vt+0x104: the first person's +0x6A0, the third person's +0x6EC, another's 0, 0x1005E860)
    const f32 c90 = f32(std::cos(1.5707963705062866)), s90 = f32(std::sin(1.5707963705062866));
    const Gear::Vec3 x1{x.x * c90 - z.x * s90, x.y * c90 - z.y * s90, x.z * c90 - z.z * s90};
    const Gear::Vec3 z1{z.x * c90 + x.x * s90, z.y * c90 + x.y * s90, z.z * c90 + x.z * s90};
    f32 pitch = 0.0f;

    if (holder_ && holder_->puppet())
        if (const auto* p = dynamic_cast<const HumanPuppet*>(holder_->puppet()->puppetOfKind(0))) pitch = p->pitch();
    if (pitch - -0.4f < 0.0f) pitch = -0.4f;
    if (0.4f - pitch < 0.0f) pitch = 0.4f;
    const f32 cp = std::cos(pitch), sp = std::sin(pitch);
    const Gear::Vec3 y2{y.x * cp - x1.x * sp, y.y * cp - x1.y * sp, y.z * cp - x1.z * sp};
    (void)x1;
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::CapsuleSweep* capsule = phys.capsuleSweepNew();
    const f32 length = halfDepth * 2.0f;

    capsule->set(&z1, radius, halfWidth, &start, &y2, length);
    lastSweep_ = {true, z1, start, y2, radius, halfWidth, length, 0};
    params->ignoreObject(puppet_->object);
    if (holder_ && holder_->puppet()) {
        if (Puppet* p = holder_->puppet()->puppetOfKind(1)) params->ignoreObject(p->object);
        if (Puppet* p = holder_->puppet()->puppetOfKind(2)) params->ignoreObject(p->object);
    }

    capsule->commit();
    params->commit();
    physics::Result* r = phys.castCapsuleSweepWorld(0, phys.worldGet(0), capsule, 5, params);
    phys.queriesRun(0);
    const i32 n = r ? r->countGet() : 0;
    lastSweep_.hits = n;
    std::vector<const void*> shapes;
    for (i32 i = 0; i < n; i++) {
        const physics::CastHit* h = r->hitGet(i);
        if (std::find(shapes.begin(), shapes.end(), h->shapeGet()) != shapes.end()) continue;
        shapes.push_back(h->shapeGet());
        const u8 kind = h->bodyKindGet(), part = h->shapePartGet();
        const u32 material = h->materialGet();
        Entity* e = hitEntity(h->objectGet());

        if (!e || !e->hittableBy(9)) {
            if (!wallAllowed_) continue;

            // The first wall: its environment record (0x1005A450), then its body's impulse
            // (0x100681D3): the hit's body (+8) when it isn't static (its vt+0xC), the sweep's
            // direction (the pitched Y) × m_Effect_PafImpulse (+0x6C4) at the hit's point, as a
            // shot's, waking it (vt+0x34(1, 1, 1))
            WeaponHit hit;
            hit.environment.push_back({u8(material), h->position, h->normal, 1});
            hits.push_back(hit);
            physics::Body* body = h->bodyGet();
            if (body && !body->staticIs()) {
                const Gear::Vec3 j{y2.x * m_Effect_PafImpulse, y2.y * m_Effect_PafImpulse, y2.z * m_Effect_PafImpulse};
                const Gear::Vec3 at = h->position;
                body->impulseApplyAt(&j, &at, true, true, true);
            }

            found = true;
            wallAllowed_ = false;
            continue;
        }

        bool seen = false;
        for (const WeaponHit& x : hits)
            if (x.entity.get() == e) seen = true;
        if (seen) continue;
        if (part == 8 || part == 10) continue;  // (those body parts don't count)

        // The line of sight from 1.5 m up the entity to 1.5 m up the holder
        const Gear::Vec3 ep = e->object->posGet(), op = owner_->object->posGet();
        const Gear::Vec3 from{ep.x, ep.y, ep.z + 1.5f}, to{op.x, op.y, op.z + 1.5f};
        if (!lineOfSight(from, to, *e, 0x40801)) continue;
        WeaponHit hit;
        hit.entity = e->handle();
        DamageInfoBodyPart bp;
        bp.flags = DamageInfoBodyPart::flagsOf(kind, part, true);
        bp.normal = h->normal;
        bp.material = material;
        bp.count = 1;
        hit.parts.push_back(bp);
        hits.push_back(hit);
        found = true;
    }

    if (r) phys.resultRelease(r);
    phys.queryParamsRelease(params);
    phys.capsuleSweepRelease(capsule);
    return found;
}

}  // namespace Rabbids
