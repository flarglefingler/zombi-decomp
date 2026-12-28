#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Puppet.h"
#include "Abi/Physics.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Puppet/Puppet.h"

// Weapon_Entity_HandToHand: the melee weapon (the cricket bat, the shovel, the nailed bat) and the player's
// "front kick" push, registered as rabbids::Weapon_Entity_HandToHand (hash 0x8DC4D4DC). This file holds its
// constructor and its virtual overrides (init, arming, the strike's action and speed, the paf that a hit
// sends) and its two hit tests: the capsule swept along the weapon puppet's bone for the primary attack, and the
// capsule swept from the zone for the push. Both sweeps go through physics::Interface (docs/deviations.md T37 for
// the stand-in that answers them).
// Was: weapon_entity_hand_to_hand.cpp (the class), weapon_entity_hand_to_hand_sweeps.cpp (the two sweeps).
// Specified by docs/gameplay/melee.md 2-5 (the sweeps: 4.2, 4.3), docs/gameplay/gore.md 6.2 (the miss's impact).

namespace Rabbids {

namespace {

// Modifier classes of OBJ_MDFGet
constexpr i64 kVisual = 3;
constexpr i64 kZone = 0x13;

// The actions of attack 0 (shootAction, actionSpeed): the strike, its win variant, and the downward strike
// (the "front" one) with its win variant
constexpr i32 kStrike = 0x28;
constexpr i32 kStrikeWin = 0x29;
constexpr i32 kStrikeFront = 0x37;
constexpr i32 kStrikeFrontWin = 0x38;

// [I] The query filters queued by SCR_AddFilter (exe 0x667E20) before the downward strike's zone overlap
// (0x10065F00): the ids and the arguments are the DLL's, their meaning is not traced (the names say what they are
// used for here)
constexpr i64 kFilterClass = 0x10000;
constexpr i64 kFilterClassArgument = 0x13;
constexpr i64 kFilterClassB = 0x90001;
constexpr i64 kFilterClassBArgument = 0xD;
constexpr i64 kFilterIgnoreObjects = 0xA0000;

constexpr i32 kMaxZoneObjects = 5;  // the objects ZDE_OverlapSnPBvBvGetAllObj may return

// The holder looks down when the view's pitch is under this
constexpr f32 kLookDownPitch = -0.5f;

// The signal list of the weapon puppet (and of the holder's puppet) that is live while the swing can hit
// (vt+0x64, signal list 1001)
constexpr i64 kSwingSignalList = 0x3E9;

// Melee weapon types an entity must be hittable by (vt+0xD0, every class answers true: 0x10201320), and the push's
constexpr i32 kMeleeHitTypeA = 6;
constexpr i32 kMeleeHitTypeB = 0x15;
constexpr i32 kMeleeHitTypeC = 0x16;
constexpr i32 kPushHitType = 9;

// The query masks of the two lines of sight (the low word)
constexpr u32 kCapsuleSightMask = 0x801;
constexpr u32 kPushSightMask = 0x40801;

// A body part's flags (DamageInfoBodyPart::flagsOf: 1 | kind << 1 | part << 3): the low three bits, the part's
// field, and the head (part 6 << 3)
constexpr i32 kFlagsLowBits = 7;
constexpr i32 kFlagsPartField = 0xFFF8;
constexpr i32 kFlagsHead = 0x30;

// [I] The body parts whose hit the push does not count (8 and 10)
constexpr i32 kPushIgnoredPartA = 8;
constexpr i32 kPushIgnoredPartB = 10;

constexpr f32 kPafOriginHeight = 1.2f;       // the paf's origin: along the object's banking (0x10065AF0)
constexpr f32 kLineOfSightHeight = 1.5f;     // metres up an entity (or the holder) the line of sight starts from
constexpr f32 kMinEyeRise = 0.1f;            // the least the eye start sits above the raised one
constexpr f32 kAnimalDamage = 100.0f;        // 0x42C80000: the damage a crow or rat takes
constexpr f32 kTurnEpsilon = 1e-07f;         // 0x10012A20: under it a vector counts as zero
constexpr f32 kPushPitchLimit = 0.4f;        // the push's pitch is clamped to +-0.4
constexpr double kQuarterTurn = 1.5707963705062866;  // pi / 2 as the DLL's float, widened

#ifdef ZD_VR
constexpr f32 kHandHalfLength = 0.45f;  // metres
constexpr f32 kHandRadius = 0.12f;
#endif

// A swing hits two entities at most
constexpr u32 kMaxEntitiesPerSwing = 2;

// The capsule's hits at most: the primary attack's (0x100685C0(4, 0): world 0, the default mask) and the push's
constexpr i32 kCapsuleMaxHits = 4;
constexpr i32 kPushMaxHits = 5;

}  // namespace

Weapon_Entity_HandToHand::Weapon_Entity_HandToHand(const reflx::View& values)
    : Weapon_Entity(values.base("rabbids::Weapon_Entity"), kClassName) {
    // 0x10065740 (the sphere cast's and the debug fields aren't read: the sphere sweep isn't mirrored)
    Tuning tuning(values, kClassName);
    m_Paf_MaxTargets = tuning.readInt("m_Paf_MaxTargets");
    m_Effect_PafImpulse = tuning.readFloat("m_Effect_PafImpulse");
    m_CapsuleCast_Radius = tuning.readFloat("m_CapsuleCast_Radius");
    m_CapsuleCast_Length = tuning.readFloat("m_CapsuleCast_Length");
    for (size_t i = 0; i < 2 && i < values.arraySize("m_Strain_AnimSpeedRatioCurve"); i++)
        m_Strain_AnimSpeedRatioCurve[i] = curveGet(values.keyElement("m_Strain_AnimSpeedRatioCurve", i).value_or(0));
    m_Strain_AnimStaminaFactorCurve = curveGet(tuning.readKey("m_Strain_AnimStaminaFactorCurve"));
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
    wallAllowed_ = true;  // +0x786

    // The visual variant: the bat's (type 6) the online unlock's (0x102DC9D0(1)), [I] 0; the others
    // 0. Of the weapon puppet's object's visuals (else the entity's), only that one renders
    variant_ = 0;
    Puppet* weaponPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    OBJ* visualsOwner = weaponPuppet ? weaponPuppet->object : object;
    for (i64 i = 0; i < ai.OBJ_MdfCountGet(visualsOwner); i++)
        if (MDF* visual = ai.OBJ_MDFGet(visualsOwner, kVisual, i))
            ai.MDF_ControlRenderSet(visual, i == variant_ ? 1 : 0);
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
    Puppet* holderPuppet = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!holderPuppet) return kStrike;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The view's pitch (vt+0x104: the first person's 0x10076680, +0x6A0; the third person's
    // 0x1007EE90, +0x6EC; another puppet's 0x1005E860, 0)
    const auto* human = dynamic_cast<const HumanPuppet*>(holderPuppet);
    if (!((human ? human->pitch() : 0.0f) < kLookDownPitch)) return kStrike;
    ai.SCR_AddFilter(kFilterClass, kFilterClassArgument, 0, 0, 0);
    ai.SCR_AddFilter(kFilterClassB, kFilterClassBArgument, 0, 0, 0);
    ai.SCR_AddFilter(kFilterIgnoreObjects, i64(reinterpret_cast<intptr_t>(object)),
                     i64(reinterpret_cast<intptr_t>(holderPuppet->object)), 0, 0);
    OBJ* found[kMaxZoneObjects] = {};
    const i64 count = zone_ ? ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, found, kMaxZoneObjects) : 0;
    for (i64 i = 0; i < count; i++) {
        const BunnyPuppet* zombie = instanceOf<BunnyPuppet>(found[i]);  // 0x1002DCE0
        if (zombie && !zombie->category(0)) return kStrikeFront;
    }

    return kStrike;
}

