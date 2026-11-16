#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Math/Trmatrix.h"
#include "Resource/ResourceContainer.h"

namespace LyN::CollisionObject {
class World;  // the collision objects (cob/), which the DYN sweeps its shapes against
struct Instance;
struct GameMaterial;
}  // namespace LyN::CollisionObject

// DYN: the character controller (Jade's DYN, JD4 DYN_*.cpp). A few spheres, boxes or ellipsoids
// ("ZDM") swept every frame against the COB meshes. The gamecode drives it through the DYN_*
// natives, mirrored here. Format and behaviour: docs/formats/physics.md, sections 1.5 and 2.
namespace LyN::Dynamics {

// A ZDM shape (the .dyn's shapes; runtime copy at dyn+0x2A8, 0x28 bytes each).
struct Zdm {
    enum Type : u8 { kSphere = 0, kBox = 1, kEllipsoid = 2 };
    Type type = kSphere;
    u8 flags = 0;             // 1 radius not scaled by the object, 2 disabled, 4 wall-only
    Gear::Vec3 center;        // object space, origin at the feet
    f32 radius = 0;           // sphere
    Gear::Vec3 min, max;      // box
    Gear::Vec3 radii;         // ellipsoid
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

// Contact bits a report's flags carry besides kWall / kGround (report +0xD0).
namespace contact {
constexpr u32 Embedded = 0x80000000;  // started inside the face (code 666): pushed out along its normal
constexpr u32 Edge = 0x20000000;      // code 667: started on an edge, or hit an edge of an up-facing face
constexpr u32 BackFace = 0x10000000;
constexpr u32 NoMove = 0x40000000;    // the centre moved less than 1 mm (the report keeps the start)
}  // namespace contact

// What BasicApply reads and changes of the engine's objects: the owner's hierarchy and the COBs'
// objects. The engine's object layer implements it (Dynamics/DynamicsModifier.cpp); the tools that run a DYN
// without objects pass none (every COB is then in range, no one has a father).
class ObjectLayer {
public:
    virtual ~ObjectLayer() = default;

    // 0x7BEC80's start: the owner has a hierarchy with a father (obj+0xC, its +8)
    virtual bool hasFather() const = 0;

    // 0x7B8F60: the COB's object is the owner's father, whose COB the first pass leaves alone
    virtual bool isFather(const LyN::CollisionObject::Instance& cob) const = 0;

    // 0x7BE260, a ground report taken: a COB whose modifier has flag 0x20000 becomes the owner's
    // father (zd_OBJ_CreateHierarchy 0x62ED80 when it has no hierarchy, else 0x62F1D0 with the COB's
    // object); any other COB drops the father (0x62F1D0(0))
    virtual void groundOn(const LyN::CollisionObject::Instance& cob, bool parents) = 0;

    // 0x7B8F60 -> 0x602FE0: the COB's object is in range of the sectors the world has raised (or has
    // none of its own, or ignores them: control flag 0x40000)
    virtual bool inRange(const LyN::CollisionObject::Instance& cob) const = 0;
};

class Dyn {
public:
    // The constructor's defaults (0x74D300): mass 1, gravity (0, 0, −9.81), WallCos 0.5,
    // MaxStep 0, RecCount 5, TimeToStop 1, everything else 0.
    Dyn();

    // A .dyn (DYN v4, loader 0x7B8770) over those defaults. Throws core::LoadError.
    static Dyn load(const LyN::Resource::Resource& resource);

    // --- The natives (docs/formats/physics.md, 2.1) ---
    void frictionSet(Gear::Vec3 k) { friction_ = k; }
    Gear::Vec3 friction() const { return friction_; }
    void frictionModelMinSpeedSet(f32 v) { minSpeed_ = v; }
    void frictionModelMinTractionSet(f32 v) { minTraction_ = v; }
    void frictionModelTimeToStopSet(f32 v) { timeToStop_ = v; }
    void gravitySet(Gear::Vec3 g) { gravity_ = g; }
    Gear::Vec3 gravity() const { return gravity_; }
    void tractionSet(Gear::Vec3 t) { traction_ = t; }
    Gear::Vec3 traction() const { return traction_; }
    void speedSet(Gear::Vec3 v) { speed_ = v; }
    Gear::Vec3 speed() const { return speed_; }
    void massSet(f32 m) { mass_ = m; }
    void flagsSet(u32 set, u32 clear) { flags_ = (flags_ | set) & ~clear; }
    u32 flags() const { return flags_; }
    void maxStepSet(f32 v) { maxStep_ = v; }
    f32 maxStep() const { return maxStep_; }
    void wallCosAngleSet(f32 v) { wallCos_ = v; }
    f32 wallCosAngle() const { return wallCos_; }
    void maxRecSet(u32 n) { recCount_ = u8(n); }
    u32 maxRec() const { return recCount_; }
    void crossableSet(u32 set, u32 clear) { crossable_ = (crossable_ | set) & ~clear; }
    u32 crossable() const { return crossable_; }
    bool controlZSpeedAfterWallCollision() const { return controlZ_; }

