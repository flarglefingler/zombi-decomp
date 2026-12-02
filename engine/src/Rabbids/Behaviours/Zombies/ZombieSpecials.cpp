#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"

#include <cmath>
#include <algorithm>
#include <vector>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Coop/CoopLink.h"

// ZombieSpecials (source): the special zombies' behaviours of the zombies' table.
//   BehaviourPunch (0x4E)          the punch: its generic action and, in the hit window, the damage sent to the target
//   BehaviourSpit (0x55)           the spit: the menace, the vomit, then the slime ball launched at the target's eye
//   BehaviourScream (0x5A)         the scream: the menace, the cry, then the copied spawners and the woken sleepers
//   BehaviourJammerTeleport (0x50) the jammer's teleport: she vanishes, whispers, and reappears at a teleport point
// Was: behaviour_punch.h / behaviour_punch.cpp, behaviour_spit.h / behaviour_spit.cpp,
// behaviour_scream.h / behaviour_scream.cpp, behaviour_teleport.h / behaviour_teleport.cpp.
// Specified in docs/gameplay/zombies.md 4.4 and docs/gameplay/zombie_types.md 5.2, 8.2, 9.2, 9.3.

namespace Rabbids {

namespace {

// The punch's damage message to the target's first-person puppet (0x10010780): its type
constexpr u32 kPunchDamageMessage = 0x1008001;

// The jammer's m_AvoidPunchType (1..7, named here by what each does, [I]): which of the distance test, the angle
// test and the target's own dodge (PlayableActor::avoidTake) a connecting punch needs
constexpr i32 kAvoidNear = 1;
constexpr i32 kAvoidAngle = 2;
constexpr i32 kAvoidNearAndAngle = 3;
constexpr i32 kAvoidTaken = 4;
constexpr i32 kAvoidTakenAndAngle = 5;
constexpr i32 kAvoidTakenAndNear = 6;
constexpr i32 kAvoidTakenAndAngleAndNear = 7;

constexpr f32 kPi = 3.1415927f;  // the line of sight's angle argument (0x10258600)

// The spit's generic actions (0x100ADFF0, 0x100AE1E0): the menace 0x200020 (kit 523 STD_PREPARE_SPIT), the vomit
// 0x200021 (524 STD_SPIT)
constexpr i32 kSpitMenaceGeneric = 0x200020;
constexpr i32 kSpitVomitGeneric = 0x200021;

// The skeleton's component class (as in the puppets): the chin's bone matrix is read from it (0x100AE2A0)
constexpr i64 kSkeleton = 6;

// The screamer's generic actions (0x100AD010, 0x100AD230): the menace 0x20003A (525 STD_PREPARE_SCREAM), the cry
// 0x20003B (526 STD_SCREAM)
constexpr i32 kScreamMenaceGeneric = 0x20003A;
constexpr i32 kScreamCryGeneric = 0x20003B;

// The paf the first player is sent by the scream (0x100AD230): its type, no damage
constexpr u32 kScreamPafMessage = 0x200000;

constexpr i32 kPuppetCategoryLying = 6;  // category 6 of the first puppet: the sleeper lies (0x100963E0 wakes it)
constexpr i32 kPlayerSlots = 4;  // the player manager's slots looked through for the first player (0x102DB610)

// The jammer's hit-teleport reaction (generic 0x8002F, 602 HIT_TELEPORT)
constexpr i32 kHitTeleport = 0x8002F;

// Her teleport sounds on her untracked list (+0x18C), played by 0x10274E90
constexpr i32 kTeleportPresenceOffVoice = 0x37;  // Zmb_Nrs_N1_Vox_Teleport_PresenceOff, each second she's gone
constexpr i32 kTeleportAppearSound = 0x38;  // Zmb_Nrs_N1_Sfx_Teleport_Appear_Temp
constexpr i32 kTeleportDisappearVoice = 0x39;  // Zmb_Nrs_N1_Sfx_Teleport_Disappear

// 0x1027B7F0(0x7F, ...): the body parts of her shape that vanish and come back [I] (the mask's bits are not named)
constexpr u32 kJammerBodyParts = 0x7F;

// 0x1008D830: the MOTION component's class (0x44)
constexpr i64 kMotionClass = 0x44;

}  // namespace

void BehaviourPunch::configure(const Entity* target, i32 generic, f32 damage, bool connected) {
    // 0x100A11D0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
    generic_ = generic;
    connected_ = connected;
    damage_ = damage;
    hit_ = false;
    touching_ = false;
}

void BehaviourPunch::enter(bool) {
    // 0x100A0B30
    auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(owner_->puppet());
    if (enemyPuppet) enemyPuppet->speedCategorySet(2);  // 0x100D01D0
    if (generic_ != -1 && enemyPuppet) enemyPuppet->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
}

i32 BehaviourPunch::update(f32, bool abort) {
    // 0x100A0F20 -> 0x100A0E40
    Puppet* puppet = owner_->puppet();  // (vt+0x94(0): its own)
    i32 result = kDone;

    if (abort) {
        result = kAborted;
    } else if (generic_ != -1 && puppet && !puppet->actions().genericDone(generic_)) {  // 0x1025BEA0
        bool inWindow = false;

        if (!puppet->hitSignal()) {  // +0x144: signal list 1001
            hit_ = false;  // vt+0x38 (0x1009FDE0)
        } else {
            hitWindow();  // vt+0x3C (0x100A0500)
            inWindow = true;
        }

        if (Entity* target = entityOfRef(target_)) {  // 0x100A09E0
            EntityCommand command;  // 0x1000CBA0
            if (!inWindow) command.sight.entity(target);  // 0x1025A4E0
            command.look.entity(target);
            owner_->commandSubmit(command);  // 0x1025B880
        }

        result = kRunning;
    }

    if (puppet && result == kRunning) {
        if (sharedLib::SoftCol* softCol = puppet->softColGet()) {
            touching_ = touching_ || ((softCol->bitsMet() >> 1) & 1) != 0;  // the player's zone (i_CBits 2)

            if (touching_) {
                if (auto* enemyPuppet = dynamic_cast<BaseEnemy_Puppet*>(puppet)) {
                    enemyPuppet->steeringMutable().rootMotionOffSet();  // +0x21C
                }
            }
        }
    }

    return result;
}

void BehaviourPunch::hitWindow() {
    // 0x100A0500
#pragma clang fp contract(off)
    if (hit_) return;

    Entity* target = entityOfRef(target_);
    if (!target) return;

    auto* playerActor = dynamic_cast<PlayableActor*>(target);
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    bool connects = connected_;

    if (bunny && bunny->jammer() && playerActor) {
        // A jammer tests the dodge again at the hit with the punch's settings, its line of sight, and
        // turns a lethal punch into the grab's kill (+0xD2D) instead of sending it
        const BunnyActor::Avoid& avoid = bunny->avoidPunch();
        const Gear::Vec3 zombiePos = owner_->object->posGet();
        const Gear::Vec3 targetPos = playerActor->object->posGet();
        const f32 dx = zombiePos.x - targetPos.x;
        const f32 dy = zombiePos.y - targetPos.y;
        const f32 dz = zombiePos.z - targetPos.z;
        const bool withinDistance = dx * dx + dy * dy + dz * dz < avoid.distance * avoid.distance;

        // 0x100A0A20: within m_AvoidHeightMin_Punch and the angle: its cosine is taken of
        // m_AvoidAngleMin_Punch in degrees, as radians (docs/known-bugs.md #60)
        auto inAngle = [&] {
            if (!(std::fabs(targetPos.z - zombiePos.z) < avoid.height)) return false;

            const Gear::Vec3 sight = owner_->object->sightGet();
            f32 x = targetPos.x - zombiePos.x;
            f32 y = targetPos.y - zombiePos.y;
            f32 z = 0.0f;

            if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y)) {
                const f32 scale = 1.0f / std::sqrt(y * y + x * x);
                x = scale * x;
                y = scale * y;
                z = scale * 0.0f;
            }

            return std::cos(avoid.angle) <= y * sight.y + x * sight.x + sight.z * z;
        };

