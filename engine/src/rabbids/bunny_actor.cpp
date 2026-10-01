#include "rabbids/bunny_actor.h"

#include "rabbids/base_enemy_puppet.h"
#include "rabbids/enemy_manager.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet.h"
#include "rabbids/random.h"
#include "rabbids/tuning.h"

namespace rabbids {

BunnyActor::BunnyActor(const reflx::View& values)
    : ActorDetector(values.base("rabbids::ActorDetector"), kClassName) {
    Tuning t(values, kClassName);
    speedCategoryInit_ = t.i("m_SpeedCategory");
    healthEasyCoef_ = t.f("m_Health_EasyCoef");
    healthSurvivorCoef_ = t.f("m_Health_SurvivorCoef");
    roamingRadius_ = t.f("m_RoamingRadius");
    sleeperDistance_ = t.f("m_sleeperDetectionDistance");
    sleeperImmediate_ = t.f("m_sleeperImmediateDetectionDistance");
    speedCategory_ = speedCategoryInit_;
    keepCadaver_ = values.base("rabbids::ActorDetector").base("rabbids::Actor").boolField("m_KeepCadaver").value_or(false);
    damageable_ = true;  // +0x2F8 (0x10093625): its update dispatches its pafs
}

void BunnyActor::zd_Reset() {
    // 0x1009B940 -> 0x10259420 (the ActorDetector's) -> 0x10256AC0 (the Actor's) -> 0x1025CE00
    Entity::zd_Reset();
    actorReset();
    detectorReset();
    // (its own state: the rage, the timers, the special types' objects, the damage types... [I] not
    // mirrored: what the next packages read)
    // The health: +0x2C0 × the difficulty's coefficient (vt+0xE0 = 0x10097500 -> 0x10255280)
    f32 coef = 1.0f;  // [I] Normal: no game flow (Easy +0xAFD: m_Health_EasyCoef; Survivor +0xAFE: m_Health_SurvivorCoef)
    healthSet(maxHealth() * coef, false, true);
}

void BunnyActor::zd_Init() {
    // 0x102562C0: the Entity's init (0x1025CAA0), vt+0x104 (0x10097960), +0x2B0..+0x2B8 = −1
    Entity::zd_Init();
    behaviours_.maskSet(0xBF);
}

void BunnyActor::zd_Start() {
    // 0x1009B4D0 -> 0x10256290 (the Actor's start): the Entity's (0x1025CA20)
    Entity::zd_Start();
    // (with no controller, +0x2F0, vt+0x100 makes it: 0x10095AE0, the brain's: [I] not mirrored)
    // 0x10291350: registered with the enemy manager
    if (EnemyManager* m = EnemyManager::instance()) {
        m->registerEnemy(object, type(), false);  // (+0xE7A: a player's zombie, never here)
        registered_ = true;
    }
    // A zombie that doesn't roam drops the interest points from its capacity
    if (roamingRadius_ <= 1e-07f) capacitySet(capacity_ & ~0x1000u, true);
}

void BunnyActor::zd_Update1(f32 dt) {
    // 0x10094AC0
    if (puppet_ && speedCategory_ == 0) speedCategory_ = i32(g_zd_Random.step() % 3u + 1u);
    actorUpdate(dt);  // 0x10253210: 0x1025B790, the pafs
}

void BunnyActor::zd_Update2(f32 dt) {
    // 0x10253CB0 (vt+0x130, 0x10095790: [I] taken as true)
    idleStandIn();
    behaviours_.update(dt);
}

void BunnyActor::idleStandIn() {
    // [I] Stands in for the brain (docs/deviations.md T32): its Idle state (0x100B6E10) starts
    // behaviour 0 (0x10263860 with generic 0x10000, no action, b1 0, b2 1, mode 4), whose start
    // (0x10263630 -> 0x1000E600) turns 0x10000 into 0x10000 + the puppet's speed category (+0x944:
    // 0, 1 or 2), stops the puppet's action (0x1025BFC0, vt+0x12C) and plays the generic action
    // (0x1000EC20 -> 0x1025BF90, vt+0x140); its update (0x102636F0) ends once the generic action is
    // done (0x1025BEA0 -> 0x102734D0), and the Idle state starts it again. Here: the same play
    // whenever the last one is done.
    auto* p = dynamic_cast<BaseEnemy_Puppet*>(puppet_);
    if (!p) return;
    const i32 c = p->speedCategory();
    const i32 generic = c == 1 ? 0x10001 : c == 2 ? 0x10002 : 0x10000;
    if (!p->actions().genericDone(generic)) return;
    p->stopAction(p->actions().action());
    p->playGenericAction(generic, false, true, 0);
}

void BunnyActor::zd_Update3(f32) {
    // 0x10094640 -> 0x102531D0 -> 0x1025B300
    commandResolve();
}

void BunnyActor::tuningTake(const zd_ZombiTunning& t) {
    // 0x100994A0 (0x10094350 copies the tuning to +0xD30)
    tuning_ = t;
    speedCategory_ = t.speedCategory;  // +0x46C
    if (0.0f < t.sleeperWakeDistance)
        sleeperDistance_ = t.sleeperWakeDistance - sleeperImmediate_ < 0.0f ? sleeperImmediate_ : t.sleeperWakeDistance;
    roamingRadius_ = t.roamingRadius;  // +0xC10
    // (tank, armored, jammer, explosive, spitter, evolved, super, stuck, screamer, doctor: [I] not
    // mirrored, none in the subway)
    capacitySet(t.perceptionCapacity, true);  // +0x3D8, 0x10258BC0
    omniscientSet(t.omniscient, -1.0f);       // vt+0x150
    if (t.ignoreSecto) {
        g_AIFunctionTable->OBJ_ControlSet(object, 0x40000, 0);
        if (puppet_) g_AIFunctionTable->OBJ_ControlSet(puppet_->object, 0x40000, 0);
    }
    keepCadaver_ = t.keepCadaver;  // +0x234
    // The scripted phases (m_ScriptPhases, +0x5C4): with m_ScriptedPhase 0 and a stance, one phase
    // {Stance, [Animation], m_Ragdoll}; else the list's ([I] not mirrored). The brain plays them.
    if (t.scriptedPhase == 0) {
        if (t.stance != -1) {
            hasPhase_ = true;
            phaseStance_ = t.stance;
        }
    }
    // (the rope constraint, m_Offset: [I] not mirrored)
    // The health, as the reset's (0x10097500 with +0x2C0 × the coefficient)
    healthSet(maxHealth() * 1.0f, false, true);
}

}  // namespace rabbids
