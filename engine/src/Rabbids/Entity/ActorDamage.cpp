#include <algorithm>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Behaviours/HitBehaviours.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

// ActorDamage (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ActorDamage.cpp                     (no class of its own)
//   ActorDamage.cpp                   (no class of its own)
//   ActorDamage.cpp                   (no class of its own)
//   ActorDamage.cpp                     (no class of its own)

namespace Rabbids {

void Actor::burnStart(const DamageInfo& paf, bool) {
    // 0x102543F0: keep one burn handle; subsequent hits do not refresh its clocks.
    if (!burn_.null()) return;
    auto b = std::make_unique<BehaviourBurn>();
    b->init(paf);
    startDirect(burn_, std::move(b));
}

}  // namespace Rabbids

// rabbids::Actor's corpse: the switch the enemy manager's cadaver list makes each frame between a
// cheap corpse (frozen: its puppet object's modifiers off but its MOTION components) and a full
// one (its ragdoll limp), and the test for going cheap. docs/formats/motion.md 5.3,
// docs/gameplay/zombies.md 5.9.

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace Rabbids {

namespace {
constexpr i64 kMotion = 0x44;  // the MOTION component's class
}  // namespace

void Actor::corpseSet(bool cheap) {
    // 0x10254CC0 (the puppet through +0xBC's vt+0x94(0))
    Puppet* p = puppet_;
    const bool limp = !cheap && p && !p->ragdollFull();
    if (cheap_ == cheap && !limp) return;
    if (p) {
        if (cheap_ != cheap) {
            const ai::AIFunctionTable& ai = *g_AIFunctionTable;
            if (!cheap) {
                // The kept ranks applied again (MDF_ControlApplySet(1)), the list emptied
                for (i64 rank : frozen_)
                    if (MDF* m = ai.OBJ_MdfByRankGet(p->object, rank)) ai.MDF_ControlApplySet(m, 1);
                frozen_.clear();
            } else {
                // Each applied modifier that isn't a MOTION component switched off, its rank kept
                // (0x10107270)
                const i64 n = ai.OBJ_MdfCountGet(p->object);
                for (i64 i = 0; i < n; i++) {
                    MDF* m = ai.OBJ_MdfByRankGet(p->object, i);
                    if (!m || ai.MDF_IsApply(m) == 0 || ai.MDF_GetType(m) == kMotion) continue;
                    frozen_.push_back(i);
                    ai.MDF_ControlApplySet(m, 0);
                }
            }
        }

        if (limp) {
            p->categorySet(2);            // vt+0x120
            p->ragdollUsedSet(true);      // +0x284
            p->ragdollCommand(0x35, 0.0f);  // 0x10276080
        }

        p->ragdollStateUpdate();  // 0x10275F30
    }

    cheap_ = cheap;
}

bool Actor::cheapAllowed() const {
    // 0x10254F20
    const Puppet* p = puppet_;

    // vt+0x74 (0x10054340): the puppet's vt+0xB4(0), or without one its speed (vt+0x6C, 0) at
    // most 1e−7
    const bool still = cheap_ || (p ? p->atRest() : true);
    const bool deathAlone = behaviours_.count() == 1 && isRunning(2);  // 0x1025DA00, 0x1025DA10
    const bool noPaf = pafs_.empty();                                    // +0x350

    if (p && !p->corpseQuiet()) return false;                            // vt+0x158
    return still && noPaf && deathAlone;
}

}  // namespace Rabbids

namespace Rabbids {}  // namespace Rabbids

// rabbids::Actor's damage: the pafs it receives (Callback_Paf on its puppet's rank-0 modifier),
// queued (vt+0x110, 0x10254000) and dispatched by its update (0x10253210), the dispatch by type
// (0x10255510), the death's start, and the combo meter its hits are graded with (0x10254900).
// docs/gameplay/melee.md 5.2, 5.3.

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

