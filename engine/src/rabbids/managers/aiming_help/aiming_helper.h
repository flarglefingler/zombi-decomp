#pragma once

#include <array>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "abi/lyn_user_manager.h"
#include "gear/math.h"
#include "rabbids/reflx/reflection.h"

// rabbids::AimingHelper (hash 0xE417C8FB, size 0x128, registration 0x102B3B80 over rabbids::AIBasic,
// constructor 0x102B1E10, vtable 0x1034AFD8; four objects carry one: the zombies' bodies, among them
// Zombie_puppet.obj and Zombie_Puppet_Fixed_Part_Ref.obj, and the RTS kit's Collector_puppet.obj): what the
// player's aim assist (docs/gameplay/firearms.md 7.4) tests against the screen's centre. It lists itself
// with the rabbids::AimingHelpManager as it initialises (0x102B39C0) and leaves at its destruction
// (0x102B1F60) or its object's BeforeDestroy_CB (0x102B1DE0 -> 0x102B2000). Its data: the shape the target
// presents on the screen (an ellipse, shape 0, or a box, shape 1: the zombies' is a box, 0.8 × 1.2 m about a
// point 0.8 m above the feet that the four bones' weighted positions replace each frame), the curves that
// scale it by the distance and score a hit by how near the centre it is and by the distance, and the snap
// box's (the same by the snap's own curves).
namespace rabbids {

class Puppet;
class PlayableActor;

class AimingHelper final : public ai::Model, private zd_LyNUser {
public:
    static constexpr const char* kClassName = "rabbids::AimingHelper";
    static constexpr u32 kHash = 0xE417C8FB;

    explicit AimingHelper(const reflx::View& values);
    // 0x102B1F60: out of the manager's list and the user manager's
    ~AimingHelper() override;
    // vt+0x14 (0x102B39C0): listed with the manager (the AI manager's +0x78, when there is one), the object's
    // skeleton component found (OBJ_MDFGet class 6, +0x120)
    void zd_Init() override;
    // vt+0x18 (0x102B3980): its puppet found (the object's first rabbids::Puppet, 0x10140E70, +0x11C),
    // BeforeDestroy_CB hooked on the modifier (0xDFFFF) and the user manager's event 0x2000 (the object pass's
    // end) asked for
    void zd_Start() override;

    // 0x102B2050 (the manager's per-helper test): the helper's record for this frame, or false for none. The
    // helper takes part when it has no puppet or its puppet is of category 0 or 4 with an actor that is none
    // or alive (health above 0), and its object applies and renders, and it is in front of the view (the
    // offset from the view's position along its sight, above 0). Its aim point (the shape's position taken
    // to the world, +0xF4) is projected; the score (+0x108) comes from the shape test and the distance
    // curve, the snap score (+0x114) from the snap box's. `point` the screen's centre (0.5, 0.5), `view`
    // the world matrix of the view (rows horizon, sight, banking, position), `viewIndex` its index.
    bool record(core::Vec2 point, const core::Mat4& view, i32 viewIndex, bool aiming);
    // 0x102B31D0: the clear line of sight from the view to the helper: the physics rays (the query mask 0x801
    // for the bones' points, the default one for the aim point alone) from the view's position that the
    // player's puppet's bodies are ignored by; with the bones, two points (their weighted centre, then the
    // highest bone raised by m_ShapeSnapBoneOffSet's second number) and the helper is kept when fewer than two
    // are blocked; else the aim point's one ray must reach this object (or an object that rabbids::ObjOwner
    // names it the owner of)
    bool lineOfSight(i32 viewIndex, const PlayableActor& actor) const;
    // 0x102B2750: the snap's 2D vector (yaw in out->x, pitch in out->y, radians) that carries the crosshair
    // `point` onto the helper's bones' span: aiming_helper_snap.cpp
    void snapVector(core::Vec2* out, core::Vec2 point, i32 viewIndex) const;

