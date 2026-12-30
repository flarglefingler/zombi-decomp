#include <algorithm>
#include <cmath>

#include "Abi/Physics.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// Weapon_Entity's shots: what a weapon finds and places when the player presses the trigger. This file holds the
// hits at the press (Weapon_Entity::pressHits: the aim ray, the dispersion of the bullets and each bullet's ray with
// its penetration), the log the tools read them from (pressRecord, pressesTake), hitEntity (the entity behind a hit
// object) and trapPlace (the ground ray that puts a trap down).
// Was: weapon_entity_press_hits.cpp (the press), weapon_entity_trap.cpp (the trap).
// Specified by docs/gameplay/firearms.md 4.2 (the press); the trap's addresses are in its comments below.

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

constexpr u32 kPressRayMask = 0x50801;  // the press's rays' query mask
constexpr f32 kMissLength = 100.0f;     // 0x42C80000: a miss's point (not +0x4AC)
const Gear::Vec3 kMissNormal{0, 0, 1};  // DAT_1035C0E8: a miss's normal

// Modifier classes of OBJ_MDFGet: the skeleton, and MOTION (the body of a hit's kind)
constexpr i64 kSkeleton = 6;
constexpr i64 kMotion = 0x44;

// The body part of a zombie's head (the critical's)
constexpr u8 kHeadPart = 6;

// The weapon types whose pellets use the perk's dispersion factor with the precision perk
// (m_Dispersion_Factor_WithPerk): [I] the shotguns', by the comment of 0x10057B37
constexpr i32 kPelletTypeA = 0x10;
constexpr i32 kPelletTypeB = 2;
constexpr i32 kPelletTypeC = 0xF;

constexpr u8 kNoSurface = 0xFF;              // a hit record's surface sound id when there is none
constexpr u32 kNoMaterial = 0xFFFFFFFFu;     // an empty body-part record's sound id (-1)
constexpr i32 kRaysPerPenetration = 3;       // a bullet's ray takes round(+0x6B8) x 3 hits at most
constexpr f32 kDefaultPenetrationCost = 100.0f;  // a hit without a game material counts this much
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr f32 kTwoPi = 6.2831855f;

// The trap's ground ray (0x10055620's types 302/303)
constexpr u32 kTrapRayMask = 1;
constexpr f32 kTrapRayLength = 2.5f;      // metres down
constexpr f32 kTrapRayLift = 0.5f;        // metres above the owner's position the ray starts
constexpr f32 kTrapSizeMargin = 0.2f;     // the first DYN shape's size minus this is how far ahead it starts
constexpr f32 kTrapEpsilon = 1e-7f;       // [I] under it a vector counts as zero (the DLL's 1e-7 test)

Gear::Vec3 matrixRow(const Gear::Mat4& matrix, int row) {
    return {matrix.m[row * 4], matrix.m[row * 4 + 1], matrix.m[row * 4 + 2]};
}

std::vector<Weapon_Entity::Press>& presses() {
    static std::vector<Weapon_Entity::Press> log;
    return log;
}

// (x + 0.5 or x − 0.5, truncated: the DLL's rounding of a float to an int)
i32 roundHalfAway(f32 x) { return i32(x <= 0.0f ? x - 0.5f : x + 0.5f); }

// 0x10050600 on a hit's body-part list: the record's flags (1 | kind << 1 | part << 3, the bit 0
// `one`), material, normal, count (a bullet's order) and position (the offset from its body)
DamageInfoBodyPart bodyPart(u8 kind, u8 part, u32 material, Gear::Vec3 normal, i32 count, bool one, Gear::Vec3 offset) {
    DamageInfoBodyPart record;
    record.flags = DamageInfoBodyPart::flagsOf(kind, part, one);
    record.material = material;
    record.normal = normal;
    record.count = count;
    record.position = offset;

    return record;
}

