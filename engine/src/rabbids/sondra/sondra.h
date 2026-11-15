#pragma once

#include <array>
#include <vector>

#include "abi/lyn_user_manager.h"

#include "rabbids/scripts/trigger.h"

namespace rabbids {

// rabbids::Sondra (0x8E6582C1, DLL registration 0x1018CF40). The live ally in
// the Swamp and Tower has an action kit and an ordered list of interest points.
class Sondra final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Sondra";
    explicit Sondra(const reflx::View& values);
    ~Sondra() override;
    void zd_Init() override;
    void zd_Start() override;
    void zd_Update(f32 dt) override;

private:
    struct InterestPoint {
        ai::Trigger trigger;
        u32 key = 0;
        f32 delay = 0;
        bool explosive = false;
        bool validated = false;
    };

    enum class State { Idle = 1, Snipe, GotoStrafe, Strafe, GotoSnipe };
    enum Action : i32 { Idle, Snipe, GotoStrafe, GotoSnipe, Strafe };

    void actionSet(Action action);
    bool actionFinished() const;
    void pointAdvance(bool validated);
    void idle(InterestPoint& point, zd_OBJ* target, zd_OBJ* laserHit, f32 dt);
    void shoot(const InterestPoint& point, zd_OBJ* target);
    void move(zd_OBJ* waypoint);
    void faceStrafe(const zd_OBJ& waypoint, f32 blend);
    core::Vec3 muzzle() const;
    void attachmentsRender(bool render);
    void attachmentsUpdate();
    void aimAt(core::Vec3 position, f32 dt);
    void aimFieldsRead(const reflx::View& values);
    void aimPoseUpdate(f32 dt);
    void laserUpdate(zd_OBJ& rifle, zd_OBJ& laser);
    struct AfterObjects final : zd_LyNUser {
        explicit AfterObjects(Sondra& owner) : owner(owner) {}
        void zd_ObjectPassEnd() override { owner.attachmentsUpdate(); }
        Sondra& owner;
    } afterObjects_{*this};
    static void afterAnim(ai::Model* model);
    static void renderOn(ai::Model* model);
    static void renderOff(ai::Model* model);
    static void beforeDestroy(ai::Model* model);

    struct LoopPoint {
        u32 key;
        f32 delay;
    };

    std::vector<InterestPoint> points_;
    std::vector<LoopPoint> loopPoints_;
    size_t loopIndex_ = 0;
    size_t current_ = 0;
    f32 elapsed_ = 0;
    f32 timeout_ = 0;
    f32 safeDistance_ = 0;
    bool triggerPassed_ = false;
    bool fired_ = false;
    State state_ = State::Idle;
    i32 action_ = -1;
    i64 node_ = -1;
    zd_MDF* kit_ = nullptr;
    zd_MDF* dyn_ = nullptr;
    zd_MDF* skeleton_ = nullptr;
    u32 rifleKey_ = 0;
    u32 laserKey_ = 0;
    core::Vec3 laserOffset_{};
    zd_OBJRef* rifle_ = nullptr;
    zd_OBJRef* laser_ = nullptr;
    zd_MDF* laserEffect_ = nullptr;
    zd_OBJRef* laserHit_ = nullptr;
    struct AimCurve {
        zd_MTH_tt_Curve* curve = nullptr;
        f32 angle = 0;
        void follow(f32 target, f32 step);
    };

    struct AimJoint {
        AimCurve yaw;
        AimCurve pitch;
        f32 speed = 0;
    };

    std::array<AimJoint, 3> spineAim_{};
    AimJoint shoulderAim_{};
    AimCurve headAim_{};
    f32 headAimSpeed_ = 0;
    f32 initialAimBlend_ = 0;
    f32 aimBlend_ = 0;
    bool aimSolved_ = false;
    std::array<core::Mat4, 13> aimedLocals_{};
    core::Vec3 aimDirection_{};
    bool aiming_ = false;
    core::Vec3 travel_{};
};

}  // namespace rabbids