    size_t zdmCount() const { return zdms_.size(); }
    const Zdm& zdm(size_t i) const { return zdms_[i]; }
    void zdmFlagsSet(size_t i, u8 set, u8 clear) { zdms_[i].flags = u8((zdms_[i].flags | set) & ~clear); }
    void zdmLocalPosSet(size_t i, Gear::Vec3 p) { zdms_[i].center = p; }
    void zdmSizeSet(size_t i, Gear::Vec3 size) {
        Zdm& z = zdms_[i];
        switch (z.type) {
            case Zdm::kSphere:
                z.radius = size.x;
                break;
            case Zdm::kBox:
                z.min = z.center - size * 0.5f;
                z.max = z.center + size * 0.5f;
                break;
            case Zdm::kEllipsoid:
                z.radii = size;
                break;
        }
    }

    // The objects it doesn't collide with (the modifier's list, +0x2AC / count +0x2B0; DYN_UnColAdd
    // / Remove): added at the end (0x74D940), removed by moving the last one into its place
    // (0x74E4B0), tested by the broadphase's pairs (0x74F610 in 0x7B8F60). Here the objects' keys:
    // the collision objects are the scene's (cob::Instance::objectKey).
    void unColAdd(u32 objectKey);
    void unColRemove(u32 objectKey);
    bool unCol(u32 objectKey) const;

    // Reports of the last apply (kept reports, newest first; DYN_ReportGet* 0x7BA2E0).
    bool hasGroundReport() const { return (reportFlags_ & kGround) != 0; }
    bool hasWallReport() const { return (reportFlags_ & kWall) != 0; }
    struct Report {  // DYN_tt_Report_ (0xE8 bytes, built by 0x7BBF60)
        u32 flags = 0;              // +0xD0 field 200: kWall / kGround and the contact bits
        Gear::Vec3 point;           // +0x04 field 3: the contact point (world)
        Gear::Vec3 speed;           // +0x10 field 4: the speed when it was built
        Gear::Vec3 responseNormal;  // +0xAC field 0: normalize(centre − contact) for spheres
        Gear::Vec3 triangleNormal;  // +0xB8 field 1
        i32 material = -1;          // field 201: the layer-0 game material id
        i32 soundMaterial = -1;     // field 202: the layer-1 sound material id (m_soundId)
        u32 zdm = 0;                // +0xD4 field 207
        const void* cob = nullptr;  // +0x00 field 206: the cob::Instance

        // Also mirrored:
        f32 distance = 0;           // +0xC4: how far the centre moved to the contact (minus the 1 mm skin)
        u32 element = 0, triangle = 0;  // +0xCC, +0xC8
        LyN::Math::TrMatrix matrix;       // +0x1C: the object's transform at the contact (position +0x9C)
        const LyN::CollisionObject::GameMaterial* gmat0 = nullptr;  // +0xD8
        const LyN::CollisionObject::GameMaterial* gmat1 = nullptr;  // +0xDC
        bool taken = false;         // +0xE0
        i32 link = -1;              // +0xE4: the previous kept report
    };

    // The n-th kept report whose flags match typeMask, counting back from the newest; null if none.
    const Report* report(u32 n, u32 typeMask) const;

    // Every kept report of the last apply, oldest first (for tools).
    std::vector<const Report*> keptReports() const;

    // --- The modifier's apply (0x74DA20 -> DYN::BasicApply, 0x7BEC80): integrates and collides,
    // once per frame with the frame dt. `owner` is the object's world matrix, moved in place.
    // `world` may be null (no collision objects). The sweep starts from the old transform, which
    // apply leaves as it found it.
    void apply(f32 dt, Gear::Mat4& owner, const LyN::CollisionObject::World* world, ObjectLayer* objects = nullptr);

    // The end of the frame (the world's 0x610BE0, after every object's update): the old transform
    // becomes the owner's current one. Call it once per frame after apply and after anything else
    // that moved or turned the owner (the player's body turns after its DYN applies).
    void frameEnd(const Gear::Mat4& owner);

    // The owner was placed rather than moved (OBJ_PosSetCut): the next apply sweeps from where it
    // is then, not from where the last apply left it.
    void cut() { hasOld_ = false; }

