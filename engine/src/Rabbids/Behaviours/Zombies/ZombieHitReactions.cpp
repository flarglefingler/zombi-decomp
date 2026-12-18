#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"

#include <cmath>
#include <map>
#include <algorithm>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Weapons/Projectiles/ProjectileKinds.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Entity/Actor.h"

// ZombieHitReactions (source): the zombies' hit behaviours (see ZombieHitReactions.h for what each one is).
//   BehaviourHitReaction         (7)    a hit on a standing zombie: the bone, the armour, the damage, the cut, the turn
//                                       to the attacker, the fall, the generic action, the effects and the sounds
//   BehaviourHitReactionDown     (8)    the same class, the reaction not played (inline in the header)
//   BehaviourHitReactionRagdoll  (9)    the same enter, then the body is handed to the ragdoll with the paf's impulse
//   BehaviourHitExplosion        (0xF)  an explosion's hit: the radial direction, the burn draw, then the hit's enter
//   BehaviourBurn                (0xA)  the zombie on fire: the burn's timers and its damage ticks
//   BehaviourBurnDeath           (0xB)  the lethal burn tick and the burn's death generic
// Was: behaviour_hit_reaction.h / .cpp, behaviour_hit_reaction_down.h, behaviour_hit_reaction_ragdoll.h / .cpp,
// behaviour_hit_explosion.h / .cpp, behaviour_burn.h / .cpp (folded together in wave 4; each part keeps its own
// comments, addresses and markers).
// Docs: docs/gameplay/melee.md 5.3, 6; docs/gameplay/gore.md 3.2, 3.4, 5.2; docs/gameplay/zombie_types.md 6.4;
// docs/formats/motion.md 5.3.

