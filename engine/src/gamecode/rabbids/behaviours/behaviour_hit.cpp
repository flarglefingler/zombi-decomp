#include "rabbids/behaviours/behaviour_hit.h"

#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/actor.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/score_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

void zd_BehaviourHit::init(f32 damage, f32 impulse, u32 type, bool kill, bool animate, core::Vec3 pos,
                           core::Vec3 dir, i32 weaponType, zd_EntityHandle sender) {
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

void zd_BehaviourHit::init(const zd_Paf& paf, bool b) {
    // 0x10262650
    kill_ = (paf.type >> 23) & 1;
    animate_ = true;
    genericB1_ = false;
    paf_ = paf;
    b8B_ = b;
}

void zd_BehaviourHit::enter(bool resumed) {
    // 0x10260620
    zd_BehaviourAction::enter(resumed);  // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0
}

void zd_BehaviourHit::apply() {
    // 0x1025FDE0
    Entity* attacker = paf_.sender.get();  // 0x1025C1C0
    Actor* attackerPlayer = attacker ? dynamic_cast<Actor*>(attacker->zd_PlayableGet()) : nullptr;  // vt+0xAC
    f32 damage = paf_.damage;
    // (the attacker's damage statistic, +0x370, and a damage power-up's ×(1 + boost) on a zombie:
    // not mirrored)
    const f32 before = owner_->healthOf(head_);
    if (kill_ && damage - before < 0.0f) damage = before;
    f32 health = 0.0f;
    if (!kill_) {
        health = before - damage;
        if (0.0f <= -health) health = 0.0f;
    }
    const bool wasAlive = 0.0f < owner_->healthOf(head_);
    owner_->healthSet(health, head_, true);  // vt+0xE0
    killed_ = wasAlive && !(0.0f < owner_->healthOf(head_));
    if (killed_) owner_->killed(paf_.type);                  // vt+0x15C
    owner_->damageDone(attackerPlayer, damage, killed_);     // vt+0x164
    // (A headshot's kill with the bat, the boots or a firearm (weapon 10, 0x10054160): the award 3,
    // 0x102B12E0, and 0x1019F8A0(7), which does nothing: [I] the platform's award, not mirrored)
    // The attacker's credit: a player's playable attacker, a kill, the owner a zombie (0x10049490: its
    // object's rabbids::BunnyActor), outside the versus modes (the game flags' bit 6, [I] 0: T18),
    // the attacker's game player (+0x328)
    if (!attackerPlayer || !killed_) return;
    BunnyActor* zombie = owner_->object ? instanceOf<BunnyActor>(owner_->object) : nullptr;
    auto* playable = dynamic_cast<PlayableActor*>(attackerPlayer);
    zd_Player* gp = playable ? playable->player() : nullptr;
    if (!gp || !zombie) return;
    // The score's event: 7 a former survivor's zombie (+0xE7A), else 2 a special one (0x10054120),
    // else 1 (0x10024280 -> 0x102A80E0 with the game player's +0x1C)
    const i32 event = zombie->playerZombie() ? ScoreManager::kFormerSurvivor
                                             : zombie->special() ? ScoreManager::kSpecial : ScoreManager::kInfected;
    if (ScoreManager* s = ScoreManager::instance()) s->award(gp->index, event);
    // The weapon's handling category (0x10009250 -> 0x10059710 with the paf's weapon type, +0x48): a
    // kill more (0x1019AB40)
    if (const GameManager* g = GameManager::instance()) {
        const i32 category = g->weaponCategory(paf_.weaponType);
        if (category != -1) gp->weaponXpAdd(u32(category), 1);
    }
    gp->kills++;  // +0x450
    // (The kills' awards (0x102B13D0: 50, 100 and 200 kills; weapons 4 and 0x52's, 0x102B12E0) are
    // the platform's, and rabbids::TrackingGlobalManager's counters (DAT_10395FF4: 0x102E1280 with
    // the zombie's kind 0xB..0x12 or 0x20, and 0x23 with the weapon's 0x102E1170) the rendezvous
    // tracking's, which nothing in the game reads: [I] not mirrored, docs/gameplay/score.md 5)
}

i32 zd_BehaviourHit::update(f32, bool abort) {
    // 0x10261D10
    Puppet* p = puppet();
    if (!p) return kDone;
    i32 r = kRunning;
    if (abort) {
        r = kAborted;
    } else if ((action_ == -1 && p->actions().genericDone(generic_)) ||        // 0x1025BEA0
               (p->actions().zd_NotPlaying(action_) && generic_ == -1)) {      // 0x1025BE80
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
