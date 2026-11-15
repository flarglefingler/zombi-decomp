#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

// rabbids::AimingHelpManager (Mng_AimingHelp.obj in _kit_interne; hash 0x915A2BEA, size 0x68,
// registration 0x102B4770, constructor 0x102B4150, vtable 0x1034B2C8; the AI manager's +0x78): the
// player's aim assist, which docs/gameplay/firearms.md 7.4 traces. The rabbids::AimingHelper
// instances (the zombies' bodies carry one) list themselves with it as they initialise (+0x54, the
// count +0x58). Each frame the player's controller (0x100EFA70) asks it to test every helper against
// the screen's centre: the best target (+0x60: the helper nearest the view whose score is above 0)
// and the best snap target (+0x64: the greatest snap score), each kept only when the line of sight
// to it is clear (0x102B31D0). Its four curves (reflected): the look stick's factor
// (m_RotationStickFactorCurve, +0x30) and the strafe tracking's shape, speed and distance factors
// (+0x38, +0x40, +0x48). Its three unnamed floats (the registration lists none) aren't read.
namespace rabbids {

class AimingHelper;
class PlayableActor;

class AimingHelpManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AimingHelpManager";

    explicit AimingHelpManager(const reflx::View& values);

    // 0x102B41D0: the AI manager's slot cleared, the list freed
    ~AimingHelpManager() override;

    // vt+0x0C (0x102B4720): the AI manager's +0x78 (Model::zd_Init stands for it, as the interest manager's)
    void zd_Init() override;

    // Through the AI manager's +0x78 (DAT_1038D7B4); null without one
    static AimingHelpManager* instance();

    // vt+0x48 (0x102B4660, from the AI manager's init, 0x10284DB0): the list emptied
    void reset();

    // 0x102B4240: a helper listed (its init, 0x102B39C0). 0x102B46D0 takes it out (its destructor and its
    // object's BeforeDestroy_CB), shifting the others up
    void add(AimingHelper* helper) { helpers_.push_back(helper); }
    void remove(const AimingHelper* helper);

    // 0x102B4280: tests every listed helper (0x102B2050) against `point` (the screen's centre, (0.5, 0.5))
    // in the view `view`, `actor`'s aiming (vt+0x1CC) deciding the shapes' scale: the best target and the
    // best snap target are chosen, each then kept only through the line of sight (0x102B31D0, which the
    // player's puppet is ignored by). Returns the greatest score of those that took the best's place (not
    // necessarily the final best's; 0 once the line of sight failed): the look's assist strength is it times
    // the stick's factor
    f32 update(core::Vec2 point, i32 view, const PlayableActor& actor);
    AimingHelper* best() const { return best_; }         // +0x60
    AimingHelper* bestSnap() const { return snap_; }     // +0x64
    size_t helperCount() const { return helpers_.size(); }  // +0x58

    // 0x102B4590: m_RotationStickFactorCurve at the look stick's squared length
    f32 rotationStickFactor(f32 lengthSquared) const;

    // 0x102B45C0: the strafe tracking's factor, m_StrafeShapeFactorCurve(shape) × m_StrafeSpeedFactorCurve(speed) ×
    // m_StrafeDistanceFactorCurve(distance) (the curves read in the order the DLL reads them: shape, speed,
    // distance; the product's operands multiplied in the reverse)
    f32 strafeFactor(f32 shape, f32 speed, f32 distance) const;

private:
    zd_MTH_tt_Curve* rotationStickFactor_ = nullptr;  // +0x30
    zd_MTH_tt_Curve* strafeShapeFactor_ = nullptr;    // +0x38
    zd_MTH_tt_Curve* strafeSpeedFactor_ = nullptr;    // +0x40
    zd_MTH_tt_Curve* strafeDistanceFactor_ = nullptr; // +0x48
    std::vector<AimingHelper*> helpers_;              // +0x54 (count +0x58)
    AimingHelper* best_ = nullptr;                    // +0x60
    AimingHelper* snap_ = nullptr;                    // +0x64
};

}  // namespace rabbids