namespace Rabbids {

namespace {

// The bones a hit lands on (the skeleton's name hashes)
constexpr u32 kSpine = 0x530EC1CB;
constexpr u32 kSpine1 = 0x8F39FA4E;
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kLeftLeg = 0x060DF401;
constexpr u32 kRightLeg = 0x863D09FC;
constexpr u32 kLeftForeArm = 0x89B93A80;
constexpr u32 kRightForeArm = 0x7257A1AA;
constexpr u32 kHeadDeform1 = 0x64C9BE01;  // the bone a head cut on a living zombie deforms (0x10260BAF's cut)

// The paf's type (DamageInfo::type): the bits this file looks at
constexpr u32 kPafExplosionBit = 12;  // bit 12 (0x1000): rabbids::Effect_Explosion's paf
constexpr u32 kPafPush = 0x8000;      // a push; also the type an explosion that does not throw is turned into
constexpr u32 kPafMelee = 0x100000;   // docs/gameplay/melee.md 5.2: a melee type (no headshot multiplier)
constexpr u32 kPafKick = 0x8020;      // a kick: it always turns the zombie to the attacker
constexpr u32 kPafBurn = 0x200;       // a burn tick (PlayerHit.cpp's kHitTypeBurn)

// The paf's weapon type (DamageInfo::weaponType)
constexpr i32 kWeaponTypeCrossbow = 4;       // the crossbow's bolt (HitBehaviours.cpp's kCrossbowWeapon)
constexpr i32 kWeaponTypeBat = 6;            // the bat
constexpr i32 kWeaponTypeBoots = 9;          // the boots' push (docs/gameplay/melee.md)
constexpr i32 kWeaponType10 = 0x0A;          // [I] the type that still bleeds a dead zombie (HitBehaviours.cpp's
                                             // kHeadHitWeapon)
constexpr i32 kWeaponTypeMelee15 = 0x15;     // [I] a melee weapon besides the bat (the three of `melee`)
constexpr i32 kWeaponTypeMelee16 = 0x16;     // [I] the same
constexpr i32 kWeaponTypeMolotov = 0x52;     // the molotov's fire (docs/gameplay/throwables.md)
constexpr i32 kWeaponTypeExplosion = 0x12F;  // the explosion's hit (PlayerShooting.cpp's kWeaponTypeTrap12F)

constexpr i32 kEntityTypePlayer = 0x15;  // Entity::type() of the player (0x15; the zombies 9)

// The puppet's categories (vt+0x120; Puppet::category answers for the category or one of its ancestors)
constexpr i32 kCategoryStanding = 0;  // the neutral category: a zombie on its feet
constexpr i32 kCategoryLying = 2;     // a body lying down
constexpr i32 kCategoryClimbing = 3;  // Steering.cpp: the climbing category
constexpr i32 kCategoryGround = 6;    // docs/gameplay/melee.md 5.3: a zombie on the ground (a sleeper)

// The armour's bits (m_Armored, +0x4F8)
constexpr u32 kArmourHead = 1;
constexpr u32 kArmourSpine = 2;
constexpr u32 kArmourForearms = 4;
constexpr u32 kArmourLegs = 8;

// The combo meter's grade of the hit (0x10254900)
constexpr i32 kLevelLight = 1;
constexpr i32 kLevelMedium = 2;  // the deaths turn a medium one into a light or a heavy one
constexpr i32 kLevelHeavy = 3;

// The fall the reaction asks for
constexpr i32 kFallLeg = 1;         // a leg's hit, by m_DamageHitLegFallProbability
constexpr i32 kFallArmour = 2;      // an armoured hit
constexpr i32 kFallJammerBack = 2;  // a jammer hit from behind; from the front it is +1 (3)

// The generic actions and the kit actions (docs/gameplay/melee.md 5.3)
constexpr i32 kGenericHitFlag = 0x80000;           // the hit reactions' range: the enemy's current generic is kept
constexpr i32 kGenericComboAlternative = 0x80044;  // the third combo action's other generic
constexpr i32 kActionComboThird = 0x70;            // the kit action of a medium hit's third combo generic
constexpr i32 kGenericBurnDeath = 0x10001B;        // the generic of the burn death (0x102602B0)
constexpr i32 kComboAlternativeChance = 5;         // [I] one chance in 5 (randomRange(0, 5) == 0): the other generic

// The zombie's sound items (kit rank 0: its effects)
constexpr i32 kSoundCutLimb = 0x32;        // a limb cut off
constexpr i32 kSoundCutHead = 0x35;        // the head cut off
constexpr i32 kSoundDeathByWeapon = 0x15;  // killed now by something that is not a melee weapon, a push or the head

// The ragdoll's commands (Puppet::ragdollCommand, 0x10276080: it sets or clears the limp flag)
constexpr i32 kRagdollStiff = 0x32;    // [I] limp cleared
constexpr i32 kRagdollLimpFor = 0x33;  // [I] limp set, the value its duration
constexpr i32 kRagdollLimp = 0x35;     // [I] limp set

constexpr i64 kMotion = 0x44;  // the MOTION component's class

constexpr f32 kRagdollDurationFraction = 0.9f;  // 0x10273300: the generic's duration × 0.9 before the ragdoll goes limp
constexpr f32 kTurnSpeed = 3.1415927f;  // 0x10261E20: the jammer's turn, π rad/s
constexpr f32 kClimberSightWeight = 1.5f;  // [I] a climbing zombie's hit direction has 1.5 of its sight taken off
constexpr f32 kRadialMinDistance = 0.0001f;  // 0x10260470: apart enough for the radial direction
constexpr f32 kFlatZLow = -0.9f;  // 0x10261440: the impulse's z between this and 0 is taken as 0
constexpr f32 kRandomScale = 7.629453e-06f;  // 1 / 131071

bool melee(i32 weaponType) {
    return weaponType == kWeaponTypeBat || weaponType == kWeaponTypeMelee15 || weaponType == kWeaponTypeMelee16;
}

// 0x10116070(a, b): a + the generator's next value × (b − a) / 131071
f32 randomFloat(f32 a, f32 b) { return f32(i32(g_zd_Random.step())) * (b - a) * kRandomScale + a; }
}  // namespace

u32 pafBone(const std::vector<DamageInfoBodyPart>& parts) {
    // 0x102668E0: the table of 11, the counts by bone (zero), the most counted of the records of
    // kind 1 (flags & 6 == 2) whose part is in the table, the first to reach a count winning
    static const u32 kBones[11] = {kSpine, kRightLeg,    kLeftLeg,     kLeftLeg,      kRightLeg,    kSpine,
                                   kHead,  kLeftForeArm, kLeftForeArm, kRightForeArm, kRightForeArm};
    std::map<u32, u32> counts;
    u32 best = 0, bone = kSpine;

    for (const DamageInfoBodyPart& record : parts) {
        if ((record.flags & 6) != 2) continue;

        const u32 part = u32(record.flags) >> 3;
        if (part >= 11) continue;

        const u32 count = ++counts[kBones[part]];
        if (best < count) {
            best = count;
            bone = kBones[part];
        }
    }

    return bone;
}

void BehaviourHitReaction::initHit(const DamageInfo& paf, bool b) {
    // 0x10262650
    init(paf, b);
    turnLeft_ = 0.0f;
    armourHit_ = false;
    headForced_ = false;
}

void BehaviourHitReaction::initSniperHit(Gear::Vec3 position, Gear::Vec3 direction) {
    init(2000.0f, 10.0f, 0, false, true, position, direction, -1, {});
    headForced_ = true;
    armourHit_ = false;
    turnLeft_ = 0.0f;
    b8B_ = false;
}

// The locals of enter (0x10260650) that its phases share, named after the decompiler's where it kept one
struct BehaviourHitReaction::EnterState {
    Puppet* firstPuppet = nullptr;
    BaseEnemy_Puppet* enemyPuppet = nullptr;
    BunnyActor* zombie = nullptr;
    bool explosion = false;  // local_30
    i32 explosionLevel = 0;  // local_38
    u32 armour = 0;
    f32 graded = 0.0f;  // local_14: what the combo grades
    bool wasDead = false;  // local_5
    bool deadNow = false;  // local_18
    bool down = false;  // local_1c
    i32 level = 0;
    bool decap = false;  // bVar3
    bool cut = false;  // local_10
    bool front = true;  // local_24
    i32 fall = 0;  // local_c
    HitReaction reaction;
    i32 generic = -1;  // local_20
};

void BehaviourHitReaction::enter(bool resumed) {
    // 0x10260650
#pragma clang fp contract(off)
    EnterState hit;
    hit.firstPuppet = owner_->puppet();  // its vt+0x94(0)
    hit.enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4

    // 0x10049490: the rabbids::BunnyActor of the actor's object (this class is the zombie's)
    hit.zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!hit.zombie) return;