        switch (avoid.type) {
            case kAvoidNear:
                connects = withinDistance;
                break;
            case kAvoidAngle:
                connects = inAngle();
                break;
            case kAvoidNearAndAngle:
                connects = withinDistance && inAngle();
                break;
            case kAvoidTaken:
                connects = !playerActor->avoidTake();
                break;
            case kAvoidTakenAndAngle:
                connects = !playerActor->avoidTake() && inAngle();
                break;
            case kAvoidTakenAndNear:
                connects = !playerActor->avoidTake() && withinDistance;
                break;
            case kAvoidTakenAndAngleAndNear:
                connects = !playerActor->avoidTake() && inAngle() && withinDistance;
                break;
            default:
                break;
        }

        connects = connects && bunny->lineOfSight(*playerActor, kPi);  // 0x10258600(π)

        if (connects && playerActor->health() <= damage_) {
            bunny->lethalPunchSet(true);  // +0xD2D
            hit_ = true;
            return;
        }
    }

    if (!connects) return;

    // 0x10010780 to the modifier of rank 0 of the target's puppet's kind 0 (+0xBC vt+0x94(0): the
    // puppet itself, a player's third person's while it's swapped in): type 0x1008001, the zombie's
    // sight, the damage, no impulse, the zombie as sender, at its position, weapon −1, a default
    // part (0x1001D380(0))
    Puppet* targetPuppet = target->puppet();
    const Puppet* first = targetPuppet ? targetPuppet->puppetOfKind(0) : nullptr;
    MDF* targetModifier = first ? g_AIFunctionTable->OBJ_MdfByRankGet(first->object, 0) : nullptr;
    const Gear::Vec3 pos = owner_->object->posGet();

    pafMessageSend(targetModifier, kPunchDamageMessage, owner_->object->sightGet(), damage_, 0.0f, owner_, pos, -1, 0,
                   0, DamageInfoBodyPart{}, nullptr);
    hit_ = true;
}

