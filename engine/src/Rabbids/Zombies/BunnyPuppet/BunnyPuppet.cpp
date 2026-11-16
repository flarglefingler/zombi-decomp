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

// BunnyPuppet (source): see the part below (the special types are in BunnyPuppetSpecials.cpp).
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_puppet.cpp                   (no class of its own)

namespace Rabbids {

void BunnyPuppet::effectsReset(bool start) {
    // 0x1008D920 -> 0x10086A60, then 0x100D01A0.
    effects_.visualNormalSet(100);
    BaseEnemy_Puppet::effectsReset(start);
}

namespace {
constexpr i64 kSkeleton = 6, kZde = 0x13;
constexpr i64 kPushed = 5005;  // 0x138D
}  // namespace

BunnyPuppet::BunnyPuppet(const reflx::View& values) : BaseEnemy_Puppet(values.base("rabbids::BaseEnemy_Puppet")) {
    // 0x10085A50 (its fields m_Type, bZombie and the Wii U scales aren't read yet)
    kind_ = 0;
    m_HatEjection_ImpulsionFactor = values.f32Field("m_HatEjection_ImpulsionFactor").value_or(0.0f);  // +0xA4C
    shouldCrawlFactor_ = values.f32Field("m_ShouldCrawl_Factor").value_or(0.0f);
    m_needToUsedPushedAnim = values.boolField("m_needToUsedPushedAnim").value_or(false);  // +0xA49
}

void BunnyPuppet::signals() {
    // 0x10086420
    Puppet::signals();  // 0x10271420
    MDF* kit = actions_.kit();  // +0xE4
    if (!kit) return;
    pushedId_ = -1;
    if (!m_needToUsedPushedAnim) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, kPushed);
    for (i64 i = 0; i < n; i++) pushedId_ = i32(ai.ACT_CurSignalIdIdGet(kit, kPushed, i));
}

BunnyPuppet::~BunnyPuppet() {
    // 0x10085E60: with the AI manager's game manager, its object's marker out (0x102893A0(object, none))
    antiPenetrationRelease();
    if (GameManager* gm = GameManager::instance()) gm->markerRemove(object, nullptr);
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
    effects_.cut(0x07C159A2);  // Head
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
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);    // +0x1FC
    zde4_ = ai.OBJ_MDFGetByID(object, kZde, 4);          // +0xA60

    // vt+0x18C(1) (0x1008D920): vt+0x1A8 (0x10086A60: m_CharacterVFX's m_VisualId_Normal = 100),
    // then 0x100D01A0(1): the Puppet's 0x10274510 (the category 0 (vt+0x120); the signal sounds'
    // lists (+0x1D4) stopped and forgotten, empty at the init; +0x283 cleared) and the effects'
    // start (0x10269930(1): the visuals, the blood mouth)
    effects_.visualNormalSet(100);
    categorySet(0);
    ragdollFlagsSet(false, ragdollUsed());
    effects_.clear(true);
    antiPenetrationInit();  // the bones' lists (+0xAD0, +0xAE0), the cast let go
    standRoom_ = true;                                   // +0xAC8 (a 16-bit 1: +0xAC9 0)
    crawlZone_ = false;
    forcedCategory_ = -1;                                // +0xACC
    smellSoundOn_ = false;                               // +0xAAC, 0x1008E180
}

void BunnyPuppet::start() {
    // 0x1008DEB0: (0x101FFEF0: nothing) the ragdoll's MOTION component kept (+0xB1C), the target at
    // its position, its axes the object's
    ragdollMotion_ = g_AIFunctionTable->OBJ_MDFGet(object, 0x44, 1);

    // BeforeDestroy_CB first (0x1000B280, id 0xDFFFF), then the target and the three callbacks
    g_ai_EngineInterface->callbackAdd(modifier, ai::kCallbackBeforeDestroy, modifier, &callbackBeforeDestroy);
    SteeringTarget t;
    t.pos = object->posGet();
    t.dir = object->sightGet();
    t.up = object->bankingGet();
    target_ = t;
    g_ai_EngineInterface->callbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackAfterAnim);
    g_ai_EngineInterface->callbackAdd(dyn_, ai::kCallbackAfterApply, modifier, &callbackAfterDyna);
    g_ai_EngineInterface->worldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userAdd(&user_, LyNUserManagerInterface::kObjectPassEnd);

    // The ragdoll's start command (0x10276080(0xE, 0): the random spawn effector, none in the
    // zombie's file). (The Wii U's head scales, with the game flags' bits 6 and 12: [I] not
    // mirrored, taken as clear)
    ragdollCommand(0xE, 0.0f);

    // +0xA5C, the sound kit (class 0x16), then the sound helper on the object's kits (0x10039B30)
    sounds_.init(object);
}

