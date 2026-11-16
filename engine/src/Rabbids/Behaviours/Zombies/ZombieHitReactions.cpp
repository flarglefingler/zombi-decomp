#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"

#include <cmath>
#include <map>
#include <algorithm>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Weapons/Projectiles/projectile_arrow.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Entity/Actor.h"

// ZombieHitReactions (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ZombieHitReactions.cpp         (no class of its own)
//   ZombieHitReactions.cpp (no class of its own)
//   ZombieHitReactions.cpp        (no class of its own)
//   ZombieHitReactions.cpp                 (no class of its own)

namespace Rabbids {

namespace {
constexpr u32 kSpine = 0x530EC1CB, kSpine1 = 0x8F39FA4E, kHead = 0x07C159A2, kNeck = 0x8023796D;
constexpr u32 kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC, kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA;
constexpr u32 kHeadDeform1 = 0x64C9BE01;

bool melee(i32 weaponType) { return weaponType == 6 || weaponType == 0x15 || weaponType == 0x16; }

// 0x10116070(a, b): a + the generator's next value × (b − a) / 131071
f32 randomFloat(f32 a, f32 b) { return f32(i32(g_zd_Random.step())) * (b - a) * 7.629453e-06f + a; }
}  // namespace

u32 pafBone(const std::vector<DamageInfoBodyPart>& parts) {
    // 0x102668E0: the table of 11, the counts by bone (zero), the most counted of the records of
    // kind 1 (flags & 6 == 2) whose part is in the table, the first to reach a count winning
    static const u32 kBones[11] = {kSpine, kRightLeg,    kLeftLeg,     kLeftLeg,      kRightLeg,    kSpine,
                                   kHead,  kLeftForeArm, kLeftForeArm, kRightForeArm, kRightForeArm};
    std::map<u32, u32> counts;
    u32 best = 0, bone = kSpine;

    for (const DamageInfoBodyPart& p : parts) {
        if ((p.flags & 6) != 2) continue;
        const u32 part = u32(p.flags) >> 3;
        if (part >= 11) continue;
        const u32 n = ++counts[kBones[part]];
        if (best < n) {
            best = n;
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

void BehaviourHitReaction::enter(bool resumed) {
    // 0x10260650
#pragma clang fp contract(off)
    Puppet* first = owner_->puppet();  // its vt+0x94(0)
    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4

    // 0x10049490: the rabbids::BunnyActor of the actor's object (this class is the zombie's)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    // Hit on the ground (category 6): it sees everything (vt+0x150(1, −1))
    if (first && first->category(6)) zombie->omniscientSet(1, -1.0f);
    const bool explosion = (paf_.type >> 12) & 1;  // local_30
    i32 explosionLevel = 0;                        // local_38
    if (!headForced_) {
        bone_ = kSpine;
        if (!explosion) {
            if (enemy && !(paf_.type & 0x8000)) bone_ = pafBone(paf_.parts);
        } else {
            // An explosion: thrown (killed, +0x7C) past a draw of the ejection threshold
            // (0x10254B90); without armour, the limbs it cuts (0x10254A90) and, with an enemy
            // puppet, their cut by its CharacterVFX (0x102673F0, the head with more than two) and
            // the bone it gives; not thrown, a push (0x8000)
            kill_ = owner_->explosionEjects(paf_.damage);
            if (zombie->armoured() == 0) {
                explosionLevel = owner_->explosionLimbs(paf_.damage);
                if (enemy) bone_ = enemy->effects().explode(explosionLevel, 2u < u32(explosionLevel));
            }

            if (!kill_) paf_.type = 0x8000;
        }
    } else {
        bone_ = kHead;
    }

    m_UseHeadHealth = bone_ == kHead;
    leg_ = (bone_ == kLeftLeg || bone_ == kRightLeg) && first && first->category(0);

    // The armour (m_Armored +0x4F8: 1 the head, 2 the spine, 4 the forearms, 8 the legs)
    const u32 armour = zombie->armoured();
    if (armour && armourCheck_) {
        if ((armour & 1) && (bone_ == kHead || bone_ == kNeck)) {
            // The helmet: it comes off (0x1008CA20) once its damage (+0x4F4) passes the maximum
            // (0x10260200), or a forced head; its damage counts on
            if (headForced_ || zombie->helmetMax() <= zombie->helmetDamage()) {
                // (HR+0x28, +0x3C, 1)
                if (auto* bp = dynamic_cast<BunnyPuppet*>(enemy)) bp->hatEject(paf_.dir, paf_.pos, true);
                zombie->armourClear(1);
            }

            zombie->helmetDamageAdd(paf_.damage);
            armourHit_ = true;
        }

        if ((armour & 2) && (bone_ == kSpine || bone_ == kSpine1)) armourHit_ = true;
        if ((armour & 4) && (bone_ == kLeftForeArm || bone_ == kRightForeArm)) armourHit_ = true;
        if ((armour & 8) && (bone_ == kLeftLeg || bone_ == kRightLeg)) armourHit_ = true;
    }

    f32 graded = paf_.damage;  // local_14: what the combo grades
    if (!armourHit_ || explosion) {
        if (m_UseHeadHealth) {
            if (!(paf_.type & 0x100000)) paf_.damage = graded * owner_->headshotMultiplier();  // +0x1C0
            zombie->rageHeadshot();  // 0x10098340
        }
    } else {
        graded = zombie->armorFactor() * graded;  // +0x4E8
        paf_.damage = graded;
    }

    damageApplied_ = paf_.damage;
    const bool wasDead = owner_->healthOf(m_UseHeadHealth) == 0.0f;  // local_5
    BehaviourAction::enter(resumed);  // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();  // 0x1025FDE0
    const bool deadNow = owner_->healthOf(m_UseHeadHealth) == 0.0f;  // local_18
    bool down = deadNow;                                   // local_1c
    comboAnimate_ = true;
    i32 level = owner_->comboGrade(graded, explosion || wasDead, down, comboAnimate_);  // 0x10254900
    animate_ = animate_ && comboAnimate_;
    bool decap = false;  // bVar3
    if (deadNow) {
        // The deaths are light or heavy: a medium one is either, by the generator
        if (level == 2) level = (i32(g_zd_Random.step()) % 2 != 0) ? 3 : 1;
        decap = m_UseHeadHealth && !armourHit_;
    }

    // A cut (local_10)
    bool cut = !armourHit_ && (decap || (level == 3 && bone_ != kSpine) || (m_UseHeadHealth && comboAnimate_));

    // A player (a sender of type 0x15) that killed it by the head or hit it with a 0x100000 type,
    // within its m_Headshot_ProjectionDistance (+0xB68; the objects' positions, 3D): the player's
    // blood (0x100DC660)
    if (((deadNow && m_UseHeadHealth) || (paf_.type & 0x100000)) && !armourHit_) {
        Entity* s = paf_.sender.get();
        if (auto* pa = s && s->type() == 0x15 ? dynamic_cast<PlayableActor*>(s) : nullptr) {
            const Gear::Vec3 d = s->object->posGet() - owner_->object->posGet();
            const f32 r = pa->headshotProjectionDistance();
            if (d.y * d.y + d.x * d.x + d.z * d.z <= r * r) pa->headshotBlood();
        }
    }

    if (enemy) {
        // 0x10260BAF: a crossbow paf carries the projectile object. After the impact's damage,
        // attach it to the bone picked from the paf's parts; a successful link adds one round of
        // inventory type 104 to the zombie's loot record (+0xE90 counts those entries).
        if (paf_.f50 && paf_.weaponType == 4) {
            OBJ* boltObj = g_AIFunctionTable->SCR_ObjRefResolve(paf_.f50);
            if (auto* bolt = boltObj ? instanceOf<Projectile_Arrow>(boltObj) : nullptr) {
                if (!bolt->breakAtZombie() &&
                    enemy->effects().projectileStick(paf_.f50, pafBone(paf_.parts), paf_.pos, cut))
                    zombie->boltLootAdd();
            }
        }

        if (cut && !armourHit_) {
            u32 part = bone_;  // local_c
            if (m_UseHeadHealth) {
                if (!deadNow) part = kHeadDeform1;

                // 0x1008CA20(dir, pos, 0)
                if (auto* bp = dynamic_cast<BunnyPuppet*>(enemy)) bp->hatEject(paf_.dir, paf_.pos, false);
            }

            if (!zombie->d2e() || !m_UseHeadHealth) {
                cut = (explosion && explosionLevel != 0) || !enemy->effects().boneCut(part);
                if (paf_.weaponType == 4) {
                    if (!enemy->effects().boneStuck(part)) enemy->effects().boneStick(part);  // 0x10266D50, 0x102668B0
                } else if (cut) {
                    enemy->effects().cut(part);  // 0x102663C0
                    SoundInstanceList tmp{{0}, 0};  // 0x1000D3F0
                    owner_->playSound(m_UseHeadHealth ? 0x35 : 0x32, tmp, -1, -1, 0);  // vt+0x98
                }
            }
        }
    }

    // The turn to the attacker (+0x8B, with the init's b): not on a dead one, and on a standing
    // one only for a push (9), a kick (0x8020), a medium or heavy hit or a leg's
    bool turn = false;
    if (!wasDead && first && first->category(0) &&
        !(paf_.weaponType != 9 && paf_.type != 0x8020 && level == 1 && !leg_))
        turn = true;
    b8B_ = b8B_ && turn;
    turnLeft_ = 0.0f;
    bool front = true;  // local_24
    Puppet* body = owner_->puppet();
    const Gear::Vec3 sight = (body ? body->object : owner_->object)->sightGet();  // vt+0x2C

    if (!b8B_ || !first || zombie->jammer() || zombie->stuck()) {
        // A jammer turns on the spot instead: +0x90 the signed angle (0x10300540) from the
        // horizontal of ±dir (− when hit from the front) to her sight about her first puppet's
        // banking (its object's vt+0x34), halved for a light hit (level 1); the update turns her
        if (first && zombie->jammer()) {
            const f32 d = paf_.dir.x * sight.x + paf_.dir.y * sight.y + paf_.dir.z * sight.z;
            front = d < 0.0f;
            const f32 f = 0.0f <= d ? 1.0f : -1.0f;

            // 0x10011680: the horizontal of f × dir, normalised (the sight without one)
            const f32 x = f * paf_.dir.x, y = f * paf_.dir.y;
            const f32 len = std::sqrt(x * x + y * y);
            Gear::Vec3 v = sight;

            if (!(std::fabs(len) <= 1e-07f)) {
                const f32 k = 1.0f / len;
                v = {k * x, k * y, k * 0.0f};
            }

            const f32 angle = signedAngle(v, sight, first->object->bankingGet());
            turnLeft_ = (level == 1 ? 0.5f : 1.0f) * angle;
        }
    } else {
        const f32 d = paf_.dir.y * sight.y + paf_.dir.x * sight.x + paf_.dir.z * sight.z;
        f32 f = -1.0f;
        if (!first->category(3)) {
            front = d < 0.0f;
            f = 0.0f <= d ? 1.0f : -1.0f;
        } else {
            paf_.dir = {paf_.dir.x - sight.x * 1.5f, paf_.dir.y - sight.y * 1.5f, paf_.dir.z - sight.z * 1.5f};
        }

        // 0x10011680: the horizontal of f × dir, normalised (the sight without one)
        const f32 x = f * paf_.dir.x, y = f * paf_.dir.y;
        const f32 len = std::sqrt(x * x + y * y);
        Gear::Vec3 v = sight;

        if (!(std::fabs(len) <= 1e-07f)) {
            const f32 k = 1.0f / len;
            v = {k * x, k * y, k * 0.0f};
        }

        if (auto* e = dynamic_cast<BaseEnemy_Puppet*>(first)) e->pendingSightSet(v);  // +0xD4
    }

    // The fall (local_c): an armour's 2, a jammer's 2 / 3, or a leg's (1) by the generator against
    // m_DamageHitLegFallProbability (+0x1D0)
    i32 fall = 0;
    bool legCheck = true;
    if (!down) {
        if (!armourHit_) {
            if (zombie->jammer()) {
                level = 1;
                fall = front + 2;
                legCheck = false;
            }
        } else {
            fall = 2;
            level = 1;
            legCheck = false;
        }
    }

    if (legCheck && leg_ && !cut && !deadNow) {
        const f32 r = randomFloat(0.0f, 1.0f);  // 0x10116070(0, 1)
        if (owner_->legFallProbability() <= r && r != owner_->legFallProbability()) fall = 1;
    }

    // The reaction (vt+0x140)
    HitReaction r;
    r.level = level;
    r.dead = down;
    r.headshot = m_UseHeadHealth;
    r.cut = cut;
    r.bone = bone_;
    r.armour = armourHit_;
    r.front = front;
    r.fall = fall;
    owner_->hitAction(paf_, r);
    i32 generic = r.generic;  // local_20
    if (enemy) {
        if (decap) {
            enemy->effects().splash(paf_.pos, paf_.dir, true);  // 0x102657C0, tilted
            enemy->soundsAlwaysSet(false);  // 0x10274FB0(0)
        } else if (paf_.weaponType != 9) {
            if (melee(paf_.weaponType) && !zombie->jammer()) {
                const i32 c = zombie->meleeComboCategory();  // 0x10096E90
                if (c != -1) enemy->categorySet(c);  // vt+0x120

                // The third combo action (0x70) of a medium generic: sometimes the other one
                if (first && first->actions().genericMap() && first->genericLookup(generic) == 0x70) {
                    if (first->inDeepWater() || randomRange(0, 5) == 0) generic = 0x80044;
                }
            }

            if (paf_.damage != 0.0f && paf_.weaponType != -1 && (!wasDead || paf_.weaponType != 10)) {
                // m_CharacterVFX's hit effect (0x10267A00: the weapon type's blood templates, the
                // hole 0x10267F70, the wound to the Shape_Manager 0x10271400; gore.md 3.2), then
                // the splash behind (0x102657C0, tilted; gore.md 3.4)
                enemy->effects().hitEffect(paf_.pos, paf_.dir, paf_.damage, paf_.type, paf_.weaponType, level, bone_,
                                           armourHit_);
                if (!armourHit_ && comboAnimate_) enemy->effects().splash(paf_.pos, paf_.dir, true);
            }
        }
    }

    deathGeneric_ = wasDead ? -1 : generic;  // +0x78
    if (!wasDead) {
        if (animate_ && generic != -1) {
            // A fall into the ragdoll: knocked down, or a leg's hit without a fall, when one may run
            const bool ragdoll = (down || (leg_ && fall == 0)) && enemy && enemy->ragdollAllowed();  // 0x10276530
            const bool b2 = !down || zombie->stuck();
            playGeneric(generic, false, b2);  // 0x1000EC20
            if (ragdoll) {
                enemy->ragdollFlagsSet(true, true);  // +0x283 = +0x284 = 1
                enemy->ragdollCommand(0x32, 0.0f);  // 0x10276080
                enemy->ragdollCommand(0x33, enemy->genericDuration(generic) * 0.9f);  // 0x10273300
                enemy->categorySet(2);
            } else if (down) {
                enemy->categorySet(2);
            }
        } else if (enemy) {
            const i32 g = enemy->actions().generic();  // +0x21C
            generic_ = (g & 0x80000) ? g : -1;
        }
    }

    b2_ = true;  // +0x19

    // The sound: alive, or a melee hit, or an armoured zombie
    if ((!wasDead || melee(paf_.weaponType) || armour != 0) && r.sound != -1) {
        SoundInstanceList tmp{{0}, 0};
        if (r.switchVariable == -1)
            owner_->playSound(r.sound, tmp, -1, -1, 0);  // vt+0x98
        else
            owner_->playSoundAt(r.sound, tmp, owner_->object, r.switchVariable, r.switchValue, 0);  // vt+0x94
    }

    // Killed now by anything but a melee weapon or a push, not by the head (or +0xD2E): item 0x15
    if (deadNow && (!m_UseHeadHealth || zombie->d2e()) && !wasDead && !melee(paf_.weaponType) && paf_.weaponType != 9) {
        SoundInstanceList tmp{{0}, 0};
        owner_->playSound(0x15, tmp, -1, -1, 0);
    }

    level_ = level;
    down_ = down;
    reaction_ = generic;
    fall_ = fall;
    front_ = front;
    zombie->hitRecord(*this);
}

i32 BehaviourHitReaction::update(f32 dt, bool abort) {
    // 0x10261E20
    const i32 r = BehaviourHit::update(dt, abort);  // 0x10261D10
    if (r != kRunning) return r;
    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (turnLeft_ != 0.0f && enemy) {
        f32 step = dt * 3.1415927f;
        if (std::fabs(turnLeft_) - step < 0.0f) step = std::fabs(turnLeft_);
        const f32 s = turnLeft_ < 0.0f ? -1.0f : 1.0f;
        turnLeft_ = turnLeft_ - s * step;
        enemy->pendingTurnSet(s * step);  // +0xE0
    }

    return r;
}

void BehaviourHitReactionRagdoll::enter(bool resumed) {
    // 0x10261440
#pragma clang fp contract(off)
    restTime_ = 1.0f;
    maxTime_ = 5.0f;
    BehaviourHitReaction::enter(resumed);  // 0x10260650
    if (!comboAnimate_) return;
    Puppet* p = owner_->puppet();
    const i32 action = p ? p->actions().action() : -1;  // +0xE8
    if (p) p->actions().speedSet(action, 0.0f);  // 0x1025BF00 -> 0x102735D0
    if (p) p->stopAction(action);  // 0x1025BFC0
    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4
    if (!enemy) return;
    if (enemy->category(6))
        if (auto* d = dynamic_cast<ActorDetector*>(owner_)) d->omniscientSet(1, -1.0f);  // vt+0x150
    enemy->categorySet(2);  // vt+0x120
    enemy->ragdollUsedSet(true);  // +0x284 = 1
    enemy->ragdollCommand(0x35, 0.0f);  // 0x10276080

    // The paf's first record's body (its kind's MOTION component, its part's body) pushed through
    // its centre (vt+0x30, a shot's, woken) by the paf's impulse along its direction, whose z
    // between −0.9 and 0 is taken as 0
    if (paf_.parts.empty()) return;
    const DamageInfoBodyPart& r = paf_.parts[0];
    MDF* motion = g_AIFunctionTable->OBJ_MDFGet(enemy->object, 0x44, r.kind());
    if (!motion) return;
    physics::Body* body = g_physics_Interface->entityGet(motion)->bodyGet(u32(r.part()));
    if (!body) return;
    const f32 x = paf_.dir.x, y = paf_.dir.y;
    f32 z = paf_.dir.z;
    if (z < 0.0f && -0.9f < z) z = 0.0f;
    const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
    const f32 j = paf_.impulse;
    const Gear::Vec3 impulse{j * (k * x), j * (k * y), j * (k * z)};

    body->impulseApply(&impulse, true, true);
}

i32 BehaviourHitReactionRagdoll::update(f32 dt, bool abort) {
    // 0x10261ED0
    restTime_ = restTime_ - dt;
    if (0.0f <= -restTime_) restTime_ = 0.0f;
    maxTime_ = maxTime_ - dt;
    if (0.0f <= -maxTime_) maxTime_ = 0.0f;
    if (abort) return kAborted;
    const Puppet* p = owner_->enemyPuppet();
    const bool rests = p && p->atRest();  // vt+0xB4 (0x1008D780)
    if ((!p || !rests || restTime_ != 0.0f) && maxTime_ != 0.0f) return kRunning;

    return kDone;
}

void BehaviourHitExplosion::enter(bool resumed) {
    // 0x10260470
#pragma clang fp contract(off)
    // The direction from the explosion to the actor's object, when they're apart
    const Gear::Vec3 p = owner_->object->posGet();  // vt+0x18
    const f32 x = p.x - paf_.pos.x, y = p.y - paf_.pos.y, z = p.z - paf_.pos.z;
    if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
        const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
        paf_.dir = {k * x, k * y, k * z};
    }

    if (paf_.weaponType != 0x52) paf_.weaponType = 0x12F;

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
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStart();
}

i32 BehaviourBurn::update(f32 dt, bool abort) {
    // 0x102619A0. No immediate damage on ignition. The after-death timer only
    // runs when already dead at the start of this update.
    if (abort) return kAborted;
    duration_ = std::max(0.0f, duration_ - dt);
    damageClock_ = std::max(0.0f, damageClock_ - dt);
    const bool dead = owner_->healthOf(false) <= 0;

    if (dead)
        afterDeath_ = std::max(0.0f, afterDeath_ - dt);
    else if (damageClock_ == 0) {
        if (paf_.weaponType != 0x52) paf_.weaponType = -1;
        paf_.type = 0x200;
        paf_.damage = owner_->burnDamageAmount();
        paf_.pos = owner_->object->posGet();
        paf_.dir = {0, 0, -1};
        paf_.parts.clear();
        BehaviourHandle hit;
        if (owner_->healthOf(false) <= paf_.damage) {
            auto b = std::make_unique<BehaviourBurnDeath>();
            b->initBurn(paf_);
            owner_->startDirect(hit, std::move(b));
        } else {
            auto b = std::make_unique<BehaviourHitReactionDown>();
            b->initDown(paf_);
            owner_->startDirect(hit, std::move(b));
            damageClock_ = owner_->burnDamageTimer();
        }
    }

    if (afterDeath_ != 0 && duration_ != 0) return kRunning;
    if (dead) owner_->reviveSet(false);
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStop();
    return kDone;
}

void BehaviourBurnDeath::enter(bool resumed) {
    // 0x102602B0. The common hit enter is exactly its first three calls.
    BehaviourHit::enter(resumed);
    owner_->reviveSet(false);
    auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (p) {
        p->effects().burnStart();
        if (p->ragdollAllowed()) {
            p->ragdollFlagsSet(true, true);
            p->ragdollCommand(0x32, 0);
            p->ragdollCommand(0x33, 1);
        }
    }

    playGeneric(0x10001B, false, true);
    if (p) p->categorySet(2);
}

void BehaviourBurnDeath::exit(bool aborted) {
    // 0x102618E0: action cleanup, then the burn's material/particle transition.
    BehaviourAction::exit(aborted);
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStop();
}

}  // namespace Rabbids
