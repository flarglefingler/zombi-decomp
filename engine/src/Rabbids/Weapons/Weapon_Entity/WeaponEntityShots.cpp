#include <algorithm>
#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// WeaponEntityShots (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   weapon_entity_press_hits.cpp                  (no class of its own)
//   weapon_entity_trap.cpp                        (no class of its own)

namespace Rabbids {

// rabbids::Weapon_Entity's hits at the press (vt+0x144, 0x100576E0) and their dispersion
// (0x10057530): what a fire-arm with m_ComputePafOnShoot (the Browning) finds when the weapon
// controller takes the press (0x100F1A90), before the shot's behaviour runs. Two rays of world 0
// through physics::Interface (vt+0x84, mask 0x50801, the holder's first-person puppet's object
// ignored): the aim ray from the aim matrix's origin (the camera) along its view to its point, the
// view turned at random inside the cone, then per projectile the bullet's ray, several hits nearest
// first, each object once, penetrating while the game materials' coefficients (GMatManager,
// 0x102A9020) add up to less than the weapon's power. docs/gameplay/firearms.md 4.2.
namespace {

constexpr u32 kMask = 0x50801;  // the press's rays' query mask
constexpr f32 kMissLength = 100.0f;  // 0x42C80000: a miss's point (not +0x4AC)
const Gear::Vec3 kUp{0, 0, 1};       // DAT_1035C0E8: a miss's normal

Gear::Vec3 row(const Gear::Mat4& m, int r) { return {m.m[r * 4], m.m[r * 4 + 1], m.m[r * 4 + 2]}; }

std::vector<Weapon_Entity::Press>& presses() {
    static std::vector<Weapon_Entity::Press> p;
    return p;
}

// (x + 0.5 or x − 0.5, truncated: the DLL's rounding of a float to an int)
i32 roundHalfAway(f32 x) { return i32(x <= 0.0f ? x - 0.5f : x + 0.5f); }

// 0x10050600 on a hit's body-part list: the record's flags (1 | kind << 1 | part << 3, the bit 0
// `one`), material, normal, count (a bullet's order) and position (the offset from its body)
DamageInfoBodyPart bodyPart(u8 kind, u8 part, u32 material, Gear::Vec3 normal, i32 count, bool one, Gear::Vec3 offset) {
    DamageInfoBodyPart p;
    p.flags = DamageInfoBodyPart::flagsOf(kind, part, one);
    p.material = material;
    p.normal = normal;
    p.count = count;
    p.position = offset;

    return p;
}

}  // namespace

Entity* hitEntity(OBJ* o) {
    // 0x1001AF10, else 0x10140E70's +0xBC
    if (!o) return nullptr;
    if (Entity* e = instanceOf<Entity>(o)) return e;
    if (Puppet* p = instanceOf<Puppet>(o)) return p->entity();

    return nullptr;
}

void Weapon_Entity::dispersion(Gear::Vec3 point, Gear::Vec3& dir, Gear::Vec3 up) {
    // 0x10057530: the half-angle (+0x5CC) the move's or the idle's opening angle, times
    // m_Precision_Automatic_ShootContinue at the precision's x (+0x5E0) when it has one; (+0x628,
    // tan of it times the view's components by the aim point's offset: no reader, not kept); `dir`
    // turned (FUN_103016D0 -> 0x10301500) about `up` by a draw × the angle, then about the first
    // `dir` by a draw × 2π
#pragma clang fp contract(off)
    (void)point;
    const f32 k = m_Precision_Automatic_ShootContinue
                      ? g_AIFunctionTable->MTH_FloatCurve(m_Precision_Automatic_ShootContinue, automaticPrecisionX_)
                      : 1.0f;
    openingAngle_ = (moving_ ? openingAngleMove_ : openingAngleIdle_) * k;
    const Gear::Vec3 first = dir;
    const f32 a = openingAngle_ * 0.017453292f;
    press_.angle = openingAngle_;
    press_.tilt = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.tilt * a, up);
    press_.roll = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.roll * 6.2831855f, first);
}

