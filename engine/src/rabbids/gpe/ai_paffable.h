#pragma once

#include "rabbids/entity/entity.h"
#include "rabbids/scripts/trigger.h"

namespace rabbids {

struct zd_Paf;

// 0x10134AE0, base of the shootable radar jammers.
class AI_Paffable : public Entity {
public:
    static constexpr const char* kClassName = "rabbids::AI_Paffable";

    explicit AI_Paffable(const reflx::View& values) : AI_Paffable(values, kClassName) {}
    ~AI_Paffable() override;
    void zd_Reset() override;
    void zd_Init() override;
    static void methodsRegister();

protected:
    AI_Paffable(const reflx::View& values, const char* className);
    i32 rank() const override { return 30; }  // 0x100A09B0
    void zd_Update1(f32 dt) override;
    virtual void onHit(const zd_Paf&) {}  // vt+0xD8

private:
    static void onPaf(ai::Model* instance, const zd_Paf& paf);
    void receive(const zd_Paf& paf);

    ai::Trigger trigger_;
    std::vector<ai::Trigger> extraTriggers_;
    zd_MDF* pafTarget_ = nullptr;
    bool playerOnly_ = false;
    bool impact_ = false;
    bool kinematic_ = false;
    bool paffed_ = false;
    bool paffedThisFrame_ = false;
    f32 execFrequency_ = 0;
    f32 execTimer_ = 0;
    f32 mass_ = 0;
    f32 impactTime_ = 0;
    core::Vec3 initialBanking_, initialSight_, initialPosition_;
    core::Vec3 banking_, sight_, offset_;
};

}  // namespace rabbids
