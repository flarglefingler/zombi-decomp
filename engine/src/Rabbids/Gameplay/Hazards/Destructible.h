#pragma once

#include <functional>

#include "Abi/Inspection.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Audio/SoundPlayers.h"

// The Entity-based destructibles (docs/gameplay/throwables.md 10). The class 0xE6D23CD1 the
// melee's and the scanner's helper 0x1004EA90 asks for is rabbids::GPE_Raven (0x10182C70), not
// one of these.
namespace Rabbids {

// rabbids::GPE_Destructible (hash 0x8F016E05, 0x1C8 bytes, registration 0x101401D0, constructor
// 0x1013FC40, vtable 0x1032F580; base rabbids::Entity): its destruction's damage effect
// (m_DamageEffectAtDestruction, +0x1A8). Its owner (+0x1B0, a rabbids::GPE_Destructible_Group
// that lists it: 0x10144C70 -> 0x10140120) is told of its destruction (0x1013FD60); no shipped
// object is a GPE_Destructible_Group. A shoot-down ladder installs the callback +0x1C0.
class GPE_Destructible : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Destructible";
    explicit GPE_Destructible(const reflx::View& values) : GPE_Destructible(values, kClassName) {}
    void reset() override;

    // +0x1B8/+0x1C0: the owner delegate invoked by 0x1013FD60.
    void destructionCallbackSet(std::function<void()> callback) { destructionCallback_ = std::move(callback); }

    // vt+0x18 (0x10140140): the Entity's start (0x1025CA20), then the object's custom bit 4
    void start() override;

    // vt+0xD0 (0x1013FD50): every weapon but the boots (9)
    bool hittableBy(i32 weapon) const override { return weapon != kWeaponTypeBoots; }

protected:
    static constexpr i32 kWeaponTypeBoots = 9;  // the boots: the only weapon type that cannot hit it (0x1013FD50)
    static constexpr i32 kApplyRank = 30;       // the apply and render rank its reset sets (vt+0xC4)

    GPE_Destructible(const reflx::View& values, const char* name);
    i32 rank() const override { return kApplyRank; }
    void update1(f32 dt) override { entityUpdate(dt); }  // 0x1025B790

    // 0x1013FDC0: m_DamageEffectAtDestruction copied at the object, its Z turned to the ground
    // under the first body's box centre, applied with `attacker` and started
    void damageEffect(Entity* attacker);

    std::function<void()> destructionCallback_;
    u32 m_DamageEffectAtDestruction = 0;  // +0x1A8 m_DamageEffectAtDestruction
};

// rabbids::GPE_Destructible_Gen (hash 0x5027393E, 2000 bytes, registration 0x10143740,
// constructor 0x101411A0, vtable 0x1032F6E0): a destructible prop with health, the shipped
// explosive barrels and gas tanks (PFB_GPE_BarrelExplosive, PFB_GPE_GazTank, _GazTankLittle)
// and two ladders. Hit (CB_Paf on its rank-0 modifier) it loses health, leaks, alerts its
// MiniMap_Danger; out of health it waits m_DelayBeforeDestruction, starts its damage effect (an
// Effect_Explosion, which in turn hits the props and actors around it) and runs its destruction
// triggers, whose TrigExec_ObjectDestroy removes it once its action is over.
class GPE_Destructible_Gen final : public GPE_Destructible {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Destructible_Gen";
    explicit GPE_Destructible_Gen(const reflx::View& values);
    ~GPE_Destructible_Gen() override;

    // vt+0x10 (0x101434C0)
    void reset() override;

    // vt+0x14 (0x10143460): the Entity's init (0x1025CAA0), then CB_Paf on its rank-0 modifier
    void init() override;

    // 0x10143740's methods (TrigExec_ObjectDestroy, TrigTest_Paf, TrigTest_Destroy,
    // TrigTest_NotDestroy, TrigTest_PafThreshold, TrigExec_StopText)
    static void methodsRegister();

    // TrigExec_ObjectDestroy (0x10142930)
    i32 scriptDestroy(const reflx::View& parameters);

    // TrigExec_StopText (0x101433B0): the kick prompt's switch (+0x6D5) off
    void stopText() { kickPrompt_ = false; }

    // TrigTest_Destroy / TrigTest_NotDestroy (0x101433C0 / 0x101433D0)
    bool destroyed() const { return destroyed_; }

    // TrigTest_Paf (0x101433E0): hit since the last test (+0x6B4), cleared
    bool takePaf() {
        const bool wasPaffed = paffed_;
        paffed_ = false;
        return wasPaffed;
    }

    // TrigTest_PafThreshold (0x10143400): the health below m_Threshold percent of the total (at or
    // above it with m_InvertResult)
    bool threshold(f32 percent, bool invert) const;

    // Tools only (ZOMBI --headless --destructibles)
    void stateGet(DestructibleState* out) const;

protected:
    // vt+0x48 (0x10141B30): the Gen's update, which doesn't call the Entity's
    void update1(f32 dt) override;

private:
    // state_ (+0x6D8)
    static constexpr i32 kStateIdle = 0;         // standing
    static constexpr i32 kStateHit = 1;          // hit: the force tests run, the hit timer counts down
    static constexpr i32 kStateDestruction = 2;  // out of health: the delay, then the destruction
    static constexpr i32 kStateRemoval = 3;      // the object is removed once its action is over