void BehaviourPunch::exit(bool) {
    // 0x100A0B70
    if (generic_ != -1) {
        if (Puppet* puppet = owner_->puppet()) puppet->stopGenericAction(generic_);  // 0x1025BFE0
    }
}

namespace {

// 0x10092E90 then 0x10091DB0(generic, 0, 0, −1): the table's behaviour 0x3E (or the default),
// started at once (0x10253F60) into `handle`
void playGeneric(Actor& actor, BehaviourHandle& handle, i32 generic) {
    std::unique_ptr<Behaviour> behaviour = actor.behaviourTable().create(kBehaviourPlayGeneric);
    if (!behaviour) behaviour = std::make_unique<BehaviourPlayGeneric>();

    if (auto* playGenericBehaviour = dynamic_cast<BehaviourPlayGeneric*>(behaviour.get())) {
        playGenericBehaviour->configure(generic, false, false, -1);
    }

    actor.startDirect(handle, std::move(behaviour));
}

}  // namespace

void BehaviourSpit::configure(const Entity* target) {
    // 0x100AE6F0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void BehaviourSpit::enter(bool resumed) {
    // 0x100ADFF0
    sub_.release();  // the null record
    launched_ = false;

    if (resumed) {
        target_ = nullptr;
        return;
    }

    playGeneric(*owner_, sub_, kSpitMenaceGeneric);
    phase_ = 1;
}

i32 BehaviourSpit::update(f32, bool abort) {
    // 0x100AE1E0
    if (abort) return kAborted;

    Entity* target = entityOfRef(target_);  // SCR_ObjRefResolve, OBJ_MDFGet 0x45, vt+0x2C
    if (!target) return kFailed;

    i32 result = kRunning;

    if (phase_ == 1) {
        if (sub_.ended()) {  // 0x100A14D0
            if (sub_.succeeded()) {  // 0x100A1460
                playGeneric(*owner_, sub_, kSpitVomitGeneric);
                phase_ = 2;
            } else {
                sub_.release();
                result = kFailed;
            }
        }
    } else if (phase_ == 2) {
        if (sub_.ended()) {
            result = sub_.succeeded() ? kDone : kFailed;
            sub_.release();
        } else {
            // The vomit's hit window (the enemy puppet's list 1001 live, +0x144), once
            const Puppet* enemyPuppet = owner_->enemyPuppet();  // vt+0xA4
            if (enemyPuppet && enemyPuppet->hitSignal() && !launched_) launch(*target);
        }
    }

    // Facing and looking at the target (0x1000CBA0, 0x1025A4E0 twice, 0x1025B880)
    EntityCommand command;
    command.sight.entity(target);
    command.look.entity(target);
    owner_->commandSubmit(command);

    return result;
}

