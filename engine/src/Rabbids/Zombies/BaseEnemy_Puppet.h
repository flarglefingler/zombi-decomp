#pragma once

#include <algorithm>
#include <utility>
#include <vector>

#include "Rabbids/Effects/character_vfx.h"
#include "Rabbids/Zombies/ZombieNavigation.h"
#include "Rabbids/Puppet/ActionMaps.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/Puppet/Steering.h"
#include "Rabbids/Reflection/Reflection.h"

// Implemented in BaseEnemy_Puppet.cpp (was base_enemy_puppet.cpp and base_enemy_puppet_look_at.cpp, wave 4.2).
// rabbids::BaseEnemy_Puppet (hash 0xCC47DB34, size 0xA40, registration 0x100D07F0 (abstract),
// constructor 0x100CDD80, vtable 0x10328838; base rabbids::Puppet): an enemy's body, the zombie's
// (rabbids::BunnyPuppet). It holds its steering (m_Steering +0x2B0), its compass rose (+0x4F4), soft
// collision (+0x508), obstacle avoidance (+0x52C), effects (+0x5D4), look-at (+0x930..) and speed
// category (+0x944). Mirrored: the init (the Puppet's, the steering's with its DYN switches and table
// draws, the obstacle avoidance's and the soft collision's), the sight steering after the DYN
// (0x100D0200) and the speed category (0x100D01D0); the movement step is the class's
// (rabbids::BunnyPuppet, docs/gameplay/zombies.md 6.4). docs/gameplay/zombies.md 7.1.
namespace Rabbids {

class BaseEnemy_Puppet : public Puppet {
public:
    // The reflected fields (0x100D07F0): m_Steering (the instance over the class defaults)
    explicit BaseEnemy_Puppet(const reflx::View& values);

    // 0x100D01D0: the speed category (+0x944); true the first time it's 2 (+0x948)
    bool speedCategorySet(i32 category);
    i32 speedCategory() const { return speedCategory_; }

    // vt+0xFC (0x100CF040): the head's horizontal sight: the Head bone's world sight
    // (SKL_GlobalSightGet, kept at +0x960), its z dropped and normalised (√((x² + y²) + 0)) when
    // |z| < 0.8 and a component is above 1e−4; else the object's sight (vt+0x2C). The detector's
    // cone and the commands' default look (BaseEnemy_Puppet.cpp)
    Gear::Vec3 look() override;

    // --- The look-at (docs/gameplay/zombies.md 7.6; BaseEnemy_Puppet.cpp) ---
    // 0x100CF1F0 (the after-physics callback's, before the head's cache): with m_bLookAt_Enabled,
    // the head on (0x10266DA0: Head not in the effects' cut set) and the actor's look type 1 to 3
    // (the target's +0x4C: a direction, a point or an entity), the weight (+0x950) slews toward 1
    // at 2/s and the target's look (+0x8C) is kept (+0x954); else toward 0. While it isn't 0 (and
    // the head is on), the head and neck turn toward the look (0x100CF7C0 with Head, Neck and
    // Spine2, the weight) and each eye toward the head's position (vt+0xF0, the last frame's
    // cache) plus the look (0x100CF3A0: LeftEye_FACE, RightEye_FACE under Head, the weight × 0.9,
    // a cone of π/4 × 1.1111112 about the head's sight).
    void lookAtUpdate(f32 dt);
    f32 lookAtWeight() const { return lookAtWeight_; }

    // vt+0xD8 (0x100D0360): placed by a target block: the Puppet's (0x10275080), then the
    // steering's reset to it (0x10282410: its speeds and directions, the DYN pushed)
    void place(const SteeringTarget& cmd) override;

    const Steering& steering() const { return steering_; }

    // vt+0xD4 (0x1008D6F0): the steering, which the path following's turn writes
    Steering& steeringMutable() { return steering_; }
    const CompassRose& compassRose() const { return compassRose_; }
    const ObstacleAvoidance& obstacleAvoidance() const { return avoidance_; }
    const sharedLib::SoftCol& softCol() const { return softCol_; }
    sharedLib::SoftCol& softCol() { return softCol_; }  // vt+0xE0
    sharedLib::SoftCol* softColGet() override { return &softCol_; }  // vt+0xE0

    // vt+0xA4 (0x100C0860): the steering's maximum speed
    f32 maxSpeed() { return steering_.maxSpeed(); }

    // vt+0xB0 (0x1008D710): the steering's measured velocity (+0x1D4 × +0x1FC)
    Gear::Vec3 steeringVelocity() const override { return steering_.measuredVelocity(); }

