#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"

#include <cmath>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PadRumble.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Effects/sfx_manager.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"

// BunnyPuppet.cpp: the zombie's body. rabbids::BunnyPuppet (Zombie_Puppet_Fixed_Part_Ref.obj's AI,
// Fixed_Part_Puppet_AI.reflx; reflected hash 0xC69212B6, registration 0x1008E5E0, constructor 0x10085A50, vtable
// 0x10323A38; base rabbids::BaseEnemy_Puppet) is a zombie as the level places it: its constructor, init and start, its
// per-frame update (the ground timer, the movement step, the animation step), the category draw, the signals and the
// four callbacks it registers on its action kit, its DYN and the world. The special types (the super zombie, the
// radar jammer, the stuck zombies, the armored zombie's helmet and the hat's ejection) are in BunnyPuppetSpecials.cpp
// and the generic actions and the anti-penetration in BunnyPuppetActions.cpp.
// Was: bunny_puppet.cpp (wave 4.2).
// Specified in docs/gameplay/zombies.md 2.3 and 7.
//
// This unit is built with -ffp-contract=off (the core of the merge): keep the `#pragma clang fp contract(off)` of
// movementStep where it is, and do not factor its float expressions.

namespace Rabbids {

namespace {

// The component classes of an object this file asks for (OBJ_MDFGet / OBJ_MDFGetByID's type).
constexpr i64 kSkeletonClass = 6;   // SKL
constexpr i64 kMotionClass = 0x44;  // MOTION (the ragdoll's is its component of rank 1)
constexpr i64 kZdeClass = 0x13;     // ZDE (the puppet's of id 4 is kept, +0xA60)

// The signal list of the push reactions' windows (0x138D) that signals() reads.
constexpr i64 kPushed = 5005;

// The head's bone (0x07C159A2, Head): the finishing blow cuts it off.
constexpr u32 kHeadBone = 0x07C159A2;

// The category tree's ids this file names (docs/gameplay/zombies.md 7).
constexpr i32 kCategoryTakenAsZero = 13;  // categorySet() takes it as category 0 (0x100865C0)
constexpr i32 kCategoryRage = 0x1B;       // Rage: like 0, it takes the forced category (0x100865C0)

// The character VFX's normal visual id (m_VisualId_Normal = 100, 0x10086A60).
constexpr i32 kVisualIdNormal = 100;

// The ragdoll's start command (0x10276080(0xE, 0): the random spawn effector, none in the zombie's file).
constexpr i32 kRagdollStartCommand = 0xE;

// The bits of the ragdoll's MOTION entity's contact state that mean "not moving" (vt+0x7C & 0x30, 0x1008D780).
constexpr u32 kContactNotMovingBits = 0x30;

// The soft collision's excluded bit 4: the other zombies (0x1008DA80).
constexpr u32 kExcludeOtherZombies = 4;

// The DYN's ZDM flag bit 2: the feet sphere is on (DYN_ZDMFlagsGet, 0x1008DA80).
constexpr i64 kDynFlagFeetSphere = 2;

// The crawl-ahead test's zone query (0x1008DA80): the filter of the zones (0x10001, queued for the ZDE class), the
// ID of the crawl zones under shutters and in vents (14) and how many zones it asks for.
constexpr i64 kZoneQueryFilter = 0x10001;
constexpr i64 kCrawlZoneId = 0xE;
constexpr i64 kMaxCrawlZones = 4;

// The hung zombie's rope (0x100867A0): the neck's bone (0x8023796D, Neck) and the rope's bottom bone (0xB09596B9).
constexpr i64 kNeckBone = i64(i32(0x8023796Du));
constexpr i64 kRopeEndBone = i64(i32(0xB09596B9u));

}  // namespace

void BunnyPuppet::effectsReset(bool start) {
    // 0x1008D920 -> 0x10086A60, then 0x100D01A0.
    effects_.visualNormalSet(kVisualIdNormal);
    BaseEnemy_Puppet::effectsReset(start);
}

BunnyPuppet::BunnyPuppet(const reflx::View& values) : BaseEnemy_Puppet(values.base("rabbids::BaseEnemy_Puppet")) {
    // 0x10085A50 (its fields m_Type, bZombie and the Wii U scales aren't read yet)
    kind_ = 0;
    m_HatEjection_ImpulsionFactor = values.f32Field("m_HatEjection_ImpulsionFactor").value_or(0.0f);  // +0xA4C
    shouldCrawlFactor_ = values.f32Field("m_ShouldCrawl_Factor").value_or(0.0f);
    m_needToUsedPushedAnim = values.boolField("m_needToUsedPushedAnim").value_or(false);  // +0xA49
}

void BunnyPuppet::signals() {
    // 0x10086420
    Puppet::signals();          // 0x10271420
    MDF* kit = actions_.kit();  // +0xE4
    if (!kit) return;

    pushedId_ = -1;
    if (!m_needToUsedPushedAnim) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 signalCount = ai.ACT_CurNumSignalsGet(kit, kPushed);
    for (i64 i = 0; i < signalCount; i++) pushedId_ = i32(ai.ACT_CurSignalIdIdGet(kit, kPushed, i));
}

BunnyPuppet::~BunnyPuppet() {
    // 0x10085E60: with the AI manager's game manager, its object's marker out (0x102893A0(object, none))
    antiPenetrationRelease();
    if (GameManager* gameManager = GameManager::instance()) gameManager->markerRemove(object, nullptr);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&user_);
}