f32 Weapon_Entity_HandToHand::actionSpeed(i32 action, f32 ratio, f32 strain) {
    // 0x10068270
    i32 curveIndex;
    if (action == kStrike || action == kStrikeWin)
        curveIndex = 0;
    else if (action == kStrikeFront || action == kStrikeFrontWin)
        curveIndex = 1;
    else
        return -1.0f;
    MathCurve* ratioCurve = m_Strain_AnimSpeedRatioCurve[curveIndex];
    if (!ratioCurve) return -1.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 speed = ai.MTH_FloatCurve(ratioCurve, ratio);
    if (m_Strain_AnimStaminaFactorCurve)
        return ai.MTH_FloatCurve(m_Strain_AnimStaminaFactorCurve, strain) * (speed - 1.0f) + 1.0f;

    return (speed - 1.0f) * strain + 1.0f;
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
    const Gear::Vec3 here = object->posGet();
    const Gear::Vec3 up = object->bankingGet();
    shotPos_ = {here.x + up.x * kPafOriginHeight, here.y + up.y * kPafOriginHeight, here.z + up.z * kPafOriginHeight};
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
    Puppet* targetPuppet = target->puppet() ? target->puppet()->puppetOfKind(0) : nullptr;
    MDF* modifier = ai.OBJ_MdfByRankGet(targetPuppet ? targetPuppet->object : target->object, 0);
    f32 damage = attack_->damageNormal;

    if (attack_->damageCoefByDistance) {
        const f32 dx = record.position.x - shotPos_.x;
        const f32 dy = record.position.y - shotPos_.y;
        const f32 dz = record.position.z - shotPos_.z;

        damage = ai.MTH_FloatCurve(attack_->damageCoefByDistance, std::sqrt(dx * dx + dy * dy + dz * dz)) * damage;
    }

    DamageInfoBodyPart part = record.part;  // FUN_10010600
    Entity* actor = target->actorGet();     // vt+0xAC
    const bool zombie = actor && actor->enemyPuppet();  // vt+0xA4

    if (attackIndex_ == 0) {
        if (zombie) {
            // The head, always (body part 6)
            part.flags = u16((part.flags & kFlagsLowBits) | kFlagsHead);

            // Unless a special zombie (0x10054120 on the actor, 0x10065CB2): the critical
            // (0x10053AA0) into a bonus of 0 added
            const auto* bunny = dynamic_cast<const BunnyActor*>(actor);
            if (!(bunny && bunny->special())) {
                f32 bonus = 0.0f;
                critical(record.position, &bonus);
                damage = bonus + damage;
            }
        }
    } else if (zombie && (part.flags & kFlagsPartField) == kFlagsHead) {
        part.flags = u16(part.flags & kFlagsLowBits);
    }

    // 0x10010780: the projectile type, the owner's sight (its object's vt+0x2C), the damage, the
    // primary attack's impulse (+0x1E0), the owner, where, the weapon type
    const Gear::Vec3 direction = owner_ ? owner_->object->sightGet() : Gear::Vec3{};
    pafMessageSend(modifier, m_Projectile_Type, direction, damage, attackPrimary_.physicsImpulse, owner_,
                   record.position, m_WeaponType, 0, 0, part, nullptr);

    return true;
}