// A pellet's direction: `dir` shifted by the draws along the aim's X (`right`) and Z (`up`) times the factor, then
// normalised twice (through the origin and back, as the DLL does)
Gear::Vec3 pelletDirection(const Gear::Vec3& dir, const Gear::Vec3& origin, const Gear::Vec3& right,
                           const Gear::Vec3& up, f32 drawX, f32 drawY, f32 factor) {
#pragma clang fp contract(off)
    const f32 vx = dir.x + right.x * drawX * factor + up.x * drawY * factor;
    const f32 vy = dir.y + right.y * drawX * factor + up.y * drawY * factor;
    const f32 vz = dir.z + right.z * drawX * factor + up.z * drawY * factor;
    const f32 inverseLength = 1.0f / std::sqrt(vy * vy + vx * vx + vz * vz);
    const Gear::Vec3 shifted{(vx * inverseLength + origin.x) - origin.x, (vy * inverseLength + origin.y) - origin.y,
                             (vz * inverseLength + origin.z) - origin.z};
    const f32 inverseShifted = 1.0f / std::sqrt(shifted.x * shifted.x + shifted.y * shifted.y + shifted.z * shifted.z);

    return {shifted.x * inverseShifted, shifted.y * inverseShifted, shifted.z * inverseShifted};
}

}  // namespace

Entity* hitEntity(OBJ* object) {
    // 0x1001AF10, else 0x10140E70's +0xBC
    if (!object) return nullptr;
    if (Entity* entity = instanceOf<Entity>(object)) return entity;
    if (Puppet* puppet = instanceOf<Puppet>(object)) return puppet->entity();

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
    const f32 precision =
        m_Precision_Automatic_ShootContinue
            ? g_AIFunctionTable->MTH_FloatCurve(m_Precision_Automatic_ShootContinue, automaticPrecisionX_)
            : 1.0f;

    openingAngle_ = (moving_ ? openingAngleMove_ : openingAngleIdle_) * precision;
#ifdef ZD_VR
    if (handSteady_) openingAngle_ = 0;
#endif
    const Gear::Vec3 first = dir;
    const f32 angle = openingAngle_ * kDegreesToRadians;
    press_.angle = openingAngle_;
    press_.tilt = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.tilt * angle, up);
    press_.roll = g_zd_RandomTable.next();
    dir = rotateCW(dir, press_.roll * kTwoPi, first);
}

