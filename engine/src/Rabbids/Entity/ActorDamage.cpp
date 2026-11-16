#include <algorithm>
#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Managers/AchievementManager.h"
#include "Rabbids/Behaviours/DeathBehaviours.h"
#include "Rabbids/Behaviours/HitBehaviours.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/score_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/Random.h"

// What happens to a rabbids::Actor when it is harmed: member functions of Actor (declared in Actor.h), in four parts:
//   burn     the burn handle a paf with the burn bit starts (burnStart, 0x102543F0)
//   corpse   the cheap / full corpse switch and the test for going cheap (corpseSet 0x10254CC0, cheapAllowed 0x10254F20)
//   damage   the pafs: queued, sorted and dispatched by type (0x10254000, 0x10253210, 0x10255510), the death's start,
//            the explosion and burn draws (0x10254B90, 0x10254A90, 0x10254B40) and the combo meter (0x10254900)
//   fall     the fall and landing test the actor's update runs (fallUpdate, 0x1025395C..0x10253B40)
// Was: actor_burn.cpp, actor_corpse.cpp, actor_damage.cpp, actor_fall.cpp.
// Docs: docs/formats/motion.md 5.3, docs/gameplay/zombies.md 5.9, docs/gameplay/melee.md 5.2, 5.3.

namespace Rabbids {

namespace {
// The MOTION component's class (the modifier type a cheap corpse leaves applied)
constexpr i64 kMotionModifierType = 0x44;

// The puppet's categories (Puppet::category, 0x102720B0) this file asks for; [I] the names of 1, 2 and 7, from what the
// code does on them (0 and 4 are "upright" in docs/gameplay/zombies.md, 3 climbs and 4 crawls in docs/player.md)
constexpr i32 kCategoryUpright = 0;
constexpr i32 kCategoryAirborne = 1;  // [I] the fall's landing test runs while it holds (0x1025395C)
constexpr i32 kCategoryGround = 2;    // [I] also what a limp corpse is set to (vt+0x120), see ZombiePathMove.h
constexpr i32 kCategoryClimbing = 3;
constexpr i32 kCategoryCrawling = 4;
constexpr i32 kCategoryNotStanding7 = 7;  // [I] the hit behaviour's "not standing" test names 7, 2 and 3 (0x10254630)

// Ragdoll command 0x35 (0x10276080): [I] limp set (ZombieHitReactions.cpp names the same one kRagdollLimp)
constexpr i32 kRagdollLimp = 0x35;

// The puppet's action custom flag 8 (vt+0x118): [I] a hit reaction is picked only for an action without it (0x10254630)
constexpr u32 kActionCustomFlag8 = 8;

// The paf's type bits (DamageInfo::type, +4) the dispatch tests (0x10255510; docs/gameplay/melee.md 5.3)
constexpr u32 kPafTypeBullet = 0x100;  // bullets: the hit behaviour (vt+0x120)
constexpr u32 kPafTypeBurn = 0x200;  // sets the actor on fire (vt+0x118)
constexpr u32 kPafTypeObject = 0x400;  // [I] not mirrored (+0x318's behaviour, vt+0x11C)
constexpr u32 kPafTypeExplosion = 0x1000;  // behaviour 0xF
constexpr u32 kPafTypeFlag2000 = 0x2000;  // [I] its own bit in the hit family of melee.md 5.3, no name there
constexpr u32 kPafTypeSurface = 0x4000;  // a surface's damage (Actor::surfaceDamage), behaviour 0xD
constexpr u32 kPafTypePush = 0x8000;  // push (the boots' kick)
constexpr u32 kPafTypeFlag10000 = 0x10000;  // [I] no name in melee.md 5.3; the hit behaviour
constexpr u32 kPafTypeFlag20000 = 0x20000;  // [I] no name in melee.md 5.3; the hit behaviour
constexpr u32 kPafTypeFlag40000 = 0x40000;  // [I] not mirrored (0x10252700, 0x10262880)
constexpr u32 kPafTypeKilled = 0x80000;  // killed outright, taken away
constexpr u32 kPafTypeMelee = 0x100000;  // melee (the bat's)

// The weapon types whose kill has an achievement (0x102B12E0 award): [I] the pairing is the DLL's, the names are ours
constexpr i32 kWeaponType4 = 4;
constexpr u32 kAchievementOfWeaponType4 = 5;
constexpr i32 kWeaponType52 = 0x52;
constexpr u32 kAchievementOfWeaponType52 = 4;

// A value (a damage, a direction's length) at most this counts as none (0x10254000, 0x10253210, 0x10254A90)
constexpr f32 kNearZero = 0.0001f;

// The random generator's integer draw to a float in [0, 1) (the same scale ZombieHitReactions.cpp uses): 1 / 131071
constexpr f32 kRandomScale = 7.629453e-06f;

// The combat levels of a hit and of the combo meter (m_DamageCombo_{Light,Medium,Heavy}Hit*, 0x10254900); [I] the
// names, from the light, medium and heavy hits of docs/gameplay/melee.md 5.3
constexpr i32 kComboLevelLight = 1;
constexpr i32 kComboLevelMedium = 2;
constexpr i32 kComboLevelHeavy = 3;

// Water this deep or shallower lets the fall's grace timer run (0x1025395C..0x10253B40); [I] named by use
constexpr f32 kShallowWaterDepth = 0.1f;
}  // namespace

// ---- Burn ----

void Actor::burnStart(const DamageInfo& paf, bool) {
    // 0x102543F0: keep one burn handle; subsequent hits do not refresh its clocks.
    if (!burn_.null()) return;

    auto burn = std::make_unique<BehaviourBurn>();
    burn->init(paf);
    startDirect(burn_, std::move(burn));
}

// ---- Corpse ----

// rabbids::Actor's corpse: the switch the enemy manager's cadaver list makes each frame between a
// cheap corpse (frozen: its puppet object's modifiers off but its MOTION components) and a full
// one (its ragdoll limp), and the test for going cheap. docs/formats/motion.md 5.3,
// docs/gameplay/zombies.md 5.9.

void Actor::corpseSet(bool cheap) {
    // 0x10254CC0 (the puppet through +0xBC's vt+0x94(0))
    Puppet* puppet = puppet_;
    const bool limp = !cheap && puppet && !puppet->ragdollFull();
    if (cheap_ == cheap && !limp) return;

    if (puppet) {
        if (cheap_ != cheap) {
            const ai::AIFunctionTable& ai = *g_AIFunctionTable;
            if (!cheap) {
                // The kept ranks applied again (MDF_ControlApplySet(1)), the list emptied
                for (i64 rank : frozen_) {
                    if (MDF* modifier = ai.OBJ_MdfByRankGet(puppet->object, rank)) ai.MDF_ControlApplySet(modifier, 1);
                }

                frozen_.clear();
            } else {
                // Each applied modifier that isn't a MOTION component switched off, its rank kept
                // (0x10107270)
                const i64 count = ai.OBJ_MdfCountGet(puppet->object);
                for (i64 i = 0; i < count; i++) {
                    MDF* modifier = ai.OBJ_MdfByRankGet(puppet->object, i);
                    if (!modifier || ai.MDF_IsApply(modifier) == 0 || ai.MDF_GetType(modifier) == kMotionModifierType)
                        continue;

                    frozen_.push_back(i);
                    ai.MDF_ControlApplySet(modifier, 0);
                }
            }
        }

        if (limp) {
            puppet->categorySet(kCategoryGround);  // vt+0x120
            puppet->ragdollUsedSet(true);  // +0x284
            puppet->ragdollCommand(kRagdollLimp, 0.0f);  // 0x10276080
        }

        puppet->ragdollStateUpdate();  // 0x10275F30
    }

    cheap_ = cheap;
}

bool Actor::cheapAllowed() const {
    // 0x10254F20
    const Puppet* puppet = puppet_;

    // vt+0x74 (0x10054340): the puppet's vt+0xB4(0), or without one its speed (vt+0x6C, 0) at
    // most 1e−7
    const bool still = cheap_ || (puppet ? puppet->atRest() : true);
    const bool deathAlone = behaviours_.count() == 1 && isRunning(kBehaviourDeath);  // 0x1025DA00, 0x1025DA10
    const bool noPaf = pafs_.empty();  // +0x350

    if (puppet && !puppet->corpseQuiet()) return false;  // vt+0x158

    return still && noPaf && deathAlone;
}

// ---- Damage ----

// rabbids::Actor's damage: the pafs it receives (Callback_Paf on its puppet's rank-0 modifier),
// queued (vt+0x110, 0x10254000) and dispatched by its update (0x10253210), the dispatch by type
// (0x10255510), the death's start, and the combo meter its hits are graded with (0x10254900).
// docs/gameplay/melee.md 5.2, 5.3.

void Actor::decayEnd() {
    // 0x1006D370 -> 0x102A7010. [I] T203: AIBasic +0x18's optional lifetime
    // gate has no host representation; the ordinary null-gate path is mirrored.
    if (auto* manager = EntityManager::instance()) manager->destroyAdd(this);
}

void Actor::activated() {
    // vt+0xB8 (0x102553C0): with a puppet, Callback_Paf on its object's rank-0 modifier
    // (0x100106E0). [I] slib::ai vt+0x140 with the puppet's object isn't mirrored.
    if (!puppet_) return;

    if (MDF* modifier = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0)) {
        pafListenerAdd(modifier, this, &callbackPaf);
    }
}