void BehaviourSpit::exit(bool) {
    // 0x100AE0F0
    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void BehaviourSpit::launch(Entity& target) {
    // 0x100AE2A0..0x100AE5C7
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    // The projectile's template (0x1001E210 on +0x524: its object when its reference is loaded)
    OBJ* projectileTemplate =
        zombie->spitProjectile() ? g_ai_EngineInterface->objectGet(zombie->spitProjectile()) : nullptr;
    if (!projectileTemplate) return;

    BaseEnemy_Puppet* body = zombie->body();  // vt+0xA4
    if (!body) return;

    // The chin's world matrix (SKL_GlobalGet on the puppet's skeleton, P+0x6CC = CharacterVFX's
    // m_BloodMouth_BoneId)
    Gear::Mat4 chinMatrix = Gear::Mat4::identity();  // (0x1000C8C0 with 0x1035C090)
    ai.SKL_GlobalGet(ai.OBJ_MDFGet(body->object, kSkeleton, 0), i64(u64(body->effects().mouthBone())), &chinMatrix);

    const Gear::Vec3 chinPos{chinMatrix.m[12], chinMatrix.m[13], chinMatrix.m[14]};  // the matrix's translation
    OBJ* slimeBall = ai.OBJ_DuplicatePosSet(projectileTemplate, &chinPos);
    ai.OBJ_ControlRenderSet(slimeBall, 1);  // vt+0x74(1)
    ai.OBJ_ControlApplySet(slimeBall, 1);  // vt+0x6C(1)

    Projectile_Base* projectile = instanceOf<Projectile_Base>(slimeBall);  // 0x1003B4F0
    if (!projectile) return;

    physics::Interface& physics = *g_physics_Interface;
    Gear::Vec3 gravity;
    physics.worldGravityGet(physics.worldGet(0), &gravity);  // world vt+0x2C
    const f32 gravityDown = -std::sqrt(gravity.x * gravity.x + gravity.y * gravity.y + gravity.z * gravity.z);
    const f32 speed = zombie->spitShootNorm();  // +0x510

    // (the game flags' RTS bit 6 and a turret target, aimed straight: [I] not taken, no RTS mode)
    const Gear::Vec3 zombieEye = zombie->eye();
    const Gear::Vec3 targetEye = target.eye();  // vt+0x5C
    Gear::Vec3 velocity;

    if (!physics.ballisticVelocityGet(speed, zombieEye, targetEye, gravityDown, &velocity)) {  // vt+0x108
        const f32 dx = targetEye.x - zombieEye.x;
        const f32 dy = targetEye.y - zombieEye.y;
        const f32 dz = targetEye.z - zombieEye.z;
        const f32 inverseDistance = 1.0f / std::sqrt(dx * dx + dy * dy + dz * dz);

        velocity = {dx * inverseDistance * speed, dy * inverseDistance * speed, dz * inverseDistance * speed};
    }

    const ProjectileAttack attack;  // 0x1004D4E0
    const f32 inverseSpeed =
        1.0f / std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);

    projectile->launchBy({velocity.x * inverseSpeed, velocity.y * inverseSpeed, velocity.z * inverseSpeed}, chinMatrix,
                         1.0f, attack, nullptr, velocity, zombie);  // vt+0x7C
    launched_ = true;
}

void BehaviourScream::enter(bool resumed) {
    // 0x100AD010
    sub_.release();

    if (resumed) {
        target_ = nullptr;
        return;
    }

    // (playGeneric, 0x10092E90 then 0x10091DB0 and 0x10253F60, is the one above: the spit's and the scream's copies
    // were the same)
    playGeneric(*owner_, sub_, kScreamMenaceGeneric);
    phase_ = 0;

    if (auto* zombie = dynamic_cast<BunnyActor*>(owner_)) {  // 0x100987C0
        if (BaseEnemy_Puppet* body = zombie->body()) body->effects().screamBurstStart();
    }
}

