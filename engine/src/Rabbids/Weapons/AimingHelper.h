#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Abi/UserManager.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/Library.h"

// AimingHelper.h: the player's aim assist (docs/gameplay/firearms.md 7.4), three gamecode classes:
//   AimingHelper      (rabbids::AimingHelper) one per target body: its screen shape and snap bones, tested against
//                     the crosshair, the line of sight to it and the snap that carries the crosshair onto it
//   AimingHelpManager (rabbids::AimingHelpManager, the AI manager's +0x78) lists the helpers and picks the best
//                     target and the best snap target each frame; holds the look stick's and the strafe's curves
//   ObjOwner          (rabbids::ObjOwner) names the object that owns the object carrying it, which the line of
//                     sight follows
// Was: AimingHelper.h, aiming_help_manager.h, obj_owner.h.

namespace Rabbids {

class Puppet;
class PlayableActor;
class AimingHelper;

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
class AimingHelper final : public ai::Model, private LyNUser {
public:
    static constexpr const char* kClassName = "rabbids::AimingHelper";
    static constexpr u32 kHash = 0xE417C8FB;

    explicit AimingHelper(const reflx::View& values);

    // 0x102B1F60: out of the manager's list and the user manager's
    ~AimingHelper() override;

    // vt+0x14 (0x102B39C0): listed with the manager (the AI manager's +0x78, when there is one), the object's
    // skeleton component found (OBJ_MDFGet class 6, +0x120)
    void init() override;

    // vt+0x18 (0x102B3980): its puppet found (the object's first rabbids::Puppet, 0x10140E70, +0x11C),
    // BeforeDestroy_CB hooked on the modifier (0xDFFFF) and the user manager's event 0x2000 (the object pass's
    // end) asked for
    void start() override;

    // 0x102B2050 (the manager's per-helper test): the helper's record for this frame, or false for none. The
    // helper takes part when it has no puppet or its puppet is of category 0 or 4 with an actor that is none
    // or alive (health above 0), and its object applies and renders, and it is in front of the view (the
    // offset from the view's position along its sight, above 0). Its aim point (the shape's position taken
    // to the world, +0xF4) is projected; the score (+0x108) comes from the shape test and the distance
    // curve, the snap score (+0x114) from the snap box's. `point` the screen's centre (0.5, 0.5), `view`
    // the world matrix of the view (rows horizon, sight, banking, position), `viewIndex` its index.
    bool record(Gear::Vec2 point, const Gear::Mat4& view, i32 viewIndex, bool aiming);

    // 0x102B31D0: the clear line of sight from the view to the helper: the physics rays (the query mask 0x801
    // for the bones' points, the default one for the aim point alone) from the view's position that the
    // player's puppet's bodies are ignored by; with the bones, two points (their weighted centre, then the
    // highest bone raised by m_ShapeSnapBoneOffSet's second number) and the helper is kept when fewer than two
    // are blocked; else the aim point's one ray must reach this object (or an object that rabbids::ObjOwner
    // names it the owner of)
    bool lineOfSight(i32 viewIndex, const PlayableActor& actor) const;

    // 0x102B2750: the snap's 2D vector (yaw in out->x, pitch in out->y, radians) that carries the crosshair
    // `point` onto the helper's bones' span: AimingHelper.cpp
    void snapVector(Gear::Vec2* out, Gear::Vec2 point, i32 viewIndex) const;

    // A snap bone (m_ShapeSnapBones: four rabbids::AimingHelper::ShapeSnapBonesParams of 0x14 bytes at +0x7C: a
    // bone's name hash, its factor and the position the object pass's end gives it)
    struct SnapBone {
        u32 id = 0;           // m_ShapeSnapBoneId (0: none)
        f32 factor = 0;       // m_ShapeSnapBoneFactor
        Gear::Vec3 position;  // m_ShapeSnapBonePosition: the bone's position in the object's frame, each frame
    };

    // 0x102B2750's body on explicit data: the four bones, m_ShapeSnapBoneOffSet's two numbers and the object's frame
    // (vt+0x3C's matrix). snapVector gives it the helper's own; the check against the DLL's code under an emulator
    // (tools/aim_snap_golden.py) gives it invented ones
    static void snapVectorOf(Gear::Vec2* out, Gear::Vec2 point, i32 viewIndex, const std::array<SnapBone, 4>& bones,
                             const f32 (&boneOffsets)[2], const Gear::Mat4& frame);

    // The record (this+0xF4 in the original, the manager reads it through them)
    f32 score() const { return score_; }                // +0x108
    f32 distance() const { return distance_; }          // +0x10C: from the view's position

    // +0x110: the point's distance to the centre over the shape's radius
    f32 ratio() const { return ratio_; }
    f32 snapScore() const { return snapScore_; }        // +0x114
    f32 snapRatio() const { return snapRatio_; }        // +0x118
    Gear::Vec3 aimPoint() const { return aimPoint_; }   // +0xF4

private:
    // The listener (+0x30, vtable 0x1034B058): vt+0x40 (0x102B3A30) at the object pass's end
    void objectPassEnd() override;