    // +0xE0: a turn (rad) the next after-DYN step applies about the up (the path following's turn
    // on the spot, 0x100A8A60)
    void pendingTurnSet(f32 turn) { pendingTurn_ = turn; }

    // +0xD4: a sight the next after-DYN step sets (the move-and-play's, 0x100AA4D0)
    void pendingSightSet(Gear::Vec3 sight) { pendingSight_ = sight; }

    // vt+0xF0 (0x1008D630): the head's position, the translation of its matrix cached after the
    // physics (+0x99C)
    // BunnyPuppet vt+0x1A0 (0x1008D6E0): the cached Spine matrix's translation.
    Gear::Vec3 spinePosition() const { return {spineMatrix_.m[12], spineMatrix_.m[13], spineMatrix_.m[14]}; }
    Gear::Vec3 headPosition() const { return {headMatrix_.m[12], headMatrix_.m[13], headMatrix_.m[14]}; }

    // vt+0xF4 (0x1008D5A0): that matrix (+0x96C), the finishing blow's anchor
    const Gear::Mat4& headMatrix() const { return headMatrix_; }

    // 0x100CF140 (BunnyActor's vt+0x17C through it): the obstacle avoidance's two rays both hit
    // (+0x548; with `strict` a DYN wall report whose normal is against the sight, cos < −0.7071,
    // 0x102727A0), or an obstacle nearer than its immediate distance (+0x549; with `strict` the
    // soft collision pushed, +0x524)
    bool blocked(bool walls, bool actors, bool strict) const;

    // --- The hit reactions (docs/gameplay/melee.md 5.3) ---
    // 0x100CEEF0: the hit map's (+0x94C, Rabbids/Puppet/ActionMaps.h) generic action for the key,
    // 0x80000 without one
    i32 hitGeneric(const HitKey& key) const;

    // 0x100CEF30 (the not-upright wait's enter, Rabbids/Behaviours/Zombies/ZombieActions.h): lying (category
    // 2), the lying category the body's pose gives (0x10276320 on the ragdoll's body 5, ±0.707:
    // 1 → 0x17, 3 → 0x12, 4 → 0x13, 5 → 0x15, 6 → 0x14, else 2; vt+0x120); whether it crawls
    // (vt+0x124 is 4)
    bool lyingPoseSet();

    // The effects (m_CharacterVFX, +0x5D4: Rabbids/Effects/character_vfx.h): the hits' blood, the splash,
    // the head's stages, the cut limbs and their set, the blood mouth
    void effectsReset(bool start) override; // 0x100D01A0
    CharacterVFX& effects() { return effects_; }
    const CharacterVFX& effects() const { return effects_; }

    // vt+0x158 (0x100CF020): the ragdoll idle (+0x281) and the effects quiet (0x10265D00)
    bool corpseQuiet() const override { return ragdollIdle_ && effects_.quiet(); }

    // What the zombie's effects and hits call that isn't mirrored (the hole, the hat's ejection
    // 0x1008CA20), recorded
    // for the tools (ZOMBI --headless --melee's effects)
    void effectHook(const char* what) { effectHooks_.push_back(what); }
    std::vector<const char*> effectHooksTake() { return std::exchange(effectHooks_, {}); }

protected:
    // 0x100D0490: the Puppet's init (0x10275DC0, through initActions with the class's map and
    // tree; the tree's build, vt+0x114, inits the compass rose), the sounds' bone (+0x1CC = Neck),
    // the look-at's caches, the steering's init (0x102827D0: its puppet and DYN, the DYN's gravity 0
    // and sphere 0 off, sphere 1 too for a rabbids::BunnyPuppet, the puppet's vt+0xB8 with the DYN,
    // its ten table draws), the obstacle avoidance's (0x1026FE80) and the soft collision's
    // (0x100130E0); the effects' between the steering's and the obstacle avoidance's (0x1026B410).
    void baseEnemyInit(PuppetActions::GenericMapGet genericMap, i32 firstAction, bool bunny);

    // vt+0x74 (0x100D0200, after the DYN applied, Callback_AfterDyna_Update): with +0x271, the
    // sight steering turns the object to the target's sight (0x1027F1E0 -> 0x1027E6E0), the
    // per-frame states cleared (0x10280C20); a pending move (+0xD4) and turn (+0xE0) applied and
    // cleared ([I] nothing sets them here)
    void afterDyna(f32 dt);

    Steering steering_;         // +0x2B0
    CompassRose compassRose_;   // +0x4F4
    sharedLib::SoftCol softCol_;  // +0x508
    ObstacleAvoidance avoidance_; // +0x52C