i32 BehaviourScream::update(f32, bool abort) {
    // 0x100AD230
    if (abort) return kAborted;
    if (!target_ || !g_AIFunctionTable->SCR_ObjRefResolve(target_)) return kFailed;

    Entity* target = entityOfRef(target_);  // 0x10090330: the reference's object's actor
    if (!target) return kFailed;

    i32 result = kRunning;
    bool signal = false;

    if (phase_ == 0) {
        if (sub_.ended()) {  // 0x100A14D0
            if (sub_.succeeded()) {  // 0x100A1460
                playGeneric(*owner_, sub_, kScreamCryGeneric);
                phase_ = 1;
            } else {
                sub_.release();
                result = kFailed;
            }
        }
    } else if (phase_ == 1) {
        if (!sub_.ended()) {
            // The cry's hit window: its first puppet's list 1001 live (+0x144)
            const Puppet* cryPuppet = owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
            signal = cryPuppet && cryPuppet->hitSignal();
        } else {
            signal = sub_.succeeded();
            result = signal ? kDone : kFailed;
            sub_.release();
        }

        if (!screamed_ && signal) {
            screamed_ = true;
            scream();
        }
    }

    // Facing and looking at the target (0x10259FC0.., 0x1025A4E0 twice, 0x1025B880)
    EntityCommand command;
    command.sight.entity(target);
    command.look.entity(target);
    owner_->commandSubmit(command);

    return result;
}

void BehaviourScream::exit(bool aborted) {
    // 0x100AD130
    if (aborted) {  // 0x100987E0
        if (auto* zombie = dynamic_cast<BunnyActor*>(owner_)) {
            if (BaseEnemy_Puppet* body = zombie->body()) body->effects().screamBurstStop();
        }
    }

    if (!sub_.null() && !sub_.ended()) sub_.kill(false);  // 0x10097990(.., 0)
    sub_.release();
}

void BehaviourScream::scream() {
    // 0x100AD230's scream
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // His listed spawners (0x100AD8C0); one of them gone: nothing at all
    std::vector<OBJ*> spawners;
    if (!zombie->screamerSpawners(spawners)) return;

    u32 spawnCount = zombie->screamerSpawnCount();  // +0x56C m_Screamer_NbZombiToSpawn
    if (spawnCount < spawners.size()) {
        // The nearest him first (0x100ACE50 over 0x100AC580: MSVC's sort, an introsort whose
        // insertion sort takes 32 entries or fewer, Rabbids/Library/MsvcRuntime.h), by the 3D distance
        // to his object
        const Gear::Vec3 screamerPos = zombie->object->posGet();
        auto distance = [&](OBJ* spawner) {
            const Gear::Vec3 pos = spawner->posGet();
            const f32 dz = pos.z - screamerPos.z;
            const f32 dy = pos.y - screamerPos.y;
            const f32 dx = pos.x - screamerPos.x;

            return std::sqrt(dy * dy + dx * dx + dz * dz);
        };

        msvcSort(spawners.begin(), spawners.end(),
                 [&](OBJ* left, OBJ* right) { return distance(left) < distance(right); });
    } else {
        spawnCount = u32(spawners.size());
    }

    // The first spawnCount copied at their spawner's position (OBJ_DuplicatePosSet) and applied (vt+0x6C),
    // marked a screamer's (+0x16C), kept (0x100AD830), while his copies are fewer than his maximum
    for (u32 i = 0; i < spawnCount; i++) {
        if (!(zombie->screamerCopyCount() < zombie->screamerMax())) break;

        OBJ* model = spawners[i];
        const Gear::Vec3 pos = model->posGet();
        OBJ* copy = ai.OBJ_DuplicatePosSet(model, &pos);

        if (!copy) continue;

        ai.OBJ_ControlApplySet(copy, 1);

        if (AI_Spawner_Template* spawnerTemplate = instanceOf<AI_Spawner_Template>(copy)) {
            spawnerTemplate->screamerSpawnSet();  // 0x100931F0
        }

        zombie->screamerCopyAdd(copy);
    }

    // The sleepers within m_Screamer_AwakeSleepersRadius (the enemy manager's 0x10291D10, 2D) whose
    // first puppet lies (category 6) wake (0x100963E0)
    if (EnemyManager* enemyManager = EnemyManager::instance()) {
        for (Actor* sleeper : enemyManager->actorsWithin(zombie->object->posGet(), zombie->screamerAwakeRadius())) {
            const Puppet* first = sleeper->puppet() ? sleeper->puppet()->puppetOfKind(0) : nullptr;
            if (!first || !first->category(kPuppetCategoryLying)) continue;

            if (auto* sleepingZombie = dynamic_cast<BunnyActor*>(sleeper)) sleepingZombie->sleeperWake();
        }
    }

    // The first player (0x102DB610): a paf 0x200000, no damage, from the screamer, along the screamer to the
    // player, at his position, on his first puppet's object (OBJ_MdfByRankGet(0), 0x10010780)
    PlayableActor* firstPlayer = nullptr;

    if (PlayerManager* playerManager = PlayerManager::instance()) {
        for (i32 i = 0; i < kPlayerSlots && !firstPlayer; i++) {
            Player* player = playerManager->slot(i);
            if (player && player->state == 0 && player->actor) firstPlayer = player->actor;
        }
    }

    if (!firstPlayer) return;

    const Gear::Vec3 playerPos = firstPlayer->object->posGet();
    const Gear::Vec3 screamerPos = zombie->object->posGet();
    const Gear::Vec3 direction{playerPos.x - screamerPos.x, playerPos.y - screamerPos.y, playerPos.z - screamerPos.z};
    const Puppet* first = firstPlayer->puppet() ? firstPlayer->puppet()->puppetOfKind(0) : nullptr;

    if (!first) return;

    pafMessageSend(ai.OBJ_MdfByRankGet(first->object, 0), kScreamPafMessage, direction, 0.0f, 0.0f, owner_, playerPos,
                   -1, 0, 0, DamageInfoBodyPart{}, nullptr);
}

