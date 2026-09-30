#pragma once

#include <vector>

#include "core/math.h"
#include "res/resource.h"

namespace cob {
class World;  // the collision objects (cob/), which the DYN sweeps its shapes against
}

// DYN: the character controller (Jade's DYN, JD4 DYN_*.cpp). A few spheres, boxes or ellipsoids
// ("ZDM") swept every frame against the COB meshes. The gamecode drives it through the DYN_*
// natives, mirrored here. Format and behaviour: docs/formats/physics.md, sections 1.5 and 2.
namespace dyn {

// A ZDM shape (the .dyn's shapes; runtime copy at dyn+0x2A8, 0x28 bytes each).
struct Zdm {
    enum Type : u8 { Sphere = 0, Box = 1, Ellipsoid = 2 };
    Type type = Sphere;
    u8 flags = 0;             // 1 radius not scaled by the object, 2 disabled, 4 wall-only
    core::Vec3 center;        // object space, origin at the feet
    f32 radius = 0;           // sphere
    core::Vec3 min, max;      // box
    core::Vec3 radii;         // ellipsoid
    u32 ellipsoidFlags = 0;
};

// Flags at dyn+0x308 (bits [V], meanings [I]).
namespace flag {
constexpr u32 Kinematic = 0x1;       // pos += v·dt
constexpr u32 LocalFrame = 0x2;      // integrate in the object's frame
constexpr u32 SkipRest = 0x8;
constexpr u32 Resting = 0x10;        // output
constexpr u32 OnGround = 0x20;       // output
constexpr u32 AlwaysCollide = 0x40;
constexpr u32 ZOnly = 0x100;
constexpr u32 StopOnReverse = 0x200;
constexpr u32 IterationsExhausted = 0x10000000;  // output
}  // namespace flag

// Report type masks for reportGet*: 1 wall, 2 ground.
constexpr u32 kWall = 1, kGround = 2;

class Dyn {
public:
    // The constructor's defaults (0x74D300): mass 1, gravity (0, 0, −9.81), WallCos 0.5,
    // MaxStep 0, RecCount 5, TimeToStop 1, everything else 0.
    Dyn();
    // A .dyn (DYN v4, loader 0x7B8770) over those defaults. Throws core::LoadError.
    static Dyn load(const res::Resource& resource);

    // --- The natives (docs/formats/physics.md, 2.1) ---
    void frictionSet(core::Vec3 k) { friction_ = k; }
    core::Vec3 friction() const { return friction_; }
    void frictionModelMinSpeedSet(f32 v) { minSpeed_ = v; }
    void frictionModelMinTractionSet(f32 v) { minTraction_ = v; }
    void frictionModelTimeToStopSet(f32 v) { timeToStop_ = v; }
    void gravitySet(core::Vec3 g) { gravity_ = g; }
    core::Vec3 gravity() const { return gravity_; }
    void tractionSet(core::Vec3 t) { traction_ = t; }
    core::Vec3 traction() const { return traction_; }
    void speedSet(core::Vec3 v) { speed_ = v; }
    core::Vec3 speed() const { return speed_; }
    void massSet(f32 m) { mass_ = m; }
    void flagsSet(u32 set, u32 clear) { flags_ = (flags_ | set) & ~clear; }
    u32 flags() const { return flags_; }
    void maxStepSet(f32 v) { maxStep_ = v; }
    f32 maxStep() const { return maxStep_; }
    void wallCosAngleSet(f32 v) { wallCos_ = v; }
    f32 wallCosAngle() const { return wallCos_; }
    void maxRecSet(u32 n) { recCount_ = n; }
    u32 maxRec() const { return recCount_; }
    void crossableSet(u32 set, u32 clear) { crossable_ = (crossable_ | set) & ~clear; }
    u32 crossable() const { return crossable_; }
    bool controlZSpeedAfterWallCollision() const { return controlZ_; }

    size_t zdmCount() const { return zdms_.size(); }
    const Zdm& zdm(size_t i) const { return zdms_[i]; }
    void zdmFlagsSet(size_t i, u8 set, u8 clear) { zdms_[i].flags = u8((zdms_[i].flags | set) & ~clear); }
    void zdmLocalPosSet(size_t i, core::Vec3 p) { zdms_[i].center = p; }
    void zdmSizeSet(size_t i, f32 r) { zdms_[i].radius = r; }

    // Reports of the last apply (kept reports, newest first; DYN_ReportGet* 0x7BA2E0).
    bool hasGroundReport() const { return (reportFlags_ & kGround) != 0; }
    bool hasWallReport() const { return (reportFlags_ & kWall) != 0; }
    struct Report {
        u32 flags = 0;              // kWall / kGround and the contact bits
        core::Vec3 point;           // field 3
        core::Vec3 speed;           // field 4
        core::Vec3 responseNormal;  // field 0
        core::Vec3 triangleNormal;  // field 1
        i32 material = -1;          // field 201: the layer-0 game material id
        i32 soundMaterial = -1;     // field 202: the layer-1 sound material id
        u32 zdm = 0;                // field 207
        const void* cob = nullptr;  // field 206
    };
    // The n-th kept report whose flags match typeMask, counting back from the newest; null if none.
    const Report* report(u32 n, u32 typeMask) const;

    // --- The apply pass (DYN::BasicApply, 0x7BEC80): integrates and collides, once per frame
    // with the frame dt. `owner` is the object's world matrix, moved in place. `world` may be
    // null (no collision objects).
    void apply(f32 dt, core::Mat4& owner, const cob::World* world);

private:
    std::vector<Zdm> zdms_;
    u32 recCount_ = 5;
    f32 wallCos_ = 0.5f;
    f32 maxStep_ = 0;
    bool controlZ_ = false;
    u32 flags_ = 0;
    u32 crossable_ = 0;
    f32 mass_ = 1;
    f32 minSpeed_ = 0, minTraction_ = 0, timeToStop_ = 1;
    [[maybe_unused]] f32 stopTimer_ = 0;  // +0x2D4, the friction model's timer
    core::Vec3 friction_, gravity_{0, 0, -9.81f}, traction_, speed_;
    u32 reportFlags_ = 0;
    std::vector<Report> reports_;
};

}  // namespace dyn