void Actor::deactivated() {
    // vt+0xBC (0x10255420): its record taken out (0x10010840)
    if (!puppet_) return;

    if (MDF* modifier = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0)) {
        pafListenerRemove(modifier, this, &callbackPaf);
    }
}

void Actor::puppetChanged(Puppet* oldPuppet) {
    // 0x10255460 (puppetSet, 0x1025C780, has set +0xBC before vt+0xC8)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (oldPuppet && puppet_) {
        if (MDF* modifier = ai.OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerRemove(modifier, this, &callbackPaf);
    }

    if (puppet_ && active()) {
        if (MDF* modifier = ai.OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerAdd(modifier, this, &callbackPaf);
    }

    Entity::puppetChanged(oldPuppet);  // 0x1025C2D0
}

void Actor::callbackPaf(ai::Model* instance, const DamageInfo& paf) {
    // 0x102529E0 -> 0x102542A0: +0x32D, the paf queued (vt+0x110). [I] With +0x2C8 (the frozen
    // flag) its vt+0x1A0(0) unfreezes it: not mirrored, nothing freezes an actor here.
    Actor& actor = *static_cast<Actor*>(instance);
    actor.pafReceived_ = true;
    actor.pafQueue(paf);
}

void Actor::pafQueue(const DamageInfo& incoming) {
    // 0x10254000
    DamageInfo paf = incoming;
    if (kNearZero < paf.damage) {
        paf.dir = {paf.dir.x * paf.damage, paf.dir.y * paf.damage, paf.dir.z * paf.damage};
        paf.pos = {paf.pos.x * paf.damage, paf.pos.y * paf.damage, paf.pos.z * paf.damage};
    }

    // The last of the queue with the same type takes it in
    DamageInfo* sameType = nullptr;
    for (DamageInfo& queued : pafs_) {
        if (queued.type == paf.type) sameType = &queued;
    }

    if (sameType) {
        sameType->dir = {sameType->dir.x + paf.dir.x, sameType->dir.y + paf.dir.y, sameType->dir.z + paf.dir.z};
        sameType->pos = {sameType->pos.x + paf.pos.x, sameType->pos.y + paf.pos.y, sameType->pos.z + paf.pos.z};
        sameType->damage = sameType->damage + paf.damage;
        sameType->impulse = sameType->impulse + paf.impulse;
        if (!paf.parts.empty()) sameType->parts.push_back(paf.parts.front());

        return;
    }

    pafs_.push_back(std::move(paf));
}

void Actor::pafsDispatch() {
    // 0x10253210's part, while +0x2F8: +0x31C, +0x308 and +0x30C cleared; the queue sorted by
    // damage (0x1006C1A0 with 0x102554F0: a.damage < b.damage). [I] The sort's order between equal
    // damages is the C++ library's.
    pafFrame_ = false;
    pafMax_ = 0.0f;
    std::sort(pafs_.begin(), pafs_.end(),
              [](const DamageInfo& first, const DamageInfo& second) { return first.damage < second.damage; });

    const std::vector<DamageInfo> queue = std::move(pafs_);
    pafs_.clear();

    for (DamageInfo paf : queue) {
        pafFrame_ = true;
        if (pafMax_ - paf.damage < 0.0f) pafMax_ = paf.damage;

        const f32 length = std::sqrt(paf.dir.y * paf.dir.y + paf.dir.x * paf.dir.x + paf.dir.z * paf.dir.z);
        if (kNearZero <= length) {
            const f32 inverseLength = 1.0f / length;
            paf.dir = {inverseLength * paf.dir.x, inverseLength * paf.dir.y, inverseLength * paf.dir.z};
            if (m_DamageCoefFromDotDir) {
                // × the curve at dot(−dir, the object's sight) (vt+0x2C)
                const Gear::Vec3 sight = object->sightGet();
                const f32 dotWithSight = -paf.dir.y * sight.y + -paf.dir.x * sight.x + -paf.dir.z * sight.z;
                paf.damage = g_AIFunctionTable->MTH_FloatCurve(m_DamageCoefFromDotDir, dotWithSight) * paf.damage;
            }
        } else {
            const Gear::Vec3 sight = object->sightGet();
            paf.dir = {-sight.x, -sight.y, -sight.z};
        }

        if (0.0f < paf.damage) {
            const f32 inverseDamage = 1.0f / paf.damage;
            paf.pos = {paf.pos.x * inverseDamage, paf.pos.y * inverseDamage, paf.pos.z * inverseDamage};
        }

        pafReceive(paf);  // vt+0x160
    }

    // 0x10253210: +0x308 records a nonempty batch; vt+0x168 receives +0x30C's maximum.
    if (pafFrame_) pafBatchEnd(pafMax_);
}

void Actor::actorUpdate(f32 dt) {
    // 0x10253210
    entityUpdate(dt);  // 0x1025B790

    if (damageable_) {
        // 0x10253210: release an ended burn before dispatching this frame's pafs.
        if (burn_.ended()) burn_.release();

        groundMaterialUpdate(dt);  // 0x10255B50 ([I] the electrified handle +0x318 remains unmirrored)
        pafsDispatch();

        // The death: dead (vt+0x114) with a behaviour 2 whose channels the mask has, not running
        // yet and allowed (0x1025DA60 forced): the time dead (+0x2F4) 0, started directly
        // (0x1019AF50), then vt+0x1C4 (nothing for the player); once it runs, the time dead
        // counted while vt+0x188. ((The +0x18 gate, vt+8: none here.) The death over (vt+0x18C):
        // revival (vt+0x180, behaviour 1) remains [I]; decay follows vt+0x19C once released)
        const BehaviourSlot* deathSlot = table_->slot(kBehaviourDeath);
        if (dead() && deathSlot && deathSlot->factory &&
            (deathSlot->channels & behaviours_.mask()) == deathSlot->channels) {
            if (!isRunning(kBehaviourDeath) &&
                behaviours_.canDo(deathSlot->priority, deathSlot->channels, deathSlot->blocked, true)) {
                timeDead_ = 0.0f;
                if (std::unique_ptr<Behaviour> death = deathBehaviour()) {
                    BehaviourHandle handle;
                    startDirect(handle, std::move(death));
                }
            } else {
                if (deathCounting()) timeDead_ = dt + timeDead_;

                // 0x102538DC..10253942: only after death, no revival, released and
                // allowed by the behaviour table. Behaviour 3 is resumable.
                // vt+0x178 is false for Actor and BunnyActor (0x1000B910).
                const auto* decaySlot = table_->slot(kBehaviourDecay);
                if (deathOver() && !reviving() && decayAllowed() && decaySlot && decaySlot->factory &&
                    canDo(kBehaviourDecay, false)) {
                    BehaviourHandle handle;
                    startResumable(handle, kBehaviourDecay);
                }
            }
        }
    }

    fallUpdate(dt);

    // (0x10255AC0, the six effect records' timers: not mirrored, OT-1225: only GenericEnemy_Actor writes them.)
    // The combo's timers
    if (0.0f < comboTime_) {
        comboTime_ = comboTime_ - dt;
        if (comboTime_ <= 0.0f) {
            comboTime_ = 0.0f;
            comboCount_ = 0;
            comboLevel_ = 0;
        }
    }

    if (0.0f < noAnimTime_) {
        f32 remaining = noAnimTime_ - dt;
        if (remaining < 0.0f) remaining = 0.0f;
        noAnimTime_ = remaining;
    }
}

namespace {
// The table's behaviour of `id` (0x1025D300, when the table has a factory for it), else the class
// the DLL makes in its place (0x98 bytes: 0x1025FD60 under the id's vtable; 0xA0 for 9)
template <typename T>
std::unique_ptr<T> hitMake(const BehaviourTable& table, i32 id) {
    std::unique_ptr<Behaviour> behaviour = table.create(id);
    if (auto* typed = dynamic_cast<T*>(behaviour.get())) {
        behaviour.release();
        return std::unique_ptr<T>(typed);
    }

    return std::make_unique<T>();
}
}  // namespace

void Actor::pafDispatch(const DamageInfo& paf) {
    // 0x10255510
    const u32 type = paf.type;
    std::unique_ptr<Behaviour> behaviour;

    if (type & kPafTypeExplosion) {
        // An explosion: behaviour 0xF, the table's (when its factory is set) or the same class
        // made in its place (0x98 bytes, 0x1025FD60 under vtable 0x103244AC), with the paf
        // (0x10262500)
        auto explosion = hitMake<BehaviourHitExplosion>(*table_, kBehaviourHitExplosion);
        explosion->initExplosion(paf);
        behaviour = std::move(explosion);
    } else if (type & kPafTypeObject) {
        // (+0x318's behaviour, vt+0x11C; +0x31C the damage. [I] Not mirrored)
    } else if (type & kPafTypeKilled) {
        // Killed outright, taken away: vt+0x1A4 (the zombie's 0x10095F80: the game player's kill
        // notice 0x1010AB30, the statistic 0xE, the death callbacks vt+0x1B0 = 0x10254210; [I] none
        // mirrored, as the death's own); with health left and a sender with a playable actor (vt+0xAC),
        // the kill's credit: the score's event 1 for its game player (+0x328's +0x1C, 0x102A80E0), the
        // paf's weapon type's handling category a kill more (0x10059710, 0x1019AB40), the game
        // player's kills (+0x450) one more, the kills' awards 0x102B13D0 and weapon types 4 and 0x52's
        // 0x102B12E0 (0x10272340 does nothing); then the entity manager's destroy list (0x102A7010): its object goes at
        // the manager's next update, the health untouched, no death, no corpse
        if (0.0f < m_Health) {
            Entity* sender = paf.sender.get();  // 0x1025C1C0
            auto* playable = sender ? dynamic_cast<PlayableActor*>(sender->playableGet()) : nullptr;
            if (Player* gamePlayer = playable ? playable->player() : nullptr) {
                if (ScoreManager* scoreManager = ScoreManager::instance()) {
                    scoreManager->award(gamePlayer->index, ScoreManager::kInfected);
                }

                if (const GameManager* gameManager = GameManager::instance()) {
                    const i32 category = gameManager->weaponCategory(paf.weaponType);
                    if (category != -1) gamePlayer->weaponXpAdd(u32(category), 1);
                }

                gamePlayer->kills++;
                if (AchievementManager* achievements = AchievementManager::instance()) {
                    achievements->killsCheck(gamePlayer->kills);  // 0x102B13D0
                    if (paf.weaponType == kWeaponType4)
                        achievements->award(kAchievementOfWeaponType4);
                    else if (paf.weaponType == kWeaponType52)
                        achievements->award(kAchievementOfWeaponType52);
                }
            }
        }

        deathCallbacksRun();  // 0x10095F80 -> vt+0x1B0, even without a death behaviour
        if (EntityManager* entityManager = EntityManager::instance()) entityManager->destroyAdd(this);
    } else if (type & kPafTypeBullet) {
        behaviour = hitBehaviour(paf);  // vt+0x120
    } else if (type & kPafTypeSurface) {
        // A surface's damage (Actor::surfaceDamage): vt+0x124 (0x10254890) with the damage and the
        // sender (0x1025C1C0), behaviour 0xD, the table's or the class made in its place
        auto surface = hitMake<BehaviourHitSurface>(*table_, kBehaviourHitSurface);
        surface->initSurface(paf.damage, paf.sender.get());
        behaviour = std::move(surface);
    } else if ((type & (kPafTypePush | kPafTypeFlag2000)) || (type & kPafTypeMelee) || (type & kPafTypeFlag20000)) {
        behaviour = hitBehaviour(paf);
    } else if (type & kPafTypeFlag40000) {
        // (0x10252700, 0x10262880. [I] Not mirrored)
    } else if (type & kPafTypeFlag10000) {
        behaviour = hitBehaviour(paf);
    }

    if (behaviour) {
        BehaviourHandle handle;
        startDirect(handle, std::move(behaviour));  // 0x10253F60
    }

    if (type & kPafTypeBurn) burnStart(paf, false);  // 0x10255510, vt+0x118
}

std::unique_ptr<Behaviour> Actor::hitBehaviour(const DamageInfo& paf) {
    // 0x10254630: with the puppet (vt+0x94(0)) standing (not in categories 7, 2 or 3) and its action
    // without custom flag 8 (vt+0x118): health at most 0 → behaviour 8 (0x10252660, init
    // 0x10262780), else 7 (0x10092E50, init 0x10262650 with 1); otherwise 9 when a ragdoll may run
    // (0x10276530, init 0x10262730 with 1), else 8
    Puppet* hitPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (!hitPuppet) return nullptr;

    if (!hitPuppet->category(kCategoryNotStanding7) && !hitPuppet->category(kCategoryGround) &&
        !hitPuppet->category(kCategoryClimbing) && !(hitPuppet->customFlags() & kActionCustomFlag8)) {
        if (m_Health <= 0.0f) {
            auto down = hitMake<BehaviourHitReactionDown>(*table_, kBehaviourHitReactionDown);
            down->initDown(paf);
            return down;
        }

        auto reaction = hitMake<BehaviourHitReaction>(*table_, kBehaviourHitReaction);
        reaction->initHit(paf, true);
        return reaction;
    }

    if (!hitPuppet->ragdollAllowed()) {
        auto down = hitMake<BehaviourHitReactionDown>(*table_, kBehaviourHitReactionDown);
        down->initDown(paf);
        return down;
    }

    auto ragdoll = hitMake<BehaviourHitReactionRagdoll>(*table_, kBehaviourHitReactionRagdoll);
    ragdoll->initRagdoll(paf, true);
    return ragdoll;
}

std::unique_ptr<Behaviour> Actor::deathBehaviour() {
    // 0x1019AF50: the table's behaviour 2 (the actor's table, +0x324: the zombies' and the
    // player's both have one, 0x1000D9D0), else the default death (0x58 bytes, vtable 0x1031A388)
    if (const BehaviourSlot* deathSlot = table_->slot(kBehaviourDeath); deathSlot && deathSlot->factory) {
        return table_->create(kBehaviourDeath);
    }

    return std::make_unique<BehaviourDeath>();
}

// The `#pragma clang fp contract(off)` lines below govern the code after them to the end of the file.

bool Actor::explosionEjects(f32 damage) const {
    // 0x10254B90
#pragma clang fp contract(off)
    const f32 threshold = (m_DamageExplosion_EjectionThresholdMin[1] - m_DamageExplosion_EjectionThresholdMin[0]) *
                              g_zd_RandomTable.next() +
                          m_DamageExplosion_EjectionThresholdMin[0];

    return threshold < damage;
}

i32 Actor::explosionLimbs(f32 damage) const {
    // 0x10254A90
#pragma clang fp contract(off)
    const f32 threshold =
        (m_DamageExplosion_DismemberedLimbThresholdMin[1] - m_DamageExplosion_DismemberedLimbThresholdMin[0]) *
            g_zd_RandomTable.next() +
        m_DamageExplosion_DismemberedLimbThresholdMin[0];

    if (!(kNearZero < threshold)) return 0;

    f32 limbs = damage / threshold;
    limbs = 0.0f < limbs ? limbs + 0.5f : limbs - 0.5f;

    return i32(limbs);  // (cvttss2si, then the float's fistp under truncation)
}

bool Actor::burnDraw() const {
    // 0x10254B40
#pragma clang fp contract(off)
    return f32(i32(g_zd_Random.step())) * kRandomScale < m_DamageExplosion_BurningProbability;
}

i32 Actor::comboGrade(f32 damage, bool fatal, bool& down, bool& animate) {
    // 0x10254900
    // The hit's own level: heavy when fatal or past the heavy threshold, medium past the medium one, else light
    i32 level = kComboLevelLight;
    if (fatal || (comboThreshold_[2] <= damage && damage != comboThreshold_[2]))
        level = kComboLevelHeavy;
    else if (comboThreshold_[1] <= damage && damage != comboThreshold_[1])
        level = kComboLevelMedium;

    animate = animate && (down || noAnimTime_ == 0.0f);
    const i32 currentLevel = comboLevel_;
    i32 grade = level;

    if (currentLevel < level) {
        comboCount_ = 1;
        comboLevel_ = level;
        animate = true;
    } else if (animate) {
        comboCount_ = comboCount_ + 1;
        grade = currentLevel;
        if (currentLevel == kComboLevelLight) {
            if (comboNumber_[0] < comboCount_) {
                comboLevel_ = kComboLevelMedium;
                grade = kComboLevelMedium;
                comboCount_ = 1;
            }
        } else if (currentLevel == kComboLevelMedium) {
            if (comboNumber_[1] < comboCount_) {
                comboLevel_ = kComboLevelHeavy;
                grade = kComboLevelHeavy;
                comboCount_ = 1;
            }
        } else if (currentLevel == kComboLevelHeavy && comboNumber_[2] < comboCount_) {
            down = true;
            comboLevel_ = 0;
            comboCount_ = 0;
        }
    }

    // The timers by the level now held
    switch (comboLevel_) {
        case kComboLevelLight:
        case kComboLevelMedium:
        case kComboLevelHeavy:
            comboTime_ = comboTimer_[comboLevel_ - 1];
            if (animate) noAnimTime_ = comboNoAnimTimer_[comboLevel_ - 1];
            break;
        default:
            comboTime_ = 0.0f;
            noAnimTime_ = 0.0f;
            break;
    }

    return grade;
}

// ---- Fall ----

void Actor::fallUpdate(f32 dt) {
    // 0x1025395C..0x10253B40, part of Actor::update (0x10253210).
    if (!puppet_) return;

    Puppet* bodyPuppet = puppet_->puppetOfKind(0);
    if (!bodyPuppet) return;

    const Gear::Vec3 speed = velocity();
    Gear::Vec3 normal{0, 1, 0};  // DAT_1035C0DC
    Gear::Vec3 surfaceVelocity{};  // zero
    const bool wall = bodyPuppet->wallContact(normal, surfaceVelocity);
    const bool ground = bodyPuppet->groundContact(normal, surfaceVelocity);

    auto enabled = [&](i32 id) {
        // 0x102527F0 / 0x10252830: factory present and all channels in the mask.
        const BehaviourSlot* slot = table_->slot(id);
        return slot && slot->factory && (slot->channels & behaviours_.mask()) == slot->channels;
    };

    if (bodyPuppet->category(kCategoryAirborne)) {
        ignoreImpactTimer_ = std::max(0.0f, ignoreImpactTimer_ - dt);
        if ((wall || ground) && ignoreImpactTimer_ == 0) {
            if (enabled(kBehaviourHitLanding)) {
                auto behaviour = table_->create(kBehaviourHitLanding);
                auto* landing = dynamic_cast<BehaviourHitLanding*>(behaviour.get());
                if (landing) {
                    const f32 height = fallReference_ - object->posGet().z;
                    landing->configure(false, 0, 0, normal, surfaceVelocity, height);
                    BehaviourHandle handle;
                    startDirect(handle, std::move(behaviour));
                }
            }

            ignoreImpactTimer_ = ignoreImpactDuration_;
        }
    } else if ((bodyPuppet->category(kCategoryUpright) || bodyPuppet->category(kCategoryCrawling) ||
                bodyPuppet->category(kCategoryGround)) &&
               !bodyPuppet->waterDepthOver(kShallowWaterDepth)) {
        ignoreImpactTimer_ = ignoreImpactDuration_;
        if (!ground && minFallSpeed_ <= -speed.z && bodyPuppet->canFall() && !isRunning(kBehaviourFall) &&
            enabled(kBehaviourFall)) {
            BehaviourHandle handle;
            startDirect(handle, table_->create(kBehaviourFall));
        }
    }

    if (ground || !(speed.z < 0)) fallReference_ = object->posGet().z;
}

}  // namespace Rabbids
