#include <unordered_map>

#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Puppet/Puppet.h"

// BunnyActorLoot (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_actor_virucide.cpp           (no class of its own)
//   bunny_actor_loot.cpp               (no class of its own)
//   bunny_actor_links.cpp              (no class of its own)

namespace Rabbids {

// rabbids::BunnyActor's virucide (+0xEB0): which zombies carry it. A plain zombie's spawn rolls it
// once a player with an inventory holds the auto-injector (0x10097840); a spawner's
// m_VirucidePolicy forces it (1, the doctor) or rules it out (2). The Prepper pad's scanner lights
// the carriers green (their Shape_Manager's Virucide channels, Rabbids/UserInterface/GamePad/AppAim/app_aim_scanner.cpp,
// Rabbids/Gameplay/Scanner/scanner_pickable_result.cpp). docs/gameplay/zombie_types.md 13.
namespace {
constexpr i32 kAutoInjector = 0x1FB;  // item 507
}  // namespace

void BunnyActor::virucideRoll() {
    // 0x10097840
#pragma clang fp contract(off)
    // The players list's local players' actors (0x102DB610(…, 4): a player of state 0 with an actor),
    // the first of them with an inventory (+0xDB0)
    PlayerManager* pm = PlayerManager::instance();
    const PlayableActor* first = nullptr;
    i32 found = 0;

    for (u32 i = 0; pm && i < 4; i++) {
        const Player* p = pm->player(i);
        if (!p || p->state != 0 || !p->actor) continue;
        if (found == 0) first = p->actor;
        found++;
    }

    if (found == 0 || !first || !first->inventory()) return;
    virucideRolled_ = true;  // +0xEE0

    // Not for a special zombie (0x10054120)
    if (special()) return;

    // The DRC manager's inventory (12) and quest items (20) applications (0x102AABF0): the quest
    // items must hold the auto-injector (0x10210BE0(0x1FB))
    DRCManager* drc = DRCManager::instance();
    AppInventory* inventory = drc ? drc->inventory() : nullptr;
    const APPQuestItems* quest = drc ? drc->questItems() : nullptr;

    if (!quest || !quest->has(kAutoInjector)) return;

    // The chance: m_StartProbaIfAutoInjectorFull (+0xC8C) while the auto-injector holds a dose (its
    // count, 0x101F6E30), else m_StartProbaIfAutoInjectorEmpty (+0xC90) + m_StartProbaByZombie
    // (+0xC94) × the enemy manager's registrations since the last carrier (+0x278)
    f32 chance = m_StartProbaIfAutoInjectorFull;
    EnemyManager* em = EnemyManager::instance();  // 0x1002FC90: the AI manager's +0x54
    if (!inventory || inventory->countOf(kAutoInjector) == 0)
        chance = f32(i32(em ? em->registrations() : 0)) * m_StartProbaByZombie + m_StartProbaIfAutoInjectorEmpty;

    // A carrier when the chance is above the random table's next value; the count starts again
    virucide_ = g_zd_RandomTable.next() < chance;
    if (virucide_ && em) em->registrationsReset();
    if (virucide_) scannerLog(8, object, 0);  // (tools)
}

void BunnyActor::virucideCallbackReset() {
    // 0x1009B940: the callback shares the zombie's object and the finishing blow's final sight test.
    m_takeSerumCallback->objectSet(object, modifier);
    m_takeSerumCallback->reset();
    if (m_takeSerumCallback->type() == 7) {
        m_takeSerumCallback->textSet(serumText_);
        m_takeSerumCallback->buttonSet(1);
        m_takeSerumCallback->genericActionSet(0x100002F);
    }

    m_takeSerumCallback->lastTestSet([this](Player* p) { return finishHimLastTest(p); });
    m_takeSerumCallback->beginCheckSet([this](Player*) {
        // 0x10098B50: a full injector refuses a serum extraction, with the scanner's message.
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* inventory = drc ? drc->inventory() : nullptr;
        const APPQuestItems* quest = drc ? drc->questItems() : nullptr;

        if (doctor_ || !quest || !quest->has(kAutoInjector) || !inventory || inventory->countOf(kAutoInjector) <= 0)
            return true;
        ai::Model* scanner = drc->application(0x12);
        if (!scanner || !scanner->object) return true;
        StringStruct message;
        message.owner = scanner->object->saveKeyGet();
        message.txtRank = 1;
        message.txdRank = 0x1B;
        m_takeSerumCallback->timedTextShow(message, 1.5f);

        return false;
    });

    m_takeSerumCallback->enable(false);
}

void BunnyActor::virucideDoctorSetup() {
    // 0x100994A0: use the doctor's eye text, button 0 and the eye-extraction action.
    m_takeSerumCallback->textSet(m_Text_ExtractDoctorEye);
    m_takeSerumCallback->buttonSet(0);
    m_takeSerumCallback->savedActionSet(0x1000032);
    m_takeSerumCallback->genericActionSet(0x1000032);
}

void BunnyActor::virucideCallbackRefresh(bool lootable) {
    // 0x1009ACD0–0x1009AF76: use the corpse pivot and the callback's reflected offset.
    m_takeSerumCallback->baseSet(object->posGet(), object->sightGet());
    m_takeSerumCallback->pointHeightSet(0.0f);
    const BaseEnemy_Puppet* puppet = body();
    const auto* carrier = puppet ? dynamic_cast<const BunnyActor*>(puppet->entity()) : nullptr;

    // 0x1008DE20 -> 0x100974D0: the body's linked actor carries Virucide. A timed
    // message or a doctor with an eligible loot pose also reaches the enable store.
    m_takeSerumCallback->enable(
        virucide_ && !alive() &&
        (m_takeSerumCallback->busyValue() >= 0.0f || (carrier && carrier->virucide()) || (doctor_ && lootable)));
}

void BunnyActor::virucideExtractionResult(bool success) {
    // 0x10096050 / 0x10096090: only a successful extraction consumes this carrier's gland.
    if (doctor_)
        m_takeSerumCallback->genericActionSet(success ? 0x1000033 : 0x1000034);
    else
        m_takeSerumCallback->genericActionSet(success ? 0x1000030 : 0x1000031);
    if (success) virucide_ = false;
}

// rabbids::BunnyActor: its body's loot (its object's rabbids::AI_InteractiveObjectCallback, +0xE5C):
// the items it's given and when it may be searched (docs/gameplay/loot.md 6).
namespace {
constexpr u32 kLootBone = 0x1630ABF4;  // a corpse's point's height
constexpr i32 kBolt = 0x68;             // a crossbow round
}  // namespace

void BunnyActor::boltLootAdd() {
    // 0x10260BAF: +0xE90 up, a bolt into the loot (+0xE5C's vt+0x54)
    ++boltLootCount_;
    if (loot_) loot_->add(kBolt, 1);
}

void BunnyActor::boltLootRemove(i32 count) {
    // 0x100985A0: one retained projectile destroyed per removed round, bounded by +0xE90.
    for (; count != 0; --count) {
        if (boltLootCount_ == 0) continue;
        if (BaseEnemy_Puppet* puppet = body()) puppet->effects().projectileRemove();
        --boltLootCount_;
    }
}

void BunnyActor::lootAdd(i32 type, i32 count) {
    // 0x10095380 (0x10093150 on its object, vt+0x54)
    if (AI_InteractiveObjectCallback* c = instanceOf<AI_InteractiveObjectCallback>(object)) c->add(type, count);
}

bool BunnyActor::lootRefresh(const Gear::Vec3& finishPoint, bool& finishOn) {
    // 0x1009A930's loot part (the game flags' bit 6, the versus modes': T18, 0)
    if (!loot_ || !object) return false;
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
    loot_->basesSet(fakePlayerZombie_ ? finishPoint : object->posGet(), sight);  // 0x10098800
    BaseEnemy_Puppet* p = body();
    const bool down = p && (p->category(2) || p->category(1));

    // The serum callback's timed message (vt+0xE0) takes precedence.
    const bool lootable = !alive() && !decaying_ && (!m_RadarJammer_Enabled || jammerDeathHandled_) && down &&
                          m_takeSerumCallback->busyValue() < 0.0f;
    if (loot_trace::on()) {
        // ZD_LOOT_TRACE: a body's lootable state and what it's made of, when it changes
        const u32 key = (alive() ? 1u : 0u) | (decaying_ ? 2u : 0u) | (down ? 4u : 0u) | (lootable ? 8u : 0u) |
                        (p && p->ragdollFull() ? 16u : 0u) | (loot_->enterCallback().inUse() ? 32u : 0u);
        static std::unordered_map<const BunnyActor*, u32> last;
        auto [it, fresh] = last.try_emplace(this, ~0u);

        if (it->second != key) {
            it->second = key;
            const Gear::Vec3 at = object->posGet();
            loot_trace::line("body %08X (serial %u) at %.3f,%.3f,%.3f: lootable %d (alive %d decaying %d down %d "
                             "serum-busy %d jammer-ok %d) ragdoll-full %d loot in use %d, modifier applied %d",
                             object->saveKeyGet(), object->debugSerialGet(), f64(at.x), f64(at.y), f64(at.z),
                             lootable ? 1 : 0, alive() ? 1 : 0, decaying_ ? 1 : 0, down ? 1 : 0,
                             m_takeSerumCallback->busyValue() < 0.0f ? 0 : 1,
                             (!m_RadarJammer_Enabled || jammerDeathHandled_) ? 1 : 0, p && p->ragdollFull() ? 1 : 0,
                             loot_->enterCallback().inUse() ? 1 : 0, doctor_ ? -1 : (lootable ? 1 : 0));
        }
    }

    if (!doctor_) g_AIFunctionTable->MDF_ControlApplySet(loot_->modifier, lootable ? 1 : 0);
    if (lootable && !fakePlayerZombie_ && p->ragdollFull()) {
        // The corpse's point at the bone's height over the object (its m_PositionGlobal, x and y 0)
        Gear::Mat4 m;
        g_AIFunctionTable->SKL_GlobalGet(p->skeleton(), i64(kLootBone), &m);  // the actor's +0xE9C
        const f32 dz = m.at(2, 3) - object->posGet().z;
        loot_->pointOffsetSet({0.0f, 0.0f, dz});  // 0x100986E0
    }

    finishOn = finishOn && !loot_->enterCallback().inUse();  // 0x10161CB0
    return lootable;
}

// rabbids::BunnyActor's part in crossing the navigation links: the kit actions of each link type's
// steps, a step's early end and the door bash's rate. The path follower plays them
// (Rabbids/Behaviours/Zombies/ZombiePathMove.h). docs/gameplay/zombies.md 6.2.
namespace {
// The zombie kit's link actions (ZombieActionKit.ack): NAVLINK_Type1_UP_1M (+ var2..4), its
// Type6 1.25 m (+ var), Type1_FALL (+ var), Type1_RECEPT (+ var), NAVLINK_UP_1M / 1M25,
// NAVLINK_FALL (+ var2, var3), NAVLINK_RECEPT, NAVLINK_ENTER (+ var2, var3), DOOR_LOOP_1 / 2 / _END,
// and the crawl's drop (0x272..0x275)
constexpr i32 kClimbUp = 0x1EE, kClimbUp125 = 0x1F2, kClimbFall = 0x1F6, kClimbRecept = 0x1FA;
constexpr i32 kUp1m = 0x1FE, kFall = 0x200, kRecept = 0x203, kEnter = 0x204;
constexpr i32 kDoorLoop1 = 0x20F, kDoorLoop2 = 0x210, kDoorLoopEnd = 0x211;
constexpr i32 kLadderLike1 = 0x1EA, kLadderLike3 = 0x1EB;
}  // namespace

i32 BunnyActor::linkAction(i32 type, i32 sub) {
    // 0x10096F80
    if (type == 0x10 || type == 0x20) {
        if (sub == 1) return kLadderLike1;
        if (sub == 3) return kLadderLike3;
        return -1;
    }

    if (type == 0x200) {
        if (sub == 0) return kDoorLoop1;
        if (sub == 1) return kDoorLoop2;
        if (sub == 2) return kDoorLoopEnd;
        return -1;
    }

    if (type != 2 && type != 4 && type != 8 && type != 0x40 && type != 0x80) return -1;

    // 0x10097020
    switch (type) {
        case 2:
        case 0x40:
            // A window or a 1 m obstacle: up (a random variant of four, kept), fall, landing
            if (sub == 0) {
                linkVariant_ = randomRange(0, 4);  // 0x10046D90(0, 4)
                return linkVariant_ + (type == 0x40 ? kClimbUp125 : kClimbUp);
            }

            if (sub == 1) return linkVariant_ + kClimbFall;
            if (sub == 2) return linkVariant_ + kClimbRecept;
            return -1;
        case 4:
        case 0x80:
            // A climb of 1 m or 1.25 m, one step
            return sub == 0 ? (type == 0x80) + kUp1m : -1;
        case 8: {
            // A drop: crawling (category 4) its own three steps, else an enter, a fall and a landing
            if (sub == 0) linkVariant_ = puppet_ && puppet_->category(4) ? -1 : 0;
            if (linkVariant_ < 0) {
                if (sub == 0) return 0x275;
                if (sub == 1) return 0x272;
                if (sub == 2) {
                    // The landing: 0x273 (Spawn_Pipe_Roof_end_PRONE) with a leg missing (vt+0xA4,
                    // 0x10266E60), else 0x274
                    const bool leg = body() && body()->effects().legCut();
                    linkVariant_ = 0;

                    return 0x274 - (leg ? 1 : 0);
                }

                return -1;
            }

            if (sub == 0) {
                linkVariant_ = randomRange(0, 3);
                return linkVariant_ + kEnter;
            }

            if (sub == 1) return linkVariant_ + kFall;
            if (sub == 2) return kRecept;
            return -1;
        }
        default:
            return -1;
    }
}

bool BunnyActor::linkActionDone() {
    // 0x1009AF80 (its three arguments unread)
    if (!puppet_) return false;
    if (!(puppet_->customFlags() & 8)) return false;  // vt+0x118
    if (!puppet_->signal1008()) return false;         // +0x145

    return puppet_->onGround();                       // vt+0xCC -> vt+0x164
}

f32 BunnyActor::doorBreakRate() const {
    // 0x100967B0 reads the live +0xD25 flag. 0x102373B0 can turn it on for a
    // previous survivor after the original tuning has already been taken.
    return evolved_ ? m_Evolve_DoorBreakCoeff : 1.0f;
}

}  // namespace Rabbids