    // CB_Paf (0x10141DD0)
    static void onPaf(ai::Model* listener, const DamageInfo& paf);
    bool accepts(const DamageInfo& paf) const;

    // 0x10142630: the action by the state (on a hit, its destruction, a hit after it)
    void hitAnimation();

    // 0x10142830: the hit's sound into +0x794 (Sound_OnPaf, item 1 by default; after the
    // destruction Sound_OnPafAfterDestruction, 3)
    void hitSound();
    i32 animationPick(const std::vector<i32>& choices, i32 fallback) const;
    void play(SoundInstanceList& list, i32 item);  // 0x10039F00 with the object

    // 0x10144300 (state 1) and 0x10144260 (state 2)
    void forceTests(f32 dt);
    void destructionDelay(f32 dt);
    void destroyNow();  // 0x10142580
    void cleanup();     // 0x10142400
    void transmitPaf(); // 0x10142930's i_transmit_paf part

    // The reflected fields (0x10143740)
    f32 m_TotalHitPoints = 0;                       // +0x1C8 m_TotalHitPoints
    f32 m_CurrentHitPoints = 0;                     // +0x1CC m_CurrentHitPoints
    f32 m_DelayBeforeDestruction = 0;               // +0x1D0 m_DelayBeforeDestruction (counted down in place)
    f32 m_DamageThreshold = 0;                      // +0x1D4 m_DamageThreshold
    bool m_LooseHealthAutomatically = false;        // +0x1D8 m_LooseHealthAutomatically
    f32 m_DamagePerSecond = 0;                      // +0x1DC m_DamagePerSecond
    std::vector<ai::Trigger> firstTriggers_;        // +0x1E0 trigger_OnFirstPaf
    i32 m_ReactPafType = -1;                        // +0x1F0 m_ReactPafType
    std::vector<i32> m_ExcludedReactPafType;        // +0x1F4 m_ExcludedReactPafType
    i32 idleSound_ = -1;                            // +0x204 Sound_Idle
    u32 idleEffect_ = 0;                            // +0x208 m_VFX_Idle
    u32 impactEffect_ = 0;                          // +0x210 m_VFX_IdleAtImpact
    ai::Trigger force1_;                            // +0x218 trig_forceDestruction1
    i32 logicalTest_ = 0;                           // +0x298 i_logicalTest (0 or, else and)
    ai::Trigger force2_;                            // +0x2A0 trig_forceDestruction2
    std::vector<ai::Trigger> destructionTriggers_;  // +0x320 trig_onDestruction (six)
    std::vector<i32> onPafAnimations_;              // +0x620 animation_OnPaf
    std::vector<ai::Trigger> pafTriggers_;          // +0x630 trigger_OnPaf
    i32 pafSound_ = -1;                             // +0x640 Sound_OnPaf
    std::vector<i32> destructionAnimations_;        // +0x644 animation_OnDestruction
    i32 destructionSound_ = -1;                     // +0x654 Sound_OnDestruction
    std::vector<i32> afterAnimations_;              // +0x658 animation_OnPafAfterDestruction
    i32 afterSound_ = -1;                           // +0x668 Sound_OnPafAfterDestruction

    // State
    std::vector<OBJRef*> impactFx_;  // +0x670: m_VFX_IdleAtImpact's copies
    MDF* zone_ = nullptr;            // +0x67C: its zone (class 0x13), the kick prompt's
    MDF* action_ = nullptr;          // +0x680: its action kit (class 0xF)
    MDF* soundKit_ = nullptr;        // +0x684: its sound kit (class 0x16)

    // +0x688: the last hit's sender when it's a player (type 0x15). [I] Held through the Entity's
    // handle where the DLL keeps the pointer (T204)
    EntityHandle attacker_;
    DamageInfo lastPaf_;  // +0x694..+0x6B0: its type, position, direction (normalised), damage
    MDF* pafTarget_ = nullptr;  // CB_Paf's modifier
    bool paffed_ = false;  // +0x6B4
    bool depleted_ = false;  // +0x6B5
    bool destroyed_ = false;  // +0x6B6
    bool destructionFeedback_ = false;  // +0x6B7
    f32 hitTimer_ = -1;  // +0x6C0
    bool removeAfterAction_ = false;  // +0x6C4: TrigExec_ObjectDestroy's o_mode 0
    f32 leakTimer_ = 0;  // +0x6C8
    bool firstHit_ = false;  // +0x6CC
    bool idlePending_ = true;  // +0x6CD: Sound_Idle played once, at the first update
    OBJRef* idleFx_ = nullptr;  // +0x6D0: m_VFX_Idle's copy
    bool kickShown_ = false;  // +0x6D4
    bool kickPrompt_ = true;  // +0x6D5
    i32 state_ = kStateIdle;  // +0x6D8: 0 idle, 1 hit (the force tests), 2 destruction, 3 removal
    SoundKitPlayer sounds_;  // (0x10039B30 with the object, at the reset)
    SoundInstanceList hitSounds_{{0}, 0};  // +0x794
    SoundInstanceList idleSounds_{{0}, 0};  // +0x7A8
    SoundInstanceList destructionSounds_{{0}, 0};  // +0x7BC (untracked from the reset)
};

}  // namespace Rabbids
