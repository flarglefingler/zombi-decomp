// rabbids::Weapon_Entity_HandToHand's hit tests, its shooting updates' vt+0x148 (0x100676D0): the
// bat's capsule along its bone (0x10066970) and the push's from the zone (0x100676F0), both
// through physics::Interface's capsule sweep (vt+0xCC, vt+0x94; docs/deviations.md T37 for the
// stand-in that answers them). docs/gameplay/melee.md 4.2, 4.3.

#include <algorithm>
#include <cmath>

#include "abi/physics.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/raven/gpe_raven.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/weapons/weapon_entity_hand_to_hand.h"
#include "rabbids/weapons/weapon_puppet.h"

namespace rabbids {

namespace {

core::Vec3 add(core::Vec3 a, core::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
core::Vec3 sub(core::Vec3 a, core::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
core::Vec3 mul(core::Vec3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
f32 dotOf(core::Vec3 a, core::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 len(core::Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
core::Vec3 row(const core::Mat4& m, int r) { return {m.m[r * 4], m.m[r * 4 + 1], m.m[r * 4 + 2]}; }

// 0x102FF9F0: a frame from a direction (its Z) and a second one (its Y, made orthogonal): Y the
// second normalised, Z the first normalised, X = Y × Z normalised (Y.x + 1 first when they're
// parallel), Y = Z × X
void frameOf(core::Vec3 z0, core::Vec3 y0, core::Vec3& x, core::Vec3& y, core::Vec3& z) {
    f32 l = len(y0);
    y = l == 0.0f ? core::Vec3{} : mul(y0, 1.0f / l);
    l = len(z0);
    z = l == 0.0f ? core::Vec3{} : mul(z0, 1.0f / l);
    x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        y.x = y.x + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    l = len(x);
    x = l == 0.0f ? core::Vec3{} : mul(x, 1.0f / l);
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};
}

// vt+0xD0 with the melee types (6, 0x15, 0x16): every class here answers true (0x10201320)
bool hittableByMelee(const Entity& e) { return e.zd_HittableBy(6) && e.zd_HittableBy(0x15) && e.zd_HittableBy(0x16); }

// 0x1004EA90: class 0xE6D23CD1 is GPE_Raven (registration 0x10182C70),
// not GPE_Destructible.
bool destructible(zd_OBJ* object) { return instanceOf<GPE_Raven>(object) != nullptr; }

}  // namespace

bool Weapon_Entity_HandToHand::lineOfSight(core::Vec3 from, core::Vec3 to, Entity& entity, u32 mask) const {
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
    physics::zd_Ray* ray = phys.zd_RayNew();
    const core::Vec3 delta = sub(to, from);

    ray->zd_Set(&from, &delta);
    if (Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr) params->zd_IgnoreObject(p->object);
    if (owner_ && owner_->puppet())
        if (Puppet* p = owner_->puppet()->puppetOfKind(0)) params->zd_IgnoreObject(p->object);
    if (entity.puppet())
        if (Puppet* p = entity.puppet()->puppetOfKind(0)) params->zd_IgnoreObject(p->object);
    params->zd_QueryMaskSet(mask, 0);

    // 0x1003CAA0(1): world 0, one hit
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* r = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), ray, 1, params);
    phys.zd_QueriesRun(0);
    const bool clear = !r || r->zd_CountGet() == 0;
    if (r) phys.zd_ResultRelease(r);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);

    return clear;
}

void Weapon_Entity_HandToHand::animalHit(zd_OBJ* animal, const physics::zd_CastHit& hit) {
    // 0x100673F2..0x100674AC: an object whose AI is a GPE_Raven (0x1004EA90) isn't an entity: the swing
    // sends its rank-0 modifier a paf at once, no line of sight, no count, no wall. Type 0 (the third
    // argument pushed is a literal zero), the direction the hit's normal reversed, 100 damage, the
    // primary attack's impulse (+0x1E0), the weapon itself as the sender (EDI), the hit's position, the
    // weapon type (+0x278), the other fields and the body part zero. The hit isn't counted (the
    // swing's found flag, local_5, stays as it was). The raven's paf receiver (0x101819C0) kills any
    // live animal whatever the paf's type.
    const core::Vec3 reversed{-hit.normal.x, -hit.normal.y, -hit.normal.z};
    zd_MDF* target = g_AIFunctionTable->OBJ_MdfByRankGet(animal, 0);
    const f32 kAnimalDamage = 100.0f;  // 0x42C80000

    zd_PafSend(target, 0, reversed, kAnimalDamage, attackPrimary_.physicsImpulse, this, hit.position, weaponType_, 0, 0,
               zd_PafBodyPart{}, nullptr);
}

bool Weapon_Entity_HandToHand::capsuleHits(zd_WeaponHits& hits) {
    // 0x10066970. Without a weapon puppet: the last matrix forgotten (+0x784)
    bool found = false;
    if (!puppet_) {
        lastValid_ = false;
        return false;
    }

    core::Mat4 m;
    puppet_->object->zd_MatrixGetM44(&m);  // its object's vt+0x3C
    lastSweep_.valid = false;
    Puppet* holder = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;

    // While the holder's puppet's signal list 1001 is live this frame (vt+0x64 with 0x3E9), from
    // the last matrix
    if (lastValid_ && holder && holder->signalNow(0x3E9)) {
        const core::Vec3 z = row(m, 2), t = row(m, 3);
        const core::Vec3 zp = row(lastMatrix_, 2), tp = row(lastMatrix_, 3);

        // The bone's turn: Zprev × Z, none when it didn't turn
        const core::Vec3 c{zp.y * z.z - zp.z * z.y, zp.z * z.x - zp.x * z.z, zp.x * z.y - zp.y * z.x};
        if (1e-07f < std::fabs(c.x) || 1e-07f < std::fabs(c.y) || 1e-07f < std::fabs(c.z)) {
            const f32 inv = 1.0f / len(c);

            // The swing's tangent at the tip (ĉ × Z): the walls' impulse direction
            const core::Vec3 w{z.z * inv * c.y - z.y * inv * c.z, z.x * inv * c.z - z.z * inv * c.x,
                               z.y * inv * c.x - z.x * inv * c.y};
            const f32 l2 = capsuleLength_ * 2.0f;
            const core::Vec3 tip = add(t, mul(z, l2)), tipPrev = add(tp, mul(zp, l2));
            core::Vec3 d = sub(tip, tipPrev);
            const f32 dist = len(d);
            core::Vec3 f = sub(mul(add(t, tp), 0.5f), tipPrev);

            d = mul(d, 1.0f / dist);
            f = mul(f, 1.0f / len(f));
            core::Vec3 fx, fy, fz;
            frameOf(d, f, fx, fy, fz);
            const core::Vec3 centre = sub(add(tip, mul(fy, capsuleLength_)), mul(fz, dist));
            physics::Interface& phys = *g_physics_Interface;

            // 0x10065710: the query's params and the capsule; its setter vt+0xC
            physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
            physics::zd_CapsuleSweep* capsule = phys.zd_CapsuleSweepNew();
            capsule->zd_Set(&fy, capsuleRadius_, capsuleLength_, &centre, &fz, dist);
            lastSweep_ = {true, fy, centre, fz, capsuleRadius_, capsuleLength_, dist, 0};
            params->zd_IgnoreObject(puppet_->object);
            if (holder_ && holder_->puppet()) {
                if (Puppet* p = holder_->puppet()->puppetOfKind(1)) params->zd_IgnoreObject(p->object);
                if (Puppet* p = holder_->puppet()->puppetOfKind(2)) params->zd_IgnoreObject(p->object);
            }

            // 0x100685C0(4, 0): world 0, four hits at most, the default mask
            capsule->zd_Commit();
            params->zd_Commit();
            physics::zd_Result* r = phys.zd_CastCapsuleSweepWorld(0, phys.zd_WorldGet(0), capsule, 4, params);
            phys.zd_QueriesRun(0);
            const i32 n = r ? r->zd_CountGet() : 0;
            lastSweep_.hits = n;
            std::vector<const void*> shapes;  // the hits' shapes seen (0x100656E0 / 0x10107270)
            for (i32 i = 0; i < n; i++) {
                const physics::zd_CastHit* h = r->zd_HitGet(i);
                const core::Vec3 ownerPos = owner_->object->zd_PosGet(), sight = owner_->object->zd_SightGet();
                if (dotOf(sub(h->position, ownerPos), sight) < 0.0f) continue;  // behind the holder
                if (std::find(shapes.begin(), shapes.end(), h->zd_ShapeGet()) != shapes.end()) continue;
                shapes.push_back(h->zd_ShapeGet());
                const u8 kind = h->zd_BodyKindGet(), part = h->zd_ShapePartGet();
                const u32 material = h->zd_MaterialGet();
                zd_OBJ* o = h->zd_ObjectGet();
                Entity* e = zd_HitEntity(o);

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
                    zd_WeaponHit hit;
                    hit.environment.push_back({u8(material), h->position, h->normal, 1});
                    hits.push_back(hit);
                    physics::zd_Body* body = h->zd_BodyGet();
                    if (body && !body->zd_StaticIs() &&
                        !(std::fabs(w.x) <= 1e-07f && std::fabs(w.y) <= 1e-07f && std::fabs(w.z) <= 1e-07f)) {
                        const f32 k = 1.0f / std::sqrt(w.y * w.y + w.x * w.x);
                        const core::Vec3 j{(k * w.x) * effectPafImpulse_, (k * w.y) * effectPafImpulse_,
                                           (k * 0.0f) * effectPafImpulse_};

                        body->zd_ImpulseApply(&j, true, true);
                    }

                    found = true;
                    wallAllowed_ = false;
                    continue;
                }

                if (2 <= entitiesThisShot_) continue;  // two entities a swing
                bool seen = false;
                for (const zd_WeaponHit& x : hits)
                    if (x.entity.get() == e) seen = true;  // 0x1025C190
                if (seen) continue;

                // The line of sight, from the entity (1.5 m up its object, or its eye when that's
                // nearer the holder's eye on the ground plane, at least 0.1 m above the first) to
                // the holder's eye (vt+0x5C)
                const core::Vec3 epos = e->object->zd_PosGet();
                core::Vec3 from{epos.x, epos.y, epos.z + 1.5f};
                const core::Vec3 eeye = e->eye(), oeye = owner_->eye();
                const f32 de = (oeye.y - eeye.y) * (oeye.y - eeye.y) + (oeye.x - eeye.x) * (oeye.x - eeye.x);
                const f32 dp = (oeye.y - from.y) * (oeye.y - from.y) + (oeye.x - from.x) * (oeye.x - from.x);

                if (de < dp) {
                    const f32 z0 = from.z;
                    from = eeye;
                    if (eeye.z - z0 < 0.1f) from.z = eeye.z + 0.1f;
                }

                if (!lineOfSight(from, oeye, *e, 0x801)) continue;
                zd_WeaponHit hit;
                hit.entity = e->handle();  // 0x1025C750
                zd_PafBodyPart bp;         // 0x10050600(kind, part, material, normal, 1, 1, 0)
                bp.flags = zd_PafBodyPart::flagsOf(kind, part, true);
                bp.normal = h->normal;
                bp.material = material;
                bp.count = 1;
                hit.parts.push_back(bp);
                hits.push_back(hit);
                entitiesThisShot_++;
                found = true;
            }

            if (r) phys.zd_ResultRelease(r);  // 0x10065940
            phys.zd_QueryParamsRelease(params);
            phys.zd_CapsuleSweepRelease(capsule);
        }
    }

