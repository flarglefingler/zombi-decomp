#include "Rabbids/Behaviours/behaviour_hit.h"
#include "Rabbids/Managers/achievement_manager.h"

#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

void BehaviourHit::init(f32 damage, f32 impulse, u32 type, bool kill, bool animate, core::Vec3 pos, core::Vec3 dir,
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

void BehaviourHit::init(const DamageInfo& paf, bool b) {
    // 0x10262650
    kill_ = (paf.type >> 23) & 1;
    animate_ = true;
    genericB1_ = false;
    paf_ = paf;
    b8B_ = b;
}

void BehaviourHit::enter(bool resumed) {
    // 0x10260620
    BehaviourAction::enter(resumed);  // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0
}

void BehaviourHit::apply() {
    // 0x1025FDE0
    Entity* attacker = paf_.sender.get();  // 0x1025C1C0
    Actor* attackerPlayer = attacker ? dynamic_cast<Actor*>(attacker->playableGet()) : nullptr;  // vt+0xAC
    f32 damage = paf_.damage;

    // (the attacker's damage statistic, +0x370, and a damage power-up's ×(1 + boost) on a zombie:
    // not mirrored)
    const f32 before = owner_->healthOf(m_UseHeadHealth);
    if (kill_ && damage - before < 0.0f) damage = before;
    f32 health = 0.0f;
    if (!kill_) {
        health = before - damage;
        if (0.0f <= -health) health = 0.0f;
    }

    const bool wasAlive = 0.0f < owner_->healthOf(m_UseHeadHealth);
    owner_->healthSet(health, m_UseHeadHealth, true);  // vt+0xE0
    killed_ = wasAlive && !(0.0f < owner_->healthOf(m_UseHeadHealth));
    if (killed_) owner_->killed(paf_.type);                  // vt+0x15C
    owner_->damageDone(attackerPlayer, damage, killed_);     // vt+0x164

    // 0x1025FDE0 tests health BEFORE the hit, not killed_: an eligible nonlethal
    // head hit also earns award 3. 0x10054160 accepts 1..3 and 11..20, plus 10 here.
    const i32 weapon = paf_.weaponType;
    const bool headWeapon = weapon == 10 || (weapon >= 1 && weapon <= 3) || (weapon >= 11 && weapon <= 20);
    if (wasAlive && m_UseHeadHealth && headWeapon)
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(3);

    // The attacker's credit: a player's playable attacker, a kill, the owner a zombie (0x10049490: its
    // object's rabbids::BunnyActor), outside the versus modes (the game flags' bit 6),
    // the attacker's game player (+0x328)
    if (!attackerPlayer || !killed_) return;
    if (const GameFlow* flow = GameFlow::instance(); flow && (flow->flags() & 0x40)) return;
    BunnyActor* zombie = owner_->object ? instanceOf<BunnyActor>(owner_->object) : nullptr;
    auto* playable = dynamic_cast<PlayableActor*>(attackerPlayer);
    Player* gp = playable ? playable->player() : nullptr;

    if (!gp || !zombie) return;

    // The score's event: 7 a former survivor's zombie (+0xE7A), else 2 a special one (0x10054120),
    // else 1 (0x10024280 -> 0x102A80E0 with the game player's +0x1C)
    const i32 event = zombie->playerZombie() ? ScoreManager::kFormerSurvivor
                      : zombie->special()    ? ScoreManager::kSpecial
                                             : ScoreManager::kInfected;

    if (ScoreManager* s = ScoreManager::instance()) s->award(gp->index, event);

    // The weapon's handling category (0x10009250 -> 0x10059710 with the paf's weapon type, +0x48): a
    // kill more (0x1019AB40)
    if (const GameManager* g = GameManager::instance()) {
        const i32 category = g->weaponCategory(paf_.weaponType);
        if (category != -1) gp->weaponXpAdd(u32(category), 1);
    }

    gp->kills++;  // +0x450
    if (AchievementManager* manager = AchievementManager::instance()) {
        manager->killsCheck(gp->kills);  // 0x102B13D0
        if (paf_.weaponType == 4)
            manager->award(5);
        else if (paf_.weaponType == 0x52)
            manager->award(4);
    }
    // (rabbids::TrackingGlobalManager's counters (DAT_10395FF4: 0x102E1280 with
    // the zombie's kind 0xB..0x12 or 0x20, and 0x23 with the weapon's 0x102E1170) the rendezvous
    // tracking's, which nothing in the game reads: [I] not mirrored, docs/gameplay/score.md 5)
}

i32 BehaviourHit::update(f32, bool abort) {
    // 0x10261D10
    Puppet* p = puppet();
    if (!p) return kDone;
    i32 r = kRunning;
    if (abort) {
        r = kAborted;
    } else if ((action_ == -1 && p->actions().genericDone(generic_)) ||        // 0x1025BEA0
               (p->actions().notPlaying(action_) && generic_ == -1)) {      // 0x1025BE80
        r = kDone;
    }

    // Killed standing: the death's generic action instead (category 2 first)
    if (p->category(0) && owner_->healthOf(false) == 0.0f && deathGeneric_ != -1 && generic_ != deathGeneric_ &&
        r == kDone) {
        p->categorySet(2);  // vt+0x120
        r = kRunning;
        playGeneric(deathGeneric_, false, false);  // 0x1000EC20
    }

    return r;
}

}  // namespace rabbids
