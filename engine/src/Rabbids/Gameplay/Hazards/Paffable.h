#pragma once

#include <vector>

#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Abi/AiModel.h"
#include "Rabbids/Reflection/Reflection.h"

// Paffable: what reacts to a paf (a hit message, DamageInfo). AI_Paffable (rabbids::AI_Paffable, 0x10134AE0, rank
// 30) is the base of the shootable radar jammers; RadarJammer (rabbids::RadarJammer, 0x1017D300) is a placed jammer
// that jams the pad and dies to shots; GPE_ZonePaf (rabbids::GPE_ZonePaf, registration 0x101857A0, class hash
// 0x1C69805D) is an authored continuous damage volume. Bodies in Paffable.cpp.
// Was: ai_paffable.h (AI_Paffable), radar_jammer.h (RadarJammer), zone_paf.h (GPE_ZonePaf).
// Docs: docs/gameplay/minimap.md (the placed radio jammers), docs/gameplay/throwables.md (GPE_ZonePaf),
// docs/gameplay/flow/scripts.md (Test_PaffableOnPaf), docs/deviations.md T284.

namespace Rabbids {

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
    Gear::Vec3 initialBanking_;
    Gear::Vec3 initialSight_;
    Gear::Vec3 initialPosition_;
    Gear::Vec3 banking_;
    Gear::Vec3 sight_;
    Gear::Vec3 offset_;
};

// 0x1017D300. Placed jammers and invisible jamming waypoints use the same class.
class RadarJammer final : public AI_Paffable {
public:
    static constexpr const char* kClassName = "rabbids::RadarJammer";
    explicit RadarJammer(const reflx::View& values);
    void reset() override;

private:
    void update1(f32 dt) override;
    void onHit(const DamageInfo& paf) override;

    SoundKitPlayer jammerSounds_;
    f32 health_ = 0;
    f32 radius_ = 0;
};

// Registration 0x101857A0, class 0x1C69805D: authored continuous damage volumes.
class GPE_ZonePaf final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::GPE_ZonePaf";
    explicit GPE_ZonePaf(const reflx::View& values);
    void init() override;  // 0x101856A0
    void update(f32 dt) override;  // 0x10185090
    static void methodsRegister();
    bool activate(bool on, bool setLifetime, f32 lifetime);  // 0x10185190
    bool active() const { return active_; }  // 0x10185210

private:
    void pafPass();  // 0x10185220
    struct Cooling {
        OBJRef* object = nullptr;
        f32 elapsed = 0;
    };

    bool active_ = false;
    f32 lifetime_ = -1;
    MathCurve* damageRadius_ = nullptr;
    MathCurve* playerDamageRadius_ = nullptr;
    f32 damage_ = 50;
    f32 playerDamage_ = 10;
    f32 frequency_ = 2;
    f32 period_ = 0;
    f32 elapsed_ = 0;
    std::vector<MDF*> zones_;
    std::vector<Cooling> cooling_;
};

}  // namespace Rabbids