    // Hit on the ground (category 6): it sees everything (vt+0x150(1, −1))
    if (hit.firstPuppet && hit.firstPuppet->category(kCategoryGround)) hit.zombie->omniscientSet(1, -1.0f);

    selectBone(hit);
    applyArmour(hit);
    gradeDamage(hit);
    applyDamage(hit, resumed);
    decideCut(hit);
    bloodOnPlayer(hit);
    dismember(hit);
    turnToAttacker(hit);
    chooseFall(hit);
    reactToHit(hit);
    playReaction(hit);

    b2_ = true;  // +0x19

    playSounds(hit);
    recordResult(hit);
}

// 0x10260650, the bone: the paf's most hit bone, the head when forced, a push or an explosion's own
void BehaviourHitReaction::selectBone(EnterState& hit) {
#pragma clang fp contract(off)
    Puppet* firstPuppet = hit.firstPuppet;
    BaseEnemy_Puppet* enemyPuppet = hit.enemyPuppet;
    BunnyActor* zombie = hit.zombie;

    hit.explosion = (paf_.type >> kPafExplosionBit) & 1;  // local_30
    hit.explosionLevel = 0;  // local_38
    if (!headForced_) {
        bone_ = kSpine;
        if (!hit.explosion) {
            if (enemyPuppet && !(paf_.type & kPafPush)) bone_ = pafBone(paf_.parts);
        } else {
            // An explosion: thrown (killed, +0x7C) past a draw of the ejection threshold
            // (0x10254B90); without armour, the limbs it cuts (0x10254A90) and, with an enemy
            // puppet, their cut by its CharacterVFX (0x102673F0, the head with more than two) and
            // the bone it gives; not thrown, a push (0x8000)
            kill_ = owner_->explosionEjects(paf_.damage);
            if (zombie->armoured() == 0) {
                hit.explosionLevel = owner_->explosionLimbs(paf_.damage);
                if (enemyPuppet) {
                    bone_ = enemyPuppet->effects().explode(hit.explosionLevel, 2u < u32(hit.explosionLevel));
                }
            }

            if (!kill_) paf_.type = kPafPush;
        }
    } else {
        bone_ = kHead;
    }

    m_UseHeadHealth = bone_ == kHead;
    leg_ = (bone_ == kLeftLeg || bone_ == kRightLeg) && firstPuppet && firstPuppet->category(kCategoryStanding);
}

// 0x10260650, the armour (m_Armored +0x4F8: 1 the head, 2 the spine, 4 the forearms, 8 the legs)
void BehaviourHitReaction::applyArmour(EnterState& hit) {
#pragma clang fp contract(off)
    BaseEnemy_Puppet* enemyPuppet = hit.enemyPuppet;
    BunnyActor* zombie = hit.zombie;

    hit.armour = zombie->armoured();
    const u32 armour = hit.armour;
    if (armour && armourCheck_) {
        if ((armour & kArmourHead) && (bone_ == kHead || bone_ == kNeck)) {
            // The helmet: it comes off (0x1008CA20) once its damage (+0x4F4) passes the maximum
            // (0x10260200), or a forced head; its damage counts on
            if (headForced_ || zombie->helmetMax() <= zombie->helmetDamage()) {
                // (HR+0x28, +0x3C, 1)
                if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(enemyPuppet))
                    bunnyPuppet->hatEject(paf_.dir, paf_.pos, true);

                zombie->armourClear(1);
            }

            zombie->helmetDamageAdd(paf_.damage);
            armourHit_ = true;
        }

        if ((armour & kArmourSpine) && (bone_ == kSpine || bone_ == kSpine1)) armourHit_ = true;
        if ((armour & kArmourForearms) && (bone_ == kLeftForeArm || bone_ == kRightForeArm)) armourHit_ = true;
        if ((armour & kArmourLegs) && (bone_ == kLeftLeg || bone_ == kRightLeg)) armourHit_ = true;
    }
}