namespace {

// 0x1006E130(object, 0) on the reference's object: its entity, none when it's an actor with no
// health left
Entity* livingEntity(OBJRef* ref) {
    Entity* entity = entityOfRef(ref);
    if (!entity) return nullptr;

    // vt+0xAC
    if (const auto* actor = dynamic_cast<const Actor*>(entity->actorGet()); actor && actor->health() <= 0.0f) {
        return nullptr;
    }

    return entity;
}

// 0x1008D830: every MOTION component (class 0x44) of the object on or off
void motionApply(OBJ* object, bool on) {
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 count = ai.OBJ_MdfCountGetByType(object, kMotionClass);

    for (i64 i = 0; i < count; i++) {
        if (MDF* motion = ai.OBJ_MDFGet(object, kMotionClass, i)) ai.MDF_ControlApplySet(motion, on ? 1 : 0);
    }
}

}  // namespace

void BehaviourJammerTeleport::enter(bool) {
    // 0x100A5EA0
    goneClock_ = -1.0f;
    whisperClock_ = -1.0f;

    if (Puppet* puppet = owner_->puppet()) {
        puppet->stopAction(puppet->actions().action());  // 0x1025BFC0(+0xE8)
        puppet->playGenericAction(kHitTeleport, false, false, 0);  // 0x1025BF90(0x8002F, 0, 0)
    }

    owner_->followModeSet(2);  // +0x1A4
}

void BehaviourJammerTeleport::vanish() {
    // 0x100A5FE0's first branch, once the reaction's over
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (Puppet* puppet = owner_->puppet()) puppet->stopGenericAction(kHitTeleport);  // 0x1025BFE0

    owner_->followModeSet(0);
    goneClock_ = 0.0f;
    whisperClock_ = 0.0f;

    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;  // vt+0xA4
    if (!body) return;

    // Her body's parts hidden (0x1027B7F0(0x7F, 0): the first that matches only), her look off
    // without the hum's stop (0x10268530(0)), her object unrendered (vt+0x74(0)), her soft collision
    // (vt+0xE0, 0x10012C80(0)) and her MOTION bodies (0x1008D830(0)) off. (0x10268370(1), the
    // projectiles stuck in her hidden: [I] none kept)
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(kJammerBodyParts, false);

    body->effects().jammerLookSet(false, false);
    body->object->controlRenderSet(false);
    if (sharedLib::SoftCol* softCol = body->softColGet()) softCol->applySet(false);
    motionApply(body->object, false);

    // The ghost runs off toward the living target (its object less hers), else along her body's
    // sight (0x10268630); her disappearing voice (item 0x39, Zmb_Nrs_N1_Sfx_Teleport_Disappear, on
    // her untracked list +0x18C)
    Gear::Vec3 direction;

    if (Entity* target = livingEntity(target_)) {
        const Gear::Vec3 jammerPos = owner_->object->posGet();
        const Gear::Vec3 targetPos = target->object->posGet();
        direction = {targetPos.x - jammerPos.x, targetPos.y - jammerPos.y, targetPos.z - jammerPos.z};
    } else {
        direction = body->object->sightGet();
    }

    body->effects().ghostMake(direction);
    body->playSoundAt(kTeleportDisappearVoice, body->wetSoundList(), body->object, -1, -1, 0);  // 0x10274E90
    if (zombie) CoopLink::jammerSend(*zombie, CoopLink::JammerEvent::Vanish, direction, -1);  // ours (co-op)
}

