// BunnyControllerStates.cpp: the states of the zombie's brain (BunnyController.h), one function per state enter, exit or
// update: idle (7), the hub that decides (0x19), the scripted phases (0xA), go to a point (6), engage (5, with the
// attack decision 0x100B3160), back off (0xC), the detection reactions (0xE, 0xD, 0xF, 0x10) and the attacks (prepare
// punch 0x1A, punch 0x1B, prepare grab 0x13, grab 0x14, the crouch-area and ladder grabs). The machine's building, its
// tick, the target and the handle are in BunnyController.cpp, with the spitter's, jammer's, screamer's and stuck states.
// Was: bunny_controller_states.cpp (wave 4.2: renamed only, it was never folded with another file).
// Specified in docs/gameplay/zombies.md 4.4, docs/gameplay/melee.md 6.

#include <cmath>
#include <limits>

#include "Gear/Logging/Log.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.h"
#include "Rabbids/Behaviours/Zombies/ZombieGrabs.h"
#include "Rabbids/Behaviours/Zombies/ZombieSpecials.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Zombies/ZombiePursuit.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Library/Random.h"

// The zombie's brain's states (Rabbids/Bunnies/BunnyController/BunnyController.h; docs/gameplay/zombies.md 4.4).
namespace Rabbids {

namespace {

// --- The machine's numbering (built by BunnyController::init, 0x100B0D40, in BunnyController.cpp) ---
// The states and the events have their own numbers. A state is named by the function that enters it (idleEnter,
// engageEnter...); `machine_.dispatch(event)` asks the transition table, whose rows are (from, to, event): each event
// below is named by the state it leads to, with the original numbers (event -> state).
constexpr i32 kStateWolfTrap = 0x15;  // the wolf trap's parent state (its children aren't mirrored: unmirroredEnter)

constexpr i32 kEventEngage = 6;  // 6 -> 5: engage, the chase and the attack decision
constexpr i32 kEventGoTo = 7;  // 7 -> 6: go to a point (roam, investigate)
constexpr i32 kEventIdle = 8;  // 8 -> 7: idle
constexpr i32 kEventPhases = 0xB;  // 0xB -> 0xA: the scripted phases
constexpr i32 kEventLeaveEngage = 0xC;  // 0xC -> 0xB: the empty sibling state, which leaves engage (then kEventEngage)
constexpr i32 kEventBackOff = 0xD;  // 0xD -> 0xC: back off
constexpr i32 kEventSmell = 0xE;  // 0xE -> 0xD: the smell reaction
constexpr i32 kEventReact = 0xF;  // 0xF -> 0xE: the sight or sound reaction
constexpr i32 kEventSleeper = 0x10;  // 0x10 -> 0xF: the sleeper's wake-up
constexpr i32 kEventNotUpright = 0x11;  // 0x11 -> 0x10: wait until upright
constexpr i32 kEventActive = 0x12;  // 0x12 -> 0x11: the active state, under which the hub decides
constexpr i32 kEventInterrupted = 0x13;  // 0x13 -> 0x12: interrupted
constexpr i32 kEventPrepareGrab = 0x14;  // 0x14 -> 0x13: prepare grab (from engage and from the punch)
constexpr i32 kEventGrab = 0x15;  // 0x15 -> 0x14: the grab-bite (action grabStart)
constexpr i32 kEventDecide = 0x19;  // 0x19 -> 0x19: the hub
constexpr i32 kEventPreparePunch = 0x1A;  // 0x1A -> 0x1A: prepare punch
constexpr i32 kEventPunchConnected = 0x1B;  // 0x1B -> 0x1B: the punch, the prepare having connected
constexpr i32 kEventPunchMissed = 0x1C;  // 0x1C -> 0x1B: the punch, the prepare having been avoided
constexpr i32 kEventCrouchGrab = 0x1E;  // 0x1E -> 0x14: the crouch-area grab (action environmentGrabStart)
constexpr i32 kEventLadderGrabTop = 0x21;  // 0x21 -> 0x14: the ladder grab from the top
constexpr i32 kEventLadderGrabBottom = 0x22;  // 0x22 -> 0x14: the ladder grab from the bottom
constexpr i32 kEventLadderGrabMiddle = 0x23;  // 0x23 -> 0x14: the ladder grab from the middle

// --- The generic actions the states play (the actor's generic-action ids) ---
constexpr i32 kGenericIdle = 0x10000;  // the idle and the waits; the puppet's speed category turns it into 0x10000..2
constexpr i32 kGenericStayPassive = 0x10001;  // the passive AI's stand-still (0x100B8F00)
constexpr i32 kGenericWaitInReach = 0x2000003;  // waiting in place within reach of a target that can't be attacked
constexpr i32 kGenericSmell = 0x5000001;  // the smell reaction's
constexpr i32 kGenericPrepareGrab = 0x2000001;  // the prepare grab's lunge (behaviour 0x3B)
constexpr i32 kGenericPreparePunch = 0x2000006;  // the prepare punch's lunge (behaviour 0x4D)
constexpr i32 kGenericPunch = 0x20001A;  // the punch (behaviour 0x4E)
constexpr i32 kGenericTaunt = 0x400000;  // IDLE_AFTER_ATTACK: the back-off's random reposition (zombies.md 4.4)

// A scripted phase's wait animation that is a punch at the target (not mirrored)
constexpr i32 kGenericScriptedPunch = 0x4000008;

// The bits every attack generic action of a scripted phase's wait animation has (0x100B2570): [I] named by its use
constexpr u32 kGenericAttackBits = 0x5000000;

// The mode of the generic-action behaviour (BehaviourGenericAction::modeSet, ZombieActions.h): 4 turns the idle's
// 0x10000 into the puppet's speed category's generic action
constexpr i32 kIdleModePlain = 1;
constexpr i32 kIdleModeBySpeedCategory = 4;

// --- The stimulus types the detector reports (docs/gameplay/zombies.md 5.2) and the masks the states ask for ---
constexpr u32 kStimulusAudition = 0x10;
constexpr u32 kStimulusInterestPoint = 0x1000;  // an interest point's lure
constexpr u32 kStimulusLastKnownPosition = 0x2000;
constexpr u32 kStimulusAny = 0x3113;  // a zombie's capacity: smell, torch, sound, sight, lure, last known position

// The types the zombie runs to (the omniscient capacity, docs/gameplay/zombies.md 4.4)
constexpr u32 kStimulusRun = 0x113113;

constexpr u32 kStimulusSightOrSound = 0x112;  // sight, torch or sound: the reaction (0xF) and its end
constexpr u32 kStimulusVisual = 0x102;  // sight or torch

// The game flow's flags (GF+0x84) the passive AI option reads (0x100B8F00, 0x100B4880): the multiplayer bit is the
// versus modes'; the other is set while the game flow is in its life-end state
constexpr u32 kGameFlagLifeEnd = 0x8;

// --- The puppet's stance categories the states test (BaseEnemy_Puppet::category) ---
constexpr i32 kCategoryStanding = 0;  // upright with the crawling category 4 (docs/gameplay/zombies.md 4.4)
constexpr i32 kCategoryLying = 2;
constexpr i32 kCategoryClimbing = 3;
constexpr i32 kCategoryCrawling = 4;
constexpr i32 kCategorySleeping = 6;  // lying on the ground: a sleeper
constexpr i32 kCategoryCrouched = 7;

// The detector's type 2: every live player detected (docs/gameplay/zombies.md 5.7)
constexpr i32 kDetectorOmniscient = 2;

// The component class asked of OBJ_MDFGet: an object's AI modifier, the model of a zombie's body (as in EnemyManager.cpp)
constexpr i64 kModelModifierType = 0x45;

// The entity types (Entity::type()) the states ask for
constexpr i32 kEntityTypePlayer = 0x15;
constexpr i32 kEntityTypeInterestPoint = 0x22;  // an interest point's entity with an AI (0x1006E130)

// The prepares' dodge types (BunnyActor::Avoid::type; 1 distance, 2 angle, 3 both, 4..7 with the push): the types
// whose distance or angle the dodge ignores are given a value that never limits it (0x100B8350, 0x100B8030)
constexpr i32 kAvoidTypeDistance = 1;
constexpr i32 kAvoidTypeAngle = 2;
constexpr i32 kAvoidTypePush = 4;  // [I] the push alone: neither the distance nor the angle
constexpr i32 kAvoidTypePushAngle = 5;  // [I] handled as the angle's: no distance
constexpr i32 kAvoidTypePushDistance = 6;  // [I] handled as the distance's: no angle
constexpr f32 kAvoidDistanceUnlimited = 100.0f;
constexpr f32 kAvoidAngleUnlimited = 180.0f;
constexpr i32 kVariantCrouchArea = 2;  // the prepare grab's variant for a player in a crouch area (vt+0x134)
constexpr i32 kVariantLadder = 3;  // the prepare grab's variant for a player on a ladder (vt+0x138)

// --- Timers, tolerances and ranges ---
constexpr f32 kTimerOff = -1.0f;  // an idle timer or the look-around's duration that isn't running
constexpr f32 kIdleTimerStep = 5.0f;  // the idle's second and third timers come this long after the one before
constexpr f32 kLookAroundDuration = 5.0f;  // the look-around on arrival at a point, without the interest point's wait

// A go-to command's arrival radius for a chase, a phase's destination, a stay
constexpr f32 kArrivalTolerance = 0.0001f;
constexpr f32 kPointArrivalRadius = 0.2f;  // the arrival radius of a go-to command to a point
constexpr f32 kPathRequestRadius = 0.5f;  // the path request's radius of the reachability test (0x100B43F0)
constexpr f32 kFacingMin = 0.7f;  // the 2D cosine to the target from which the zombie attacks
constexpr f32 kSweepRadius = 0.2f;  // the attack's clear-line sphere (0x100B3160)
constexpr f32 kSweepHeight = 1.0f;  // the sweep's height above the feet (the target's too)
constexpr f32 kSweepHeightCrawling = 0.5f;  // the same for a crawling zombie
constexpr f32 kSleeperImmediateMin = 0.0001f;  // the least distance of a sleeper's immediate wake-up
constexpr f32 kDegreesToRadians = 0.017453292f;

// The back-off's random reposition: a draw over 80 of 100 (one time in five)
constexpr f32 kRepositionThreshold = 80.0f;
constexpr f32 kPercent = 100.0f;
constexpr f32 kEnvironmentGrabReach = 1.0f;  // a ladder end's height within which a zombie counts as at it
constexpr f32 kLadderTopFacingMin = -0.2f;  // the top: the ladder's sight against the way from the end
constexpr f32 kLadderBottomFacingMax = 0.2f;  // the bottom: the same
constexpr f32 kLadderMiddleSlope = 0.7f;  // the middle: the player's height over its distance

// The path request's link types the reachability test allows besides the actor's own (the walkable ones)
constexpr u32 kLinkTypeWalk = BehaviourPathMove::kLinkTypeWalk;

// An entity counts as a target while it isn't a dead playable actor (the states' test)
bool targetable(const Entity* entity) {
    if (!entity) return false;
    const Entity* playable = const_cast<Entity*>(entity)->playableGet();
    return !playable || static_cast<const Actor*>(playable)->alive();
}

std::unique_ptr<BehaviourGenericAction> genericAction(i32 behaviourId, i32 generic, const EntityCommand& command,
                                                      bool firstFlag, bool secondFlag, f32 duration) {
    // The table's factory (0x1025D300: the id's class, the not-upright wait's for 0x31) then
    // 0x10263860 (its flags' meaning isn't traced)
    std::unique_ptr<BehaviourGenericAction> behaviour;
    std::unique_ptr<Behaviour> made = bunnyBehaviourTable().create(behaviourId);
    if (auto* genericBehaviour = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        behaviour.reset(genericBehaviour);
    } else {
        behaviour = std::make_unique<BehaviourGenericAction>(behaviourId);
    }

    behaviour->configure(generic, -1, command, firstFlag, secondFlag, duration);
    return behaviour;
}

// The game option "passive AI" (0x100B8F00, 0x100B4880): the game flow's flag 8 without flag 0x40 (the versus
// modes'). The flag is set while the game flow is in its life-end state (0x1019E860, entered at the player's
// death), so the zombies that lost their target stand idle meanwhile.
bool passiveAI() {
    const GameFlow* flow = GameFlow::instance();
    const u32 flags = flow ? flow->flags() : 0;
    return (flags & GameFlow::kFlagMultiplayer) == 0 && (flags & kGameFlagLifeEnd) != 0;
}

f32 randomBetween(f32 low, f32 high) {
    // (high − low) × the random table's next + low
    return (high - low) * g_zd_RandomTable.next() + low;
}

// The engage decision's first step (0x100B3160): the 2D cosine between the actor's sight and the way to the target
// (dx, dy: the way, distance: its length); 0 when either has no horizontal part
f32 facingCosine(const Gear::Vec3& sight, f32 dx, f32 dy, f32 distance) {
    const f32 inverseDistance = 1.0f / distance;
    const f32 facingX = inverseDistance * dx;
    const f32 facingY = inverseDistance * dy;
    f32 facing = 0.0f;

    if ((1e-07f < std::fabs(sight.x) || 1e-07f < std::fabs(sight.y)) &&
        (1e-07f < std::fabs(facingX) || 1e-07f < std::fabs(facingY))) {
        const f32 sightXSquared = sight.x * sight.x;
        const f32 sightInverse = 1.0f / std::sqrt(sight.y * sight.y + sightXSquared);
        const f32 facingInverse = 1.0f / std::sqrt(facingY * facingY + facingX * facingX);

        facing = facingY * facingInverse * sight.y * sightInverse + facingX * facingInverse * sight.x * sightInverse +
                 facingInverse * 0.0f * sightInverse * 0.0f;
    }

    return facing;
}

// The engage decision's sweep (0x100B3160): whether nothing but the target stands between the zombie and it
bool attackLineClear(BunnyActor& actor, BaseEnemy_Puppet* body, Entity* targetEntity, PlayableActor* player,
                     const Gear::Vec3& actorPos, const Gear::Vec3& targetPos, f32 dz, bool crawling) {
    // The sweep: a 0.2 m sphere from 1 m (0.5 crawling) above the actor's feet to 1 m (0.5 in
    // a crouch area) above the target's, both at the higher one
    Gear::Vec3 from{actorPos.x, actorPos.y, actorPos.z + (crawling ? kSweepHeightCrawling : kSweepHeight)};
    f32 toZ = targetPos.z + kSweepHeight;
    if (dz <= 0.0f)
        toZ = toZ - dz;
    else
        from.z = from.z + dz;
    const Gear::Vec3 delta{targetPos.x - from.x, targetPos.y - from.y, toZ - from.z};
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* query = phys.queryParamsNew();  // 0x10062230
    physics::SphereSweep* sweep = phys.sphereSweepNew();

    sweep->set(kSweepRadius, &from, &delta);
    query->ignoreObject(actor.object);
    if (body) query->ignoreObject(body->object);

    // The target's playable actor (its actor, vt+0xAC, then vt+0x128: the player's itself,
    // none for a zombie's target): the objects of its puppets of kinds 1 and 2 (vt+0x94:
    // the first-person puppet, which answers any kind, with the capsule the default mask
    // meets by 0x2000); its grabber's and puncher's (+0xE50, +0xE54) puppets' objects
    if (Entity* targetActor = targetEntity->actorGet())
        if (Entity* playable = targetActor->playableGet()) {
            if (Puppet* playablePuppet = playable->puppet()) {
                Puppet* puppetOfKind1 = playablePuppet->puppetOfKind(1);
                Puppet* puppetOfKind2 = playablePuppet->puppetOfKind(2);
                if (puppetOfKind1) query->ignoreObject(puppetOfKind1->object);
                if (puppetOfKind2) query->ignoreObject(puppetOfKind2->object);
            }

            if (player) {
                // The zombies holding its slots: each one's actor (0x10090330) and its first
                // puppet's object (vt+0x94(0))
                for (OBJ* holder : {player->grabber(), player->puncher()}) {
                    Actor* holderActor = holder ? instanceOf<Actor>(holder) : nullptr;
                    Puppet* holderPuppet =
                        holderActor && holderActor->puppet() ? holderActor->puppet()->puppetOfKind(0) : nullptr;

                    if (holderPuppet) query->ignoreObject(holderPuppet->object);
                }
            }
        }
    sweep->commit();  // 0x10064DA0(4, world 0)
    query->commit();
    physics::Result* result = phys.castSphereSweepWorld(0, phys.worldGet(0), sweep, 4, query);
    phys.queriesRun(0);
    bool clear = !result || result->countGet() == 0;
    if (result && result->countGet() == 1) {
        // One hit on a zombie's body (a rabbids::BunnyPuppet, 0x1002DCE0) doesn't count
        const physics::CastHit* hit = result->hitGet(0);
        OBJ* hitObject = hit ? hit->objectGet() : nullptr;
        MDF* model = hitObject ? g_AIFunctionTable->OBJ_MDFGet(hitObject, kModelModifierType, 0) : nullptr;

        clear = model && dynamic_cast<BunnyPuppet*>(g_ai_EngineInterface->modelGet(model));
    }

    if (result) phys.resultRelease(result);
    phys.sphereSweepRelease(sweep);
    phys.queryParamsRelease(query);

    return clear;
}

// The engage decision's last step (0x100B3160): the punch (true) or the grab (false)
bool punchChosen(BunnyActor& actor, Entity* targetEntity, const Gear::Vec3& actorPos, const Gear::Vec3& targetPos) {
    // The punch or the grab: behind the target (the way from it to the actor against its
    // forward, 0x1006B4A0, under m_ForbiddenGrabAngle), the first attack, or the roll
    f32 behindX = actorPos.x - targetPos.x;
    f32 behindY = actorPos.y - targetPos.y;
    if (!(std::fabs(behindX) <= 1e-07f && std::fabs(behindY) <= 1e-07f)) {  // 0x10012A20
        const f32 behindInverse = 1.0f / std::sqrt(behindY * behindY + behindX * behindX);
        behindX = behindInverse * behindX;
        behindY = behindInverse * behindY;
    }

    const Gear::Vec3 forward =
        targetEntity->puppet() ? targetEntity->puppet()->object->sightGet() : targetEntity->object->sightGet();
    const bool behind = forward.y * behindY + forward.x * behindX + forward.z * 0.0f < actor.forbiddenGrabAngle();
    const f32 damage = actor.punchDamage();  // 0x10096730
    const f32 health = static_cast<Actor*>(targetEntity)->health();  // 0x10255200(0)
    const bool lethal = health <= damage;
    const f32 roll = g_zd_RandomTable.next() * kPercent;
    const f32 chance = actor.punchCurve() ? g_AIFunctionTable->MTH_FloatCurve(actor.punchCurve(), health) : 0.0f;
    const bool randomPunch = roll <= chance;

    return !actor.jammerLethal(lethal) && (actor.forcePunch(lethal) || behind || randomPunch);
}
}  // namespace

// --- 0x12: interrupted ---

void BunnyController::interruptedEnter() {
    // 0x100B7D20: the behaviour killed for good, the handle released
    if (handle_.null()) return;
    handleKill(true);
}

// --- 7: idle ---

void BunnyController::idleEnter() {
    // 0x100B8F00
    if (passiveAI()) {
        // The game option's passive AI (bit 3 without bit 6 of [DAT_10379E8C+0x10CC]+0x84): stand still
        // with generic action 0x10001, looking nowhere (the DLL's lookups of the target's AI instance have
        // no effect), and no idle timer runs (-1), so the zombie stays until something interrupts it
        commandStay();
        start(genericAction(kBehaviourIdle, kGenericStayPassive, command_, false, true, 0.0f));
        idle_[0] = idle_[1] = idle_[2] = kTimerOff;

        return;
    }

    idle_[0] = g_zd_RandomTable.next() + actor_.idleExtra();
    idle_[1] = idle_[0] + kIdleTimerStep;
    idle_[2] = idle_[1] + kIdleTimerStep;
    actor_.idleExtraSet(1.0f);
    if (idle_[0] <= 0.0f) {
        if (handle_.null() || handle_.ended()) return;
        handle_.kill(false);
        handle_.release();
        return;
    }

    commandStay();

    // The head looks at the target (C+0x108, the command's look) or the point
    if (Entity* targetEntity = entityOfRef(target_); targetEntity && targetable(targetEntity))
        command_.look.entity(targetEntity);
    else if (pointValid_)
        command_.look.face(point_);

    const i32 mode = (target(true) || fresh(kStimulusAny)) ? kIdleModePlain : kIdleModeBySpeedCategory;
    auto idleBehaviour = genericAction(kBehaviourIdle, kGenericIdle, command_, false, false, 0.0f);
    idleBehaviour->modeSet(mode);
    start(std::move(idleBehaviour));
}

void BunnyController::idleUpdate(f32 dt) {
    // 0x100B6730
    for (f32& timer : idle_)
        if (0.0f < timer) {
            f32 remaining = timer - dt;
            if (0.0f <= -remaining) remaining = 0.0f;
            timer = remaining;
        }

    const bool waited = idle_[1] == 0.0f || !actor_.blocked(false, true, false);
    if (!(idle_[0] == 0.0f && waited)) return;

    bool activate;
    if (Entity* best = bestTarget(true, true); !best) {
        activate = 1e-07f <= actor_.roamingRadius();
    } else if (idle_[2] == 0.0f) {
        idle_[0] = 1.0f;
        activate = true;
    } else {
        // 0x100B43F0: reachable (a spitter, or within m_DistanceThresholdForPrepareGrab, or a
        // complete path)
        bool reachable = true;
        const Gear::Vec3 actorPos = actor_.object->posGet();
        const Gear::Vec3 targetPos = best->object->posGet();
        const f32 x = targetPos.x - actorPos.x;
        const f32 y = targetPos.y - actorPos.y;
        const f32 z = targetPos.z - actorPos.z;
        const f32 xSquared = x * x;

        if (!actor_.spitter() &&
            actor_.prepareGrabDistance() <= std::sqrt(y * y + xSquared + z * z)) {  // (+0xCD8 first)
            reachable = false;
            if (navigation::Path* path = g_navigation_Interface ? g_navigation_Interface->pathNew() : nullptr) {
                navigation::PathRequest request;  // 0x10093AF0
                request.start = actorPos;
                request.dest = targetPos;
                request.layer = actor_.pathFindLayer();
                request.areaMask = actor_.pathAreaMask();
                request.partial = 0;
                request.linkTypeLow = actor_.pathLinkTypes() | kLinkTypeWalk;
                request.radius = kPathRequestRadius;
                reachable = path->compute(&request) == 0;
                path->release();
            }
        }

        idle_[0] = 1.0f;
        activate = reachable;
    }

    if (activate) machine_.dispatch(kEventActive);
}

// --- 0x11: active ---

void BunnyController::activeEnterExit() {
    // 0x100B6A60: the jammer's re-attack cleared (+0x15C −1, +0x160 released)
    reappear_ = -1.0f;
    reappearTarget_ = nullptr;
}

void BunnyController::activeUpdate(f32 dt) {
    // 0x100B4590 (BunnyController.cpp)
    reattackUpdate(dt);
}

// --- 0x19: decide ---

void BunnyController::hubUpdate() {
    // 0x100B4880
    if (!handle_.null() && !handle_.ended()) handleKill(true);
    BaseEnemy_Puppet* body = actor_.body();
    const bool notUprightNow = body && !(body->category(kCategoryStanding) || body->category(kCategoryCrawling));
    bool notUpright = notUprightNow;
    bool react = !noReact_ && body && !body->category(kCategoryCrawling) && !body->category(kCategoryLying) &&
                 actor_.detectorType() != kDetectorOmniscient;

    noReact_ = false;
    if (machine_.active(kStateWolfTrap)) return;  // 0x10013AC0

    // (the wolf trap, A+0xE45 with +0x154: [I] not mirrored, never caught)
    if (phase_ < actor_.phases().size()) {
        machine_.dispatch(kEventPhases);
        return;
    }

    const bool isFresh = fresh(kStimulusAny);
    react = react && isFresh;
    i32 reactionEvent = kEventSmell;
    if (react) {
        const u32 stimulus = actor_.perceived();
        if (stimulus & kStimulusLastKnownPosition) {
            react = false;
        } else if (stimulus & kStimulusSightOrSound) {
            reactionEvent = kEventReact;
            roamCentreReset_ = true;
        }

        if (body && body->category(kCategorySleeping)) {
            if (stimulus & kStimulusAudition) {
                react = false;
                notUpright = true;
            } else {
                reactionEvent = kEventSleeper;
            }
        }
    }

    if (isFresh || !pointValid_) {
        pointValid_ = actor_.pointGet(&point_);  // 0x100B0390
        pointStimulus_ = actor_.perceived();
    }

    Entity* best = bestTarget(true, true);
    targetSet(nullptr);
    if (best && targetable(best)) targetSet(best);
    Entity* liveTarget = target(true);
    if (!liveTarget) {
        if (!pointValid_ && 1e-07f <= actor_.roamingRadius()) {
            if (roamCentreReset_) actor_.roamingCenterReset();  // 0x10097810
            roamCentreReset_ = false;
            actor_.roam();  // 0x10096480
            react = react && fresh(kStimulusAny);
            pointValid_ = actor_.pointGet(&point_);
            pointStimulus_ = actor_.perceived();
        }
    } else {
        point_ = liveTarget->object->posGet();
    }

    if (react) {
        machine_.dispatch(reactionEvent);
        return;
    }

    if (notUpright) {
        machine_.dispatch(kEventNotUpright);
        return;
    }

    if (!liveTarget) {
        if (!pointValid_ || passiveAI()) {  // (the passive AI option: the game flow's life-end state)
            actor_.idleExtraSet(1.0f);
            machine_.dispatch(kEventIdle);
            return;
        }

        machine_.dispatch(kEventGoTo);
        return;
    }

    if (pointStimulus_ == kStimulusInterestPoint && liveTarget->type() == kEntityTypeInterestPoint) {
        // A lure (an interest point's entity of type 0x22 with an AI, 0x1006E130): [I] none here
        return;
    }

    machine_.dispatch(kEventEngage);
}

// --- 0xA: the scripted phases ---

void BunnyController::phaseEnter() {
    // 0x100B8980 -> 0x100B2570
    phaseStart();
}

void BunnyController::phaseStart() {
    // 0x100B2570
#pragma clang fp contract(off)
    const auto& phases = actor_.phases();
    if (phase_ >= phases.size()) return;
    const ScriptPhase& phase = phases[phase_];
    const Gear::Vec3 pos = actor_.object->posGet();
    Gear::Vec3 dest = pos;
    Gear::Vec3 destSight{};

    if (OBJ* destinationObject =
            phase.destination ? g_AIFunctionTable->SCR_ObjRefResolve(phase.destination) : nullptr) {
        dest = destinationObject->posGet();
        destSight = destinationObject->sightGet();
    }

    Gear::Vec3 direction{dest.x - pos.x, dest.y - pos.y, 0.0f};
    if (std::fabs(direction.x) <= kArrivalTolerance && std::fabs(direction.y) <= kArrivalTolerance)
        direction = actor_.object->sightGet();
    const f32 inverseLength =
        1.0f / std::sqrt(direction.y * direction.y + direction.x * direction.x + direction.z * direction.z);
    direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    command_.reset();
    command_.goToValue(dest, kArrivalTolerance, 0.0f);
    command_.speed.value1(phase.speed);  // 0x1025A590
    command_.sight.direction(direction);

    // The wait animation: one of the phase's, drawn with the generator; 0x10000 without
    i32 waitAnim = kGenericIdle;
    if (!phase.waitAnims.empty()) {
        const i32 count = i32(phase.waitAnims.size());
        waitAnim = phase.waitAnims[size_t(i32(g_zd_Random.step()) % count)];
    }

    const bool isAttack =
        waitAnim == kGenericScriptedPunch || (u32(waitAnim) & kGenericAttackBits) == kGenericAttackBits;
    noReact_ = isAttack;
    phaseReact_ = !isAttack;
    phaseTime_ = 0.0f;
    if (waitAnim == kGenericScriptedPunch) {
        // A punch at the best target (beh 0x4E, 0x100A11D0): [I] not mirrored (package 9; OT-0654, OT-0661, T40)
        return;
    }

    auto scriptedMove = std::make_unique<BehaviourScriptedMove>();
    scriptedMove->configure(command_, 0, waitAnim, phase.stance, phase.ragdoll, destSight, phase_);  // 0x100ADED0
    start(std::move(scriptedMove));
}

void BunnyController::phaseUpdate() {
    // 0x100B58A0
    phaseTime_ = phaseTime_ + g_AIFunctionTable->TIME_GetDT();
    const auto& phases = actor_.phases();
    BaseEnemy_Puppet* body = actor_.body();
    bool startNext = handle_.null();

    if (!handle_.null()) {
        if (!handle_.ended()) {
            // 0x100B5954: the puppet's current item has custom bit 8 (customFlags, vt+0x118), its signal list
            // 1008 is live (+0x145), the actor isn't crossing a link (+0x2C6, 0x10255390(0)) and the puppet is
            // on the ground (vt+0x164: +0x234 > 0): the item is cut, and the phase goes on as if it had ended
            const bool cut = body && (body->customFlags() & 8u) != 0 && body->signal1008() && !actorCrossing(false) &&
                             body->onGround();
            if (!cut) {
                if (actorCrossing(true)) return;
                if (phaseReact_ && fresh(kStimulusAny)) {
                    machine_.dispatch(kEventDecide);
                    return;
                }

                if (phase_ != phases.size() - 1) return;
                if (!body || body->actions().generic() != kGenericIdle) return;
                if (body->category(kCategorySleeping) || body->category(kCategoryCrouched)) return;
                if (actor_.roamingRadius() < 1e-07f) return;
                machine_.dispatch(kEventDecide);

                return;
            }
        }

        // Ended (or cut): on to the next phase once it succeeded, or the puppet is on the ground (0x100B5AB0:
        // vt+0x164), or the phase is cut on a hit
        if (!handle_.succeeded() && !(body && body->onGround()) &&
            !(phase_ < phases.size() && phases[phase_].cutAnimOnHit))
            return;
        phase_ = phase_ + 1;
        if (phases.size() <= phase_ && actor_.phasesLoop()) phase_ = 0;

        // (m_Trigger_ScriptedPhaseLoop's test, 0x1001D070 / 0x102FE8D0: the three BunnyActor objects' trigger is empty, so true)
        startNext = true;
    }

    if (startNext && phase_ < phases.size()) {
        phaseStart();
        return;
    }

    home_ = actor_.object->posGet();
    machine_.dispatch(kEventDecide);
}

void BunnyController::phaseExit() {
    // 0x100B6940: the phases done for good once left
    phase_ = u32(actor_.phases().size());
}

// --- 6: go to a point (roam, investigate) ---

void BunnyController::goToEnter() {
    // 0x100B8990: vt+0x14's behaviour started, the target dropped
    start(goToBehaviour());
    targetSet(nullptr);
}

std::unique_ptr<Behaviour> BunnyController::goToBehaviour() {
    // vt+0x14 (0x100B00A0)
#pragma clang fp contract(off)
    const Gear::Vec3 pos = actor_.object->posGet();
    const Gear::Vec3 destination = pointValid_ ? point_ : pos;
    if (actor_.perceived() == 0) {
        // The roaming growl: voice item 3 on the puppet's list (0x10274E90)
        roamVoice_ = true;
        if (Puppet* body = actor_.puppet()) body->playSound(3, body->ownSounds(), -1, -1, 0);
    } else {
        roamCentreReset_ = true;
    }

    Gear::Vec3 direction{destination.x - pos.x, destination.y - pos.y, 0.0f};
    if (std::fabs(direction.x) <= kArrivalTolerance && std::fabs(direction.y) <= kArrivalTolerance)
        direction = actor_.object->sightGet();
    const f32 inverseLength =
        1.0f / std::sqrt(direction.y * direction.y + direction.x * direction.x + direction.z * direction.z);
    direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    command_.reset();
    command_.goToValue(destination, kPointArrivalRadius, 0.0f);
    command_.speed.factor2(1.0f);
    Gear::Vec3 waitSight;
    f32 waitTime = 0.0f;
    if (actor_.waitGet(&waitSight, &waitTime)) {  // 0x10258380
        command_.sight.direction(waitSight);
        lookAround_ = waitTime;
    } else {
        command_.sight.direction(direction);
    }

    const bool run = (pointStimulus_ & kStimulusRun) != 0;
    armed_ = true;
    if (run) noReact_ = true;
    auto pathMove = std::make_unique<BehaviourPathMove>(kBehaviourPathMove);
    pathMove->configure(command_, run ? 1 : 0, false);  // 0x100A7E00(cmd, run, 0)

    return pathMove;
}

void BunnyController::goToUpdate() {
    // 0x100B5C00
    if (!handle_.succeeded()) {
        if (actorCrossing(true)) return;
        if (pointValid_) {
            if (!fresh(kStimulusAny)) return;
            if (actor_.perceived() == kStimulusInterestPoint) return;
        }

        if (roamVoice_) {
            roamVoice_ = false;
            if (Puppet* body = actor_.puppet()) soundListStop(body->ownSounds());  // 0x10274FF0
        }
    } else {
        if (roamVoice_) {
            roamVoice_ = false;
            if (Puppet* body = actor_.puppet()) soundListStop(body->ownSounds());
        }

        if (armed_) {
            // Arrived: a look around for the interest point's wait, else 5 s
            armed_ = noReact_ = false;
            f32 duration = kLookAroundDuration;
            if (0.0f <= lookAround_) {
                duration = lookAround_;
                lookAround_ = kTimerOff;
            }

            start(genericAction(kBehaviourIdle, kGenericIdle, command_, false, true, duration));
            return;
        }
        // (an interest point's habituation, 0x10257CA0 on stimulus 0x1000: package 8)
    }

    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();  // 0x100986D0
    machine_.dispatch(kEventDecide);
}

void BunnyController::goToExit() {
    // 0x100B6960: the point forgotten when the move failed, or was aborted without a stimulus of
    // 0x113113
    if (handle_.null()) return;
    if (!handle_.failed()) {  // 0x100AFDD0
        if (!handle_.aborted()) return;  // 0x100AFD60
        if (pointStimulus_ & kStimulusRun) return;
    }

    pointValid_ = false;
    pointStimulus_ = 0;
    actor_.roamPointClear();
}

// --- 5: engage ---

void BunnyController::engageEnter() {
    // 0x100B6FF0 -> vt+0x18 (0x100AFE40)
    actor_.roamingRadiusAfterAttack();  // m_RoamingRadius = m_RoamingRadiusAfterAttack
    commandStay();
    Entity* targetEntity = entityOfRef(target_);
    if (targetEntity && targetable(targetEntity)) {
        command_.goToEntity(targetEntity, kArrivalTolerance);  // 0x1025A380
        command_.sight.entity(targetEntity);
        command_.look.entity(targetEntity);
    } else if (pointValid_) {
        command_.goToValue(point_, kPointArrivalRadius, 0.0f);
        command_.sight.face(point_);
        command_.look.face(point_);
    }

    armed_ = true;
    auto chase = std::make_unique<BehaviourChase>();
    chase->configure(command_, 1, true);  // 0x100A1160
    start(std::move(chase));
}

void BunnyController::engageUpdate() {
    // 0x100B4860
    if (!actorCrossing(true)) engageDecide();  // vt+0x1C
}

void BunnyController::engageDecide() {
    // 0x100B3160
#pragma clang fp contract(off)
    Entity* targetEntity = target(true);
    Entity* best = bestTarget(true, true);
    BaseEnemy_Puppet* body = actor_.body();

    if (!targetEntity || targetEntity != best) {
        if (!body || !body->category(kCategoryClimbing)) {
            if (!handle_.null()) handleKill(false);
            handle_.release();
            machine_.dispatch(kEventDecide);
            return;
        }
    }

    if (targetEntity && !handle_.null() && armed_) {
        const Gear::Vec3 actorPos = actor_.object->posGet();
        const Gear::Vec3 targetPos = targetEntity->object->posGet();
        const f32 dx = targetPos.x - actorPos.x;
        const f32 dy = targetPos.y - actorPos.y;
        const f32 dz = targetPos.z - actorPos.z;
        const f32 distance = std::sqrt(dx * dx + dy * dy + dz * dz);

        // The facing: the 2D cosine between the actor's sight and the way to the target
        const Gear::Vec3 sight = actor_.object->sightGet();
        const f32 facing = facingCosine(sight, dx, dy, distance);

        const bool crawling = body && body->category(kCategoryCrawling);
        PlayableActor* player = nullptr;
        bool hitOk = false;
        bool canGrab = false;

        if (targetEntity->type() == kEntityTypePlayer) {
            hitOk = static_cast<Actor*>(targetEntity)->alive();  // the target's +0x1B4 > 0

            // The target's playable actor (its actor, vt+0xAC, then vt+0x12C)
            if (Entity* targetActor = targetEntity->actorGet())
                player = dynamic_cast<PlayableActor*>(targetActor->playableGet());

            // 0x100B3541: 0x100DCF70(this zombie) gates every attack decision below (the punch, the
            // grab, the crouch-area and ladder grabs). The player is free to be attacked only when
            // it isn't held (+0xE4F), no other zombie holds its grabber or puncher slot
            // (+0xE50, +0xE54), the last grab's invincibility is over (+0xE60) and its first-person
            // puppet takes pafs. Otherwise the zombie waits in reach (the branch after the attacks)
            canGrab = player && player->attackable(actor_.object);

            // Then the anxious voice (0x100B38E6): 0x100B2DA0 with this zombie's actor
            if (player) player->enemyAttackFeedback(actor_);
        }

        // The spitter (0x100B38FC, BunnyController.cpp)
        if (engageSpit(targetEntity, distance, crawling, hitOk)) return;
        if (canGrab) {
            if (player && hitOk && tryEnvironmentGrab(*player, crawling)) return;
            if (actor_.prepareGrabDistance() <= distance || !hitOk || facing <= kFacingMin ||
                actor_.avoidHeightMinPunch() <= std::fabs(dz)) {
                if (actor_.isRunning(kBehaviourChase)) return;
                machine_.dispatch(kEventLeaveEngage);
                machine_.dispatch(kEventEngage);
                return;
            }

            if (!attackLineClear(actor_, body, targetEntity, player, actorPos, targetPos, dz, crawling)) {
                if (actor_.isRunning(kBehaviourChase)) return;
                machine_.dispatch(kEventLeaveEngage);
                machine_.dispatch(kEventEngage);
                return;
            }

            // The punch or the grab: behind the target, the first attack, or the roll
            const bool punch = punchChosen(actor_, targetEntity, actorPos, targetPos);

            if (actor_.avoidHeightMinGrab() <= std::fabs(dz) || punch)
                machine_.dispatch(kEventPreparePunch);
            else
                machine_.dispatch(kEventPrepareGrab);

            return;
        }

        // Not grabbable (another target, or someone else grabs): wait in place within reach
        if (actor_.prepareGrabDistance() <= distance) return;
        if (actor_.isRunning(kBehaviourIdle)) return;
        if (!actor_.blocked(true, true, true)) return;
        if (!handle_.null()) handleKill(true);
        commandStay();
        if (Entity* commandTarget = entityOfRef(target_); commandTarget && targetable(commandTarget))
            command_.sight.entity(commandTarget);
        else if (pointValid_)
            command_.sight.face(point_);
        start(genericAction(kBehaviourIdle, kGenericWaitInReach, command_, false, false, 0.0f));  // (0x100AFA10 first)

        return;
    }

    if (!((!targetEntity || handle_.null()) && armed_)) time_ = 0.0f;  // +0x74
    if (!handle_.null() && handle_.ended()) handle_.release();
    if (handle_.null()) machine_.dispatch(kEventBackOff);
}

// --- 0xC: back off ---

void BunnyController::backOffEnter() {
    // 0x100B6AA0
#pragma clang fp contract(off)
    Entity* targetEntity = bestTarget(true, true);
    if (targetEntity) {
        const Gear::Vec3 actorPos = actor_.object->posGet();
        const Gear::Vec3 targetPos = targetEntity->object->posGet();
        f32 x = targetPos.x - actorPos.x;
        f32 y = targetPos.y - actorPos.y;
        f32 z = targetPos.z - actorPos.z;
        const f32 distance = std::sqrt(y * y + x * x + z * z);

        if (distance < actor_.distanceToLaunch() - actor_.margeToLaunch()) {
            command_.reset();
            actor_.alwaysLookingAtTargetSet(true);  // +0x224
            if (1e-07f < std::fabs(x) || 1e-07f < std::fabs(y) || 1e-07f < std::fabs(z)) {
                const f32 inverseDistance = 1.0f / distance;
                x = x * inverseDistance;
                y = y * inverseDistance;
                z = inverseDistance * z;
            }

            const f32 launchDistance = actor_.distanceToLaunch();
            x = x * launchDistance;
            y = y * launchDistance;
            z = z * launchDistance;
            command_.goToValue({targetPos.x - x, targetPos.y - y, targetPos.z - z}, kArrivalTolerance, 0.0f);
            command_.speed.factor2(1.0f);
            command_.sight.entity(targetEntity);
            auto pathMove = std::make_unique<BehaviourPathMove>(kBehaviourPathMove);
            pathMove->configure(command_, 1, true);
            start(std::move(pathMove));

            return;
        }
    }

    // A random reposition one time in five
    if (kRepositionThreshold < g_zd_RandomTable.next() * kPercent) {
        command_.reset();
        command_.goToValue(actor_.object->posGet(), kArrivalTolerance, 0.0f);
        command_.speed.factor2(1.0f);
        if (targetEntity) command_.sight.entity(targetEntity);
        auto moveAndPlay = std::make_unique<BehaviourMoveAndPlay>(kBehaviourMoveAndPlay);
        moveAndPlay->configure(command_, 1, kGenericTaunt, -1, {});  // 0x100AA870
        start(std::move(moveAndPlay));
    }
}

void BunnyController::backOffUpdate() {
    // 0x100B4720
    if (!handle_.null() && !handle_.ended()) return;
    handle_.release();
    machine_.dispatch(kEventDecide);
}

// --- 0xE / 0xD / 0xF / 0x10: the reactions ---

void BunnyController::reactEnter() {
    // 0x100B7000
#pragma clang fp contract(off)
    commandStay();
    if (Entity* targetEntity = entityOfRef(target_); targetEntity && targetable(targetEntity))
        command_.look.entity(targetEntity);
    else if (pointValid_)
        command_.look.face(point_);
    Entity* liveTarget = target(true);
    const bool visual = (pointStimulus_ & kStimulusVisual) != 0;

    // The turn toward the look (the command resolved from the actor, 0x1025A5E0)
    EntityCommand turnCommand;
    turnCommand.merge(command_);
    const Gear::Vec3 pos = actor_.object->posGet();
    const Gear::Vec3 sight = actor_.object->sightGet();
    const Gear::Vec3 look = actor_.puppet() ? actor_.puppet()->look() : sight;

    turnCommand.resolve(pos, sight, actor_.eye(), look, actor_.maxSpeed());
    f32 turn = 0.0f, angle = 0.0f;
    const i32 turnGeneric = actor_.turnGeneric(turnCommand.look.dir, true, &turn, &angle);
    f32 duration = randomBetween(actor_.soundDetection(0), actor_.soundDetection(1));

    if (visual && liveTarget) {
        const Gear::Vec3 targetPos = liveTarget->object->posGet();
        const f32 farSight = actor_.distanceFarSee();
        if (farSight * farSight < (targetPos.y - pos.y) * (targetPos.y - pos.y) +
                                      (targetPos.x - pos.x) * (targetPos.x - pos.x) +
                                      (targetPos.z - pos.z) * (targetPos.z - pos.z))
            duration = randomBetween(actor_.visualDetection(0), actor_.visualDetection(1));
    }

    start(genericAction(kBehaviourReaction, turnGeneric, command_, false, true, duration));
    noReact_ = true;
}

void BunnyController::reactUpdate() {
    // 0x100B4CD0
    if (handle_.succeeded()) machine_.dispatch(kEventDecide);
}

void BunnyController::smellEnter() {
    // 0x100B7630
    commandStay();
    const f32 duration = randomBetween(actor_.smellDetection(0), actor_.smellDetection(1));
    start(genericAction(kBehaviourReaction, kGenericSmell, command_, false, true, duration));
}

void BunnyController::smellUpdate() {
    // 0x100B4FC0
    const u32 stimulus = actor_.perceived();
    if (!handle_.succeeded() && !(stimulus & kStimulusSightOrSound)) return;
    if (stimulus & kStimulusVisual) {
        Entity* best = bestTarget(true, true);
        targetSet(nullptr);
        if (best && targetable(best)) targetSet(best);
    } else if (stimulus == kStimulusAudition) {
        targetSet(nullptr);
    }

    machine_.dispatch(kEventDecide);
}

void BunnyController::sleeperEnter() {
    // 0x100B7460
    commandStay();
    const f32 duration = randomBetween(actor_.sleeperDuration(0), actor_.sleeperDuration(1));
    start(genericAction(kBehaviourReaction, kGenericIdle, command_, false, true, duration));
}

void BunnyController::sleeperUpdate() {
    // 0x100B4D90
#pragma clang fp contract(off)
    Entity* best = bestTarget(true, true);
    targetSet(nullptr);
    if (!best) {
        // Back to the last phase, in the puppet's category now
        phase_ = phase_ - 1;
        if (phase_ < actor_.phases().size())
            if (Puppet* body = actor_.puppet()) actor_.phasesMutable()[phase_].stance = body->categoryCurrent();
        machine_.dispatch(kEventDecide);

        return;
    }

    if (targetable(best)) targetSet(best);
    const Gear::Vec3 targetPos = best->object->posGet();
    const Gear::Vec3 actorPos = actor_.object->posGet();
    const f32 x = actorPos.x - targetPos.x;
    const f32 y = actorPos.y - targetPos.y;
    const f32 z = actorPos.z - targetPos.z;
    const f32 distance = std::sqrt(y * y + x * x + z * z);
    f32 immediate = actor_.sleeperImmediate();

    if (immediate - kSleeperImmediateMin < 0.0f) immediate = kSleeperImmediateMin;
    if (immediate <= distance) {
        const f32 inverseDistance = 1.0f / distance;
        const Gear::Vec3 targetSight = best->object->sightGet();
        const f32 cosine = targetSight.y * (inverseDistance * y) + targetSight.x * (inverseDistance * x) +
                           targetSight.z * (inverseDistance * z);

        if (std::cos(actor_.sleeperAngleMax() * kDegreesToRadians) <= cosine) {
            if (!handle_.succeeded()) return;  // 0x100A1460
            machine_.dispatch(kEventDecide);
            return;
        }
    }

    machine_.dispatch(kEventDecide);
}

void BunnyController::notUprightEnter() {
    // 0x100B6E10: facing the target (sight and look) or the point; behaviour 0x31 with the generic
    // 0x10000, which its enter turns into the puppet's get-up (0x100CEF30)
    commandStay();
    if (Entity* targetEntity = entityOfRef(target_); targetEntity && targetable(targetEntity)) {
        command_.sight.entity(targetEntity);
        command_.look.entity(targetEntity);
    } else if (pointValid_) {
        command_.sight.face(point_);
        command_.look.face(point_);
    }

    auto waitUpright = std::make_unique<BehaviourWaitUpright>();
    waitUpright->configure(kGenericIdle, -1, command_, false, true, 0.0f);
    start(std::move(waitUpright));
}

void BunnyController::notUprightUpdate() {
    // 0x100B47F0
    if (!handle_.null() && handle_.succeeded()) machine_.dispatch(kEventDecide);
}

// --- The attacks: prepare punch (0x1A), punch (0x1B), prepare grab (0x13), grab (0x14) ---

namespace {
PlayableActor* playableOf(Entity* entity) {
    // the entity's vt+0xAC, then its vt+0x12C: the playable actor, null for another
    return entity ? dynamic_cast<PlayableActor*>(entity->playableGet()) : nullptr;
}
}  // namespace

bool BunnyController::slotHeld(bool grabber) const {
    // 0x100B2300 (grabber, C+0x157) / 0x100B2420 (puncher, C+0x158): the slot taken, and the live
    // target's player slot (+0xE50 / +0xE54) holding this zombie
    if (!(grabber ? grabberHeld_ : puncherHeld_)) return false;
    PlayableActor* playable = playableOf(target(true));
    if (!playable) return false;

    return (grabber ? playable->grabber() : playable->puncher()) == actor_.object;
}

void BunnyController::slotSet(bool grabber, bool on) {
    // 0x100B2AC0 (grabber) / 0x100B2BB0 (puncher): with a live player target, the slot taken (this
    // zombie in its +0xE50 / +0xE54) or, when it holds this zombie, given back; without one, the
    // flag cleared
    bool& held = grabber ? grabberHeld_ : puncherHeld_;
    PlayableActor* playable = playableOf(target(true));
    if (!playable) {
        held = false;
        return;
    }

    held = on;
    if (on) {
        if (grabber)
            playable->grabberSet(actor_.object);  // 0x1000B810
        else
            playable->puncherSet(actor_.object);

        return;
    }

    if ((grabber ? playable->grabber() : playable->puncher()) != actor_.object) return;
    if (grabber)
        playable->grabberSet(nullptr);
    else
        playable->puncherSet(nullptr);
}

void BunnyController::preparePunchEnter() {
    // 0x100B8350: the puncher slot taken when the target is a live player; behaviour 0x4D (the
    // prepare class, generic 0x2000006) with the punch's dodge settings (the types 2 and 5 without a
    // distance, 100; 1 and 6 without an angle, 180; 4 neither), started resumable
    slotSet(false, true);
    Entity* targetEntity = target(true);
    const BunnyActor::Avoid& avoid = actor_.avoidPunch();
    f32 distance = avoid.distance;
    f32 angle = avoid.angle;

    switch (avoid.type) {
        case kAvoidTypeAngle:
        case kAvoidTypePushAngle:
            distance = kAvoidDistanceUnlimited;
            break;
        case kAvoidTypePush:
            distance = kAvoidDistanceUnlimited;
            angle = kAvoidAngleUnlimited;
            break;
        case kAvoidTypeDistance:
        case kAvoidTypePushDistance:
            angle = kAvoidAngleUnlimited;
            break;
        default:
            break;
    }

    auto prepare =
        std::make_unique<BehaviourPrepareAttack>(kBehaviourPreparePunch);  // (the table's 0x4D, else a fresh one)
    prepare->configure(targetEntity, kGenericPreparePunch, 0, avoid.type, avoid.window, avoid.qteStart, distance, angle,
                       avoid.height, avoid.debug);
    start(std::move(prepare));
}

void BunnyController::preparePunchUpdate() {
    // 0x100B5620: once the prepare ended: connected and still the puncher, on to the punch (event
    // 0x1B); else the puncher slot given back, and aborted, interrupted (0x13), otherwise the
    // punch that misses (0x1C)
    if (handle_.null() || !handle_.ended()) return;
    if (handle_.succeeded() && slotHeld(false)) {
        handle_.release();
        machine_.dispatch(kEventPunchConnected);
        return;
    }

    slotSet(false, false);
    if (handle_.aborted()) {
        machine_.dispatch(kEventInterrupted);
        return;
    }

    handle_.release();
    machine_.dispatch(kEventPunchMissed);
}

void BunnyController::punchEnter() {
    // 0x100B8640 (its event: 0x1B connected, 0x1C missed): the puncher slot by it; the damage, a
    // jammer's m_JammerDamageFirstattack_Punch or 0x10096730's; behaviour 0x4E (generic 0x20001A)
    const bool connected = machine_.event() == kEventPunchConnected;
    slotSet(false, connected);
    Entity* targetEntity = target(true);
    const f32 damage = actor_.jammer() ? actor_.jammerPunchDamage() : actor_.punchDamage();
    auto punch = std::make_unique<BehaviourPunch>();  // (the table's 0x4E, else a fresh one)

    punch->configure(targetEntity, kGenericPunch, damage, connected);
    start(std::move(punch));
}

void BunnyController::punchUpdate() {
    // 0x100B5740: the punch over: the hub (0x19), the grab's cool-down flag (+0xE58) cleared; a
    // jammer's lethal punch (+0xD2D): its handle killed, on to the grab (0x14)
    if (!handle_.null() && handle_.ended()) {
        handle_.release();
        machine_.dispatch(kEventDecide);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    if (actor_.lethalPunch()) {
        if (!handle_.null()) handleKill(true);  // 0x10097990
        actor_.lethalPunchSet(false);
        handle_.release();
        machine_.dispatch(kEventPrepareGrab);
    }
}

void BunnyController::punchExit() {
    // 0x100B68D0: the puncher slot given back, the first attack done (+0xD2C)
    slotSet(false, false);
    actor_.firstAttackClear();
}

void BunnyController::prepareGrabEnter() {
    // 0x100B8030: the grabber slot taken when the target is a live player; armed (C+0x78); the
    // variant 3 (and the dodge's type 1) when the player is on a ladder (vt+0x138), 2 in a crouch
    // area (vt+0x134), else 0; the types' distance and angle as the punch's; behaviour 0x3B
    // (generic 0x2000001), started resumable
    slotSet(true, true);
    Entity* targetEntity = target(true);
    armed_ = true;
    const BunnyActor::Avoid& avoid = actor_.avoidGrab();
    i32 type = avoid.type;
    i32 variant = 0;
    f32 distance = avoid.distance;
    f32 angle = avoid.angle;

    if (PlayableActor* playable = playableOf(targetEntity)) {
        if (playable->ladder()) {
            variant = kVariantLadder;
            type = kAvoidTypeDistance;
        } else if (playable->inCrouchArea()) {
            variant = kVariantCrouchArea;
        }
    }

    switch (type) {
        case kAvoidTypeAngle:
        case kAvoidTypePushAngle:
            distance = kAvoidDistanceUnlimited;
            break;
        case kAvoidTypePush:
            distance = kAvoidDistanceUnlimited;
            angle = kAvoidAngleUnlimited;
            break;
        case kAvoidTypeDistance:
        case kAvoidTypePushDistance:
            angle = kAvoidAngleUnlimited;
            break;
        default:
            break;
    }

    auto prepare = std::make_unique<BehaviourPrepareAttack>(kBehaviourPrepareGrab);
    prepare->configure(targetEntity, kGenericPrepareGrab, variant, type, avoid.window, avoid.qteStart, distance, angle,
                       avoid.height, avoid.debug);
    start(std::move(prepare));
}

void BunnyController::prepareGrabUpdate() {
    // 0x100B54F0: once the prepare ended: connected and still the grabber, on to the grab (0x15,
    // whose action starts behaviour 0x39); else the grabber slot given back and, the cool-down over
    // (+0xE58), the hub (0x19, the flag cleared), otherwise idle (8)
    if (handle_.null() || !handle_.ended()) return;
    if (handle_.succeeded() && slotHeld(true)) {
        handle_.release();
        machine_.dispatch(kEventGrab);
        return;
    }

    slotSet(true, false);
    handle_.release();
    if (actor_.grabCoolDownOver()) {
        machine_.dispatch(kEventDecide);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    machine_.dispatch(kEventIdle);
}

bool BunnyController::tryEnvironmentGrab(PlayableActor& player, bool crawling) {
    // 0x100B3500–0x100B3C91: the crouch area and both ladder endpoints.
    const auto& limits = actor_.environmentGrabDistances();
    const Gear::Vec3 zombie = actor_.object->posGet();
    const Gear::Vec3 feet = player.object->posGet();
    const Gear::Vec3 delta = feet - zombie;
    const f32 distance = Gear::length(delta);

    if (player.inCrouchArea() && !crawling && distance < limits.crouch) {
        const CrouchArea* area = player.crouchAreaIn();
        if (area && !area->noZombieGrab() &&
            Gear::dot(area->object->sightGet(), area->object->posGet() - zombie) > 0.0f) {
            machine_.dispatch(kEventCrouchGrab);
            return true;
        }
    }

    Ladder* ladder = player.ladder();
    if (!ladder) return false;
    const Gear::Vec3 sight = ladder->object->sightGet();
    Gear::Vec3 bottom = ladder->down().point();
    Gear::Vec3 top = ladder->up().point();

    bottom.z -= ladder->down().pointHeight();
    top.z -= ladder->up().pointHeight();
    const Gear::Vec3 atBottom = zombie - bottom;
    const Gear::Vec3 atTop = zombie - top;
    const f32 unreachable = std::numeric_limits<f32>::max();
    const f32 playerTop = std::abs(atTop.z) < kEnvironmentGrabReach ? Gear::length(feet - top) : unreachable;
    const f32 playerBottom = std::abs(atBottom.z) < kEnvironmentGrabReach ? Gear::length(feet - bottom) : unreachable;

    if (playerTop < limits.topPlayer && Gear::dot(sight, atTop) >= kLadderTopFacingMin &&
        Gear::length(atTop) < limits.topZombie) {
        machine_.dispatch(kEventLadderGrabTop);
        return true;
    }

    if (crawling) return false;
    if (playerBottom < limits.bottomPlayer && Gear::dot(sight, atBottom) <= kLadderBottomFacingMax &&
        Gear::length(atBottom) < limits.bottomZombie) {
        machine_.dispatch(kEventLadderGrabBottom);
        return true;
    }

    if (playerBottom > limits.middleFromBottom && playerTop > limits.middleFromTop && distance < limits.middleZombie &&
        delta.z > kLadderMiddleSlope * distance) {
        machine_.dispatch(kEventLadderGrabMiddle);
        return true;
    }

    return false;
}

void BunnyController::environmentGrabStart(i32 event) {
    Entity* targetEntity = target(false);
    Entity* targetActor = targetEntity ? targetEntity->actorGet() : nullptr;
    auto* player = targetActor ? dynamic_cast<PlayableActor*>(targetActor->playableGet()) : nullptr;

    if (!player || !player->alive()) return;
    if (!handle_.null()) handleKill(false);
    if (event == kEventCrouchGrab) {
        auto crouchGrab = std::make_unique<BehaviourCrouchGrab>();
        crouchGrab->targetSet(player);
        start(std::move(crouchGrab));
        return;
    }

    auto ladderGrab = std::make_unique<BehaviourLadderGrab>();
    ladderGrab->targetSet(player);
    auto kind = BehaviourLadderGrab::kTop;
    if (event == kEventLadderGrabBottom) {
        Puppet* playerPuppet = player->puppet();
        Puppet* zombiePuppet = actor_.puppet();
        if (!playerPuppet || !zombiePuppet) return;
        const f32 side =
            Gear::dot(playerPuppet->object->xAxisGet(), zombiePuppet->position() - playerPuppet->position());
        kind = side < 0.0f ? BehaviourLadderGrab::kBottomLeft : BehaviourLadderGrab::kBottomRight;
    }

    if (event == kEventLadderGrabMiddle) kind = BehaviourLadderGrab::kMiddle;
    ladderGrab->kindSet(kind);
    start(std::move(ladderGrab));
}

void BunnyController::grabStart() {
    // 0x100B0510: the target (+0x5C's first object's actor, none when its actor, vt+0xAC, is dead);
    // behaviour 0x39 (the table's, else a fresh one) configured with it (0x100AE6F0), started
    // resumable into +0x58
    Entity* targetEntity = target(false);
    if (targetEntity)
        if (auto* targetActor = dynamic_cast<Actor*>(targetEntity->actorGet());
            targetActor && targetActor->health() <= 0.0f)
            targetEntity = nullptr;
    auto grab = std::make_unique<BehaviourGrab>();
    grab->configure(targetEntity);
    start(std::move(grab));
}

void BunnyController::grabEnter() {
    // 0x100B7C60: the grabber slot taken when the target is a live player (its behaviour comes from
    // the transition's action)
    slotSet(true, true);
}

void BunnyController::grabUpdate() {
    // 0x100B5380: the grab over: the hub (0x19, the cool-down flag cleared) when +0xE58, else idle (8)
    if (handle_.null() || !handle_.ended()) return;
    handle_.release();
    if (actor_.grabCoolDownOver()) {
        machine_.dispatch(kEventDecide);
        actor_.grabCoolDownOverSet(false);
        return;
    }

    machine_.dispatch(kEventIdle);
}

void BunnyController::grabExit() {
    // 0x100B68C0: the grabber slot given back
    slotSet(true, false);
}

void BunnyController::unmirroredEnter(i32 state) {
    // The wolf trap's states 0x16 and 0x17 (their behaviours aren't mirrored): the wolf trap's own paf
    // (rabbids::AI_WolfTrap) is what brings a zombie to them, and no object of the data is one (OT-0686,
    // tools/check_data_census.py, dead classes). The grab states' actions are all mirrored (OT-1227); state 0x1F
    // has no event (OT-0685, T40)
    static_cast<void>(state);
}

}  // namespace Rabbids
