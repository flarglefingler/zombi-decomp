// rabbids::Weapon_Entity's hits at the press (vt+0x144, 0x100576E0) and their dispersion
// (0x10057530): what a fire-arm with m_ComputePafOnShoot (the Browning) finds when the weapon
// controller takes the press (0x100F1A90), before the shot's behaviour runs. Two rays of world 0
// through physics::Interface (vt+0x84, mask 0x50801, the holder's first-person puppet's object
// ignored): the aim ray from the aim matrix's origin (the camera) along its view to its point, the
// view turned at random inside the cone, then per projectile the bullet's ray, several hits nearest
// first, each object once, penetrating while the game materials' coefficients (GMatManager,
// 0x102A9020) add up to less than the weapon's power. docs/gameplay/firearms.md 4.2.

#include <algorithm>
#include <cmath>

#include "abi/physics.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/managers/gmat_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"
#include "rabbids/random.h"
#include "rabbids/vector.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {

constexpr u32 kMask = 0x50801;  // the press's rays' query mask
constexpr f32 kMissLength = 100.0f;  // 0x42C80000: a miss's point (not +0x4AC)
const core::Vec3 kUp{0, 0, 1};       // DAT_1035C0E8: a miss's normal

core::Vec3 row(const core::Mat4& m, int r) { return {m.m[r * 4], m.m[r * 4 + 1], m.m[r * 4 + 2]}; }

std::vector<Weapon_Entity::zd_Press>& presses() {
    static std::vector<Weapon_Entity::zd_Press> p;
    return p;
}

// (x + 0.5 or x − 0.5, truncated: the DLL's rounding of a float to an int)
i32 roundHalfAway(f32 x) { return i32(x <= 0.0f ? x - 0.5f : x + 0.5f); }

// 0x10050600 on a hit's body-part list: the record's flags (1 | kind << 1 | part << 3, the bit 0
// `one`), material, normal, count (a bullet's order) and position (the offset from its body)
zd_PafBodyPart bodyPart(u8 kind, u8 part, u32 material, core::Vec3 normal, i32 count, bool one, core::Vec3 offset) {
    zd_PafBodyPart p;
    p.flags = zd_PafBodyPart::flagsOf(kind, part, one);
    p.material = material;
    p.normal = normal;
    p.count = count;
    p.position = offset;

    return p;
}

}  // namespace

Entity* zd_HitEntity(zd_OBJ* o) {
    // 0x1001AF10, else 0x10140E70's +0xBC
    if (!o) return nullptr;
    if (Entity* e = instanceOf<Entity>(o)) return e;
    if (Puppet* p = instanceOf<Puppet>(o)) return p->entity();

    return nullptr;
}

void Weapon_Entity::dispersion(core::Vec3 point, core::Vec3& dir, core::Vec3 up) {
    // 0x10057530: the half-angle (+0x5CC) the move's or the idle's opening angle, times
    // m_Precision_Automatic_ShootContinue at the precision's x (+0x5E0) when it has one; (+0x628,
    // tan of it times the view's components by the aim point's offset: no reader, not kept); `dir`
    // turned (FUN_103016D0 -> 0x10301500) about `up` by a draw × the angle, then about the first
    // `dir` by a draw × 2π
#pragma clang fp contract(off)
    (void)point;
    const f32 k =
        precisionAutomatic_ ? g_AIFunctionTable->MTH_FloatCurve(precisionAutomatic_, automaticPrecisionX_) : 1.0f;
    openingAngle_ = (moving_ ? openingAngleMove_ : openingAngleIdle_) * k;
    const core::Vec3 first = dir;
    const f32 a = openingAngle_ * 0.017453292f;
    press_.angle = openingAngle_;
    press_.tilt = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.tilt * a, up);
    press_.roll = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.roll * 6.2831855f, first);
}