// rabbids::Weapon_Entity_HandToHand's hit tests, its shooting updates' vt+0x148 (0x100676D0): the
// bat's capsule along its bone (0x10066970) and the push's from the zone (0x100676F0), both
// through physics::Interface's capsule sweep (vt+0xCC, vt+0x94; docs/deviations.md T37 for the
// stand-in that answers them). docs/gameplay/melee.md 4.2, 4.3.
namespace {

Gear::Vec3 vecAdd(Gear::Vec3 a, Gear::Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Gear::Vec3 vecSub(Gear::Vec3 a, Gear::Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Gear::Vec3 vecScale(Gear::Vec3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
f32 vecDot(Gear::Vec3 a, Gear::Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
f32 vecLength(Gear::Vec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
Gear::Vec3 matrixRow(const Gear::Mat4& matrix, int row) {
    return {matrix.m[row * 4], matrix.m[row * 4 + 1], matrix.m[row * 4 + 2]};
}

// 0x102FF9F0: a frame from a direction (its Z) and a second one (its Y, made orthogonal): Y the
// second normalised, Z the first normalised, X = Y × Z normalised (Y.x + 1 first when they're
// parallel), Y = Z × X
void frameOf(Gear::Vec3 zIn, Gear::Vec3 yIn, Gear::Vec3& x, Gear::Vec3& y, Gear::Vec3& z) {
    f32 length = vecLength(yIn);
    y = length == 0.0f ? Gear::Vec3{} : vecScale(yIn, 1.0f / length);
    length = vecLength(zIn);
    z = length == 0.0f ? Gear::Vec3{} : vecScale(zIn, 1.0f / length);
    x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= kTurnEpsilon && std::fabs(x.y) <= kTurnEpsilon && std::fabs(x.z) <= kTurnEpsilon) {
        y.x = y.x + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    length = vecLength(x);
    x = length == 0.0f ? Gear::Vec3{} : vecScale(x, 1.0f / length);
    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};
}

// vt+0xD0 with the melee types (6, 0x15, 0x16): every class here answers true (0x10201320)
bool hittableByMelee(const Entity& entity) {
    return entity.hittableBy(kMeleeHitTypeA) && entity.hittableBy(kMeleeHitTypeB) && entity.hittableBy(kMeleeHitTypeC);
}

// 0x10065E40: how far (squared, m) the crosshair's hostile target may be from the holder, 2 m
constexpr f32 kMeleeHostileRangeSquared = 4.0f;

// 0x1004EA90: class 0xE6D23CD1 is GPE_Raven (registration 0x10182C70),
// not GPE_Destructible.
bool destructible(OBJ* object) { return instanceOf<GPE_Raven>(object) != nullptr; }

}  // namespace

void Weapon_Entity_HandToHand::crosshairHostileSet(bool hostile) {
    // 0x10065E40: a hostile target (+0x604) farther than 2 m from the holder (squared distance over 4) is not one
    if (hostile && owner_ && owner_->object) {
        if (OBJ* target = crosshairTargetObject()) {
            const Gear::Vec3 holderPosition = owner_->object->posGet();  // vt+0x18
            const Gear::Vec3 targetPosition = target->posGet();
            const f32 dx = holderPosition.x - targetPosition.x;
            const f32 dy = holderPosition.y - targetPosition.y;
            const f32 dz = holderPosition.z - targetPosition.z;

            if (kMeleeHostileRangeSquared < dy * dy + dx * dx + dz * dz) hostile = false;
        }
    }

    Weapon_Entity::crosshairHostileSet(hostile);  // 0x10052C60
}

bool Weapon_Entity_HandToHand::lineOfSight(Gear::Vec3 from, Gear::Vec3 to, Entity& entity, u32 mask) const {
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::Ray* ray = phys.rayNew();
    const Gear::Vec3 delta = vecSub(to, from);

    ray->set(&from, &delta);
    if (Puppet* weaponPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr) params->ignoreObject(weaponPuppet->object);
    if (owner_ && owner_->puppet()) {
        if (Puppet* holderPuppet = owner_->puppet()->puppetOfKind(0)) params->ignoreObject(holderPuppet->object);
    }

    if (entity.puppet()) {
        if (Puppet* entityPuppet = entity.puppet()->puppetOfKind(0)) params->ignoreObject(entityPuppet->object);
    }

    params->queryMaskSet(mask, 0);

    // 0x1003CAA0(1): world 0, one hit
    ray->commit();
    params->commit();
    physics::Result* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    const bool clear = !result || result->countGet() == 0;
    if (result) phys.resultRelease(result);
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

#ifdef ZD_VR
    if (const auto* playable = owner_ ? dynamic_cast<const PlayableActor*>(owner_->playableGet()) : nullptr;
        playable && playable->handSwinging())
        return handPathHits(hits);
#endif

    Gear::Mat4 matrix;
    puppet_->object->matrixGetM44(&matrix);  // its object's vt+0x3C
    lastSweep_.valid = false;
    Puppet* holderPuppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;

    // While the holder's puppet's signal list 1001 is live this frame (vt+0x64 with 0x3E9), from
    // the last matrix: the capsule the bone's turn sweeps, then its hits
    if (lastValid_ && holderPuppet && holderPuppet->signalNow(kSwingSignalList)) {
        Sweep capsule;
        Gear::Vec3 tangent;
        if (swingCapsule(matrix, capsule, tangent)) found = sweepSwing(hits, capsule, tangent);
    }

    lastMatrix_ = matrix;
    lastValid_ = true;
    return found;
}

#ifdef ZD_VR
bool Weapon_Entity_HandToHand::handPathHits(WeaponHits& hits) {
    // The game's capsule reaches past the bat, which its animation makes up for: a hand's is as long as the bat seen
    const f32 length = std::exchange(m_CapsuleCast_Length, std::min(m_CapsuleCast_Length, kHandHalfLength));
    const f32 radius = std::exchange(m_CapsuleCast_Radius, std::min(m_CapsuleCast_Radius, kHandRadius));
    bool found = false;
    for (size_t i = 1; i < handPath_.size(); ++i) {
        lastMatrix_ = handPath_[i - 1];
        Sweep capsule;
        Gear::Vec3 tangent;
        if (swingCapsule(handPath_[i], capsule, tangent)) found = sweepSwing(hits, capsule, tangent) || found;
    }

    if (handPath_.size() > 1) handPath_.erase(handPath_.begin(), handPath_.end() - 1);
    m_CapsuleCast_Length = length;
    m_CapsuleCast_Radius = radius;
    lastValid_ = false;
    return found;
}
#endif

bool Weapon_Entity_HandToHand::swingCapsule(const Gear::Mat4& matrix, Sweep& capsule, Gear::Vec3& tangent) const {
    // 0x10066970: the capsule from the bone's last matrix to this one; false when the bone didn't turn
    const Gear::Vec3 boneZ = matrixRow(matrix, 2);
    const Gear::Vec3 bonePos = matrixRow(matrix, 3);
    const Gear::Vec3 prevZ = matrixRow(lastMatrix_, 2);
    const Gear::Vec3 prevPos = matrixRow(lastMatrix_, 3);

    // The bone's turn: Zprev × Z, none when it didn't turn
    const Gear::Vec3 turn{prevZ.y * boneZ.z - prevZ.z * boneZ.y, prevZ.z * boneZ.x - prevZ.x * boneZ.z,
                          prevZ.x * boneZ.y - prevZ.y * boneZ.x};
    if (kTurnEpsilon < std::fabs(turn.x) || kTurnEpsilon < std::fabs(turn.y) || kTurnEpsilon < std::fabs(turn.z)) {
        const f32 inverseTurn = 1.0f / vecLength(turn);

        // The swing's tangent at the tip (ĉ × Z): the walls' impulse direction
        tangent = {boneZ.z * inverseTurn * turn.y - boneZ.y * inverseTurn * turn.z,
                   boneZ.x * inverseTurn * turn.z - boneZ.z * inverseTurn * turn.x,
                   boneZ.y * inverseTurn * turn.x - boneZ.x * inverseTurn * turn.y};
        const f32 tipDistance = m_CapsuleCast_Length * 2.0f;
        const Gear::Vec3 tip = vecAdd(bonePos, vecScale(boneZ, tipDistance));
        const Gear::Vec3 prevTip = vecAdd(prevPos, vecScale(prevZ, tipDistance));
        Gear::Vec3 direction = vecSub(tip, prevTip);
        const f32 distance = vecLength(direction);
        Gear::Vec3 sideways = vecSub(vecScale(vecAdd(bonePos, prevPos), 0.5f), prevTip);

        direction = vecScale(direction, 1.0f / distance);
        sideways = vecScale(sideways, 1.0f / vecLength(sideways));
        Gear::Vec3 frameX, frameY, frameZ;
        frameOf(direction, sideways, frameX, frameY, frameZ);
        const Gear::Vec3 centre =
            vecSub(vecAdd(tip, vecScale(frameY, m_CapsuleCast_Length)), vecScale(frameZ, distance));

        capsule = {true, frameY, centre, frameZ, m_CapsuleCast_Radius, m_CapsuleCast_Length, distance, 0};
        return true;
    }

    return false;
}

bool Weapon_Entity_HandToHand::sweepSwing(WeaponHits& hits, const Sweep& capsuleFrame, Gear::Vec3 tangent) {
    // 0x10066970: the cast, then each hit once: a crow or rat, a wall (once), an entity (two a swing)
    bool found = false;
    physics::Interface& phys = *g_physics_Interface;

    // 0x10065710: the query's params and the capsule; its setter vt+0xC
    physics::QueryParams* params = phys.queryParamsNew();
    physics::CapsuleSweep* capsule = phys.capsuleSweepNew();
    capsule->set(&capsuleFrame.axis, m_CapsuleCast_Radius, m_CapsuleCast_Length, &capsuleFrame.centre,
                 &capsuleFrame.direction, capsuleFrame.length);
    lastSweep_ = capsuleFrame;
    params->ignoreObject(puppet_->object);
    if (holder_ && holder_->puppet()) {
        if (Puppet* kind1 = holder_->puppet()->puppetOfKind(1)) params->ignoreObject(kind1->object);
        if (Puppet* kind2 = holder_->puppet()->puppetOfKind(2)) params->ignoreObject(kind2->object);
    }

    // 0x100685C0(4, 0): world 0, four hits at most, the default mask
    capsule->commit();
    params->commit();
    physics::Result* result = phys.castCapsuleSweepWorld(0, phys.worldGet(0), capsule, kCapsuleMaxHits, params);
    phys.queriesRun(0);
    const i32 count = result ? result->countGet() : 0;
    lastSweep_.hits = count;
    std::vector<const void*> shapes;  // the hits' shapes seen (0x100656E0 / 0x10107270)
    for (i32 i = 0; i < count; i++) {
        const physics::CastHit* cast = result->hitGet(i);
        const Gear::Vec3 ownerPos = owner_->object->posGet();
        const Gear::Vec3 sight = owner_->object->sightGet();

        if (vecDot(vecSub(cast->position, ownerPos), sight) < 0.0f) continue;  // behind the holder
        if (std::find(shapes.begin(), shapes.end(), cast->shapeGet()) != shapes.end()) continue;
        shapes.push_back(cast->shapeGet());
        const u8 kind = cast->bodyKindGet();
        const u8 part = cast->shapePartGet();
        const u32 material = cast->materialGet();
        OBJ* hitObject = cast->objectGet();
        Entity* entity = hitEntity(hitObject);

        if (!entity || !hittableByMelee(*entity)) {
            if (destructible(hitObject)) {
                animalHit(hitObject, *cast);
                continue;
            }

            if (!wallAllowed_) continue;
            wallImpulse(hits, *cast, material, tangent);
            found = true;
            wallAllowed_ = false;

            continue;
        }

        if (swingEntityHit(hits, *cast, *entity, kind, part, material)) found = true;
    }

    if (result) phys.resultRelease(result);  // 0x10065940
    phys.queryParamsRelease(params);
    phys.capsuleSweepRelease(capsule);
    return found;
}

void Weapon_Entity_HandToHand::wallImpulse(WeaponHits& hits, const physics::CastHit& cast, u32 material,
                                           Gear::Vec3 tangent) {
    // The first wall a shot: its environment record (0x10050700), then its body's
    // impulse (0x100675AC): the hit's body (+8) when it isn't static (its vt+0xC),
    // m_Effect_PafImpulse (+0x6C4) along (w.x, w.y, 0) normalised, through its
    // centre as a shot's, waking it (vt+0x30(1, 1)); none for a w within 1e−7 of
    // zero (0x10012A20)
    WeaponHit wallHit;
    wallHit.environment.push_back({u8(material), cast.position, cast.normal, 1});
    hits.push_back(wallHit);
    physics::Body* body = cast.bodyGet();
    if (body && !body->staticIs() &&
        !(std::fabs(tangent.x) <= kTurnEpsilon && std::fabs(tangent.y) <= kTurnEpsilon &&
          std::fabs(tangent.z) <= kTurnEpsilon)) {
        const f32 inverseLength = 1.0f / std::sqrt(tangent.y * tangent.y + tangent.x * tangent.x);
        const Gear::Vec3 impulse{(inverseLength * tangent.x) * m_Effect_PafImpulse,
                                 (inverseLength * tangent.y) * m_Effect_PafImpulse,
                                 (inverseLength * 0.0f) * m_Effect_PafImpulse};

        body->impulseApply(&impulse, true, true);
    }
}

bool Weapon_Entity_HandToHand::swingEntityHit(WeaponHits& hits, const physics::CastHit& cast, Entity& entity, u8 kind,
                                              u8 part, u32 material) {
    // The capsule's hit on an entity: two entities a swing, each once, with a clear line of sight
    // to the holder
    if (kMaxEntitiesPerSwing <= entitiesThisShot_) return false;  // two entities a swing
    bool alreadyHit = false;
    for (const WeaponHit& listed : hits)
        if (listed.entity.get() == &entity) alreadyHit = true;  // 0x1025C190
    if (alreadyHit) return false;

    // The line of sight, from the entity (1.5 m up its object, or its eye when that's
    // nearer the holder's eye on the ground plane, at least 0.1 m above the first) to
    // the holder's eye (vt+0x5C)
    const Gear::Vec3 entityPos = entity.object->posGet();
    Gear::Vec3 from{entityPos.x, entityPos.y, entityPos.z + kLineOfSightHeight};
    const Gear::Vec3 entityEye = entity.eye();
    const Gear::Vec3 ownerEye = owner_->eye();
    const f32 eyeDistance = (ownerEye.y - entityEye.y) * (ownerEye.y - entityEye.y) +
                            (ownerEye.x - entityEye.x) * (ownerEye.x - entityEye.x);
    const f32 raisedDistance =
        (ownerEye.y - from.y) * (ownerEye.y - from.y) + (ownerEye.x - from.x) * (ownerEye.x - from.x);

    if (eyeDistance < raisedDistance) {
        const f32 raisedZ = from.z;
        from = entityEye;
        if (entityEye.z - raisedZ < kMinEyeRise) from.z = entityEye.z + kMinEyeRise;
    }

    if (!lineOfSight(from, ownerEye, entity, kCapsuleSightMask)) return false;
    WeaponHit entityHit;
    entityHit.entity = entity.handle();  // 0x1025C750
    DamageInfoBodyPart bodyPart;         // 0x10050600(kind, part, material, normal, 1, 1, 0)
    bodyPart.flags = DamageInfoBodyPart::flagsOf(kind, part, true);
    bodyPart.normal = cast.normal;
    bodyPart.material = material;
    bodyPart.count = 1;
    entityHit.parts.push_back(bodyPart);
    hits.push_back(entityHit);
    entitiesThisShot_++;

    return true;
}

bool Weapon_Entity_HandToHand::pushHits(WeaponHits& hits) {
    // 0x100676F0: while the weapon puppet's signal list 1001 is live. Left whole (116 lines): the capsule's
    // frame, the cast and the hits' loop are its three paragraphs, and cutting them out turned the wall impulse's
    // three products from one two-lane and one scalar multiply into other multiplies (the compiled code differs)
    bool found = false;
    if (!puppet_ || !puppet_->signalNow(kSwingSignalList) || !zone_) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The zone's box in the weapon's object's frame: its back face's middle, its half extents
    Gear::Vec3 zoneOffset, zoneMin, zoneMax;
    ai.ZDE_LocalPosGet(zone_, &zoneOffset);
    ai.ZDE_GetMin(zone_, &zoneMin);
    ai.ZDE_GetMax(zone_, &zoneMax);
    const Gear::Vec3 middle{(zoneMin.x + zoneMax.x) * 0.5f, (zoneMin.y + zoneMax.y) * 0.5f,
                            (zoneMin.z + zoneMax.z) * 0.5f};
    const f32 halfDepth = std::fabs(zoneMax.y - middle.y);
    const f32 radius = std::fabs(zoneMax.z - middle.z);
    const f32 halfWidth = std::fabs(zoneMax.x - middle.x);
    const Gear::Vec3 local{middle.x + zoneOffset.x, (middle.y - halfDepth) + zoneOffset.y, middle.z + zoneOffset.z};
    Gear::Mat4 matrix;

    object->matrixGetM44(&matrix);
    Gear::Vec3 axisX = matrixRow(matrix, 0);
    Gear::Vec3 axisY = matrixRow(matrix, 1);
    Gear::Vec3 axisZ = matrixRow(matrix, 2);
    const Gear::Vec3 origin = matrixRow(matrix, 3);
    const Gear::Vec3 start{axisY.x * local.y + axisX.x * local.x + axisZ.x * local.z + origin.x,
                           axisY.y * local.y + axisX.y * local.x + axisZ.y * local.z + origin.y,
                           axisY.z * local.y + axisX.z * local.x + axisZ.z * local.z + origin.z};

    // Turned by 90° about Y (X and Z in double, as cos / sin of π/2 rounded to floats), then
    // pitched by the holder's view pitch clamped to ±0.4 about the new X (its puppet's kind 0's
    // vt+0x104: the first person's +0x6A0, the third person's +0x6EC, another's 0, 0x1005E860)
    const f32 cosQuarter = f32(std::cos(kQuarterTurn));
    const f32 sinQuarter = f32(std::sin(kQuarterTurn));
    const Gear::Vec3 turnedX{axisX.x * cosQuarter - axisZ.x * sinQuarter, axisX.y * cosQuarter - axisZ.y * sinQuarter,
                             axisX.z * cosQuarter - axisZ.z * sinQuarter};
    const Gear::Vec3 turnedZ{axisZ.x * cosQuarter + axisX.x * sinQuarter, axisZ.y * cosQuarter + axisX.y * sinQuarter,
                             axisZ.z * cosQuarter + axisX.z * sinQuarter};
    f32 pitch = 0.0f;

    if (holder_ && holder_->puppet()) {
        if (const auto* human = dynamic_cast<const HumanPuppet*>(holder_->puppet()->puppetOfKind(0)))
            pitch = human->pitch();
    }

    if (pitch - -kPushPitchLimit < 0.0f) pitch = -kPushPitchLimit;
    if (kPushPitchLimit - pitch < 0.0f) pitch = kPushPitchLimit;
    const f32 cosPitch = std::cos(pitch);
    const f32 sinPitch = std::sin(pitch);
    const Gear::Vec3 pitchedY{axisY.x * cosPitch - turnedX.x * sinPitch, axisY.y * cosPitch - turnedX.y * sinPitch,
                              axisY.z * cosPitch - turnedX.z * sinPitch};

    (void)turnedX;
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* params = phys.queryParamsNew();
    physics::CapsuleSweep* capsule = phys.capsuleSweepNew();
    const f32 length = halfDepth * 2.0f;

    capsule->set(&turnedZ, radius, halfWidth, &start, &pitchedY, length);
    lastSweep_ = {true, turnedZ, start, pitchedY, radius, halfWidth, length, 0};
    params->ignoreObject(puppet_->object);
    if (holder_ && holder_->puppet()) {
        if (Puppet* kind1 = holder_->puppet()->puppetOfKind(1)) params->ignoreObject(kind1->object);
        if (Puppet* kind2 = holder_->puppet()->puppetOfKind(2)) params->ignoreObject(kind2->object);
    }

    capsule->commit();
    params->commit();
    physics::Result* result = phys.castCapsuleSweepWorld(0, phys.worldGet(0), capsule, kPushMaxHits, params);
    phys.queriesRun(0);
    const i32 count = result ? result->countGet() : 0;
    lastSweep_.hits = count;
    std::vector<const void*> shapes;
    for (i32 i = 0; i < count; i++) {
        const physics::CastHit* cast = result->hitGet(i);
        if (std::find(shapes.begin(), shapes.end(), cast->shapeGet()) != shapes.end()) continue;
        shapes.push_back(cast->shapeGet());
        const u8 kind = cast->bodyKindGet();
        const u8 part = cast->shapePartGet();
        const u32 material = cast->materialGet();
        Entity* entity = hitEntity(cast->objectGet());

        if (!entity || !entity->hittableBy(kPushHitType)) {
            if (!wallAllowed_) continue;

            // The first wall: its environment record (0x1005A450), then its body's impulse
            // (0x100681D3): the hit's body (+8) when it isn't static (its vt+0xC), the sweep's
            // direction (the pitched Y) × m_Effect_PafImpulse (+0x6C4) at the hit's point, as a
            // shot's, waking it (vt+0x34(1, 1, 1))
            WeaponHit wallHit;
            wallHit.environment.push_back({u8(material), cast->position, cast->normal, 1});
            hits.push_back(wallHit);
            physics::Body* body = cast->bodyGet();
            if (body && !body->staticIs()) {
                const Gear::Vec3 impulse{pitchedY.x * m_Effect_PafImpulse, pitchedY.y * m_Effect_PafImpulse,
                                         pitchedY.z * m_Effect_PafImpulse};
                const Gear::Vec3 at = cast->position;

                body->impulseApplyAt(&impulse, &at, true, true, true);
            }

            found = true;
            wallAllowed_ = false;
            continue;
        }

        bool alreadyHit = false;
        for (const WeaponHit& listed : hits)
            if (listed.entity.get() == entity) alreadyHit = true;
        if (alreadyHit) continue;
        if (part == kPushIgnoredPartA || part == kPushIgnoredPartB) continue;  // (those body parts don't count)

        // The line of sight from 1.5 m up the entity to 1.5 m up the holder
        const Gear::Vec3 entityPos = entity->object->posGet();
        const Gear::Vec3 ownerPos = owner_->object->posGet();
        const Gear::Vec3 from{entityPos.x, entityPos.y, entityPos.z + kLineOfSightHeight};
        const Gear::Vec3 to{ownerPos.x, ownerPos.y, ownerPos.z + kLineOfSightHeight};

        if (!lineOfSight(from, to, *entity, kPushSightMask)) continue;
        WeaponHit entityHit;
        entityHit.entity = entity->handle();
        DamageInfoBodyPart bodyPart;
        bodyPart.flags = DamageInfoBodyPart::flagsOf(kind, part, true);
        bodyPart.normal = cast->normal;
        bodyPart.material = material;
        bodyPart.count = 1;
        entityHit.parts.push_back(bodyPart);
        hits.push_back(entityHit);
        found = true;
    }

    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.capsuleSweepRelease(capsule);
    return found;
}

}  // namespace Rabbids