    // The after-physics' caches (0x100867A0): the global matrices of the head bone (+0x5FC: the
    // effects' m_BoneId_Head) and of the spine (0x530EC1CB), the object's without a head bone
    void headMatricesCache();

    // 0x100CF7C0: the head and the neck turned toward `lookDirection` (a world direction), by `weight`. The
    // neck's (Ln) and head's (Lh) locals and `parent`'s owner matrix (Op, Spine2) give the neck's
    // and head's in the object's space (N = Ln·Op, H = Lh·N; 0x10012790), and the animation's own
    // angles of their locals' sights (0x102FF0C0: A = pitchH + pitchN, B = −yawH − yawN). The
    // frame F is the identity at the head (a slerp toward CamBox's owner matrix, +0x9EC, while the
    // body's custom flags have 0x10, its share +0xA2C slewing to 1 at 2/s, and back to 0 after
    // once +0xA30 is set; 0x102FEFB0). The look in the object's axes (OBJ_VecGlobalToLocal) then
    // F's (0x100247F0) (F's sight for a null look) gives a yaw and a pitch (0x102FF0C0's, the pitch
    // negated past |yaw| > π/2), times `weight`, the yaw kept to ±1.5 and the pitch to ±1.3, slewed at 8/s
    // (+0xA34, +0xA38); the yaw × m_LookAt_HorizontalAngleFactor(A) when it has A's sign, the pitch ×
    // m_LookAt_VerticalAngleFactor(B) when it has B's. Then N and H each turn by 0.4 of them: about
    // the object's Z by −0.4 yaw (0x102FF2B0, their translations kept) and about their own Z by
    // 0.4 pitch (the head after the neck, so it turns 0.8 of the yaw); the locals Ln = N·Op⁻¹ and
    // Lh = H·N⁻¹ (0x1005F560) are set back (SKL_LocalSet).
    void lookAtHeadNeck(u32 head, u32 neck, u32 parent, Gear::Vec3 lookDirection, f32 weight);

    // 0x100CF3A0: an eye turned toward `point`: the unit direction from the eye (the world's; none
    // within 1e−7) kept within `cone` of the head's world sight (with `headAxis`, else a zero
    // axis; 0x10300CD0), the eye's backward axis (−its sight) blended toward it by the look-at's
    // weight (MTH_VecBlendRotate), and the eye's world rotation (SKL_GlobalRotationGet) turned
    // about that blend × the backward axis by `weight` × the angle from the backward axis to the
    // clamped direction (0x10300540, MTH_M44FromRotation; nothing when the cross is within 1e−4)
    // then set back (SKL_GlobalRotationSet)
    void lookAtEye(u32 eye, u32 head, Gear::Vec3 point, f32 weight, f32 cone, bool headAxis);
    Gear::Vec3 pendingSight_;   // +0xD4
    f32 pendingTurn_ = 0;       // +0xE0
    Gear::Mat4 headMatrix_;     // +0x96C
    Gear::Mat4 spineMatrix_;    // +0x9AC
    u32 headBone_ = 0;          // +0x5FC (m_CharacterVFX's m_BoneId_Head, +0x5D4 + 0x28)
    bool m_bLookAt_Enabled = false;                    // +0x930 m_bLookAt_Enabled
    MathCurve* m_LookAt_VerticalAngleFactor = nullptr;     // +0x934 m_LookAt_VerticalAngleFactor
    MathCurve* m_LookAt_HorizontalAngleFactor = nullptr;   // +0x93C m_LookAt_HorizontalAngleFactor
    f32 lookAtWeight_ = 0;                          // +0x950
    Gear::Vec3 lookAtDir_;                          // +0x954: the target's look while it's on
    Gear::Vec3 headSight_{0, 1, 0};                 // +0x960: look()'s
    Gear::Mat4 camBox_;                             // +0x9EC: CamBox's owner matrix
    f32 camBoxBlend_ = 1;                           // +0xA2C (the init's 1)
    bool camBoxOn_ = false;                         // +0xA30
    f32 lookAtYaw_ = 0, lookAtPitch_ = 0;           // +0xA34, +0xA38
    i32 speedCategory_ = 0;     // +0x944
    bool closeRange_ = false;   // +0x948
    bool sightSteering_ = true; // +0x271 (1 from the constructor's 0x100 at +0x270)
    CharacterVFX effects_;      // +0x5D4: m_CharacterVFX
    std::vector<const char*> effectHooks_;
};

}  // namespace Rabbids
