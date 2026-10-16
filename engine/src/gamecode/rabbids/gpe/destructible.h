#pragma once

#include "rabbids/entity/entity.h"
#include "rabbids/paf.h"
#include "rabbids/scripts/trigger.h"

namespace rabbids {
// 0x101401D0 / 0x10143740: the Entity-based destructibles. The similarly named
// class 0xE6D23CD1 used by the scanner/melee helper is a separate registration.
class GPE_Destructible : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Destructible";
    explicit GPE_Destructible(const reflx::View& v) : GPE_Destructible(v, kClassName) {}
    void zd_Start() override;
    bool zd_HittableBy(i32 weapon) const override { return weapon != 9; } // 0x1013FD50
protected:
    GPE_Destructible(const reflx::View& v, const char* name);
    i32 rank() const override { return 30; }
    void zd_Update1(f32 dt) override { entityUpdate(dt); } // 0x1025B790
    void damageEffect(Entity* attacker); // 0x1013FDC0
    u32 damageEffect_ = 0; // +0x1A8
};

class GPE_Destructible_Gen final : public GPE_Destructible {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Destructible_Gen";
    explicit GPE_Destructible_Gen(const reflx::View& v);
    ~GPE_Destructible_Gen() override;
    void zd_Reset() override;
    void zd_Init() override;
    static void methodsRegister();
    i32 scriptDestroy(const reflx::View& v); // 0x10142930
    void stopText() { showKick_ = false; } // 0x101433B0
    bool destroyed() const { return destroyed_; }
    bool takePaf() { const bool p = paffed_; paffed_ = false; return p; }
    bool threshold(f32 percent, bool invert) const;
protected:
    void zd_Update1(f32 dt) override; // 0x10141B30 (does not call Entity's update)
private:
    static void onPaf(ai::Model*, const zd_Paf&);
    bool accepts(const zd_Paf&) const;
    void animation(const std::vector<i32>& choices, i32 fallback);
    void hitFeedback();
    void destroyNow(); // 0x10142580
    void cleanup(); // 0x10142400
    void sound(zd_SoundInstanceList&, i32);
    void attachEffect(u32 key, core::Vec3 pos, const core::Vec3* sight);
    void transmitPaf();

    f32 totalHP_ = 0, hp_ = 0, delay_ = 0, threshold_ = 0, damagePerSecond_ = 0;
    bool autoDamage_ = false;
    i32 reactType_ = -1, logicalTest_ = 0;
    std::vector<i32> excluded_, onPafAnimations_, destructionAnimations_, afterAnimations_;
    std::vector<ai::Trigger> firstTriggers_, pafTriggers_, destructionTriggers_;
    ai::Trigger force1_, force2_;
    i32 idleSound_ = -1, pafSound_ = -1, destructionSound_ = -1, afterSound_ = -1;
    u32 idleEffect_ = 0, impactEffect_ = 0;
    zd_MDF* pafTarget_ = nullptr;
    zd_MDF* action_ = nullptr;
    zd_MDF* soundKit_ = nullptr;
    zd_SoundKitPlayer effectsSounds_;
    zd_SoundInstanceList hitSounds_, idleSounds_, destructionSounds_;
    std::vector<zd_OBJRef*> effects_;
    zd_EntityHandle attacker_;
    zd_Paf lastPaf_;
    bool paffed_ = false, depleted_ = false, destroyed_ = false, destructionFeedback_ = false;
    bool firstHit_ = false, idlePending_ = false, removeAfterAction_ = false, showKick_ = true;
    f32 damageTimer_ = 0, hitTimer_ = -1;
    i32 state_ = 0; // +0x6D8: 0 idle, 1 hit/force test, 2 destruction delay, 3 cleanup
};
} // namespace rabbids