void BunnyPuppet::effectSignal(i32 id) {
    // 0x100861D0: the pad's rumble (0x100861EF..0x1008624F: an inline descriptor, priority 2, mode 1,
    // no curve, force 1.0 for 0.3 s, to 0x102BE6B0), then the head cut off (0x102663C0) and smashed
    // (0x10267630)
    if (id != 1) return;

    PadRumbleDescriptor smash;
    smash.priority = 2;
    smash.mode = 1;
    smash.force = 1.0f;
    smash.duration = 0.3f;  // 0x3E99999A
    PadRumble::queue(smash);

    effects_.cut(kHeadBone);
    effects_.headSmash();
}

void BunnyPuppet::reset() {
    // vt+0x10 = 0x10276570
    forcedCategory_ = -1;  // (+0xACC, the init's; the reset's category draw reads it)
    puppetReset();
}

void BunnyPuppet::init() {
    // 0x1008E180 -> 0x100D0490
    baseEnemyInit(&genericActionsGet, 0, true);

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeletonClass, 0);  // +0x1FC
    zde4_ = ai.OBJ_MDFGetByID(object, kZdeClass, 4);       // +0xA60

    // vt+0x18C(1) (0x1008D920): vt+0x1A8 (0x10086A60: m_CharacterVFX's m_VisualId_Normal = 100),
    // then 0x100D01A0(1): the Puppet's 0x10274510 (the category 0 (vt+0x120); the signal sounds'
    // lists (+0x1D4) stopped and forgotten, empty at the init; +0x283 cleared) and the effects'
    // start (0x10269930(1): the visuals, the blood mouth)
    effects_.visualNormalSet(kVisualIdNormal);
    categorySet(0);
    ragdollFlagsSet(false, ragdollUsed());
    effects_.clear(true);

    antiPenetrationInit();  // the bones' lists (+0xAD0, +0xAE0), the cast let go
    standRoom_ = true;      // +0xAC8 (a 16-bit 1: +0xAC9 0)
    crawlZone_ = false;
    forcedCategory_ = -1;   // +0xACC
    smellSoundOn_ = false;  // +0xAAC, 0x1008E180
}

