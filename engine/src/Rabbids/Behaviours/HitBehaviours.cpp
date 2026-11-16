#include "Rabbids/Behaviours/HitBehaviours.h"

#include "Rabbids/Managers/AchievementManager.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/score_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"

// The behaviours of an actor that has been hit.
//   BehaviourHit         the base: init copies the paf that hurt the actor, enter takes its damage (apply: the health,
//                        the kill's credit, the score, the achievements) and update ends with the reaction, or turns
//                        into the death's generic action when the hit killed an actor standing
//   BehaviourHitLanding  slot 0xE: the hit of a fall; plays the landing's front or back generic and the splash of a
//                        kill
//   BehaviourHitSurface  slot 0xD: the hit a surface does to an actor standing on it; the damage, then the zombie's
//                        hit generic and the hit effect on the Spine
// Was: behaviour_hit.cpp (BehaviourHit), behaviour_hit_landing.cpp (BehaviourHitLanding), behaviour_hit_surface.cpp
// (BehaviourHitSurface).
// Docs: docs/gameplay/melee.md 5.3 and 7.2; docs/gameplay/zombies.md 5.10; docs/gameplay/score.md 2.
namespace Rabbids {

namespace {

constexpr i32 kLyingCategory = 2;  // the puppet's category of a body lying down (vt+0x120)

// The paf type's bit 0x800000: the paf takes all the health (+0x7C `kill`)
constexpr u32 kPafKillBit = 23;

// 0x1025FDE0: the game flags' bit 6, the versus modes, outside which a kill is credited to its game player
constexpr u32 kVersusModesFlag = 0x40;

// The weapon types the kill credit and the achievements tell apart (docs/gameplay/gore.md, throwables.md)
constexpr i32 kCrossbowWeapon = 4;  // the crossbow's bolt
constexpr i32 kMolotovWeapon = 0x52;
constexpr i32 kHeadHitWeapon = 10;  // accepted for the head-hit award besides 1..3 and 11..20 (0x10054160)

// The achievements (rabbids::AchievementManager, docs/gameplay/score.md 5) the hit awards
constexpr u32 kAchievementHeadHit = 3;       // a qualifying head hit, fatal or not
constexpr u32 kAchievementMolotovKill = 4;
constexpr u32 kAchievementCrossbowKill = 5;

// The generics of the landing hit (0x10261630): the back one, +1 the front one (0x8002D)
constexpr i32 kLandingBackGeneric = 0x8002C;

constexpr u32 kSpine = 0x530EC1CB;         // the hit effect's bone
constexpr i32 kEnemyHitGeneric = 0x80019;  // BunnyPuppet's vt+0x1BC (0x1008D700) answers it

}  // namespace

void BehaviourHit::init(f32 damage, f32 impulse, u32 type, bool kill, bool animate, Gear::Vec3 pos, Gear::Vec3 dir,
                        i32 weaponType, EntityHandle sender) {
    // 0x10262550
    paf_.type = type;
    paf_.damage = damage;
    paf_.impulse = impulse;
    paf_.pos = pos;
    paf_.dir = dir;
    paf_.weaponType = weaponType;
    paf_.sender = sender;
    animate_ = animate;
    kill_ = kill;
    genericB1_ = false;
}

void BehaviourHit::init(const DamageInfo& paf, bool flag8B) {
    // 0x10262650
    kill_ = (paf.type >> kPafKillBit) & 1;
    animate_ = true;
    genericB1_ = false;
    paf_ = paf;
    b8B_ = flag8B;
}

void BehaviourHit::enter(bool resumed) {
    // 0x10260620
    BehaviourAction::enter(resumed);         // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0
}

void BehaviourHit::apply() {
    // 0x1025FDE0
    Entity* attacker = paf_.sender.get();                                                       // 0x1025C1C0
    Actor* attackerPlayer = attacker ? dynamic_cast<Actor*>(attacker->playableGet()) : nullptr;  // vt+0xAC
    f32 damage = paf_.damage;

    // (the attacker's damage statistic, +0x370, and a damage power-up's ×(1 + boost) on a zombie:
    // not mirrored)
    const f32 healthBefore = owner_->healthOf(m_UseHeadHealth);
    if (kill_ && damage - healthBefore < 0.0f) damage = healthBefore;

    f32 health = 0.0f;
    if (!kill_) {
        health = healthBefore - damage;
        if (0.0f <= -health) health = 0.0f;
    }

    const bool wasAlive = 0.0f < owner_->healthOf(m_UseHeadHealth);
    owner_->healthSet(health, m_UseHeadHealth, true);  // vt+0xE0
    killed_ = wasAlive && !(0.0f < owner_->healthOf(m_UseHeadHealth));
    if (killed_) owner_->killed(paf_.type);               // vt+0x15C
    owner_->damageDone(attackerPlayer, damage, killed_);  // vt+0x164

    // 0x1025FDE0 tests health BEFORE the hit, not killed_: an eligible nonlethal
    // head hit also earns award 3. 0x10054160 accepts 1..3 and 11..20, plus 10 here.
    const i32 weapon = paf_.weaponType;
    const bool headWeapon = weapon == kHeadHitWeapon || (weapon >= 1 && weapon <= 3) || (weapon >= 11 && weapon <= 20);
    if (wasAlive && m_UseHeadHealth && headWeapon)
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(kAchievementHeadHit);

    // The attacker's credit: a player's playable attacker, a kill, the owner a zombie (0x10049490: its
    // object's rabbids::BunnyActor), outside the versus modes (the game flags' bit 6),
    // the attacker's game player (+0x328)
    if (!attackerPlayer || !killed_) return;
    if (const GameFlow* flow = GameFlow::instance(); flow && (flow->flags() & kVersusModesFlag)) return;

    BunnyActor* zombie = owner_->object ? instanceOf<BunnyActor>(owner_->object) : nullptr;
    auto* playable = dynamic_cast<PlayableActor*>(attackerPlayer);
    Player* gamePlayer = playable ? playable->player() : nullptr;

    if (!gamePlayer || !zombie) return;

    // The score's event: 7 a former survivor's zombie (+0xE7A), else 2 a special one (0x10054120),
    // else 1 (0x10024280 -> 0x102A80E0 with the game player's +0x1C)
    i32 event = ScoreManager::kInfected;
    if (zombie->playerZombie())
        event = ScoreManager::kFormerSurvivor;
    else if (zombie->special())
        event = ScoreManager::kSpecial;

    if (ScoreManager* score = ScoreManager::instance()) score->award(gamePlayer->index, event);

    // The weapon's handling category (0x10009250 -> 0x10059710 with the paf's weapon type, +0x48): a
    // kill more (0x1019AB40)
    if (const GameManager* gameManager = GameManager::instance()) {
        const i32 category = gameManager->weaponCategory(paf_.weaponType);
        if (category != -1) gamePlayer->weaponXpAdd(u32(category), 1);
    }

    gamePlayer->kills++;  // +0x450
    if (AchievementManager* manager = AchievementManager::instance()) {
        manager->killsCheck(gamePlayer->kills);  // 0x102B13D0

        if (paf_.weaponType == kCrossbowWeapon)
            manager->award(kAchievementCrossbowKill);
        else if (paf_.weaponType == kMolotovWeapon)
            manager->award(kAchievementMolotovKill);
    }
    // (rabbids::TrackingGlobalManager's counters (DAT_10395FF4: 0x102E1280 with
    // the zombie's kind 0xB..0x12 or 0x20, and 0x23 with the weapon's 0x102E1170) the rendezvous
    // tracking's, which nothing in the game reads: [I] not mirrored, docs/gameplay/score.md 5)
}

i32 BehaviourHit::update(f32, bool abort) {
    // 0x10261D10
    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return kDone;

    i32 result = kRunning;
    if (abort) {
        result = kAborted;
    } else if ((action_ == -1 && actorPuppet->actions().genericDone(generic_)) ||   // 0x1025BEA0
               (actorPuppet->actions().notPlaying(action_) && generic_ == -1)) {    // 0x1025BE80
        result = kDone;
    }

    // Killed standing: the death's generic action instead (category 2 first)
    if (actorPuppet->category(0) && owner_->healthOf(false) == 0.0f && deathGeneric_ != -1 &&
        generic_ != deathGeneric_ && result == kDone) {
        actorPuppet->categorySet(kLyingCategory);  // vt+0x120
        result = kRunning;
        playGeneric(deathGeneric_, false, false);  // 0x1000EC20
    }

    return result;
}

void BehaviourHitLanding::configure(bool quiet, f32 damage, f32 impulse, Gear::Vec3 normal, Gear::Vec3 surfaceVelocity,
                                    f32 height) {
    // 0x102627C0: a landing supplies no attacker, weapon or contact position.
    init(damage, impulse, 0, false, true, {}, {0, 1, 0}, -1, {});
    normal_ = normal;
    surfaceVelocity_ = surfaceVelocity;
    height_ = height;
    quiet_ = quiet;
}

void BehaviourHitLanding::enter(bool resumed) {
    // 0x10261630: common hit bookkeeping, then the front/back landing generic.
    BehaviourHit::enter(resumed);

    Puppet* actorPuppet = puppet();
    if (!actorPuppet) return;

    sight_ = actorPuppet->object->sightGet();
    const bool front = Gear::dot(surfaceVelocity_, sight_) >= 0;
    const f32 health = owner_->healthOf(false);

    if (!actorPuppet->ragdollFull()) {
        generic_ = quiet_ ? -1 : kLandingBackGeneric + i32(front);
        b1_ = false;
        b2_ = false;
        if (generic_ != -1) playGeneric(generic_, false, false);
    } else {
        actorPuppet->categorySet(kLyingCategory);
    }

    if (health == 0) {
        if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet()))
            enemy->effects().splash(enemy->position(), normal_ * -1.0f, false);
    }
}

void BehaviourHitSurface::initSurface(f32 damage, Entity* sender) {
    // 0x10262900 (the base's constructor, 0x1025FCC0, made the paf: type 0, direction (0, 1, 0))
    init(damage, 0.0f, 0, false, true, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, -1,
         sender ? sender->handle() : EntityHandle{});
}

void BehaviourHitSurface::enter(bool resumed) {
    // 0x10261830
    BehaviourAction::enter(resumed);         // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0

    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4
    Puppet* actorPuppet = puppet();                                        // vt+0x94(0)
    if (!actorPuppet || !actorPuppet->category(0)) return;

    if (animate_) {
        if (!enemy) return;
        playGeneric(kEnemyHitGeneric, false, false);  // 0x1000EC20
    }

    // The hit effect at level 1 (the argument after the weapon type)
    if (enemy)
        enemy->effects().hitEffect(paf_.pos, paf_.dir, paf_.damage, paf_.type, paf_.weaponType, 1, kSpine, false);
}

}  // namespace Rabbids