void Weapon_Entity::pressHits(i32 index, WeaponHits& hits) {
    // 0x100576E0 (the attack's index isn't read)
#pragma clang fp contract(off)
    (void)index;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    criticalBonus_ = 0.0f;  // +0x1F0
    hits.clear();
    press_ = Press{};
    press_.weapon = this;

    // The aim ray: from the aim matrix's origin (+0x544) along its view (+0x524) × +0x4AC, one hit;
    // its point (+0x61C), or 100 m along the view
    const Gear::Vec3 o = row(aim_, 3), f = row(aim_, 1), r = row(aim_, 0), u = row(aim_, 2);
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();
    const Gear::Vec3 aimDelta{f.x * distanceMax_, f.y * distanceMax_, f.z * distanceMax_};

    ray->set(&o, &aimDelta);
    params->queryMaskSet(kMask, 0);
    if (holderObject_) params->ignoreObject(holderObject_);
    physics::World* world = phys.worldGet(0);
    ray->commit();
    params->commit();
    physics::Result* aimResult = phys.castRayWorld(0, world, ray, 1, params);
    phys.queriesRun(0);
    if (!aimResult || aimResult->countGet() == 0)
        aimPoint_ = {o.x + f.x * kMissLength, o.y + f.y * kMissLength, o.z + f.z * kMissLength};
    else
        aimPoint_ = aimResult->hitGet(0)->position;
    Gear::Vec3 dir = f;
    dispersion(aimPoint_, dir, u);
    press_.origin = o;
    press_.aim = f;
    press_.aimPoint = aimPoint_;
    press_.dir = dir;

    physics::QueryParams* bulletParams = phys.queryParamsNew();
    physics::Ray* bulletRay = phys.rayNew();
    physics::Result* result = nullptr;
    const GMatManager* gmat = GMatManager::instance();
    bool entityHit = false;  // the statistics' (local_5)

    for (u32 projectile = 0; projectile < m_ProjectileCount_ByShot; projectile++) {
        Gear::Vec3 d = dir;

        // A pellet with its own offset (m_Dispersion_Offset; the shotguns'): its x and y each drawn
        // within ± m_Dispersion_HitPoint_Offset, along the aim's X and Z × m_Dispersion_Factor
        // (m_Dispersion_Factor_WithPerk, +0x2B0, for types 0x10, 2, 0xF with the precision perk:
        // +0x430 can be had and +0x434 on; or any type with the upgrade forced, +0x3D4: 0x10057B37),
        // normalised twice (through the origin and back, as the DLL does)
        if (projectile < m_Dispersion_Offset.size()) {
            const Gear::Vec3& off = m_Dispersion_Offset[projectile];
            const f32 h = m_Dispersion_HitPoint_Offset;
            const f32 x0 = off.x - h, y0 = off.y - h;
            const f32 fx = ((off.x + h) - x0) * g_zd_RandomTable.next() + x0;
            const f32 fy = ((off.y + h) - y0) * g_zd_RandomTable.next() + y0;
            const WeaponPerkForUpdagrade::Entry& precision = m_MyWeaponPerk.perks[WeaponPerkForUpdagrade::kPrecision];
            const bool pellets = m_WeaponType == 0x10 || m_WeaponType == 2 || m_WeaponType == 0xF;
            const bool perk = (pellets && precision.canHave != 0 && precision.onWeapon) || m_MyWeaponPerk.forceUpgrade;
            const f32 k = perk ? m_Dispersion_Factor_WithPerk : m_Dispersion_Factor;
            const f32 vx = dir.x + r.x * fx * k + u.x * fy * k;
            const f32 vy = dir.y + r.y * fx * k + u.y * fy * k;
            const f32 vz = dir.z + r.z * fx * k + u.z * fy * k;
            const f32 inv = 1.0f / std::sqrt(vy * vy + vx * vx + vz * vz);
            const Gear::Vec3 w{(vx * inv + o.x) - o.x, (vy * inv + o.y) - o.y, (vz * inv + o.z) - o.z};
            const f32 inv2 = 1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z);

            d = {w.x * inv2, w.y * inv2, w.z * inv2};
        }

        // The bullet's ray: O → O + d × +0x4AC, round(+0x6B8) × 3 hits at most
        const Gear::Vec3 delta{d.x * distanceMax_, d.y * distanceMax_, d.z * distanceMax_};
        bulletRay->set(&o, &delta);
        bulletParams->queryMaskSet(kMask, 0);
        if (holderObject_) bulletParams->ignoreObject(holderObject_);
        const i32 maxHits = roundHalfAway(penetratingPower_) * 3;
        bulletRay->commit();
        bulletParams->commit();
        if (result) phys.resultRelease(result);
        result = phys.castRayWorld(0, world, bulletRay, maxHits, bulletParams);
        phys.queriesRun(0);
        i32 count = result ? result->countGet() : 0;
        press_.rayHits = count;

        if (count < 1) {
            // A miss: a record {0xFF, 100 m along d, up, order 1} for the first hit entry without an
            // entity, or a new one
            const HitEnvironment miss{
                0xFF, {o.x + d.x * kMissLength, o.y + d.y * kMissLength, o.z + d.z * kMissLength}, kUp, 1};
            bool done = false;
            for (WeaponHit& h : hits)
                if (!h.entity.get()) {  // 0x1025C190
                    h.environment.push_back(miss);
                    done = true;
                    break;
                }
            if (!done) {
                WeaponHit h;  // 0x1004EF00
                h.environment.push_back(miss);
                hits.push_back(h);
            }

            continue;
        }

        // The hits nearest first, each object once; its order (`nth`) the objects met before it
        std::vector<OBJ*> objects;
        f32 cost = 0.0f;
        for (i32 k = 0; k < count; k++) {
            const physics::CastHit* hit = result->hitGet(k);
            const Gear::Vec3 pos = hit->position;
            OBJ* obj = hit->objectGet();

            if (std::find(objects.begin(), objects.end(), obj) != objects.end()) continue;
            const i32 nth = i32(objects.size());
            objects.push_back(obj);

            // Its penetrating coefficient (a negative one counts 1): the count of hits left loses its
            // rounded magnitude, and the cost reaching the power ends the ray after this hit
            f32 c = gmat ? gmat->penetratingCoef(hit->gameMaterialGet()) : 100.0f;
            if (c < 0.0f) c = 1.0f;
            cost = c + cost;
            count -= roundHalfAway(std::fabs(c));
            if (penetratingPower_ <= cost) count = 0;
            const Gear::Vec3 normal = hit->normal;
            Entity* entity = hitEntity(obj);
            if (!obj || ai.OBJ_IsDying(obj) != 0) {
                // No object, or a dying one: an environment record {0xFF, the point, the normal, nth}
                WeaponHit h;
                h.environment.push_back({0xFF, pos, normal, nth});
                hits.push_back(h);

                continue;
            }

            // Its body (the MOTION component of the hit's kind, physics::Interface vt+0x2C, the
            // part's body, vt+0x84): the offset from it. (With the game flags' bits 6 and 12, the
            // network's, a null offset: [I] the flags are 0.) [I] The DLL doesn't test the body for
            // null; a hit without one here gets a null offset
            const u8 kind = hit->bodyKindGet(), part = hit->shapePartGet();
            const u32 material = hit->materialGet();
            Gear::Vec3 bp = pos;

            if (MDF* motion = ai.OBJ_MDFGet(obj, 0x44, kind))
                if (physics::Entity* e = phys.entityGet(motion))
                    if (physics::Body* b = e->bodyGet(part)) b->positionGet(&bp);
            const Gear::Vec3 offset{pos.x - bp.x, pos.y - bp.y, pos.z - bp.z};

            // A plain zombie (a rabbids::BunnyActor, class 0xDDE20F06, without its specials' fields
            // +0xD26, +0x478, +0x4F8, +0xCD8, +0xCEC, +0xD24, tested inline at 0x100581F0) hit on
            // part 6 (the head): the critical (0x10053AA0) into +0x1F0
            if (const auto* z = dynamic_cast<const BunnyActor*>(entity); z && !z->special() && part == 6)
                critical(pos, &criticalBonus_);

            // The entity's hit entry: the one listed, or a new one (0x1025C750)
            WeaponHit* entry = nullptr;
            for (WeaponHit& h : hits)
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
                                       : bodyPart(0, 0, 0xFFFFFFFFu, normal, nth, false, Gear::Vec3{}));
        }
    }

    // (The statistics: the game manager's +0x60 +0x204 for a press that reached an entity, else
    // +0x208: [I] not mirrored)
    (void)entityHit;
    press_.criticalBonus = criticalBonus_;
    press_.hits = hits;
    pressRecord(press_);
    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(bulletParams);
    phys.rayRelease(bulletRay);
    if (aimResult) phys.resultRelease(aimResult);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