// 0x10260650, the damage: the head's multiplier, or the armour's factor
void BehaviourHitReaction::gradeDamage(EnterState& hit) {
#pragma clang fp contract(off)
    BunnyActor* zombie = hit.zombie;

    hit.graded = paf_.damage;  // local_14: what the combo grades
    if (!armourHit_ || hit.explosion) {
        if (m_UseHeadHealth) {
            if (!(paf_.type & kPafMelee)) paf_.damage = hit.graded * owner_->headshotMultiplier();  // +0x1C0

            zombie->rageHeadshot();  // 0x10098340
        }
    } else {
        hit.graded = zombie->armorFactor() * hit.graded;  // +0x4E8
        paf_.damage = hit.graded;
    }
}

// 0x10260650, the hit applied (0x1025FDE0) and graded by the combo meter (0x10254900)
void BehaviourHitReaction::applyDamage(EnterState& hit, bool resumed) {
#pragma clang fp contract(off)
    damageApplied_ = paf_.damage;
    hit.wasDead = owner_->healthOf(m_UseHeadHealth) == 0.0f;  // local_5
    BehaviourAction::enter(resumed);  // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();  // 0x1025FDE0
    hit.deadNow = owner_->healthOf(m_UseHeadHealth) == 0.0f;  // local_18
    hit.down = hit.deadNow;  // local_1c
    comboAnimate_ = true;
    hit.level = owner_->comboGrade(hit.graded, hit.explosion || hit.wasDead, hit.down, comboAnimate_);  // 0x10254900
    animate_ = animate_ && comboAnimate_;
    hit.decap = false;  // bVar3
    if (hit.deadNow) {
        // The deaths are light or heavy: a medium one is either, by the generator
        if (hit.level == kLevelMedium) hit.level = (i32(g_zd_Random.step()) % 2 != 0) ? kLevelHeavy : kLevelLight;

        hit.decap = m_UseHeadHealth && !armourHit_;
    }
}

// 0x10260650, the cut (local_10)
void BehaviourHitReaction::decideCut(EnterState& hit) {
#pragma clang fp contract(off)
    hit.cut = !armourHit_ &&
              (hit.decap || (hit.level == kLevelHeavy && bone_ != kSpine) || (m_UseHeadHealth && comboAnimate_));
}

// 0x10260650, the player's blood: a player (a sender of type 0x15) that killed it by the head or hit it with a
// 0x100000 type, within its m_Headshot_ProjectionDistance (+0xB68; the objects' positions, 3D): the player's blood
// (0x100DC660)
void BehaviourHitReaction::bloodOnPlayer(EnterState& hit) {
#pragma clang fp contract(off)
    if (((hit.deadNow && m_UseHeadHealth) || (paf_.type & kPafMelee)) && !armourHit_) {
        Entity* sender = paf_.sender.get();
        auto* player = sender && sender->type() == kEntityTypePlayer ? dynamic_cast<PlayableActor*>(sender) : nullptr;
        if (player) {
            const Gear::Vec3 offset = sender->object->posGet() - owner_->object->posGet();
            const f32 maxDistance = player->headshotProjectionDistance();
            if (offset.y * offset.y + offset.x * offset.x + offset.z * offset.z <= maxDistance * maxDistance)
                player->headshotBlood();
        }
    }
}

// 0x10260650, the dismemberment: the crossbow's bolt stuck (0x10260BAF), the bone or the head cut
void BehaviourHitReaction::dismember(EnterState& hit) {
#pragma clang fp contract(off)
    BaseEnemy_Puppet* enemyPuppet = hit.enemyPuppet;
    BunnyActor* zombie = hit.zombie;

    if (enemyPuppet) {
        // 0x10260BAF: a crossbow paf carries the projectile object. After the impact's damage,
        // attach it to the bone picked from the paf's parts; a successful link adds one round of
        // inventory type 104 to the zombie's loot record (+0xE90 counts those entries).
        if (paf_.f50 && paf_.weaponType == kWeaponTypeCrossbow) {
            OBJ* boltObject = g_AIFunctionTable->SCR_ObjRefResolve(paf_.f50);
            if (auto* bolt = boltObject ? instanceOf<Projectile_Arrow>(boltObject) : nullptr) {
                if (!bolt->breakAtZombie() &&
                    enemyPuppet->effects().projectileStick(paf_.f50, pafBone(paf_.parts), paf_.pos, hit.cut))
                    zombie->boltLootAdd();
            }
        }

        if (hit.cut && !armourHit_) {
            u32 part = bone_;  // local_c
            if (m_UseHeadHealth) {
                if (!hit.deadNow) part = kHeadDeform1;

                // 0x1008CA20(dir, pos, 0)
                if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(enemyPuppet))
                    bunnyPuppet->hatEject(paf_.dir, paf_.pos, false);
            }

            if (!zombie->d2e() || !m_UseHeadHealth) {
                hit.cut = (hit.explosion && hit.explosionLevel != 0) || !enemyPuppet->effects().boneCut(part);
                if (paf_.weaponType == kWeaponTypeCrossbow) {
                    // 0x10266D50, 0x102668B0
                    if (!enemyPuppet->effects().boneStuck(part)) enemyPuppet->effects().boneStick(part);
                } else if (hit.cut) {
                    enemyPuppet->effects().cut(part);  // 0x102663C0
                    SoundInstanceList soundList{{0}, 0};  // 0x1000D3F0
                    owner_->playSound(m_UseHeadHealth ? kSoundCutHead : kSoundCutLimb, soundList, -1, -1,
                                      0);  // vt+0x98
                    CoopLink::zombieSoundSend(*owner_, m_UseHeadHealth ? kSoundCutHead : kSoundCutLimb, -1, -1,
                                              0);  // ours (co-op, coop.md 12.64)
                }
            }
        }
    }
}