void BunnyPuppet::start() {
    // 0x1008DEB0: (0x101FFEF0: nothing) the ragdoll's MOTION component kept (+0xB1C), the target at
    // its position, its axes the object's
    ragdollMotion_ = g_AIFunctionTable->OBJ_MDFGet(object, kMotionClass, 1);

    // BeforeDestroy_CB first (0x1000B280, id 0xDFFFF), then the target and the three callbacks
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);

    SteeringTarget startTarget;
    startTarget.pos = object->posGet();
    startTarget.dir = object->sightGet();
    startTarget.up = object->bankingGet();
    target_ = startTarget;

    g_ai_EngineInterface->callbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackAfterAnim);
    g_ai_EngineInterface->callbackAdd(dyn_, ai::kCallbackAfterApply, modifier, &callbackAfterDyna);
    g_ai_EngineInterface->worldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&user_, LyNUserManagerInterface::kObjectPassEnd);

    // The ragdoll's start command (0x10276080(0xE, 0): the random spawn effector, none in the
    // zombie's file). (The Wii U's head scales, with the game flags' bits 6 and 12: [I] not
    // mirrored, taken as clear)
    ragdollCommand(kRagdollStartCommand, 0.0f);

    // +0xA5C, the sound kit (class 0x16), then the sound helper on the object's kits (0x10039B30)
    sounds_.init(object);
}

bool BunnyPuppet::atRest() const {
    // 0x1008D780: the speed (vt+0xAC) at most 1e−7, unless fully ragdolled with its MOTION
    // component: then its hips (body 0) asleep, or with contact analysis on (entity vt+0x50) its
    // state's not-moving bits (vt+0x7C & 0x30), else not
    const bool still = std::fabs(speed_) <= 1e-07f;
    if (!ragdollFull() || !ragdollMotion_) return still;

    physics::Entity* entity = g_physics_Interface->entityGet(ragdollMotion_);
    if (entity->bodyGet(0)->isAsleep()) return true;  // vt+0x28(0) -> vt+0xD8
    if (entity->contactAnalyzeGet()) return (entity->contactStateGet() & kContactNotMovingBits) != 0;

    return false;
}

void BunnyPuppet::update(f32 dt) {
    // vt+0x48 (0x10086160): the delegate (0x10272E20), then 0x100869C0(+0x270) (the helmet's
    // sound parameter 10)
    delegateRun();
    helmetSet(soundParam10_);

    // vt+0x4C (0x10086180): the ground timer (vt+0x160), the movement step (vt+0x6C), the animation
    // step (vt+0x78)
    groundTimerUpdate(dt);
    movementStep(dt);
    animationStep(dt);
}

