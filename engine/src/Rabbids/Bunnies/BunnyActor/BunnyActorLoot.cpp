#include <unordered_map>

#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/APPQuestItems.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Coop/CoopLink.h"

// BunnyActorLoot: what a rabbids::BunnyActor (a zombie) carries and gives, as members of BunnyActor (no class of its
// own). Three parts:
//   - the virucide: which zombies carry it, and the take-serum callback that extracts it (docs/gameplay/zombie_types.md
//     13);
//   - the body's loot: the items it is given and when it may be searched (docs/gameplay/loot.md 6);
//   - the navigation links: the kit actions of each link type's steps and the door bash's rate
//     (docs/gameplay/zombies.md 6.2).
// Was: bunny_actor_virucide.cpp, bunny_actor_loot.cpp, bunny_actor_links.cpp (wave 4.2). Each part keeps its own
// comments, addresses and markers below. The file-level `#pragma clang fp contract(off)` of the virucide's roll stays
// where the old virucide file had it.

namespace Rabbids {

// rabbids::BunnyActor's virucide (+0xEB0): which zombies carry it. A plain zombie's spawn rolls it
// once a player with an inventory holds the auto-injector (0x10097840); a spawner's
// m_VirucidePolicy forces it (1, the doctor) or rules it out (2). The Prepper pad's scanner lights
// the carriers green (their Shape_Manager's Virucide channels, Rabbids/UserInterface/GamePad/AppAim/AppAimScanner.cpp,
// Rabbids/Gameplay/Scanner/ScannerPickableKinds.cpp). docs/gameplay/zombie_types.md 13.
namespace {
constexpr i32 kAutoInjector = 0x1FB;  // item 507

constexpr u32 kPlayerSlots = 4;  // the player manager's slots looked through for a local player (0x102DB610(..., 4))

constexpr i32 kDrcApplicationScanner = 0x12;  // 0x10098B50: the DRC manager's application that shows the scanner
constexpr i32 kInjectorFullTxdRank = 0x1B;    // [I] the scanner's text rank of "the injector is full" (0x10098B50)
constexpr f32 kTimedMessageSeconds = 1.5f;    // 0x10098B50: how long that message stays up

constexpr i32 kCallbackTypeTakeSerum = 7;  // [I] the InteractiveCallback template type that extracts the serum

// The take-serum callback's generic actions (the player's extraction; the doctor's eye has its own)
constexpr i32 kGenericTakeSerum = 0x100002F;         // [I] the extraction under way (0x1009B940)
constexpr i32 kGenericSerumSuccess = 0x1000030;      // 0x10096050: the extraction worked
constexpr i32 kGenericSerumFailure = 0x1000031;      // 0x10096090: the extraction failed
constexpr i32 kGenericDoctorEye = 0x1000032;         // 0x100994A0: the doctor's eye extraction
constexpr i32 kGenericDoctorEyeSuccess = 0x1000033;  // 0x10096050: the doctor's eye extraction worked
constexpr i32 kGenericDoctorEyeFailure = 0x1000034;  // 0x10096090: the doctor's eye extraction failed
}  // namespace

void BunnyActor::virucideRoll() {
    // 0x10097840
#pragma clang fp contract(off)
    // The players list's local players' actors (0x102DB610(…, 4): a player of state 0 with an actor),
    // the first of them with an inventory (+0xDB0)
    PlayerManager* players = PlayerManager::instance();
    const PlayableActor* first = nullptr;
    i32 found = 0;

    for (u32 i = 0; players && i < kPlayerSlots; i++) {
        const Player* player = players->player(i);
        if (!player || player->state != 0 || !player->actor) continue;
        if (found == 0) first = player->actor;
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
    EnemyManager* enemyManager = EnemyManager::instance();  // 0x1002FC90: the AI manager's +0x54
    if (!inventory || inventory->countOf(kAutoInjector) == 0)
        chance = f32(i32(enemyManager ? enemyManager->registrations() : 0)) * m_StartProbaByZombie +
                 m_StartProbaIfAutoInjectorEmpty;

    // A carrier when the chance is above the random table's next value; the count starts again
    virucide_ = g_zd_RandomTable.next() < chance;
    if (virucide_ && enemyManager) enemyManager->registrationsReset();
    if (virucide_) scannerLog(8, object, 0);  // (tools)
}

void BunnyActor::virucideCallbackReset() {
    // 0x1009B940: the callback shares the zombie's object and the finishing blow's final sight test.
    m_takeSerumCallback->objectSet(object, modifier);
    m_takeSerumCallback->reset();
    if (m_takeSerumCallback->type() == kCallbackTypeTakeSerum) {
        m_takeSerumCallback->textSet(serumText_);
        m_takeSerumCallback->buttonSet(1);
        m_takeSerumCallback->genericActionSet(kGenericTakeSerum);
    }

    m_takeSerumCallback->lastTestSet([this](Player* player) { return finishHimLastTest(player); });
    m_takeSerumCallback->beginCheckSet([this](Player*) {
        // 0x10098B50: a full injector refuses a serum extraction, with the scanner's message.
        const DRCManager* drc = DRCManager::instance();
        const AppInventory* inventory = drc ? drc->inventory() : nullptr;
        const APPQuestItems* quest = drc ? drc->questItems() : nullptr;

        if (doctor_ || !quest || !quest->has(kAutoInjector) || !inventory || inventory->countOf(kAutoInjector) <= 0)
            return true;
        ai::Model* scanner = drc->application(kDrcApplicationScanner);
        if (!scanner || !scanner->object) return true;
        StringStruct message;
        message.owner = scanner->object->saveKeyGet();
        message.txtRank = 1;
        message.txdRank = kInjectorFullTxdRank;
        m_takeSerumCallback->timedTextShow(message, kTimedMessageSeconds);

        return false;
    });

    m_takeSerumCallback->enable(false);
}

void BunnyActor::virucideDoctorSetup() {
    // 0x100994A0: use the doctor's eye text, button 0 and the eye-extraction action.
    m_takeSerumCallback->textSet(m_Text_ExtractDoctorEye);
    m_takeSerumCallback->buttonSet(0);
    m_takeSerumCallback->savedActionSet(kGenericDoctorEye);
    m_takeSerumCallback->genericActionSet(kGenericDoctorEye);
}

void BunnyActor::virucideCallbackRefresh(bool lootable) {
    // 0x1009ACD0–0x1009AF76: use the corpse pivot and the callback's reflected offset.
    m_takeSerumCallback->baseSet(object->posGet(), object->sightGet());
    m_takeSerumCallback->pointHeightSet(0.0f);
    const BaseEnemy_Puppet* enemyBody = body();
    const auto* carrier = enemyBody ? dynamic_cast<const BunnyActor*>(enemyBody->entity()) : nullptr;

    // 0x1008DE20 -> 0x100974D0: the body's linked actor carries Virucide. A timed
    // message or a doctor with an eligible loot pose also reaches the enable store.
    m_takeSerumCallback->enable(
        virucide_ && (!alive() || CoopLink::replicaDead(*this)) &&
        (m_takeSerumCallback->busyValue() >= 0.0f || (carrier && carrier->virucide()) || (doctor_ && lootable)));
}

void BunnyActor::virucideExtractionResult(bool success) {
    // 0x10096050 / 0x10096090: only a successful extraction consumes this carrier's gland.
    if (doctor_)
        m_takeSerumCallback->genericActionSet(success ? kGenericDoctorEyeSuccess : kGenericDoctorEyeFailure);
    else
        m_takeSerumCallback->genericActionSet(success ? kGenericSerumSuccess : kGenericSerumFailure);
    if (success) {
        serumTaken_ = !doctor_;
        virucide_ = false;
    }
}

// rabbids::BunnyActor: its body's loot (its object's rabbids::AI_InteractiveObjectCallback, +0xE5C):
// the items it's given and when it may be searched (docs/gameplay/loot.md 6).
namespace {
constexpr u32 kLootBone = 0x1630ABF4;  // a corpse's point's height
constexpr i32 kBolt = 0x68;            // a crossbow round

// The puppet's categories of a body that is down (Puppet::category answers for the category or one of its ancestors)
constexpr i32 kCategoryDown = 1;   // [I] a body that is down (the loot may be searched)
constexpr i32 kCategoryLying = 2;  // a body lying down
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
    if (AI_InteractiveObjectCallback* lootCallback = instanceOf<AI_InteractiveObjectCallback>(object))
        lootCallback->add(type, count);
}

bool BunnyActor::lootRefresh(const Gear::Vec3& finishPoint, bool& finishOn) {
    // 0x1009A930's loot part (the game flags' bit 6, the versus modes': T18, 0)
    if (!loot_ || !object) return false;
    const Gear::Vec3 sight = object->sightGet();                                 // vt+0x2C
    loot_->basesSet(fakePlayerZombie_ ? finishPoint : object->posGet(), sight);  // 0x10098800
    BaseEnemy_Puppet* enemyBody = body();
    const bool down = enemyBody && (enemyBody->category(kCategoryLying) || enemyBody->category(kCategoryDown));

    // The serum callback's timed message (vt+0xE0) takes precedence. Ours (co-op, coop.md 12.31): a guest's copy has no
    // health of its own (the host's brain kills it), so the host's states saying it is dead count as its death
    const bool dead = !alive() || CoopLink::replicaDead(*this);
    const bool lootable = dead && !decaying_ && (!m_RadarJammer_Enabled || jammerDeathHandled_) && down &&
                          m_takeSerumCallback->busyValue() < 0.0f;
    if (loot_trace::on()) {
        // ZD_LOOT_TRACE: a body's lootable state and what it's made of, when it changes. The key's bits:
        // 1 alive, 2 decaying, 4 down, 8 lootable, 16 ragdoll full, 32 the loot's enter callback in use
        const u32 key = (alive() ? 1u : 0u) | (decaying_ ? 2u : 0u) | (down ? 4u : 0u) | (lootable ? 8u : 0u) |
                        (enemyBody && enemyBody->ragdollFull() ? 16u : 0u) |
                        (loot_->enterCallback().inUse() ? 32u : 0u);
        static std::unordered_map<const BunnyActor*, u32> last;
        auto [it, fresh] = last.try_emplace(this, ~0u);

        if (it->second != key) {
            it->second = key;
            const Gear::Vec3 at = object->posGet();
            loot_trace::line(
                "body %08X (serial %u) at %.3f,%.3f,%.3f: lootable %d (alive %d decaying %d down %d "
                "serum-busy %d jammer-ok %d) ragdoll-full %d loot in use %d, modifier applied %d",
                object->saveKeyGet(), object->debugSerialGet(), f64(at.x), f64(at.y), f64(at.z), lootable ? 1 : 0,
                alive() ? 1 : 0, decaying_ ? 1 : 0, down ? 1 : 0, m_takeSerumCallback->busyValue() < 0.0f ? 0 : 1,
                (!m_RadarJammer_Enabled || jammerDeathHandled_) ? 1 : 0, enemyBody && enemyBody->ragdollFull() ? 1 : 0,
                loot_->enterCallback().inUse() ? 1 : 0, doctor_ ? -1 : (lootable ? 1 : 0));
        }
    }

    if (!doctor_) g_AIFunctionTable->MDF_ControlApplySet(loot_->modifier, lootable ? 1 : 0);
    if (lootable && !fakePlayerZombie_ && enemyBody->ragdollFull()) {
        // The corpse's point at the bone's height over the object (its m_PositionGlobal, x and y 0)
        Gear::Mat4 boneMatrix;
        g_AIFunctionTable->SKL_GlobalGet(enemyBody->skeleton(), i64(kLootBone), &boneMatrix);  // the actor's +0xE9C
        const f32 dz = boneMatrix.at(2, 3) - object->posGet().z;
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

// The crawl's drop (a link of type 8 crossed by a crawling zombie): its three steps
constexpr i32 kCrawlDropStart = 0x275;    // step 0
constexpr i32 kCrawlDropFall = 0x272;     // step 1
constexpr i32 kCrawlDropLanding = 0x274;  // step 2 (0x273 with a leg missing)

// The navigation link types (ZombiePathMove.h's kLinkType...; the bits of the path request)
constexpr i32 kLinkTypeClimb02 = 0x02;   // [I] a climb: a window or a 1 m obstacle
constexpr i32 kLinkTypeClimb04 = 0x04;   // [I] a climb of 1 m
constexpr i32 kLinkTypeDrop08 = 0x08;    // [I] a drop
constexpr i32 kLinkTypeLadderA = 0x10;   // a ladder-like link (kit action 0x1EA)
constexpr i32 kLinkTypeLadderB = 0x20;   // a ladder-like link (kit action 0x1EB)
constexpr i32 kLinkTypeClimb40 = 0x40;   // [I] a climb: a window or an obstacle of 1.25 m
constexpr i32 kLinkTypeClimb80 = 0x80;   // [I] a climb of 1.25 m
constexpr i32 kLinkTypeDoor = 0x200;     // a door (DOOR_LOOP_1, _2, _END)

constexpr i32 kClimbVariants = 4;  // 0x10097020: the up, fall and landing actions come in four variants
constexpr i32 kEnterVariants = 3;  // 0x10097020: the drop's enter and fall come in three variants

constexpr u32 kCustomFlagStepEnd = 8;  // 0x1009AF80: the action's custom flag that lets a link's step end early
}  // namespace

i32 BunnyActor::linkAction(i32 type, i32 sub) {
    // 0x10096F80
    if (type == kLinkTypeLadderA || type == kLinkTypeLadderB) {
        if (sub == 1) return kLadderLike1;
        if (sub == 3) return kLadderLike3;
        return -1;
    }

    if (type == kLinkTypeDoor) {
        if (sub == 0) return kDoorLoop1;
        if (sub == 1) return kDoorLoop2;
        if (sub == 2) return kDoorLoopEnd;
        return -1;
    }

    if (type != kLinkTypeClimb02 && type != kLinkTypeClimb04 && type != kLinkTypeDrop08 && type != kLinkTypeClimb40 &&
        type != kLinkTypeClimb80)
        return -1;

    // 0x10097020
    switch (type) {
        case kLinkTypeClimb02:
        case kLinkTypeClimb40:
            // A window or a 1 m obstacle: up (a random variant of four, kept), fall, landing
            if (sub == 0) {
                linkVariant_ = randomRange(0, kClimbVariants);  // 0x10046D90(0, 4)
                return linkVariant_ + (type == kLinkTypeClimb40 ? kClimbUp125 : kClimbUp);
            }

            if (sub == 1) return linkVariant_ + kClimbFall;
            if (sub == 2) return linkVariant_ + kClimbRecept;
            return -1;
        case kLinkTypeClimb04:
        case kLinkTypeClimb80:
            // A climb of 1 m or 1.25 m, one step
            return sub == 0 ? (type == kLinkTypeClimb80) + kUp1m : -1;
        case kLinkTypeDrop08: {
            // A drop: crawling (category 4) its own three steps, else an enter, a fall and a landing
            if (sub == 0) linkVariant_ = puppet_ && puppet_->category(4) ? -1 : 0;
            if (linkVariant_ < 0) {
                if (sub == 0) return kCrawlDropStart;
                if (sub == 1) return kCrawlDropFall;
                if (sub == 2) {
                    // The landing: 0x273 (Spawn_Pipe_Roof_end_PRONE) with a leg missing (vt+0xA4,
                    // 0x10266E60), else 0x274
                    const bool leg = body() && body()->effects().legCut();
                    linkVariant_ = 0;

                    return kCrawlDropLanding - (leg ? 1 : 0);
                }

                return -1;
            }

            if (sub == 0) {
                linkVariant_ = randomRange(0, kEnterVariants);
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
    if (!(puppet_->customFlags() & kCustomFlagStepEnd)) return false;  // vt+0x118
    if (!puppet_->signal1008()) return false;                          // +0x145

    return puppet_->onGround();  // vt+0xCC -> vt+0x164
}

f32 BunnyActor::doorBreakRate() const {
    // 0x100967B0 reads the live +0xD25 flag. 0x102373B0 can turn it on for a
    // previous survivor after the original tuning has already been taken.
    return evolved_ ? m_Evolve_DoorBreakCoeff : 1.0f;
}

}  // namespace Rabbids