void BehaviourJammerTeleport::reappear() {
    // 0x100A5FE0's reappearance
#pragma clang fp contract(off)
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    BaseEnemy_Puppet* body = zombie ? zombie->body() : nullptr;
    if (body) body->effects().ghostDestroy();  // 0x10268930

    Entity* target = livingEntity(target_);
    Gear::Vec3 pos = owner_->object->posGet();
    Gear::Vec3 sight = owner_->object->sightGet();

    // Her teleport points (0x100A5E40, A+0xCB0). With a target that's a player's actor: those
    // farther than m_JammerTeleportPointsRadiusMin (A+0x498) from it and off its view
    // (CAM_View3Dto2D: behind, or x or y outside [0, 1]; [I] the player's viewport is 0), else
    // every one; one drawn by the generator (0x10046D90), its position and sight
    std::vector<OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<OBJ*>{};

    if (!points.empty()) {
        auto* playerActor = target ? dynamic_cast<PlayableActor*>(target->actorGet()) : nullptr;

        if (playerActor && playerActor->player()) {
            const Gear::Vec3 targetPos = target->object->posGet();
            const f32 minRadius = zombie->jammerPointsRadiusMin();
            std::vector<OBJ*> offViewPoints;

            for (OBJ* point : points) {
                const Gear::Vec3 pointPos = point->posGet();
                const f32 dx = pointPos.x - targetPos.x;
                const f32 dy = pointPos.y - targetPos.y;
                const f32 dz = pointPos.z - targetPos.z;
                const f32 distance = std::sqrt(dy * dy + dx * dx + dz * dz);

                if (!(minRadius < distance)) continue;

                Gear::Vec3 screenPos{};
                g_AIFunctionTable->CAM_View3Dto2D(0, &pointPos, &screenPos);

                if (screenPos.z < 0.0f || screenPos.x < 0.0f || 1.0f < screenPos.x || screenPos.y < 0.0f ||
                    1.0f < screenPos.y) {
                    offViewPoints.push_back(point);
                }
            }

            if (!offViewPoints.empty()) points = std::move(offViewPoints);
        }

        OBJ* pick = points[size_t(randomRange(0, i32(points.size())))];
        pos = pick->posGet();
        sight = pick->sightGet();
    }

    // Facing the target (3D, normalised) when it's away from the point, else her own sight
    if (target) {
        const Gear::Vec3 targetPos = target->object->posGet();
        const f32 x = targetPos.x - pos.x;
        const f32 y = targetPos.y - pos.y;
        const f32 z = targetPos.z - pos.z;

        if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
            const f32 scale = 1.0f / std::sqrt(x * x + y * y + z * z);
            sight = {scale * x, scale * y, scale * z};
        } else {
            sight = owner_->object->sightGet();
        }
    }

    owner_->placeAt(pos, sight, {0, 0, 1}, true, false, true, true);  // 0x1025C8C0(.., 1, 0, 1, 1)

    if (body) {
        // Her look back without the hum (0x10268420(0)), her appearing voice (item 0x38,
        // Zmb_Nrs_N1_Sfx_Teleport_Appear_Temp) and the flash (0x102685F0)
        body->effects().jammerLookSet(true, false);
        body->playSoundAt(kTeleportAppearSound, body->wetSoundList(), body->object, -1, -1, 0);
        body->effects().teleportFlash();
    }
    if (zombie) CoopLink::jammerSend(*zombie, CoopLink::JammerEvent::Reappear, pos, -1);  // ours (co-op)
}

