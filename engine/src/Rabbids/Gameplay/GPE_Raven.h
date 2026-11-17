#pragma once

#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/MiniMapElements.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Weapons/DamageInfo.h"

namespace Rabbids {

// 0x10182C70, class 0xE6D23CD1: ravens, rats and pigeons share the animal pickup and death path.
// Was: gpe_raven.h. The code is GPE_Raven.cpp (docs/gameplay/ambient_animals.md).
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

    i32 animalType_ = 0;  // m_AnimalType: 0 crow, 1 rat, 2 pigeon
    u32 ravenImpact_ = 0;  // m_VFX_Impact_Raven
    u32 ratImpact_ = 0;  // m_VFX_Impact_Rat
    InteractiveCallback pickup_;
    f32 terminalSpeed_ = 14;  // the fall speed the speed eases to (m/s)
    f32 speed_ = 2;
    f32 fallTime_ = 0;
    bool bounced_ = false;
    Gear::Vec3 velocity_{};
    OBJRef* corpse_ = nullptr;
    MDF* skeleton_ = nullptr;
    MDF* action_ = nullptr;
    MDF* pafTarget_ = nullptr;
    bool dying_ = false;
    bool dead_ = false;
    i32 deathAction_ = 0;
    SonarActor sonar_;
    Gear::Vec3 scanPoint_{};
    Gear::Vec3 groundPosition_{};
    Gear::Vec3 groundNormal_{};
    bool grounded_ = false;
    bool pickedUp_ = false;
};

}  // namespace Rabbids
