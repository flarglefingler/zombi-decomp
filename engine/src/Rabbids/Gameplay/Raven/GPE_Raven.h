#pragma once

#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/MiniMap/sonar_actor.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Weapons/DamageInfo.h"

namespace rabbids {

// 0x10182C70, class 0xE6D23CD1: ravens, rats and pigeons share the animal pickup and death path.
class GPE_Raven final : public ScannerPickable {
public:
    static constexpr const char* kClassName = "rabbids::GPE_Raven";
    explicit GPE_Raven(const reflx::View& values);
    ~GPE_Raven() override;
    void reset() override;
    void init() override;
    void start() override;
    void update(f32 dt) override;
    static void methodsRegister();
    bool dead() const { return dead_; }  // +0x3A5, read by the mounted weapon's target test.
    Gear::Vec3 scanPoint() const { return scanPoint_; }  // 0x10181990, +0x3D0.

private:
    static void paf(ai::Model* model, const DamageInfo& hit);
    static void applyOff(ai::Model* model);
    static void beforeDestroy(ai::Model* model);
    static void afterPhysics(ai::Model* model);
    void die(Gear::Vec3 direction);
    void deathUpdate(f32 dt);
    void fallUpdate(f32 dt);
    bool pickup();

    i32 animalType_ = 0;
    u32 ravenImpact_ = 0, ratImpact_ = 0;
    InteractiveCallback pickup_;
    f32 terminalSpeed_ = 14, speed_ = 2, fallTime_ = 0;
    bool bounced_ = false;
    Gear::Vec3 velocity_{};
    OBJRef* corpse_ = nullptr;
    MDF* skeleton_ = nullptr;
    MDF* action_ = nullptr;
    MDF* pafTarget_ = nullptr;
    bool dying_ = false, dead_ = false;
    i32 deathAction_ = 0;
    SonarActor sonar_;
    Gear::Vec3 scanPoint_{};
    Gear::Vec3 groundPosition_{}, groundNormal_{};
    bool grounded_ = false, pickedUp_ = false;
};

}  // namespace rabbids