bool BunnyPuppet::atRest() const {
    // 0x1008D780: the speed (vt+0xAC) at most 1e−7, unless fully ragdolled with its MOTION
    // component: then its hips (body 0) asleep, or with contact analysis on (entity vt+0x50) its
    // state's not-moving bits (vt+0x7C & 0x30), else not
    const bool still = std::fabs(speed_) <= 1e-07f;
    if (!ragdollFull() || !ragdollMotion_) return still;
    physics::Entity* e = g_physics_Interface->entityGet(ragdollMotion_);
    if (e->bodyGet(0)->isAsleep()) return true;           // vt+0x28(0) -> vt+0xD8
    if (e->contactAnalyzeGet()) return (e->contactStateGet() & 0x30) != 0;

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
            softCol_.excludedSet(0, 4);
        else
            softCol_.excludedSet(4, 0);
        const Gear::Vec3 p = softCol_.compute(1.0f);  // 0x10012D00
        const f32 m = maxSpeed();                      // vt+0xA4
        push = {p.x * m, p.y * m, p.z * m};
    }

    // The obstacle avoidance while the DYN's feet sphere is on (DYN_ZDMFlagsGet bit 2)
    f32 avoid = 0.0f;
    if ((ai.DYN_ZDMFlagsGet(dyn_, 0) & 2) == 0) {
        const Gear::Vec3 pos = object->posGet();
        const f32 dx = target_.pos.x - pos.x, dy = target_.pos.y - pos.y, dz = target_.pos.z - pos.z;
        const f32 distance = std::sqrt(dy * dy + dx * dx + dz * dz);

        avoid = (1.0f - target_.blend) * avoidance_.compute(distance, target_.f48);  // 0x1026FAE0
    } else {
        avoidance_.reset();  // 0x1026FEA0
    }

    // The compass rose's speed (0x1026CCC0) into the current mode's maximum (0x1027E570)
    const f32 s = compassRose_.speed();
    if (0.0f < s) steering_.maxSpeedSet(s);
    steering_.update(dt, push, avoid);   // 0x1027F580
    speed_ = steering_.measuredSpeed();  // +0x264 = the steering's +0x1FC (+0x4AC)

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
        ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
        Gear::Vec3 p = object->posGet();
        if (standRoom_) {
            const Gear::Vec3 sight = object->sightGet();
            p = {sight.x * shouldCrawlFactor_ + p.x, sight.y * shouldCrawlFactor_ + p.y,
                 sight.z * shouldCrawlFactor_ + p.z};
        }

        MDF* zones[4];
        const i64 n = ai.ZDE_OverlapSnPBvBvGetAllMdf(softCol_.zone(), zones, 4);
        for (i64 i = 0; i < n; i++)
            if (ai.MDF_IDGet(zones[i]) == 0xE) crawlZone_ = crawlZone_ || ai.ZDE_OverlapBvPos(zones[i], &p) != 0;
        standRoom_ = standRoom_ && !crawlZone_;
    }
}

void BunnyPuppet::animationStep(f32 dt) {
    // 0x1008DA20: the action request (vt+0x134), then the compass rose
    actions_.request(dt, object);  // 0x10273880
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
    return actions_.mbMove(object);                  // 0x10271FE0
}