void Weapon_Entity::pressHits(i32 index, WeaponHits& hits) {
    // 0x100576E0 (the attack's index isn't read). Left whole (about 170 lines) with its pragma: its steps (the aim
    // ray, each bullet's dispersion, ray and hits) share a dozen locals and the physics queries, and every cut
    // tried (the miss record, the body's offset) changed the stack layout or the vector/scalar split of the
    // offset's subtractions; only the pellet's direction (pelletDirection, with its own pragma) is cut out, which
    // compiles to the same float operations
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
    const Gear::Vec3 origin = matrixRow(aim_, 3);
    const Gear::Vec3 forward = matrixRow(aim_, 1);
    const Gear::Vec3 right = matrixRow(aim_, 0);
    const Gear::Vec3 up = matrixRow(aim_, 2);
    physics::QueryParams* aimParams = phys.queryParamsNew();
    physics::Ray* aimRay = phys.rayNew();
    const Gear::Vec3 aimDelta{forward.x * distanceMax_, forward.y * distanceMax_, forward.z * distanceMax_};

    aimRay->set(&origin, &aimDelta);
    aimParams->queryMaskSet(kPressRayMask, 0);
    if (holderObject_) aimParams->ignoreObject(holderObject_);
    physics::World* world = phys.worldGet(0);
    aimRay->commit();
    aimParams->commit();
    physics::Result* aimResult = phys.castRayWorld(0, world, aimRay, 1, aimParams);
    phys.queriesRun(0);
    if (!aimResult || aimResult->countGet() == 0) {
        aimPoint_ = {origin.x + forward.x * kMissLength, origin.y + forward.y * kMissLength,
                     origin.z + forward.z * kMissLength};
    } else {
        aimPoint_ = aimResult->hitGet(0)->position;
    }

    Gear::Vec3 dir = forward;
    dispersion(aimPoint_, dir, up);
    press_.origin = origin;
    press_.aim = forward;
    press_.aimPoint = aimPoint_;
    press_.dir = dir;

    physics::QueryParams* bulletParams = phys.queryParamsNew();
    physics::Ray* bulletRay = phys.rayNew();
    physics::Result* result = nullptr;
    const GMatManager* gmat = GMatManager::instance();
    bool entityHit = false;  // the statistics' (local_5)

    for (u32 projectile = 0; projectile < m_ProjectileCount_ByShot; projectile++) {
        Gear::Vec3 bulletDir = dir;

        // A pellet with its own offset (m_Dispersion_Offset; the shotguns'): its x and y each drawn
        // within ± m_Dispersion_HitPoint_Offset, along the aim's X and Z × m_Dispersion_Factor
        // (m_Dispersion_Factor_WithPerk, +0x2B0, for types 0x10, 2, 0xF with the precision perk:
        // +0x430 can be had and +0x434 on; or any type with the upgrade forced, +0x3D4: 0x10057B37),
        // normalised twice (through the origin and back, as the DLL does)
        if (projectile < m_Dispersion_Offset.size()) {
            const Gear::Vec3& offset = m_Dispersion_Offset[projectile];
            const f32 hitPointOffset = m_Dispersion_HitPoint_Offset;
            const f32 minX = offset.x - hitPointOffset;
            const f32 minY = offset.y - hitPointOffset;
            const f32 drawX = ((offset.x + hitPointOffset) - minX) * g_zd_RandomTable.next() + minX;
            const f32 drawY = ((offset.y + hitPointOffset) - minY) * g_zd_RandomTable.next() + minY;
            const WeaponPerkForUpdagrade::Entry& precision = m_MyWeaponPerk.perks[WeaponPerkForUpdagrade::kPrecision];
            const bool pellets =
                m_WeaponType == kPelletTypeA || m_WeaponType == kPelletTypeB || m_WeaponType == kPelletTypeC;
            const bool perk = (pellets && precision.canHave != 0 && precision.onWeapon) || m_MyWeaponPerk.forceUpgrade;
            const f32 factor = perk ? m_Dispersion_Factor_WithPerk : m_Dispersion_Factor;

            bulletDir = pelletDirection(dir, origin, right, up, drawX, drawY, factor);
        }

        // The bullet's ray: O → O + d × +0x4AC, round(+0x6B8) × 3 hits at most
        const Gear::Vec3 delta{bulletDir.x * distanceMax_, bulletDir.y * distanceMax_, bulletDir.z * distanceMax_};
        bulletRay->set(&origin, &delta);
        bulletParams->queryMaskSet(kPressRayMask, 0);
        if (holderObject_) bulletParams->ignoreObject(holderObject_);
        const i32 maxHits = roundHalfAway(penetratingPower_) * kRaysPerPenetration;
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
            const HitEnvironment miss{kNoSurface,
                                      {origin.x + bulletDir.x * kMissLength, origin.y + bulletDir.y * kMissLength,
                                       origin.z + bulletDir.z * kMissLength},
                                      kMissNormal,
                                      1};
            bool placed = false;

            for (WeaponHit& existing : hits)
                if (!existing.entity.get()) {  // 0x1025C190
                    existing.environment.push_back(miss);
                    placed = true;
                    break;
                }
            if (!placed) {
                WeaponHit missHit;  // 0x1004EF00
                missHit.environment.push_back(miss);
                hits.push_back(missHit);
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
            f32 coefficient = gmat ? gmat->penetratingCoef(hit->gameMaterialGet()) : kDefaultPenetrationCost;
            if (coefficient < 0.0f) coefficient = 1.0f;
            cost = coefficient + cost;
            count -= roundHalfAway(std::fabs(coefficient));
            if (penetratingPower_ <= cost) count = 0;
            const Gear::Vec3 normal = hit->normal;
            Entity* entity = hitEntity(obj);
            if (!obj || ai.OBJ_IsDying(obj) != 0) {
                // No object, or a dying one: an environment record {0xFF, the point, the normal, nth}
                WeaponHit environmentHit;
                environmentHit.environment.push_back({kNoSurface, pos, normal, nth});
                hits.push_back(environmentHit);

                continue;
            }

            // Its body (the MOTION component of the hit's kind, physics::Interface vt+0x2C, the
            // part's body, vt+0x84): the offset from it. (With the game flags' bits 6 and 12, the
            // network's, a null offset: [I] the flags are 0.) [I] The DLL doesn't test the body for
            // null; a hit without one here gets a null offset
            const u8 kind = hit->bodyKindGet();
            const u8 part = hit->shapePartGet();
            const u32 material = hit->materialGet();
            Gear::Vec3 bodyPosition = pos;

            if (MDF* motion = ai.OBJ_MDFGet(obj, kMotion, kind))
                if (physics::Entity* physicsEntity = phys.entityGet(motion))
                    if (physics::Body* body = physicsEntity->bodyGet(part)) body->positionGet(&bodyPosition);
            const Gear::Vec3 offset{pos.x - bodyPosition.x, pos.y - bodyPosition.y, pos.z - bodyPosition.z};

            // A plain zombie (a rabbids::BunnyActor, class 0xDDE20F06, without its specials' fields
            // +0xD26, +0x478, +0x4F8, +0xCD8, +0xCEC, +0xD24, tested inline at 0x100581F0) hit on
            // part 6 (the head): the critical (0x10053AA0) into +0x1F0
            if (const auto* bunny = dynamic_cast<const BunnyActor*>(entity);
                bunny && !bunny->special() && part == kHeadPart)
                critical(pos, &criticalBonus_);

            // The entity's hit entry: the one listed, or a new one (0x1025C750)
            WeaponHit* entry = nullptr;
            for (WeaponHit& existing : hits)
                if (existing.entity.get() == entity) {
                    entry = &existing;
                    break;
                }
            const bool alreadyListed = entry != nullptr;
            if (!alreadyListed) {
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
            const bool hasBody = alreadyListed ? ai.OBJ_MDFGet(obj, kSkeleton, 0) != nullptr
                                               : ai.OBJ_MDFGet(obj, kMotion, kind) != nullptr;
            entry->parts.push_back(hasBody ? bodyPart(kind, part, material, normal, nth, true, offset)
                                           : bodyPart(0, 0, kNoMaterial, normal, nth, false, Gear::Vec3{}));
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
    phys.queryParamsRelease(aimParams);
    phys.rayRelease(aimRay);
}

void Weapon_Entity::pressRecord(const Press& press) { presses().push_back(press); }

std::vector<Weapon_Entity::Press> Weapon_Entity::pressesTake() {
    std::vector<Press> taken = std::move(presses());
    presses().clear();
    return taken;
}

void Weapon_Entity::trapPlace() {
    // 0x10055620's types 302/303: a 2.5 m ground ray, half a metre above the owner's
    // kind-0 puppet, ahead by its first DYN shape's size minus 0.2 m. Mask 1, context/world 0.
    Puppet* ownerPuppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!ownerPuppet) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 from = ownerPuppet->object->posGet();
    if (ownerPuppet->dyn()) {
        const f32 size = ai.DYN_ZDMSizeGet(ownerPuppet->dyn(), 0) - kTrapSizeMargin;
        const Gear::Vec3 forward = ownerPuppet->object->sightGet();
        from.x += forward.x * size;
        from.y += forward.y * size;
        from.z += forward.z * size;
    }

    from.z += kTrapRayLift;
    const Gear::Vec3 delta{0, 0, -kTrapRayLength};
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();

    ray->set(&from, &delta);
    params->queryMaskSet(kTrapRayMask, 0);
    if (holderObject_) params->ignoreObject(holderObject_);
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);

    if (result && result->countGet() > 0) {
        const physics::CastHit* hit = result->hitGet(0);
        const Gear::Vec3 position = hit->position;
        if (std::fabs(position.x) > kTrapEpsilon || std::fabs(position.y) > kTrapEpsilon ||
            std::fabs(position.z) > kTrapEpsilon) {
            // 0x10051DD0: copy at the hit, keep its sight while turning its banking to the
            // normal, apply/render and parent it to the hit object. The function returns 1
            // even without a projectile template/copy; the caller still counts the shot.
            OBJ* model = m_Projectile_Obj ? g_ai_EngineInterface->objectGet(m_Projectile_Obj) : nullptr;
            OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &position) : nullptr;
            placedTrap_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            if (copy) {
                const Gear::Vec3 normal = hit->normal;
                const Gear::Vec3 sight = copy->sightGet();
                if (std::fabs(normal.x) > kTrapEpsilon || std::fabs(normal.y) > kTrapEpsilon ||
                    std::fabs(normal.z) > kTrapEpsilon)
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