    // BeforeDestroy_CB (0x102B1DE0 -> 0x102B2000): out of the manager's list and the user manager's
    static void callbackBeforeDestroy(ai::Model* helper);

    // The shape's size, scaled by the distance curves, and the snap bones
    // The curves read from the reflection; the helper's own reflected fields
    i32 m_HelperShape = 0;                       // +0x34 m_HelperShape: 0 an ellipse, 1 a box
    Gear::Vec3 m_HelperShapeSize;                // +0x38 m_HelperShapeSize (x, y read)
    Gear::Vec3 m_HelperShapePosition;  // +0x44 m_HelperShapePosition (the bones' weighted position replaces it)
    MathCurve* m_DistanceFactorCurve = nullptr;  // +0x50 m_DistanceFactorCurve
    MathCurve* m_DistanceScaleCurve_X = nullptr;  // +0x58 m_DistanceScaleCurve_X
    MathCurve* m_DistanceScaleCurve_Y = nullptr;  // +0x60 m_DistanceScaleCurve_Y
    MathCurve* m_ShapeFactorCurve = nullptr;  // +0x68 m_ShapeFactorCurve
    Gear::Vec3 m_ShapeAimingScale;  // +0x70 m_ShapeAimingScale (x, y read)
    std::array<SnapBone, 4> m_ShapeSnapBones;  // +0x7C m_ShapeSnapBones
    f32 m_ShapeSnapBoneOffSet[2] = {0, 0};  // +0xCC m_ShapeSnapBoneOffSet
    MathCurve* m_SnapShapeFactorCurve = nullptr;  // +0xD4 m_SnapShapeFactorCurve
    MathCurve* m_SnapDistanceFactorCurve = nullptr;  // +0xDC m_SnapDistanceFactorCurve
    MathCurve* m_SnapDistanceScaleCurve_X = nullptr;  // +0xE4 m_SnapDistanceScaleCurve_X
    MathCurve* m_SnapDistanceScaleCurve_Y = nullptr;  // +0xEC m_SnapDistanceScaleCurve_Y

    // The record
    Gear::Vec3 aimPoint_;  // +0xF4
    Gear::Vec2 screen_;  // +0x100: the aim point on the screen
    f32 score_ = 0;  // +0x108
    f32 distance_ = 0;  // +0x10C
    f32 ratio_ = 0;  // +0x110
    f32 snapScore_ = 0;  // +0x114
    f32 snapRatio_ = 0;  // +0x118
    Puppet* puppet_ = nullptr;  // +0x11C: the object's rabbids::Puppet
    MDF* skeleton_ = nullptr;  // +0x120: the object's skeleton component
    bool listed_ = false;
};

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
class AimingHelpManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::AimingHelpManager";

    explicit AimingHelpManager(const reflx::View& values);

    // 0x102B41D0: the AI manager's slot cleared, the list freed
    ~AimingHelpManager() override;

    // vt+0x0C (0x102B4720): the AI manager's +0x78 (Model::init stands for it, as the interest manager's)
    void init() override;

    // Through the AI manager's +0x78 (DAT_1038D7B4); null without one
    static AimingHelpManager* instance();

    // vt+0x48 (0x102B4660, from the AI manager's init, 0x10284DB0): the list emptied
    void managerReset();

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
    f32 aimingUpdate(Gear::Vec2 point, i32 view, const PlayableActor& actor);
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
    MathCurve* rotationStickFactor_ = nullptr;  // +0x30
    MathCurve* strafeShapeFactor_ = nullptr;    // +0x38
    MathCurve* strafeSpeedFactor_ = nullptr;    // +0x40
    MathCurve* strafeDistanceFactor_ = nullptr; // +0x48
    std::vector<AimingHelper*> helpers_;              // +0x54 (count +0x58)
    AimingHelper* best_ = nullptr;                    // +0x60
    AimingHelper* snap_ = nullptr;                    // +0x64
};

// rabbids::ObjOwner (hash 0xFB21BA5A, registration 0x102479C0..0x10247B00; one reflected field, m_Owner at +0x30):
// names the object that owns the object carrying it. The aim assist's line of sight (0x102B31D0, through
// 0x1008EB10, the object's first instance of the class) lets a ray that hits such an object count as hitting
// its owner. No shipped object carries one (tools/level_scripts.py --classes lists none), so the line of sight
// always finds none; the class is registered so that an object that did would get its instance.
class ObjOwner final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ObjOwner";

    explicit ObjOwner(const reflx::View& values) : owner_(Tuning(values, kClassName).readKey("m_Owner")) {}

    // m_Owner's object (the reference's first resolved one), null for none
    OBJ* owner() const { return owner_ ? g_ai_EngineInterface->objectGet(owner_) : nullptr; }

private:
    u32 owner_ = 0;  // +0x30
};

}  // namespace Rabbids