void BunnyPuppet::callbackAfterAnim(ai::Model* puppet) {
    // 0x100859C0 -> 0x10086720: the steering's 0x1027FAF0 with TIME's dt (the root motion with the
    // body's custom flags and magic box, vt+0x118 / +0x11C, then the push into the DYN)
    BunnyPuppet& p = *static_cast<BunnyPuppet*>(puppet);
    p.steering_.afterAnim(g_AIFunctionTable->TIME_GetDT());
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
    BunnyPuppet& p = *static_cast<BunnyPuppet*>(puppet);
    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    p.antiPenetration(dt);
    p.lookAtUpdate(dt);
    if (p.rope_ && p.ropeSkeleton_) p.ropeFollow();
    p.headMatricesCache();
    p.effects_.update(dt);
    p.waterRay();
}

void BunnyPuppet::callbackBeforeDestroy(ai::Model* puppet) {
    // 0x100866D0
    BunnyPuppet& p = *static_cast<BunnyPuppet*>(puppet);
    soundListStop(p.smellSounds_);                            // 0x10274FF0 on +0xA84
    g_ai_EngineInterface->worldCallbacksRemove(p.modifier);  // vt+0x58 on +0x20
    p.effects_.clear(false);                                  // 0x10269930(0)
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->userRemove(&p.user_);  // vt+0x10
}

void BunnyPuppet::ropeSet(OBJ* rope) {
    // 0x1008D940
    rope_ = rope;
    ropeSkeleton_ = rope ? g_AIFunctionTable->OBJ_MDFGet(rope, 6, 0) : nullptr;
}

void BunnyPuppet::ropeFollow() {
    // 0x100867A0: the neck's world translation (SKL_GlobalTranslationGet on the body's skeleton,
    // +0x1FC); the rope's banking the way from the neck to the rope's origin (OBJ_BankingSet with
    // its own sight, OBJ_SightGet); the rope's bone 0xB09596B9 at the neck (SKL_GlobalTranslationSet)
    // and turned as the neck (SKL_GlobalRotationGet / Set)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    constexpr i64 kNeck = i64(i32(0x8023796Du)), kRopeEnd = i64(i32(0xB09596B9u));
    Gear::Vec3 neck{};

    ai.SKL_GlobalTranslationGet(skeleton(), kNeck, &neck);
    const Gear::Vec3 r = rope_->posGet();  // vt+0x18
    const Gear::Vec3 up{r.x - neck.x, r.y - neck.y, r.z - neck.z};
    Gear::Vec3 sight{};

    ai.OBJ_SightGet(rope_, &sight);
    ai.OBJ_BankingSet(rope_, &up, &sight);
    ai.SKL_GlobalTranslationSet(ropeSkeleton_, kRopeEnd, &neck);
    Gear::Mat4 rot;
    ai.SKL_GlobalRotationGet(skeleton(), kNeck, &rot);
    ai.SKL_GlobalRotationSet(ropeSkeleton_, kRopeEnd, &rot);
}

void BunnyPuppet::categorySet(i32 c) {
    // 0x100865C0
    if (c == 13) c = 0;
    const auto hasChildren = [&](i32 x) {  // 0x10272110
        return x >= 0 && size_t(x) < categoryHasChildren_.size() && categoryHasChildren_[size_t(x)] != 0;
    };

    if (hasChildren(c)) {
        // the current one kept when it's c's random leaf (0x102720B0, 0x10272110, 0x10272130)
        const bool currentRandom =
            size_t(category_) < categoryRandom_.size() && categoryRandom_[size_t(category_)] != 0;
        if (category(c) && !hasChildren(category_) && currentRandom) return;
        if ((c == 0 || c == 0x1B) && forcedCategory_ != -1) {
            category_ = forcedCategory_;
            return;
        }

        // c's random children (0x10271E30), one drawn with the generator
        std::vector<i32> children;
        for (size_t i = 0; i < categoryParents_.size(); i++)
            if (categoryParents_[i] == c && categoryRandom_[i] != 0) children.push_back(i32(i));
        if (!children.empty()) c = children[size_t(i32(g_zd_Random.step()) % i32(children.size()))];
    }

    category_ = c;  // 0x10272100
}

}  // namespace Rabbids