    // A snap bone (m_ShapeSnapBones: four rabbids::AimingHelper::ShapeSnapBonesParams of 0x14 bytes at +0x7C: a
    // bone's name hash, its factor and the position the object pass's end gives it)
    struct SnapBone {
        u32 id = 0;           // m_ShapeSnapBoneId (0: none)
        f32 factor = 0;       // m_ShapeSnapBoneFactor
        core::Vec3 position;  // m_ShapeSnapBonePosition: the bone's position in the object's frame, each frame
    };
    // 0x102B2750's body on explicit data: the four bones, m_ShapeSnapBoneOffSet's two numbers and the object's frame
    // (vt+0x3C's matrix). snapVector gives it the helper's own; the check against the DLL's code under an emulator
    // (tools/aim_snap_golden.py) gives it invented ones
    static void snapVectorOf(core::Vec2* out, core::Vec2 point, i32 viewIndex, const std::array<SnapBone, 4>& bones,
                             const f32 (&offsets)[2], const core::Mat4& frame);

    // The record (this+0xF4 in the original, the manager reads it through them)
    f32 score() const { return score_; }                // +0x108
    f32 distance() const { return distance_; }          // +0x10C: from the view's position
    f32 ratio() const { return ratio_; }                // +0x110: the point's distance to the centre over the shape's radius
    f32 snapScore() const { return snapScore_; }        // +0x114
    f32 snapRatio() const { return snapRatio_; }        // +0x118
    core::Vec3 aimPoint() const { return aimPoint_; }   // +0xF4

private:
    // The listener (+0x30, vtable 0x1034B058): vt+0x40 (0x102B3A30) at the object pass's end
    void zd_ObjectPassEnd() override;
    // BeforeDestroy_CB (0x102B1DE0 -> 0x102B2000): out of the manager's list and the user manager's
    static void callbackBeforeDestroy(ai::Model* helper);

    // The shape's size, scaled by the distance curves, and the snap bones
    // The curves read from the reflection; the helper's own reflected fields
    i32 shape_ = 0;                       // +0x34 m_HelperShape: 0 an ellipse, 1 a box
    core::Vec3 shapeSize_;                // +0x38 m_HelperShapeSize (x, y read)
    core::Vec3 shapePosition_;            // +0x44 m_HelperShapePosition (the bones' weighted position replaces it)
    zd_MTH_tt_Curve* distanceFactor_ = nullptr;      // +0x50 m_DistanceFactorCurve
    zd_MTH_tt_Curve* distanceScaleX_ = nullptr;      // +0x58 m_DistanceScaleCurve_X
    zd_MTH_tt_Curve* distanceScaleY_ = nullptr;      // +0x60 m_DistanceScaleCurve_Y
    zd_MTH_tt_Curve* shapeFactor_ = nullptr;         // +0x68 m_ShapeFactorCurve
    core::Vec3 shapeAimingScale_;                    // +0x70 m_ShapeAimingScale (x, y read)
    std::array<SnapBone, 4> bones_;                  // +0x7C m_ShapeSnapBones
    f32 boneOffset_[2] = {0, 0};                     // +0xCC m_ShapeSnapBoneOffSet
    zd_MTH_tt_Curve* snapShapeFactor_ = nullptr;     // +0xD4 m_SnapShapeFactorCurve
    zd_MTH_tt_Curve* snapDistanceFactor_ = nullptr;  // +0xDC m_SnapDistanceFactorCurve
    zd_MTH_tt_Curve* snapDistanceScaleX_ = nullptr;  // +0xE4 m_SnapDistanceScaleCurve_X
    zd_MTH_tt_Curve* snapDistanceScaleY_ = nullptr;  // +0xEC m_SnapDistanceScaleCurve_Y
    // The record
    core::Vec3 aimPoint_;     // +0xF4
    core::Vec2 screen_;       // +0x100: the aim point on the screen
    f32 score_ = 0;           // +0x108
    f32 distance_ = 0;        // +0x10C
    f32 ratio_ = 0;           // +0x110
    f32 snapScore_ = 0;       // +0x114
    f32 snapRatio_ = 0;       // +0x118
    Puppet* puppet_ = nullptr;      // +0x11C: the object's rabbids::Puppet
    zd_MDF* skeleton_ = nullptr;    // +0x120: the object's skeleton component
    bool listed_ = false;
};

}  // namespace rabbids