// 0x10260650, the turn to the attacker (+0x8B, with the init's b): not on a dead one, and on a standing one only for
// a push (9), a kick (0x8020), a medium or heavy hit or a leg's
void BehaviourHitReaction::turnToAttacker(EnterState& hit) {
#pragma clang fp contract(off)
    Puppet* firstPuppet = hit.firstPuppet;
    BunnyActor* zombie = hit.zombie;

    bool turn = false;
    if (!hit.wasDead && firstPuppet && firstPuppet->category(kCategoryStanding) &&
        !(paf_.weaponType != kWeaponTypeBoots && paf_.type != kPafKick && hit.level == kLevelLight && !leg_))
        turn = true;

    b8B_ = b8B_ && turn;
    turnLeft_ = 0.0f;
    hit.front = true;  // local_24
    Puppet* body = owner_->puppet();
    const Gear::Vec3 sight = (body ? body->object : owner_->object)->sightGet();  // vt+0x2C

    if (!b8B_ || !firstPuppet || zombie->jammer() || zombie->stuck()) {
        // A jammer turns on the spot instead: +0x90 the signed angle (0x10300540) from the
        // horizontal of ±dir (− when hit from the front) to her sight about her first puppet's
        // banking (its object's vt+0x34), halved for a light hit (level 1); the update turns her
        if (firstPuppet && zombie->jammer()) {
            const f32 alongSight = paf_.dir.x * sight.x + paf_.dir.y * sight.y + paf_.dir.z * sight.z;
            hit.front = alongSight < 0.0f;
            const f32 sign = 0.0f <= alongSight ? 1.0f : -1.0f;

            // 0x10011680: the horizontal of sign × dir, normalised (the sight without one)
            const f32 x = sign * paf_.dir.x;
            const f32 y = sign * paf_.dir.y;
            const f32 length = std::sqrt(x * x + y * y);
            Gear::Vec3 horizontal = sight;

            if (!(std::fabs(length) <= 1e-07f)) {
                const f32 inverseLength = 1.0f / length;
                horizontal = {inverseLength * x, inverseLength * y, inverseLength * 0.0f};
            }

            const f32 angle = signedAngle(horizontal, sight, firstPuppet->object->bankingGet());
            turnLeft_ = (hit.level == kLevelLight ? 0.5f : 1.0f) * angle;
        }
    } else {
        const f32 alongSight = paf_.dir.y * sight.y + paf_.dir.x * sight.x + paf_.dir.z * sight.z;
        f32 sign = -1.0f;
        if (!firstPuppet->category(kCategoryClimbing)) {
            hit.front = alongSight < 0.0f;
            sign = 0.0f <= alongSight ? 1.0f : -1.0f;
        } else {
            paf_.dir = {paf_.dir.x - sight.x * kClimberSightWeight, paf_.dir.y - sight.y * kClimberSightWeight,
                        paf_.dir.z - sight.z * kClimberSightWeight};
        }

        // 0x10011680: the horizontal of sign × dir, normalised (the sight without one)
        const f32 x = sign * paf_.dir.x;
        const f32 y = sign * paf_.dir.y;
        const f32 length = std::sqrt(x * x + y * y);
        Gear::Vec3 horizontal = sight;

        if (!(std::fabs(length) <= 1e-07f)) {
            const f32 inverseLength = 1.0f / length;
            horizontal = {inverseLength * x, inverseLength * y, inverseLength * 0.0f};
        }

        if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(firstPuppet)) enemy->pendingSightSet(horizontal);  // +0xD4
    }
}