void BunnyPuppet::movementStep(f32 dt) {
    // 0x1008DA80
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The soft collision's push (0x10012C60: its zone applies), bit 4 (the other zombies) excluded
    // while the command's root-motion blend (+0xAC, the target's +0x44) is positive
    Gear::Vec3 push{};
    if (softCol_.applied()) {
        if (target_.blend <= 0.0f)
            softCol_.excludedSet(0, kExcludeOtherZombies);
        else
            softCol_.excludedSet(kExcludeOtherZombies, 0);

        const Gear::Vec3 softPush = softCol_.compute(1.0f);  // 0x10012D00
        const f32 maximumSpeed = maxSpeed();                 // vt+0xA4
        push = {softPush.x * maximumSpeed, softPush.y * maximumSpeed, softPush.z * maximumSpeed};
    }

    // The obstacle avoidance while the DYN's feet sphere is on (DYN_ZDMFlagsGet bit 2)
    f32 avoidance = 0.0f;
    if ((ai.DYN_ZDMFlagsGet(dyn_, 0) & kDynFlagFeetSphere) == 0) {
        const Gear::Vec3 pos = object->posGet();
        const f32 dx = target_.pos.x - pos.x;
        const f32 dy = target_.pos.y - pos.y;
        const f32 dz = target_.pos.z - pos.z;
        const f32 distance = std::sqrt(dy * dy + dx * dx + dz * dz);

        avoidance = (1.0f - target_.blend) * avoidance_.compute(distance, target_.f48);  // 0x1026FAE0
    } else {
        avoidance_.reset();  // 0x1026FEA0
    }

    // The compass rose's speed (0x1026CCC0) into the current mode's maximum (0x1027E570)
    const f32 compassSpeed = compassRose_.speed();
    if (0.0f < compassSpeed) steering_.maxSpeedSet(compassSpeed);
    steering_.update(dt, push, avoidance);  // 0x1027F580
    speed_ = steering_.measuredSpeed();     // +0x264 = the steering's +0x1FC (+0x4AC)

    // The ragdoll's state (0x10275F30) and the repulsive zones' switch (0x10276F90), alive or not
    ragdollStateUpdate();
    repulsiveZonesUpdate();

    // The crawl-ahead test while the actor is alive: no leg missing (0x10266E60 on the effects' cut
    // set), and no zone of ID 14 (filter 0x10001: zones) overlapping the soft collision's zone (the
    // crawl zones under shutters and in vents, layer 3 as the soft collision's) contains the position
    // m_ShouldCrawl_Factor ahead (the object's position itself with a leg missing)
    standRoom_ = crawlZone_ = false;
    const auto* actor = dynamic_cast<const Actor*>(actor_);
    if (actor && 0.0f < actor->health()) {
        standRoom_ = !effects_.legCut();
        ai.SCR_AddFilter(kZoneQueryFilter, kZdeClass, 0, 0, 0);

        Gear::Vec3 probe = object->posGet();
        if (standRoom_) {
            const Gear::Vec3 sight = object->sightGet();
            probe = {sight.x * shouldCrawlFactor_ + probe.x, sight.y * shouldCrawlFactor_ + probe.y,
                     sight.z * shouldCrawlFactor_ + probe.z};
        }

        MDF* zones[kMaxCrawlZones];
        const i64 zoneCount = ai.ZDE_OverlapSnPBvBvGetAllMdf(softCol_.zone(), zones, kMaxCrawlZones);
        for (i64 i = 0; i < zoneCount; i++) {
            if (ai.MDF_IDGet(zones[i]) == kCrawlZoneId) {
                crawlZone_ = crawlZone_ || ai.ZDE_OverlapBvPos(zones[i], &probe) != 0;
            }
        }

        standRoom_ = standRoom_ && !crawlZone_;
    }
}

void BunnyPuppet::animationStep(f32 dt) {
    // 0x1008DA20: the action request (vt+0x134), then the compass rose
    actions_.request(dt, object);                       // 0x10273880
    compassRose_.update(hasCommand(), speedCategory_);  // 0x1026CD60
}

u32 BunnyPuppet::customFlags() const {
    // 0x10086540
    const u32 bits = actions_.customFlags();  // 0x10271EC0
    if (const_cast<BunnyPuppet*>(this)->hasCommand()) return compassRose_.customFlags() | bits;

    return bits;
}

Gear::Vec3 BunnyPuppet::mbMove() {
    // 0x10086590
    if (hasCommand()) return compassRose_.mbMove();  // 0x1026CC30

    return actions_.mbMove(object);  // 0x10271FE0
}

void BunnyPuppet::callbackAfterAnim(ai::Model* puppet) {
    // 0x100859C0 -> 0x10086720: the steering's 0x1027FAF0 with TIME's dt (the root motion with the
    // body's custom flags and magic box, vt+0x118 / +0x11C, then the push into the DYN)
    BunnyPuppet& bunny = *static_cast<BunnyPuppet*>(puppet);
    bunny.steering_.afterAnim(g_AIFunctionTable->TIME_GetDT());
}

void BunnyPuppet::callbackAfterDyna(ai::Model* puppet) {
    // 0x100859F0 -> 0x10086760 -> vt+0x74 (0x100D0200)
    static_cast<BunnyPuppet*>(puppet)->afterDyna(g_AIFunctionTable->TIME_GetDT());
}

void BunnyPuppet::callbackAfterPhysics(ai::Model* puppet) {
    // 0x10085A20 -> 0x100867A0: the anti-penetration (0x1008CD50), the look-at (0x100CF1F0, with
    // TIME's dt), the hung zombie's rope (+0xA68 / +0xA6C), the head's and the spine's matrices cached
    // (+0x96C, +0x9AC: the eye, the actor's vt+0x5C), the effects' update (0x1026AC20), then the water
    // ray last (0x102754D0, at 0x100869B1; docs/gameplay/water.md 3)
    BunnyPuppet& bunny = *static_cast<BunnyPuppet*>(puppet);
    const f32 dt = g_AIFunctionTable->TIME_GetDT();

    bunny.antiPenetration(dt);
    bunny.lookAtUpdate(dt);
    if (bunny.rope_ && bunny.ropeSkeleton_) bunny.ropeFollow();
    bunny.headMatricesCache();
    bunny.effects_.update(dt);
    bunny.waterRay();
}