i32 BehaviourJammerTeleport::update(f32 dt, bool abort) {
    // 0x100A5FE0
#pragma clang fp contract(off)
    if (abort) return kAborted;

    auto* zombie = dynamic_cast<BunnyActor*>(owner_);

    if (goneClock_ < 0.0f) {
        Puppet* puppet = owner_->puppet();
        if (puppet && puppet->actions().genericDone(kHitTeleport)) vanish();  // 0x1025BEA0
        return kRunning;
    }

    goneClock_ = goneClock_ + dt;
    whisperClock_ = dt + whisperClock_;

    if (zombie && zombie->jammerReappearIn() + zombie->jammerReappearTime() < goneClock_) {
        reappear();
        return kDone;
    }

    if (1.0f < whisperClock_) {
        // Each second her presence's whisper (item 0x37, Zmb_Nrs_N1_Vox_Teleport_PresenceOff) from
        // a teleport point drawn by the generator
        whisperClock_ = 0.0f;
        const std::vector<OBJ*> points = zombie ? zombie->jammerPointObjects() : std::vector<OBJ*>{};

        if (!points.empty()) {
            const i32 index = randomRange(0, i32(points.size()));
            OBJ* pick = points[size_t(index)];

            if (BaseEnemy_Puppet* body = zombie->body()) {
                body->playSoundAt(kTeleportPresenceOffVoice, body->wetSoundList(), pick, -1, -1, 0);
            }
            CoopLink::jammerSend(*zombie, CoopLink::JammerEvent::Whisper, pick->posGet(), index);  // ours (co-op)
        }
    }

    return kRunning;
}

void BehaviourJammerTeleport::exit(bool) {
    // 0x100A5F00
    auto* zombie = dynamic_cast<BunnyActor*>(owner_);
    if (!zombie) return;

    zombie->jammerDrawsAfterTeleport();  // +0xCC8, +0xCCC

    BaseEnemy_Puppet* body = zombie->body();
    if (!body) return;

    // Her object rendered (vt+0x74(1)), her soft collision (0x10012C80(1)) and MOTION bodies
    // (0x1008D830(1)) back; (0x10268370(0): [I] none kept); her parts shown (0x1027B7F0(0x7F, 1));
    // the ghost ended (0x10268930)
    body->object->controlRenderSet(true);
    if (sharedLib::SoftCol* softCol = body->softColGet()) softCol->applySet(true);

    motionApply(body->object, true);
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object)) shapes->partsShow(kJammerBodyParts, true);

    body->effects().ghostDestroy();
}

void jammerTeleportShown(BunnyActor& zombie, i32 event, const Gear::Vec3& at, i32 point) {
    BaseEnemy_Puppet* body = zombie.body();
    if (!body) return;

    switch (CoopLink::JammerEvent(event)) {
        case CoopLink::JammerEvent::Vanish:  // (BehaviourJammerTeleport::vanish, 0x100A5FE0)
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object))
                shapes->partsShow(kJammerBodyParts, false);
            body->effects().jammerLookSet(false, false);
            body->object->controlRenderSet(false);
            if (sharedLib::SoftCol* softCol = body->softColGet()) softCol->applySet(false);
            motionApply(body->object, false);
            body->effects().ghostMake(at);
            body->playSoundAt(kTeleportDisappearVoice, body->wetSoundList(), body->object, -1, -1, 0);
            break;
        case CoopLink::JammerEvent::Whisper: {  // (its update's, each second)
            const std::vector<OBJ*> points = zombie.jammerPointObjects();
            if (point >= 0 && size_t(point) < points.size())
                body->playSoundAt(kTeleportPresenceOffVoice, body->wetSoundList(), points[size_t(point)], -1, -1, 0);
            break;
        }
        case CoopLink::JammerEvent::Reappear:  // (reappear's, then exit's, 0x100A5F00)
            body->effects().ghostDestroy();
            body->effects().jammerLookSet(true, false);
            body->playSoundAt(kTeleportAppearSound, body->wetSoundList(), body->object, -1, -1, 0);
            body->effects().teleportFlash();
            body->object->controlRenderSet(true);
            if (sharedLib::SoftCol* softCol = body->softColGet()) softCol->applySet(true);
            motionApply(body->object, true);
            if (Shape_Manager* shapes = instanceOf<Shape_Manager>(body->object))
                shapes->partsShow(kJammerBodyParts, true);
            break;
    }
}

}  // namespace Rabbids