// 0x10260650, the fall (local_c): an armour's 2, a jammer's 2 / 3, or a leg's (1) by the generator against
// m_DamageHitLegFallProbability (+0x1D0)
void BehaviourHitReaction::chooseFall(EnterState& hit) {
#pragma clang fp contract(off)
    BunnyActor* zombie = hit.zombie;

    hit.fall = 0;
    bool legCheck = true;
    if (!hit.down) {
        if (!armourHit_) {
            if (zombie->jammer()) {
                hit.level = kLevelLight;
                hit.fall = hit.front + kFallJammerBack;
                legCheck = false;
            }
        } else {
            hit.fall = kFallArmour;
            hit.level = kLevelLight;
            legCheck = false;
        }
    }

    if (legCheck && leg_ && !hit.cut && !hit.deadNow) {
        const f32 draw = randomFloat(0.0f, 1.0f);  // 0x10116070(0, 1)
        if (owner_->legFallProbability() <= draw && draw != owner_->legFallProbability()) hit.fall = kFallLeg;
    }
}

// 0x10260650, the reaction (vt+0x140) and the effects: the generic action the zombie gives, the melee combo's
// stance, the blood and the splash
void BehaviourHitReaction::reactToHit(EnterState& hit) {
#pragma clang fp contract(off)
    Puppet* firstPuppet = hit.firstPuppet;
    BaseEnemy_Puppet* enemyPuppet = hit.enemyPuppet;
    BunnyActor* zombie = hit.zombie;

    HitReaction& reaction = hit.reaction;
    reaction.level = hit.level;
    reaction.dead = hit.down;
    reaction.headshot = m_UseHeadHealth;
    reaction.cut = hit.cut;
    reaction.bone = bone_;
    reaction.armour = armourHit_;
    reaction.front = hit.front;
    reaction.fall = hit.fall;
    owner_->hitAction(paf_, reaction);
    hit.generic = reaction.generic;  // local_20
    if (enemyPuppet) {
        if (hit.decap) {
            enemyPuppet->effects().splash(paf_.pos, paf_.dir, true);  // 0x102657C0, tilted
            enemyPuppet->soundsAlwaysSet(false);  // 0x10274FB0(0)
        } else if (paf_.weaponType != kWeaponTypeBoots) {
            if (melee(paf_.weaponType) && !zombie->jammer()) {
                const i32 comboCategory = zombie->meleeComboCategory();  // 0x10096E90
                if (comboCategory != -1) enemyPuppet->categorySet(comboCategory);  // vt+0x120

                // The third combo action (0x70) of a medium generic: sometimes the other one
                if (firstPuppet && firstPuppet->actions().genericMap() &&
                    firstPuppet->genericLookup(hit.generic) == kActionComboThird) {
                    if (firstPuppet->inDeepWater() || randomRange(0, kComboAlternativeChance) == 0)
                        hit.generic = kGenericComboAlternative;
                }
            }

            if (paf_.damage != 0.0f && paf_.weaponType != -1 && (!hit.wasDead || paf_.weaponType != kWeaponType10)) {
                // m_CharacterVFX's hit effect (0x10267A00: the weapon type's blood templates, the
                // hole 0x10267F70, the wound to the Shape_Manager 0x10271400; gore.md 3.2), then
                // the splash behind (0x102657C0, tilted; gore.md 3.4)
                enemyPuppet->effects().hitEffect(paf_.pos, paf_.dir, paf_.damage, paf_.type, paf_.weaponType, hit.level,
                                                 bone_, armourHit_);
                if (!armourHit_ && comboAnimate_) enemyPuppet->effects().splash(paf_.pos, paf_.dir, true);
            }
        }
    }
}

// 0x10260650, the generic action played: a fall into the ragdoll, the knock-down, or the enemy's current generic kept
void BehaviourHitReaction::playReaction(EnterState& hit) {
#pragma clang fp contract(off)
    BaseEnemy_Puppet* enemyPuppet = hit.enemyPuppet;
    BunnyActor* zombie = hit.zombie;

    deathGeneric_ = hit.wasDead ? -1 : hit.generic;  // +0x78
    if (!hit.wasDead) {
        if (animate_ && hit.generic != -1) {
            // A fall into the ragdoll: knocked down, or a leg's hit without a fall, when one may run
            const bool ragdoll =
                (hit.down || (leg_ && hit.fall == 0)) && enemyPuppet && enemyPuppet->ragdollAllowed();  // 0x10276530
            const bool genericFlagB2 = !hit.down || zombie->stuck();
            playGeneric(hit.generic, false, genericFlagB2);  // 0x1000EC20
            if (ragdoll) {
                enemyPuppet->ragdollFlagsSet(true, true);  // +0x283 = +0x284 = 1
                enemyPuppet->ragdollCommand(kRagdollStiff, 0.0f);  // 0x10276080
                // 0x10273300
                enemyPuppet->ragdollCommand(kRagdollLimpFor,
                                            enemyPuppet->genericDuration(hit.generic) * kRagdollDurationFraction);
                enemyPuppet->categorySet(kCategoryLying);
            } else if (hit.down) {
                enemyPuppet->categorySet(kCategoryLying);
            }
        } else if (enemyPuppet) {
            const i32 current = enemyPuppet->actions().generic();  // +0x21C
            generic_ = (current & kGenericHitFlag) ? current : -1;
        }
    }
}