namespace Rabbids {

void Actor::decayEnd() {
    // 0x1006D370 -> 0x102A7010. [I] T203: AIBasic +0x18's optional lifetime
    // gate has no host representation; the ordinary null-gate path is mirrored.
    if (auto* manager = EntityManager::instance()) manager->destroyAdd(this);
}

void Actor::activated() {
    // vt+0xB8 (0x102553C0): with a puppet, Callback_Paf on its object's rank-0 modifier
    // (0x100106E0). [I] slib::ai vt+0x140 with the puppet's object isn't mirrored.
    if (!puppet_) return;
    if (MDF* m = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerAdd(m, this, &callbackPaf);
}

void Actor::deactivated() {
    // vt+0xBC (0x10255420): its record taken out (0x10010840)
    if (!puppet_) return;
    if (MDF* m = g_AIFunctionTable->OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerRemove(m, this, &callbackPaf);
}

void Actor::puppetChanged(Puppet* old) {
    // 0x10255460 (puppetSet, 0x1025C780, has set +0xBC before vt+0xC8)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (old && puppet_)
        if (MDF* m = ai.OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerRemove(m, this, &callbackPaf);
    if (puppet_ && active())
        if (MDF* m = ai.OBJ_MdfByRankGet(puppet_->object, 0)) pafListenerAdd(m, this, &callbackPaf);
    Entity::puppetChanged(old);  // 0x1025C2D0
}

void Actor::callbackPaf(ai::Model* instance, const DamageInfo& paf) {
    // 0x102529E0 -> 0x102542A0: +0x32D, the paf queued (vt+0x110). [I] With +0x2C8 (the frozen
    // flag) its vt+0x1A0(0) unfreezes it: not mirrored, nothing freezes an actor here.
    Actor& a = *static_cast<Actor*>(instance);
    a.pafReceived_ = true;
    a.pafQueue(paf);
}

void Actor::pafQueue(const DamageInfo& in) {
    // 0x10254000
    DamageInfo p = in;
    if (0.0001f < p.damage) {
        p.dir = {p.dir.x * p.damage, p.dir.y * p.damage, p.dir.z * p.damage};
        p.pos = {p.pos.x * p.damage, p.pos.y * p.damage, p.pos.z * p.damage};
    }

    // The last of the queue with the same type takes it in
    DamageInfo* same = nullptr;
    for (DamageInfo& q : pafs_)
        if (q.type == p.type) same = &q;
    if (same) {
        same->dir = {same->dir.x + p.dir.x, same->dir.y + p.dir.y, same->dir.z + p.dir.z};
        same->pos = {same->pos.x + p.pos.x, same->pos.y + p.pos.y, same->pos.z + p.pos.z};
        same->damage = same->damage + p.damage;
        same->impulse = same->impulse + p.impulse;
        if (!p.parts.empty()) same->parts.push_back(p.parts.front());

        return;
    }

    pafs_.push_back(std::move(p));
}

void Actor::pafsDispatch() {
    // 0x10253210's part, while +0x2F8: +0x31C, +0x308 and +0x30C cleared; the queue sorted by
    // damage (0x1006C1A0 with 0x102554F0: a.damage < b.damage). [I] The sort's order between equal
    // damages is the C++ library's.
    pafFrame_ = false;
    pafMax_ = 0.0f;
    std::sort(pafs_.begin(), pafs_.end(), [](const DamageInfo& a, const DamageInfo& b) { return a.damage < b.damage; });
    const std::vector<DamageInfo> queue = std::move(pafs_);
    pafs_.clear();

    for (DamageInfo p : queue) {
        pafFrame_ = true;
        if (pafMax_ - p.damage < 0.0f) pafMax_ = p.damage;
        const f32 len = std::sqrt(p.dir.y * p.dir.y + p.dir.x * p.dir.x + p.dir.z * p.dir.z);
        if (0.0001f <= len) {
            const f32 k = 1.0f / len;
            p.dir = {k * p.dir.x, k * p.dir.y, k * p.dir.z};
            if (m_DamageCoefFromDotDir) {
                // × the curve at dot(−dir, the object's sight) (vt+0x2C)
                const Gear::Vec3 s = object->sightGet();
                const f32 d = -p.dir.y * s.y + -p.dir.x * s.x + -p.dir.z * s.z;
                p.damage = g_AIFunctionTable->MTH_FloatCurve(m_DamageCoefFromDotDir, d) * p.damage;
            }
        } else {
            const Gear::Vec3 s = object->sightGet();
            p.dir = {-s.x, -s.y, -s.z};
        }

        if (0.0f < p.damage) {
            const f32 k = 1.0f / p.damage;
            p.pos = {p.pos.x * k, p.pos.y * k, p.pos.z * k};
        }

        pafReceive(p);  // vt+0x160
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
        const BehaviourSlot* s = table_->slot(2);
        if (dead() && s && s->factory && (s->channels & behaviours_.mask()) == s->channels) {
            if (!isRunning(2) && behaviours_.canDo(s->priority, s->channels, s->blocked, true)) {
                timeDead_ = 0.0f;
                if (std::unique_ptr<Behaviour> b = deathBehaviour()) {
                    BehaviourHandle h;
                    startDirect(h, std::move(b));
                }
            } else {
                if (deathCounting()) timeDead_ = dt + timeDead_;

                // 0x102538DC..10253942: only after death, no revival, released and
                // allowed by the behaviour table. Behaviour 3 is resumable.
                // vt+0x178 is false for Actor and BunnyActor (0x1000B910).
                const auto* decay = table_->slot(3);
                if (deathOver() && !reviving() && decayAllowed() && decay && decay->factory && canDo(3, false)) {
                    BehaviourHandle h;
                    startResumable(h, 3);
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
        f32 t = noAnimTime_ - dt;
        if (t < 0.0f) t = 0.0f;
        noAnimTime_ = t;
    }
}

namespace {
// The table's behaviour of `id` (0x1025D300, when the table has a factory for it), else the class
// the DLL makes in its place (0x98 bytes: 0x1025FD60 under the id's vtable; 0xA0 for 9)
template <typename T>
std::unique_ptr<T> hitMake(const BehaviourTable& table, i32 id) {
    std::unique_ptr<Behaviour> b = table.create(id);
    if (auto* t = dynamic_cast<T*>(b.get())) {
        b.release();
        return std::unique_ptr<T>(t);
    }

    return std::make_unique<T>();
}
}  // namespace

void Actor::pafDispatch(const DamageInfo& paf) {
    // 0x10255510
    const u32 t = paf.type;
    std::unique_ptr<Behaviour> b;

    if (t & 0x1000) {
        // An explosion: behaviour 0xF, the table's (when its factory is set) or the same class
        // made in its place (0x98 bytes, 0x1025FD60 under vtable 0x103244AC), with the paf
        // (0x10262500)
        auto e = hitMake<BehaviourHitExplosion>(*table_, 0xF);
        e->initExplosion(paf);
        b = std::move(e);
    } else if (t & 0x400) {
        // (+0x318's behaviour, vt+0x11C; +0x31C the damage. [I] Not mirrored)
    } else if (t & 0x80000) {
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
            if (Player* gp = playable ? playable->player() : nullptr) {
                if (ScoreManager* s = ScoreManager::instance()) s->award(gp->index, ScoreManager::kInfected);
                if (const GameManager* g = GameManager::instance()) {
                    const i32 category = g->weaponCategory(paf.weaponType);
                    if (category != -1) gp->weaponXpAdd(u32(category), 1);
                }

                gp->kills++;
                if (AchievementManager* manager = AchievementManager::instance()) {
                    manager->killsCheck(gp->kills);  // 0x102B13D0
                    if (paf.weaponType == 4)
                        manager->award(5);
                    else if (paf.weaponType == 0x52)
                        manager->award(4);
                }
            }
        }

        deathCallbacksRun();  // 0x10095F80 -> vt+0x1B0, even without a death behaviour
        if (EntityManager* m = EntityManager::instance()) m->destroyAdd(this);
    } else if (t & 0x100) {
        b = hitBehaviour(paf);  // vt+0x120
    } else if (t & 0x4000) {
        // A surface's damage (Actor::surfaceDamage): vt+0x124 (0x10254890) with the damage and the
        // sender (0x1025C1C0), behaviour 0xD, the table's or the class made in its place
        auto h = hitMake<BehaviourHitSurface>(*table_, 0xD);
        h->initSurface(paf.damage, paf.sender.get());
        b = std::move(h);
    } else if ((t & 0xA000) || (t & 0x100000) || (t & 0x20000)) {
        b = hitBehaviour(paf);
    } else if (t & 0x40000) {
        // (0x10252700, 0x10262880. [I] Not mirrored)
    } else if (t & 0x10000) {
        b = hitBehaviour(paf);
    }

    if (b) {
        BehaviourHandle h;
        startDirect(h, std::move(b));  // 0x10253F60
    }

    if (t & 0x200) burnStart(paf, false); // 0x10255510, vt+0x118
}

std::unique_ptr<Behaviour> Actor::hitBehaviour(const DamageInfo& paf) {
    // 0x10254630: with the puppet (vt+0x94(0)) standing (not in categories 7, 2 or 3) and its action
    // without custom flag 8 (vt+0x118): health at most 0 → behaviour 8 (0x10252660, init
    // 0x10262780), else 7 (0x10092E50, init 0x10262650 with 1); otherwise 9 when a ragdoll may run
    // (0x10276530, init 0x10262730 with 1), else 8
    Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (!p) return nullptr;
    if (!p->category(7) && !p->category(2) && !p->category(3) && !(p->customFlags() & 8)) {
        if (m_Health <= 0.0f) {
            auto b = hitMake<BehaviourHitReactionDown>(*table_, 8);
            b->initDown(paf);
            return b;
        }

        auto b = hitMake<BehaviourHitReaction>(*table_, 7);
        b->initHit(paf, true);
        return b;
    }

    if (!p->ragdollAllowed()) {
        auto b = hitMake<BehaviourHitReactionDown>(*table_, 8);
        b->initDown(paf);
        return b;
    }

    auto b = hitMake<BehaviourHitReactionRagdoll>(*table_, 9);
    b->initRagdoll(paf, true);
    return b;
}

std::unique_ptr<Behaviour> Actor::deathBehaviour() {
    // 0x1019AF50: the table's behaviour 2 (the actor's table, +0x324: the zombies' and the
    // player's both have one, 0x1000D9D0), else the default death (0x58 bytes, vtable 0x1031A388)
    if (const BehaviourSlot* s = table_->slot(2); s && s->factory) return table_->create(2);
    return std::make_unique<BehaviourDeath>();
}

bool Actor::explosionEjects(f32 damage) const {
    // 0x10254B90
#pragma clang fp contract(off)
    const f32 t = (m_DamageExplosion_EjectionThresholdMin[1] - m_DamageExplosion_EjectionThresholdMin[0]) *
                      g_zd_RandomTable.next() +
                  m_DamageExplosion_EjectionThresholdMin[0];
    return t < damage;
}

i32 Actor::explosionLimbs(f32 damage) const {
    // 0x10254A90
#pragma clang fp contract(off)
    const f32 t =
        (m_DamageExplosion_DismemberedLimbThresholdMin[1] - m_DamageExplosion_DismemberedLimbThresholdMin[0]) *
            g_zd_RandomTable.next() +
        m_DamageExplosion_DismemberedLimbThresholdMin[0];
    if (!(0.0001f < t)) return 0;
    f32 n = damage / t;
    n = 0.0f < n ? n + 0.5f : n - 0.5f;

    return i32(n);  // (cvttss2si, then the float's fistp under truncation)
}

bool Actor::burnDraw() const {
    // 0x10254B40
#pragma clang fp contract(off)
    return f32(i32(g_zd_Random.step())) * 7.629453e-06f < m_DamageExplosion_BurningProbability;
}

i32 Actor::comboGrade(f32 damage, bool fatal, bool& down, bool& animate) {
    // 0x10254900
    i32 level = 1;
    if (fatal || (comboThreshold_[2] <= damage && damage != comboThreshold_[2]))
        level = 3;
    else if (comboThreshold_[1] <= damage && damage != comboThreshold_[1])
        level = 2;
    animate = animate && (down || noAnimTime_ == 0.0f);
    const i32 cur = comboLevel_;
    i32 r = level;

    if (cur < level) {
        comboCount_ = 1;
        comboLevel_ = level;
        animate = true;
    } else if (animate) {
        comboCount_ = comboCount_ + 1;
        r = cur;
        if (cur == 1) {
            if (comboNumber_[0] < comboCount_) {
                comboLevel_ = 2;
                r = 2;
                comboCount_ = 1;
            }
        } else if (cur == 2) {
            if (comboNumber_[1] < comboCount_) {
                comboLevel_ = 3;
                r = 3;
                comboCount_ = 1;
            }
        } else if (cur == 3 && comboNumber_[2] < comboCount_) {
            down = true;
            comboLevel_ = 0;
            comboCount_ = 0;
        }
    }

    // The timers by the level now held
    switch (comboLevel_) {
        case 1:
        case 2:
        case 3:
            comboTime_ = comboTimer_[comboLevel_ - 1];
            if (animate) noAnimTime_ = comboNoAnimTimer_[comboLevel_ - 1];
            break;
        default:
            comboTime_ = 0.0f;
            noAnimTime_ = 0.0f;
            break;
    }

    return r;
}

}  // namespace Rabbids

namespace Rabbids {

void Actor::fallUpdate(f32 dt) {
    // 0x1025395C..0x10253B40, part of Actor::update (0x10253210).
    if (!puppet_) return;
    Puppet* p = puppet_->puppetOfKind(0);
    if (!p) return;
    const Gear::Vec3 speed = velocity();
    Gear::Vec3 normal{0, 1, 0}, surfaceVelocity{};  // DAT_1035C0DC / zero
    const bool wall = p->wallContact(normal, surfaceVelocity);
    const bool ground = p->groundContact(normal, surfaceVelocity);

    auto enabled = [&](i32 id) {
        // 0x102527F0 / 0x10252830: factory present and all channels in the mask.
        const BehaviourSlot* slot = table_->slot(id);
        return slot && slot->factory && (slot->channels & behaviours_.mask()) == slot->channels;
    };

    if (p->category(1)) {
        ignoreImpactTimer_ = std::max(0.0f, ignoreImpactTimer_ - dt);
        if ((wall || ground) && ignoreImpactTimer_ == 0) {
            if (enabled(0xE)) {
                auto b = table_->create(0xE);
                auto* landing = dynamic_cast<BehaviourHitLanding*>(b.get());
                if (landing) {
                    const f32 height = fallReference_ - object->posGet().z;
                    landing->configure(false, 0, 0, normal, surfaceVelocity, height);
                    BehaviourHandle handle;
                    startDirect(handle, std::move(b));
                }
            }

            ignoreImpactTimer_ = ignoreImpactDuration_;
        }
    } else if ((p->category(0) || p->category(4) || p->category(2)) && !p->waterDepthOver(0.1f)) {
        ignoreImpactTimer_ = ignoreImpactDuration_;
        if (!ground && minFallSpeed_ <= -speed.z && p->canFall() && !isRunning(0x15) && enabled(0x15)) {
            BehaviourHandle handle;
            startDirect(handle, table_->create(0x15));
        }
    }

    if (ground || !(speed.z < 0)) fallReference_ = object->posGet().z;
}

}  // namespace Rabbids