void Weapon_Entity::pressRecord(const Press& press) { presses().push_back(press); }

std::vector<Weapon_Entity::Press> Weapon_Entity::pressesTake() {
    std::vector<Press> p = std::move(presses());
    presses().clear();
    return p;
}

void Weapon_Entity::trapPlace() {
    // 0x10055620's types 302/303: a 2.5 m ground ray, half a metre above the owner's
    // kind-0 puppet, ahead by its first DYN shape's size minus 0.2 m. Mask 1, context/world 0.
    auto* puppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!puppet) return;
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 from = puppet->object->posGet();
    if (puppet->dyn()) {
        const f32 size = ai.DYN_ZDMSizeGet(puppet->dyn(), 0) - .2f;
        const auto forward = puppet->object->sightGet();
        from.x += forward.x * size;
        from.y += forward.y * size;
        from.z += forward.z * size;
    }

    from.z += .5f;
    const Gear::Vec3 delta{0, 0, -2.5f};
    auto& phys = *g_physics_Interface;
    auto* params = phys.queryParamsNew();
    auto* ray = phys.rayNew();

    ray->set(&from, &delta);
    params->queryMaskSet(1, 0);
    if (holderObject_) params->ignoreObject(holderObject_);
    ray->commit();
    params->commit();
    auto* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (result && result->countGet() > 0) {
        const auto* hit = result->hitGet(0);
        const auto pos = hit->position;
        if (std::fabs(pos.x) > 1e-7f || std::fabs(pos.y) > 1e-7f || std::fabs(pos.z) > 1e-7f) {
            // 0x10051DD0: copy at the hit, keep its sight while turning its banking to the
            // normal, apply/render and parent it to the hit object. The function returns 1
            // even without a projectile template/copy; the caller still counts the shot.
            OBJ* model = m_Projectile_Obj ? g_ai_EngineInterface->objectGet(m_Projectile_Obj) : nullptr;
            OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &pos) : nullptr;
            placedTrap_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            if (copy) {
                const auto normal = hit->normal, sight = copy->sightGet();
                if (std::fabs(normal.x) > 1e-7f || std::fabs(normal.y) > 1e-7f || std::fabs(normal.z) > 1e-7f)
                    copy->bankingSightSet(&normal, &sight);
                ai.OBJ_ControlApplySet(copy, 1);
                ai.OBJ_ControlRenderSet(copy, 1);
                if (OBJ* parent = hit->objectGet()) ai.OBJ_HieSetFather(copy, parent);
            }

            shotCounted();
        }
    }

    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}

}  // namespace Rabbids