// 0x10260650, the sounds: the reaction's own, and the death's
void BehaviourHitReaction::playSounds(EnterState& hit) {
#pragma clang fp contract(off)
    BunnyActor* zombie = hit.zombie;
    const HitReaction& reaction = hit.reaction;

    // The sound: alive, or a melee hit, or an armoured zombie
    if ((!hit.wasDead || melee(paf_.weaponType) || hit.armour != 0) && reaction.sound != -1) {
        SoundInstanceList soundList{{0}, 0};
        if (reaction.switchVariable == -1)
            owner_->playSound(reaction.sound, soundList, -1, -1, 0);  // vt+0x98
        else
            owner_->playSoundAt(reaction.sound, soundList, owner_->object, reaction.switchVariable,
                                reaction.switchValue, 0);  // vt+0x94
        CoopLink::zombieSoundSend(*owner_, reaction.sound, reaction.switchVariable, reaction.switchValue,
                                  0);  // ours (co-op, coop.md 12.64)
    }

    // Killed now by anything but a melee weapon or a push, not by the head (or +0xD2E): item 0x15
    if (hit.deadNow && (!m_UseHeadHealth || zombie->d2e()) && !hit.wasDead && !melee(paf_.weaponType) &&
        paf_.weaponType != kWeaponTypeBoots) {
        SoundInstanceList soundList{{0}, 0};
        owner_->playSound(kSoundDeathByWeapon, soundList, -1, -1, 0);
        CoopLink::zombieSoundSend(*owner_, kSoundDeathByWeapon, -1, -1, 0);  // ours (co-op, coop.md 12.64)
    }
}

// 0x10260650, the end: what the enter found, for the tools, and the zombie's record of the hit
void BehaviourHitReaction::recordResult(EnterState& hit) {
#pragma clang fp contract(off)
    level_ = hit.level;
    down_ = hit.down;
    reaction_ = hit.generic;
    fall_ = hit.fall;
    front_ = hit.front;
    hit.zombie->hitRecord(*this);
}

i32 BehaviourHitReaction::update(f32 dt, bool abort) {
    // 0x10261E20
    const i32 result = BehaviourHit::update(dt, abort);  // 0x10261D10
    if (result != kRunning) return result;

    auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (turnLeft_ != 0.0f && enemyPuppet) {
        f32 step = dt * kTurnSpeed;
        if (std::fabs(turnLeft_) - step < 0.0f) step = std::fabs(turnLeft_);

        const f32 direction = turnLeft_ < 0.0f ? -1.0f : 1.0f;
        turnLeft_ = turnLeft_ - direction * step;
        enemyPuppet->pendingTurnSet(direction * step);  // +0xE0
    }

    return result;
}

void BehaviourHitReactionRagdoll::enter(bool resumed) {
    // 0x10261440
#pragma clang fp contract(off)
    restTime_ = 1.0f;
    maxTime_ = 5.0f;
    BehaviourHitReaction::enter(resumed);  // 0x10260650
    if (!comboAnimate_) return;

    Puppet* puppet = owner_->puppet();
    const i32 action = puppet ? puppet->actions().action() : -1;  // +0xE8
    if (puppet) puppet->actions().speedSet(action, 0.0f);  // 0x1025BF00 -> 0x102735D0
    if (puppet) puppet->stopAction(action);  // 0x1025BFC0

    auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4
    if (!enemyPuppet) return;

    if (enemyPuppet->category(kCategoryGround))
        if (auto* detector = dynamic_cast<ActorDetector*>(owner_)) detector->omniscientSet(1, -1.0f);  // vt+0x150

    enemyPuppet->categorySet(kCategoryLying);  // vt+0x120
    enemyPuppet->ragdollUsedSet(true);  // +0x284 = 1
    enemyPuppet->ragdollCommand(kRagdollLimp, 0.0f);  // 0x10276080

    // The paf's first record's body (its kind's MOTION component, its part's body) pushed through
    // its centre (vt+0x30, a shot's, woken) by the paf's impulse along its direction, whose z
    // between −0.9 and 0 is taken as 0
    if (paf_.parts.empty()) return;

    const DamageInfoBodyPart& record = paf_.parts[0];
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(enemyPuppet->object, kMotion, record.kind());
    if (!motion) return;

    physics::Body* body = g_physics_Interface->entityGet(motion)->bodyGet(u32(record.part()));
    if (!body) return;

    const f32 x = paf_.dir.x;
    const f32 y = paf_.dir.y;
    f32 z = paf_.dir.z;
    if (z < 0.0f && kFlatZLow < z) z = 0.0f;

    const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
    const f32 impulseScale = paf_.impulse;
    const Gear::Vec3 impulse{impulseScale * (k * x), impulseScale * (k * y), impulseScale * (k * z)};

    body->impulseApply(&impulse, true, true);
    CoopLink::ragdollImpulseSend(*enemyPuppet, u8(record.kind()), u16(record.part()), impulse);
}