void Weapon_Entity::pressHits(i32 index, zd_WeaponHits& hits) {
    // 0x100576E0 (the attack's index isn't read)
#pragma clang fp contract(off)
    (void)index;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    criticalBonus_ = 0.0f;  // +0x1F0
    hits.clear();
    press_ = zd_Press{};
    press_.weapon = this;

    // The aim ray: from the aim matrix's origin (+0x544) along its view (+0x524) × +0x4AC, one hit;
    // its point (+0x61C), or 100 m along the view
    const core::Vec3 o = row(aim_, 3), f = row(aim_, 1), r = row(aim_, 0), u = row(aim_, 2);
    physics::zd_QueryParams* params = phys.zd_QueryParamsNew();
    physics::zd_Ray* ray = phys.zd_RayNew();
    const core::Vec3 aimDelta{f.x * distanceMax_, f.y * distanceMax_, f.z * distanceMax_};

    ray->zd_Set(&o, &aimDelta);
    params->zd_QueryMaskSet(kMask, 0);
    if (holderObject_) params->zd_IgnoreObject(holderObject_);
    physics::zd_World* world = phys.zd_WorldGet(0);
    ray->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* aimResult = phys.zd_CastRayWorld(0, world, ray, 1, params);
    phys.zd_QueriesRun(0);
    if (!aimResult || aimResult->zd_CountGet() == 0)
        aimPoint_ = {o.x + f.x * kMissLength, o.y + f.y * kMissLength, o.z + f.z * kMissLength};
    else
        aimPoint_ = aimResult->zd_HitGet(0)->position;
    core::Vec3 dir = f;
    dispersion(aimPoint_, dir, u);
    press_.origin = o;
    press_.aim = f;
    press_.aimPoint = aimPoint_;
    press_.dir = dir;

    physics::zd_QueryParams* bulletParams = phys.zd_QueryParamsNew();
    physics::zd_Ray* bulletRay = phys.zd_RayNew();
    physics::zd_Result* result = nullptr;
    const GMatManager* gmat = GMatManager::instance();
    bool entityHit = false;  // the statistics' (local_5)

    for (u32 projectile = 0; projectile < projectileCountByShot_; projectile++) {
        core::Vec3 d = dir;

        // A pellet with its own offset (m_Dispersion_Offset; the shotguns'): its x and y each drawn
        // within ± m_Dispersion_HitPoint_Offset, along the aim's X and Z × m_Dispersion_Factor
        // (m_Dispersion_Factor_WithPerk, +0x2B0, for types 0x10, 2, 0xF with the precision perk:
        // +0x430 can be had and +0x434 on; or any type with the upgrade forced, +0x3D4: 0x10057B37),
        // normalised twice (through the origin and back, as the DLL does)
        if (projectile < dispersionOffsets_.size()) {
            const core::Vec3& off = dispersionOffsets_[projectile];
            const f32 h = dispersionHitPointOffset_;
            const f32 x0 = off.x - h, y0 = off.y - h;
            const f32 fx = ((off.x + h) - x0) * g_zd_RandomTable.next() + x0;
            const f32 fy = ((off.y + h) - y0) * g_zd_RandomTable.next() + y0;
            const WeaponPerkForUpdagrade::Entry& precision = perks_.perks[WeaponPerkForUpdagrade::kPrecision];
            const bool pellets = weaponType_ == 0x10 || weaponType_ == 2 || weaponType_ == 0xF;
            const bool perk = (pellets && precision.canHave != 0 && precision.onWeapon) || perks_.forceUpgrade;
            const f32 k = perk ? dispersionFactorPerk_ : dispersionFactor_;
            const f32 vx = dir.x + r.x * fx * k + u.x * fy * k;
            const f32 vy = dir.y + r.y * fx * k + u.y * fy * k;
            const f32 vz = dir.z + r.z * fx * k + u.z * fy * k;
            const f32 inv = 1.0f / std::sqrt(vy * vy + vx * vx + vz * vz);
            const core::Vec3 w{(vx * inv + o.x) - o.x, (vy * inv + o.y) - o.y, (vz * inv + o.z) - o.z};
            const f32 inv2 = 1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);

            d = {w.x * inv2, w.y * inv2, w.z * inv2};
        }

        // The bullet's ray: O → O + d × +0x4AC, round(+0x6B8) × 3 hits at most
        const core::Vec3 delta{d.x * distanceMax_, d.y * distanceMax_, d.z * distanceMax_};
        bulletRay->zd_Set(&o, &delta);
        bulletParams->zd_QueryMaskSet(kMask, 0);
        if (holderObject_) bulletParams->zd_IgnoreObject(holderObject_);
        const i32 maxHits = roundHalfAway(penetratingPower_) * 3;
        bulletRay->zd_Commit();
        bulletParams->zd_Commit();
        if (result) phys.zd_ResultRelease(result);
        result = phys.zd_CastRayWorld(0, world, bulletRay, maxHits, bulletParams);
        phys.zd_QueriesRun(0);
        i32 count = result ? result->zd_CountGet() : 0;
        press_.rayHits = count;

        if (count < 1) {
            // A miss: a record {0xFF, 100 m along d, up, order 1} for the first hit entry without an
            // entity, or a new one
            const zd_HitEnvironment miss{
                0xFF, {o.x + d.x * kMissLength, o.y + d.y * kMissLength, o.z + d.z * kMissLength}, kUp, 1};
            bool done = false;
            for (zd_WeaponHit& h : hits)
                if (!h.entity.get()) {  // 0x1025C190
                    h.environment.push_back(miss);
                    done = true;
                    break;
                }
            if (!done) {
                zd_WeaponHit h;  // 0x1004EF00
                h.environment.push_back(miss);
                hits.push_back(h);
            }

            continue;
        }

        // The hits nearest first, each object once; its order (`nth`) the objects met before it
        std::vector<zd_OBJ*> objects;
        f32 cost = 0.0f;
        for (i32 k = 0; k < count; k++) {
            const physics::zd_CastHit* hit = result->zd_HitGet(k);
            const core::Vec3 pos = hit->position;
            zd_OBJ* obj = hit->zd_ObjectGet();

            if (std::find(objects.begin(), objects.end(), obj) != objects.end()) continue;
            const i32 nth = i32(objects.size());
            objects.push_back(obj);

            // Its penetrating coefficient (a negative one counts 1): the count of hits left loses its
            // rounded magnitude, and the cost reaching the power ends the ray after this hit
            f32 c = gmat ? gmat->penetratingCoef(hit->zd_GameMaterialGet()) : 100.0f;
            if (c < 0.0f) c = 1.0f;
            cost = c + cost;
            count -= roundHalfAway(std::fabs(c));
            if (penetratingPower_ <= cost) count = 0;
            const core::Vec3 normal = hit->normal;
            Entity* entity = zd_HitEntity(obj);
            if (!obj || ai.OBJ_IsDying(obj) != 0) {
                // No object, or a dying one: an environment record {0xFF, the point, the normal, nth}
                zd_WeaponHit h;
                h.environment.push_back({0xFF, pos, normal, nth});
                hits.push_back(h);

                continue;
            }

            // Its body (the MOTION component of the hit's kind, physics::Interface vt+0x2C, the
            // part's body, vt+0x84): the offset from it. (With the game flags' bits 6 and 12, the
            // network's, a null offset: [I] the flags are 0.) [I] The DLL doesn't test the body for
            // null; a hit without one here gets a null offset
            const u8 kind = hit->zd_BodyKindGet(), part = hit->zd_ShapePartGet();
            const u32 material = hit->zd_MaterialGet();
            core::Vec3 bp = pos;

            if (zd_MDF* motion = ai.OBJ_MDFGet(obj, 0x44, kind))
                if (physics::zd_Entity* e = phys.zd_EntityGet(motion))
                    if (physics::zd_Body* b = e->zd_BodyGet(part)) b->zd_PositionGet(&bp);
            const core::Vec3 offset{pos.x - bp.x, pos.y - bp.y, pos.z - bp.z};

            // A plain zombie (a rabbids::BunnyActor, class 0xDDE20F06, without its specials' fields
            // +0xD26, +0x478, +0x4F8, +0xCD8, +0xCEC, +0xD24, tested inline at 0x100581F0) hit on
            // part 6 (the head): the critical (0x10053AA0) into +0x1F0
            if (const auto* z = dynamic_cast<const BunnyActor*>(entity); z && !z->special() && part == 6)
                critical(pos, &criticalBonus_);

            // The entity's hit entry: the one listed, or a new one (0x1025C750)
            zd_WeaponHit* entry = nullptr;
            for (zd_WeaponHit& h : hits)
                if (h.entity.get() == entity) {
                    entry = &h;
                    break;
                }
            const bool listed = entry != nullptr;
            if (!listed) {
                hits.emplace_back();
                entry = &hits.back();
                if (entity) entry->entity = entity->handle();
            }

            if (!entity) {
                // No entity: an environment record {the surface's sound id, the point, the normal, nth}
                entry->environment.push_back({u8(material), pos, normal, nth});
                continue;
            }

            entityHit = true;

            // A body-part record (0x10050600) {kind, part, sound id, normal, nth, 1, the offset}, or an
            // empty one {0, 0, −1, normal, nth, 0, none} when the object has no MOTION component of
            // that kind (a new entry; a listed one tests for a skeleton instead, class 6 index 0)
            const bool has = listed ? ai.OBJ_MDFGet(obj, 6, 0) != nullptr : ai.OBJ_MDFGet(obj, 0x44, kind) != nullptr;
            entry->parts.push_back(has ? bodyPart(kind, part, material, normal, nth, true, offset)
                                       : bodyPart(0, 0, 0xFFFFFFFFu, normal, nth, false, core::Vec3{}));
        }
    }

    // (The statistics: the game manager's +0x60 +0x204 for a press that reached an entity, else
    // +0x208: [I] not mirrored)
    (void)entityHit;
    press_.criticalBonus = criticalBonus_;
    press_.hits = hits;
    zd_PressRecord(press_);
    if (result) phys.zd_ResultRelease(result);
    phys.zd_QueryParamsRelease(bulletParams);
    phys.zd_RayRelease(bulletRay);
    if (aimResult) phys.zd_ResultRelease(aimResult);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);
}

void Weapon_Entity::zd_PressRecord(const zd_Press& press) { presses().push_back(press); }

std::vector<Weapon_Entity::zd_Press> Weapon_Entity::zd_PressesTake() {
    std::vector<zd_Press> p = std::move(presses());
    presses().clear();
    return p;
}

}  // namespace rabbids