    // The owner's old transform's position (0x633B20 +0x80, OBJ_OldPosGet); false before the first
    // frame's end or after a cut.
    bool oldPosition(Gear::Vec3& out) const {
        if (!hasOld_) return false;
        out = old_.t;
        return true;
    }

    // How many collision passes (Collide calls after the pre-pass) the last apply ran.
    u32 lastIterations() const { return lastIterations_; }

private:
    struct Owner;

    // The pieces of BasicApply, named as in JD4.
    const Report* collide(Owner& o, bool prePass, u32 iteration, bool& stop, u32& colFlags);
    void collideCandidates(Owner& o, bool prePass, u32 iteration, u32& colFlags);
    void collideCob(Owner& o, const LyN::CollisionObject::Instance& cob, bool prePass, u32& colFlags);
    void computeShapeGlobalVars(Owner& o, u32 zdm, const LyN::CollisionObject::Instance& cob);
    void collideShapeWithCob(u32 zdm, u32& colFlags);
    void collideOctreeNode(u32 zdm, u16 node, u32& colFlags);
    void collideOctreeLeaf(u32 zdm, u16 node, u32& colFlags);
    void testAndCollideTriangle(u32 zdm, u32 element, u32 triangle, Gear::Vec3 lo, Gear::Vec3 hi, u32& colFlags);
    void collideSphereTriangle(u32 zdm, u32 element, u32 triangle, Gear::Vec3 faceNormal, u32& colFlags);
    bool buildReport(Report& rep, u32 zdm, Gear::Vec3 contact, Gear::Vec3& newCenter, Gear::Vec3 faceNormal,
                     u32 triangle, u32 element, f32 distance, u32& localFlags);
    void pushReport(const Report& rep);
    void updateLinearSpeedAfterCollision(const Report& rep);
    void initReportList();

    std::vector<Zdm> zdms_;
    u8 recCount_ = 5;
    f32 wallCos_ = 0.5f;
    f32 maxStep_ = 0;
    bool controlZ_ = false;
    u32 flags_ = 0;
    u32 crossable_ = 0;
    f32 mass_ = 1;
    f32 minSpeed_ = 0, minTraction_ = 0, timeToStop_ = 1;
    f32 stopTimer_ = 0;  // +0x2D4, the friction model's timer
    Gear::Vec3 friction_, gravity_{0, 0, -9.81f}, traction_, speed_;
    u32 reportFlags_ = 0;  // +0x40

    // The report array (+0x30) and its counters.
    std::vector<Report> reports_;
    u32 reportCount_ = 0;   // +0x34
    u32 passFirst_ = 0;     // +0x38: first report of this pass
    i32 firstKept_ = -1;    // +0x44
    i32 lastKept_ = -1;     // +0x48
    u32 keptCount_ = 0;     // +0x4C
    bool groundLatch_ = false;  // +0x310: a ground report was taken in this apply

    // The owner's old transform (0x633B20): frameEnd's, the world's 0x610BE0 after the frame.
    LyN::Math::TrMatrix old_;
    bool hasOld_ = false;
    f32 frameDt_ = 0;  // the frame's dt (DAT_00D93A64), which the friction model's timer adds
    u32 lastIterations_ = 0;
    const LyN::CollisionObject::World* world_ = nullptr;
    ObjectLayer* objects_ = nullptr;  // during apply
    std::vector<u32> unCol_;  // +0x2AC / +0x2B0

    // The per-shape sweep in COB space (dyn+0x58..0xA4, 0x1C8, 0x138, 0x258..0x264)
    struct Sweep {
        Gear::Vec3 newCenter;   // +0x58: the ZDM's centre at the current transform
        Gear::Vec3 oldCenter;   // +0x64: at the old transform
        Gear::Vec3 mid;         // +0x70: the swept box's centre
        Gear::Vec3 disp;        // +0x7C: new − old
        Gear::Vec3 dir;         // +0x88: normalised disp (0 when there's none)
        f32 length = 0;         // +0x94
        f32 worldRadius = 0;    // +0x98
        f32 radius = 0;         // +0x9C: in COB space
        f32 half = 0;           // +0xA0: the swept box's half size
        const LyN::CollisionObject::Instance* cob = nullptr;  // +0xA4
        LyN::Math::TrMatrix cobMatrix;   // +0x1C8
        LyN::Math::TrMatrix cobInverse;  // +0x138
        Gear::Vec3 sphereCenter;   // +0x258: the sphere tested (the old centre)
        f32 sphereRadius = 0;      // +0x264
    } sweep_;
    Owner* owner_ = nullptr;  // during apply
    std::vector<u32> visited_;  // the octree walk's per-triangle bitset (DAT_00D93CB0 + 0x308)
};

}  // namespace LyN::Dynamics
