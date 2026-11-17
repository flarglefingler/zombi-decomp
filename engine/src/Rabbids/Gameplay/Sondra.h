#pragma once

#include <array>
#include <vector>

#include "Abi/UserManager.h"

#include "Rabbids/Triggers/trigger.h"

namespace Rabbids {

// rabbids::Sondra (0x8E6582C1, DLL registration 0x1018CF40). The live ally in
// the Swamp and Tower has an action kit and an ordered list of interest points.
// Was: sondra.h. The code is in two files on purpose: Sondra.cpp (the interest points, the shot, the laser, the
// drive of the DYN) is built with the project's default floating-point contraction; SondraAim.cpp (the aim curves
// and the joints' aiming, aimFieldsRead / AimCurve::follow / aimPoseUpdate) is built with -ffp-contract=off, and each
// stays equal to the old file's instructions. docs/gameplay/flow/scripts.md (Sondra's Swamp encounter).
class Sondra final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Sondra";

    // The skeleton's bones both files name (hashes of the bone names; the DLL's values [V]): the rifle follows the
    // right prop, which is a child of RightHand in H_M_reg_Skelet.skn, and the aim solver keeps both props' frames.
    static constexpr u32 kBoneRightProp1 = 0x9820BF06;
    static constexpr u32 kBoneLeftProp1 = 0xFA3E2E67;

    explicit Sondra(const reflx::View& values);
    ~Sondra() override;
    void init() override;
    void start() override;
    void update(f32 dt) override;

private:
    struct InterestPoint {
        ai::Trigger trigger;
        u32 key = 0;
        f32 delay = 0;
        bool explosive = false;
        bool validated = false;
    };

    enum class State { Idle = 1, Snipe, GotoStrafe, Strafe, GotoSnipe };
    enum Action : i32 { kIdle, kSnipe, kGotoStrafe, kGotoSnipe, kStrafe };

    void actionSet(Action action);
    bool actionFinished() const;
    void pointAdvance(bool validated);
    void idle(InterestPoint& point, OBJ* target, OBJ* laserHit, f32 dt);
    void shoot(const InterestPoint& point, OBJ* target);
    void move(OBJ* waypoint);
    void faceStrafe(const OBJ& waypoint, f32 blend);
    Gear::Vec3 muzzle() const;
    void attachmentsRender(bool render);
    void attachmentsUpdate();
    void aimAt(Gear::Vec3 position, f32 dt);
    void aimFieldsRead(const reflx::View& values);
    void aimPoseUpdate(f32 dt);
    void laserUpdate(OBJ& rifle, OBJ& laser);
    struct AfterObjects final : LyNUser {
        explicit AfterObjects(Sondra& owner) : owner(owner) {}
        void objectPassEnd() override { owner.attachmentsUpdate(); }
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
    MDF* kit_ = nullptr;
    MDF* dyn_ = nullptr;
    MDF* skeleton_ = nullptr;
    u32 rifleKey_ = 0;
    u32 laserKey_ = 0;
    Gear::Vec3 laserOffset_{};
    OBJRef* rifle_ = nullptr;
    OBJRef* laser_ = nullptr;
    MDF* laserEffect_ = nullptr;
    OBJRef* laserHit_ = nullptr;
    struct AimCurve {
        MathCurve* curve = nullptr;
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
    std::array<Gear::Mat4, 13> aimedLocals_{};
    Gear::Vec3 aimDirection_{};
    bool aiming_ = false;
    Gear::Vec3 travel_{};
};

}  // namespace Rabbids
