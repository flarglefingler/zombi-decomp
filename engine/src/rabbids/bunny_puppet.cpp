#include "rabbids/bunny_puppet.h"

#include <cmath>

#include "rabbids/interfaces.h"
#include "rabbids/random.h"

namespace rabbids {

namespace {
constexpr i64 kSkeleton = 6, kZde = 0x13;
}  // namespace

BunnyPuppet::BunnyPuppet(const reflx::View& values)
    : BaseEnemy_Puppet(values.base("rabbids::BaseEnemy_Puppet")) {
    // 0x10085A50 (its fields m_Type, bZombie, m_needToUsedPushedAnim, m_HatEjection_ImpulsionFactor,
    // m_ShouldCrawl_Factor and the Wii U scales aren't read yet)
    kind_ = 0;
}

BunnyPuppet::~BunnyPuppet() {
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserRemove(&user_);
}

void BunnyPuppet::zd_Reset() {
    // vt+0x10 = 0x10276570
    forcedCategory_ = -1;  // (+0xACC, the init's; the reset's category draw reads it)
    puppetReset();
}

void BunnyPuppet::zd_Init() {
    // 0x1008E180 -> 0x100D0490
    baseEnemyInit(&genericActionsGet, 0, true);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);    // +0x1FC
    zde4_ = ai.OBJ_MDFGetByID(object, kZde, 4);          // +0xA60
    forcedCategory_ = -1;                                // +0xACC
}

void BunnyPuppet::zd_Start() {
    // 0x1008DEB0: the target at its position, its axes the object's
    SteeringTarget t;
    t.pos = object->zd_PosGet();
    t.dir = object->zd_SightGet();
    t.up = object->zd_BankingGet();
    target_ = t;
    g_ai_EngineInterface->zd_CallbackAdd(actions_.kit(), ai::kCallbackAfterApply, modifier, &callbackAfterAnim);
    g_ai_EngineInterface->zd_CallbackAdd(dyn_, ai::kCallbackAfterApply, modifier, &callbackAfterDyna);
    g_ai_EngineInterface->zd_WorldCallbackAdd(modifier, 0, 1, &callbackAfterPhysics);
    if (g_LyNUserManagerInterface) g_LyNUserManagerInterface->zd_UserAdd(&user_, LyNUserManagerInterface::kObjectPassEnd);
    // +0xA5C, the sound kit (class 0x16), then the sound helper on the object's kits (0x10039B30)
    sounds_.init(object);
}

void BunnyPuppet::zd_Update(f32 dt) {
    // vt+0x48 (0x10086160): the delegate (0x10272E20), then 0x100869C0(+0x270) (the sound
    // parameter 10's switch: [I] not mirrored)
    delegateRun();
    // vt+0x4C (0x10086180): the ground timer (vt+0x160), the movement step (vt+0x6C), the animation
    // step (vt+0x78)
    groundTimerUpdate(dt);
    movementStep(dt);
    animationStep(dt);
}

void BunnyPuppet::movementStep(f32 dt) {
    // 0x1008DA80: the soft collision's push (0x10012C60: its ZDE applied; [I] not mirrored, none
    // here), the obstacle avoidance's factor (0 with sphere 0 off, which the init set: its reset
    // 0x1026FEA0), the compass rose's speed into the steering's maximum (0x1026CCC0: 0 without a
    // command, the maximum isn't set), then the steering (0x1027F580)
    steering_.tickVariations(dt);
    steering_.measure(dyn_);
    if (hasCommand())
        steering_.goTo(target_, position(), dt);  // [I] the wobble and the Bezier branch aren't mirrored
    else
        steering_.noCommand(dt);
    if (!category(3)) steering_.clampToMaxSpeed();
    speed_ = steering_.measuredSpeed();  // +0x264 = the steering's +0x1FC (+0x4AC)
    // [I] The MOTION bodies' states (0x10275F30, 0x10276F90: the ragdoll's) and the water's test
    // (with the actor's +0x1B4 > 0, the ZDE's overlap) aren't mirrored
}

void BunnyPuppet::animationStep(f32 dt) {
    // 0x1008DA20
    actions_.request(dt, object);  // vt+0x134 (0x10273880)
}

void BunnyPuppet::callbackAfterAnim(ai::Model* puppet) {
    // 0x100859C0 -> 0x10086720: the steering's 0x1027FAF0 with TIME's dt
    BunnyPuppet& p = *static_cast<BunnyPuppet*>(puppet);
    const f32 dt = g_AIFunctionTable->TIME_GetDT();
    // vt+0x118 (0x10086540): the item's custom flags, | 0x16000 while it has a command (not on a
    // ladder); the magic box's move from the node (vt+0x11C, 0x10086590: the compass rose's
    // ACT_NodeMBMoveGet with a command; [I] the Puppet's without one, the only case here)
    const bool command = p.hasCommand();
    u32 bits = p.actions_.customFlags();
    if (command && !p.category(3)) bits |= 0x16000;
    const f32 blend = command ? p.target_.blend : 0.0f;
    p.steering_.rootMotion(dt, bits, blend, [&] { return p.actions_.mbMove(p.object); });
    p.steering_.applyToDyn(p.dyn_, dt, p.object, p.groundTimer_, bits);
}

void BunnyPuppet::callbackAfterDyna(ai::Model* puppet) {
    // 0x100859F0 -> 0x10086760 -> vt+0x74 (0x100D0200)
    static_cast<BunnyPuppet*>(puppet)->afterDyna(g_AIFunctionTable->TIME_GetDT());
}

void BunnyPuppet::callbackAfterPhysics(ai::Model*) {
    // 0x10085A20 -> 0x100867A0: [I] not mirrored (the anti-penetration, the look-at, the head's
    // cache, the effects, the water ray)
}

void BunnyPuppet::categorySet(i32 c) {
    // 0x100865C0
    if (c == 13) c = 0;
    const auto hasChildren = [&](i32 x) {  // 0x10272110
        return x >= 0 && size_t(x) < categoryHasChildren_.size() && categoryHasChildren_[size_t(x)] != 0;
    };
    if (hasChildren(c)) {
        // the current one kept when it's c's random leaf (0x102720B0, 0x10272110, 0x10272130)
        const bool currentRandom = size_t(category_) < categoryRandom_.size() && categoryRandom_[size_t(category_)] != 0;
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

}  // namespace rabbids