    lastMatrix_ = m;
    lastValid_ = true;
    return found;
}

bool Weapon_Entity_HandToHand::pushHits(zd_WeaponHits& hits) {
    // 0x100676F0: while the weapon puppet's signal list 1001 is live
    bool found = false;
    if (!puppet_ || !puppet_->signalNow(0x3E9) || !zone_) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The zone's box in the weapon's object's frame: its back face's middle, its half extents
    core::Vec3 lp, lo, hi;
    ai.ZDE_LocalPosGet(zone_, &lp);
    ai.ZDE_GetMin(zone_, &lo);
    ai.ZDE_GetMax(zone_, &hi);
    const core::Vec3 mid{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
    const f32 halfDepth = std::fabs(hi.y - mid.y), radius = std::fabs(hi.z - mid.z),
              halfWidth = std::fabs(hi.x - mid.x);
    const core::Vec3 local{mid.x + lp.x, (mid.y - halfDepth) + lp.y, mid.z + lp.z};
    core::Mat4 m;

    object->zd_MatrixGetM44(&m);
    core::Vec3 x = row(m, 0), y = row(m, 1), z = row(m, 2);
    const core::Vec3 t = row(m, 3);
    const core::Vec3 start{y.x * local.y + x.x * local.x + z.x * local.z + t.x,
                           y.y * local.y + x.y * local.x + z.y * local.z + t.y,
                           y.z * local.y + x.z * local.x + z.z * local.z + t.z};

    // Turned by 90° about Y (X and Z in double, as cos / sin of π/2 rounded to floats), then
    // pitched by the holder's view pitch clamped to ±0.4 about the new X (its puppet's kind 0's
    // vt+0x104: the first person's +0x6A0, the third person's +0x6EC, another's 0, 0x1005E860)
    const f32 c90 = f32(std::cos(1.5707963705062866)), s90 = f32(std::sin(1.5707963705062866));
    const core::Vec3 x1{x.x * c90 - z.x * s90, x.y * c90 - z.y * s90, x.z * c90 - z.z * s90};
    const core::Vec3 z1{z.x * c90 + x.x * s90, z.y * c90 + x.y * s90, z.z * c90 + x.z * s90};
    f32 pitch = 0.0f;

    if (holder_ && holder_->puppet())
        if (const auto* p = dynamic_cast<const HumanPuppet*>(holder_->puppet()->puppetOfKind(0))) pitch = p->pitch();
    if (pitch - -0.4f < 0.0f) pitch = -0.4f;
    if (0.4f - pitch < 0.0f) pitch = 0.4f;
    const f32 cp = std::cos(pitch), sp = std::sin(pitch);
    const core::Vec3 y2{y.x * cp - x1.x * sp, y.y * cp - x1.y * sp, y.z * cp - x1.z * sp};
    (void)x1;
    physics::Interface& phys = *g_physics_Interface;
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
    physics::zd_CapsuleSweep* capsule = phys.zd_CapsuleSweepNew();
    const f32 length = halfDepth * 2.0f;

    capsule->zd_Set(&z1, radius, halfWidth, &start, &y2, length);
    lastSweep_ = {true, z1, start, y2, radius, halfWidth, length, 0};
    params->zd_IgnoreObject(puppet_->object);
    if (holder_ && holder_->puppet()) {
        if (Puppet* p = holder_->puppet()->puppetOfKind(1)) params->zd_IgnoreObject(p->object);
        if (Puppet* p = holder_->puppet()->puppetOfKind(2)) params->zd_IgnoreObject(p->object);
    }

    capsule->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* r = phys.zd_CastCapsuleSweepWorld(0, phys.zd_WorldGet(0), capsule, 5, params);
    phys.zd_QueriesRun(0);
    const i32 n = r ? r->zd_CountGet() : 0;
    lastSweep_.hits = n;
    std::vector<const void*> shapes;
    for (i32 i = 0; i < n; i++) {
        const physics::zd_CastHit* h = r->zd_HitGet(i);
        if (std::find(shapes.begin(), shapes.end(), h->zd_ShapeGet()) != shapes.end()) continue;
        shapes.push_back(h->zd_ShapeGet());
        const u8 kind = h->zd_BodyKindGet(), part = h->zd_ShapePartGet();
        const u32 material = h->zd_MaterialGet();
        Entity* e = zd_HitEntity(h->zd_ObjectGet());

        if (!e || !e->zd_HittableBy(9)) {
            if (!wallAllowed_) continue;

            // The first wall: its environment record (0x1005A450), then its body's impulse
            // (0x100681D3): the hit's body (+8) when it isn't static (its vt+0xC), the sweep's
            // direction (the pitched Y) × m_Effect_PafImpulse (+0x6C4) at the hit's point, as a
            // shot's, waking it (vt+0x34(1, 1, 1))
            zd_WeaponHit hit;
            hit.environment.push_back({u8(material), h->position, h->normal, 1});
            hits.push_back(hit);
            physics::zd_Body* body = h->zd_BodyGet();
            if (body && !body->zd_StaticIs()) {
                const core::Vec3 j{y2.x * effectPafImpulse_, y2.y * effectPafImpulse_, y2.z * effectPafImpulse_};
                const core::Vec3 at = h->position;
                body->zd_ImpulseApplyAt(&j, &at, true, true, true);
            }

            found = true;
            wallAllowed_ = false;
            continue;
        }

        bool seen = false;
        for (const zd_WeaponHit& x : hits)
            if (x.entity.get() == e) seen = true;
        if (seen) continue;
        if (part == 8 || part == 10) continue;  // (those body parts don't count)

        // The line of sight from 1.5 m up the entity to 1.5 m up the holder
        const core::Vec3 ep = e->object->zd_PosGet(), op = owner_->object->zd_PosGet();
        const core::Vec3 from{ep.x, ep.y, ep.z + 1.5f}, to{op.x, op.y, op.z + 1.5f};
        if (!lineOfSight(from, to, *e, 0x40801)) continue;
        zd_WeaponHit hit;
        hit.entity = e->handle();
        zd_PafBodyPart bp;
        bp.flags = zd_PafBodyPart::flagsOf(kind, part, true);
        bp.normal = h->normal;
        bp.material = material;
        bp.count = 1;
        hit.parts.push_back(bp);
        hits.push_back(hit);
        found = true;
    }

    if (r) phys.zd_ResultRelease(r);
    phys.zd_QueryParamsRelease(params);
    phys.zd_CapsuleSweepRelease(capsule);
    return found;
}

}  // namespace rabbids