void BunnyPuppet::callbackBeforeDestroy(ai::Model* puppet) {
    // 0x100866D0
    BunnyPuppet& bunny = *static_cast<BunnyPuppet*>(puppet);
    soundListStop(bunny.smellSounds_);                           // 0x10274FF0 on +0xA84
    g_ai_EngineInterface->worldCallbacksRemove(bunny.modifier);  // vt+0x58 on +0x20
    bunny.effects_.clear(false);                                 // 0x10269930(0)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&bunny.user_);  // vt+0x10
}

void BunnyPuppet::ropeSet(OBJ* rope) {
    // 0x1008D940
    rope_ = rope;
    ropeSkeleton_ = rope ? g_AIFunctionTable->OBJ_MDFGet(rope, kSkeletonClass, 0) : nullptr;
}

void BunnyPuppet::ropeFollow() {
    // 0x100867A0: the neck's world translation (SKL_GlobalTranslationGet on the body's skeleton,
    // +0x1FC); the rope's banking the way from the neck to the rope's origin (OBJ_BankingSet with
    // its own sight, OBJ_SightGet); the rope's bone 0xB09596B9 at the neck (SKL_GlobalTranslationSet)
    // and turned as the neck (SKL_GlobalRotationGet / Set)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Vec3 neck{};

    ai.SKL_GlobalTranslationGet(skeleton(), kNeckBone, &neck);
    const Gear::Vec3 ropeOrigin = rope_->posGet();  // vt+0x18
    const Gear::Vec3 bankingUp{ropeOrigin.x - neck.x, ropeOrigin.y - neck.y, ropeOrigin.z - neck.z};
    Gear::Vec3 sight{};

    ai.OBJ_SightGet(rope_, &sight);
    ai.OBJ_BankingSet(rope_, &bankingUp, &sight);
    ai.SKL_GlobalTranslationSet(ropeSkeleton_, kRopeEndBone, &neck);

    Gear::Mat4 neckRotation;
    ai.SKL_GlobalRotationGet(skeleton(), kNeckBone, &neckRotation);
    ai.SKL_GlobalRotationSet(ropeSkeleton_, kRopeEndBone, &neckRotation);
}

void BunnyPuppet::categorySet(i32 requested) {
    // 0x100865C0
    if (requested == kCategoryTakenAsZero) requested = 0;
    const auto hasChildren = [&](i32 candidate) {  // 0x10272110
        return candidate >= 0 && size_t(candidate) < categoryHasChildren_.size() &&
               categoryHasChildren_[size_t(candidate)] != 0;
    };

    if (hasChildren(requested)) {
        // the current one kept when it's the requested one's random leaf (0x102720B0, 0x10272110, 0x10272130)
        const bool currentRandom =
            size_t(category_) < categoryRandom_.size() && categoryRandom_[size_t(category_)] != 0;
        if (category(requested) && !hasChildren(category_) && currentRandom) return;

        if ((requested == 0 || requested == kCategoryRage) && forcedCategory_ != -1) {
            category_ = forcedCategory_;
            return;
        }

        // the requested one's random children (0x10271E30), one drawn with the generator
        std::vector<i32> children;
        for (size_t i = 0; i < categoryParents_.size(); i++) {
            if (categoryParents_[i] == requested && categoryRandom_[i] != 0) children.push_back(i32(i));
        }

        if (!children.empty()) {
            requested = children[size_t(i32(g_zd_Random.step()) % i32(children.size()))];
        }
    }

    category_ = requested;  // 0x10272100
}

}  // namespace Rabbids
