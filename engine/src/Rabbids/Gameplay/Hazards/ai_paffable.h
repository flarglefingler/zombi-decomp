#pragma once

#include "Rabbids/Entity/entity.h"
#include "Rabbids/Triggers/trigger.h"

namespace rabbids {

struct DamageInfo;

// 0x10134AE0, base of the shootable radar jammers.
class AI_Paffable : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::AI_Paffable";

    explicit AI_Paffable(const reflx::View& values) : AI_Paffable(values, kClassName) {}
    ~AI_Paffable() override;
    void reset() override;
    void init() override;
    static void methodsRegister();

protected:
    AI_Paffable(const reflx::View& values, const char* className);
    i32 rank() const override { return 30; }  // 0x100A09B0
    void update1(f32 dt) override;
    virtual void onHit(const DamageInfo&) {}  // vt+0xD8

private:
    static void onPaf(ai::Model* instance, const DamageInfo& paf);
    void receive(const DamageInfo& paf);

    ai::Trigger trigger_;
    std::vector<ai::Trigger> extraTriggers_;
    MDF* pafTarget_ = nullptr;
    bool playerOnly_ = false;
    bool impact_ = false;
    bool kinematic_ = false;
    bool paffed_ = false;
    bool paffedThisFrame_ = false;
    f32 execFrequency_ = 0;
    f32 execTimer_ = 0;
    f32 mass_ = 0;
    f32 impactTime_ = 0;
    Gear::Vec3 initialBanking_, initialSight_, initialPosition_;
    Gear::Vec3 banking_, sight_, offset_;
};

}  // namespace rabbids