i32 BehaviourHitReactionRagdoll::update(f32 dt, bool abort) {
    // 0x10261ED0
    restTime_ = restTime_ - dt;
    if (0.0f <= -restTime_) restTime_ = 0.0f;

    maxTime_ = maxTime_ - dt;
    if (0.0f <= -maxTime_) maxTime_ = 0.0f;

    if (abort) return kAborted;

    const Puppet* enemyPuppet = owner_->enemyPuppet();
    const bool rests = enemyPuppet && enemyPuppet->atRest();  // vt+0xB4 (0x1008D780)
    if ((!enemyPuppet || !rests || restTime_ != 0.0f) && maxTime_ != 0.0f) return kRunning;

    return kDone;
}

void BehaviourHitExplosion::enter(bool resumed) {
    // 0x10260470
#pragma clang fp contract(off)
    // The direction from the explosion to the actor's object, when they're apart
    const Gear::Vec3 position = owner_->object->posGet();  // vt+0x18
    const f32 x = position.x - paf_.pos.x;
    const f32 y = position.y - paf_.pos.y;
    const f32 z = position.z - paf_.pos.z;
    if (kRadialMinDistance < std::fabs(x) || kRadialMinDistance < std::fabs(y) || kRadialMinDistance < std::fabs(z)) {
        const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
        paf_.dir = {k * x, k * y, k * z};
    }

    if (paf_.weaponType != kWeaponTypeMolotov) paf_.weaponType = kWeaponTypeExplosion;

    // Set on fire with m_DamageExplosion_BurningProbability (0x10254B40): vt+0x118(paf, 1).
    if (owner_->burnDraw()) owner_->burnStart(paf_, true);

    // (the kill statistic by the zombie's type, 0x102E1280: telemetry, not mirrored)
    BehaviourHitReaction::enter(resumed);  // 0x10260650
}

void BehaviourBurn::enter(bool) {
    // 0x10260270: +0x238, +0x244, +0x23C copied, then vt+0xA4's VFX.
    duration_ = owner_->burnDuration();
    damageClock_ = owner_->burnDamageTimer();
    afterDeath_ = owner_->burnDurationAfterDeath();
    if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) enemyPuppet->effects().burnStart();
}

i32 BehaviourBurn::update(f32 dt, bool abort) {
    // 0x102619A0. No immediate damage on ignition. The after-death timer only
    // runs when already dead at the start of this update.
    if (abort) return kAborted;

    duration_ = std::max(0.0f, duration_ - dt);
    damageClock_ = std::max(0.0f, damageClock_ - dt);
    const bool dead = owner_->healthOf(false) <= 0;

    if (dead) {
        afterDeath_ = std::max(0.0f, afterDeath_ - dt);
    } else if (damageClock_ == 0) {
        if (paf_.weaponType != kWeaponTypeMolotov) paf_.weaponType = -1;

        paf_.type = kPafBurn;
        paf_.damage = owner_->burnDamageAmount();
        paf_.pos = owner_->object->posGet();
        paf_.dir = {0, 0, -1};
        paf_.parts.clear();
        BehaviourHandle hit;
        if (owner_->healthOf(false) <= paf_.damage) {
            auto burnDeath = std::make_unique<BehaviourBurnDeath>();
            burnDeath->initBurn(paf_);
            owner_->startDirect(hit, std::move(burnDeath));
        } else {
            auto hitDown = std::make_unique<BehaviourHitReactionDown>();
            hitDown->initDown(paf_);
            owner_->startDirect(hit, std::move(hitDown));
            damageClock_ = owner_->burnDamageTimer();
        }
    }

    if (afterDeath_ != 0 && duration_ != 0) return kRunning;

    if (dead) owner_->reviveSet(false);

    if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) enemyPuppet->effects().burnStop();

    return kDone;
}

void BehaviourBurnDeath::enter(bool resumed) {
    // 0x102602B0. The common hit enter is exactly its first three calls.
    BehaviourHit::enter(resumed);
    owner_->reviveSet(false);

    auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (enemyPuppet) {
        enemyPuppet->effects().burnStart();
        if (enemyPuppet->ragdollAllowed()) {
            enemyPuppet->ragdollFlagsSet(true, true);
            enemyPuppet->ragdollCommand(kRagdollStiff, 0);
            enemyPuppet->ragdollCommand(kRagdollLimpFor, 1);
        }
    }

    playGeneric(kGenericBurnDeath, false, true);
    if (enemyPuppet) enemyPuppet->categorySet(kCategoryLying);
}

void BehaviourBurnDeath::exit(bool aborted) {
    // 0x102618E0: action cleanup, then the burn's material/particle transition.
    BehaviourAction::exit(aborted);
    if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) enemyPuppet->effects().burnStop();
}

}  // namespace Rabbids
