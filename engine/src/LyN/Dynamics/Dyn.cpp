// DYN: the character controller (docs/formats/physics.md, section 2), transcribed from ZOMBI.exe
// function by function (addresses below) with its operation order: built with -ffp-contract=off
// so every product and sum rounds on its own like the exe's SSE code.
#include "Dynamics/Dyn.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "CollisionObject/COB.h"
#include "CollisionObject/Reaper.h"
#include "Gear/Logging/Log.h"
#include "Math/Wml.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Dynamics {

using Gear::Vec3;

namespace {

constexpr f32 kSkin = 0.001f;           // 0x3A83126F: contact skin, rest tolerance
constexpr f32 kFar = 3.402822e+38f;     // the selection's starting distance
constexpr f32 kTMax = 3.4028222e+38f;   // 0x7F7FFFF8, the sweep's tMax

Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(Vec3 v, f32 s) { return {v.x * s, v.y * s, v.z * s}; }

// expf as __libm_sse2_expf (0xAA20D8): through double, which rounds to the nearest float. The exe's
// own expf could differ in the last bit for some inputs (docs/formats/physics.md).
f32 expF(f32 x) { return f32(std::exp(f64(x))); }

// 0x7C0BB0 ComputeSumOfForces: mass·gravity + traction.
Vec3 sumOfForces(f32 mass, Vec3 gravity, Vec3 traction) {
    Vec3 f{gravity.x * mass, gravity.y * mass, gravity.z * mass};
    return {f.x + traction.x, f.y + traction.y, f.z + traction.z};
}

// 0x7BEB00: per axis a / k, 0 where k is 0.
Vec3 divPerAxis(Vec3 a, Vec3 k) {
    return {k.x == 0 ? 0.0f : a.x / k.x, k.y == 0 ? 0.0f : a.y / k.y, k.z == 0 ? 0.0f : a.z / k.z};
}

void warnLocalFrame() {
    static bool once = false;
    if (!once)
        LOG_WARN("DYN flag 2 (integrate in the object's frame) isn't implemented; integrating in the world frame");
    once = true;
}

// 0x7C0850 ComputeSpeedAfterDt, per axis: F/k + (v0 − F/k)·e^(−k·dt/m), or v0 + F/m·dt when k is 0.
void speedAfterDt(f32 dt, Vec3 v0, f32 mass, Vec3 k, Vec3 gravity, Vec3 traction, Vec3& out, u32 flags) {
    if (flags & flag::Kinematic) return;
    if (flags & flag::LocalFrame) warnLocalFrame();
    const Vec3 f = sumOfForces(mass, gravity, traction);
    const Vec3 fk = divPerAxis(f, k);
    const Vec3 diff = sub(fk, v0);

    auto axis = [&](f32 kk, f32 ff, f32 fkk, f32 d, f32 v) {
        if (kk == 0) return (ff / mass) * dt + v;
        const f32 e = expF((-kk * dt) / mass);
        return fkk - d * e;
    };

    const f32 x = axis(k.x, f.x, fk.x, diff.x, v0.x);
    const f32 y = axis(k.y, f.y, fk.y, diff.y, v0.y);
    const f32 z = axis(k.z, f.z, fk.z, diff.z, v0.z);

    if (flags & flag::ZOnly) {
        out.z = z;
    } else {
        out = {x, y, z};
    }
}

// 0x7C03A0 ComputePosAfterDt, per axis: p0 + F/k·dt + (m/k)(e − 1)(F/k − v0), or
// p0 + v0·dt + F·dt²/2m when k is 0; p0 + v0·dt when kinematic.
Vec3 posAfterDt(f32 dt, Vec3 p0, Vec3 v0, f32 mass, Vec3 k, Vec3 gravity, Vec3 traction, u32 flags) {
    if (flags & flag::Kinematic) return add(p0, scale(v0, dt));
    if (flags & flag::LocalFrame) warnLocalFrame();
    const Vec3 f = sumOfForces(mass, gravity, traction);
    auto axis = [&](f32 kk, f32 ff, f32 v, f32& a, f32& b) {
        if (kk == 0) {
            a = ((dt * dt) / (mass * 2.0f)) * ff;
            b = v * dt;
        } else {
            const f32 e = expF((-kk * dt) / mass);
            a = (dt / kk) * ff;
            b = (((e - 1.0f) * mass) / kk) * ((1.0f / kk) * ff - v);
        }
    };

    Vec3 a, b;
    axis(k.x, f.x, v0.x, a.x, b.x);
    axis(k.y, f.y, v0.y, a.y, b.y);
    axis(k.z, f.z, v0.z, a.z, b.z);

    return add(add(p0, a), b);
}

// 0xBBA470: the box [mn, mx] against the point c inflated by h, by the sign bits of the six
// differences (a −0 counts as negative).
bool boxTouches(Vec3 c, f32 h, Vec3 mn, Vec3 mx) {
    const f32 d[6] = {c.x - (mn.x - h), c.y - (mn.y - h), c.z - (mn.z - h),
                      (mx.x + h) - c.x, (mx.y + h) - c.y, (mx.z + h) - c.z};
    u32 bits = 0;

    for (f32 v : d) {
        u32 u;
        std::memcpy(&u, &v, 4);
        bits |= u;
    }

    return (bits & 0x80000000u) == 0;
}

// 0x5121C0 / 0x512120: an octree node's box corner.
Vec3 nodeCorner(const LyN::K3D::Octree& o, const u8 q[3]) {
    constexpr f32 k = 0.0039215689f;  // 0x3B808081
    return {(o.max.x - o.min.x) * (f32(q[0]) * k) + o.min.x, (o.max.y - o.min.y) * (f32(q[1]) * k) + o.min.y,
            (o.max.z - o.min.z) * (f32(q[2]) * k) + o.min.z};
}

f32 maxOf3(Vec3 s) {
    const f32 m = s.x - s.y < 0 ? s.y : s.x;
    return m - s.z < 0 ? s.z : m;
}

}  // namespace

// The owner object's transforms during an apply (obj+0x74 and its old block).
struct Dyn::Owner {
    LyN::Math::TrMatrix cur;
    LyN::Math::TrMatrix old;
    bool hasFather = false;  // a hierarchy with a father at the apply's start (0x7BEC80)
};

Dyn::Dyn() = default;

Dyn Dyn::load(const LyN::Resource::Resource& resource) {
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECC80): magic, version (3: two more bytes), flags, type, id, prefab key
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError(".dyn: no modifier header");
    const u16 mdfVersion = r.readU16();
    if (mdfVersion == 3) r.skip(2);
    r.skip(4 + 2 + 2 + 4);
    const u32 v = resource.version();
    Dyn d;
    if (v >= 1) r.skip(4);
    d.recCount_ = r.readU8();
    r.skip(16);
    d.wallCos_ = r.readF32();
    if (v >= 2) d.maxStep_ = r.readF32();
    r.skip(8);
    const u32 n = v >= 3 ? r.readU32() : 1;
    auto vec3 = [&] {
        Gear::Vec3 p;
        p.x = r.readF32();
        p.y = r.readF32();
        p.z = r.readF32();

        return p;
    };

    for (u32 i = 0; i < n; i++) {
        Zdm z;
        z.type = Zdm::Type(r.readU8());
        z.flags = r.readU8();
        switch (z.type) {
            case Zdm::kSphere:  // 0x548850
                z.radius = r.readF32();
                z.center = vec3();
                r.skip(4);
                break;
            case Zdm::kBox:  // 0x548740
                z.min = vec3();
                z.max = vec3();
                z.center = vec3();
                r.skip(4);

                break;
            case Zdm::kEllipsoid:  // 0x7B8E60
                z.radii = vec3();
                z.center = vec3();
                z.ellipsoidFlags = r.readU32();
                break;
            default:
                throw Gear::LoadError(Gear::format(".dyn: shape type %u", unsigned(z.type)));
        }

        d.zdms_.push_back(z);
    }

    if (v >= 4) d.controlZ_ = r.readU32() != 0;
    return d;
}

// 0x750080 through the kept list (+0x48, linked by +0xE4), newest first.
const Dyn::Report* Dyn::report(u32 n, u32 typeMask) const {
    for (i32 i = lastKept_; i != -1; i = reports_[size_t(i)].link) {
        const Report& r = reports_[size_t(i)];
        if ((r.flags & typeMask) && n-- == 0) return &r;
    }

    return nullptr;
}

std::vector<const Dyn::Report*> Dyn::keptReports() const {
    std::vector<const Report*> out;
    for (i32 i = lastKept_; i != -1; i = reports_[size_t(i)].link) out.insert(out.begin(), &reports_[size_t(i)]);
    return out;
}

// 0x74DDC0 InitReportList.
void Dyn::initReportList() {
    reportCount_ = 0;
    passFirst_ = 0;
    firstKept_ = -1;
    lastKept_ = -1;
    keptCount_ = 0;
    reportFlags_ &= ~3u;
}

// 0x74FFA0: append (the array grows by 10; slots are reused after InitReportList).
void Dyn::pushReport(const Report& rep) {
    if (reportCount_ >= reports_.size()) reports_.resize(reportCount_ + 10);
    reports_[reportCount_++] = rep;
}

// 0x7BEC80 DYN::BasicApply.
void Dyn::apply(f32 dt, Gear::Mat4& ownerMatrix, const LyN::CollisionObject::World* world, ObjectLayer* objects) {
    Owner o;
    o.hasFather = objects && objects->hasFather();
    objects_ = objects;
    o.cur = LyN::Math::TrMatrix::fromMat4(ownerMatrix);
    if (!hasOld_) {
        old_ = o.cur;
        hasOld_ = true;
    }

    o.old = old_;
    owner_ = &o;
    world_ = world;
    frameDt_ = dt;

    groundLatch_ = false;                        // +0x310
    const bool hasFather = o.hasFather;

    // The report state before the pre-pass, which the resting shortcut puts back
    const u32 savedCount = reportCount_, savedFlags = reportFlags_, savedFirst = passFirst_, savedKept = keptCount_;
    const i32 savedFirstKept = firstKept_, savedLastKept = lastKept_;
    const LyN::Math::TrMatrix startCur = o.cur;        // [EBP-0x2CC]
    const LyN::Math::TrMatrix startOld = o.old;        // [EBP-0x35C]
    Vec3 v0 = speed_;                            // local_40
    bool stop = false;
    u32 colFlags = 0;
    const Report* rep = collide(o, true, 0, stop, colFlags);
    const bool prePassReport = rep != nullptr;

    speedAfterDt(frameDt_, v0, mass_, friction_, gravity_, traction_, speed_, flags_);
    const Vec3 speedAfter = speed_;              // local_1E8
    flags_ &= ~flag::ZOnly;
    f32 dtLeft = frameDt_;                       // local_10
    const bool stopOnReverse = (flags_ & flag::StopOnReverse) != 0;
    flags_ &= 0xEFFFFDFFu;                       // clears 0x200 and 0x10000000
    Vec3 lastDisp{0, 0, 0};                      // local_B0 (DAT_00DB932C, zero)
    f32 moveLen = 0;                             // local_30
    bool first = true;                           // local_94
    i32 lastRep = -1;                            // local_2C
    i32 repIndex = -1;                           // local_C's index
    Vec3 disp;                                   // local_28
    u32 i = 0;

    lastIterations_ = 0;
    auto restoreRotation = [&] {                 // 0x62FA40 with the start rotation
        std::memcpy(o.cur.r, startCur.r, sizeof(o.cur.r));
        if (!o.cur.scaled()) std::memcpy(o.cur.m, o.cur.r, sizeof(o.cur.m));
    };

    for (; i < recCount_; i++) {
        if (!first) {
            disp = scale(v0, dtLeft);
            o.cur.t = add(disp, o.cur.t);
        } else {
            o.cur.t = posAfterDt(dtLeft, o.cur.t, v0, mass_, friction_, gravity_, traction_, flags_);
            first = false;
            disp = sub(o.cur.t, o.old.t);
            lastDisp = disp;
        }

        if (i == 0 && !(flags_ & flag::SkipRest)) {
            // Resting: on the ground and moving only along gravity (within 1 mm): stay
            if ((flags_ & flag::OnGround) && !(flags_ & flag::AlwaysCollide) &&
                !LyN::Math::isNearZero(gravity_, kSkin) && !stop && !prePassReport) {
                const Vec3 g = LyN::Math::normalized(gravity_);
                const f32 d = (g.x * disp.x + g.y * disp.y) + g.z * disp.z;
                if (0 < d) {
                    const Vec3 along = scale(g, d);
                    const Vec3 lateral = sub(disp, along);
                    if (std::fabs(lateral.x) < kSkin && std::fabs(lateral.y) < kSkin && std::fabs(lateral.z) < kSkin) {
                        flags_ |= flag::Resting;
                        o.cur.t = startCur.t;
                        speed_ = {0, 0, 0};
                        reportCount_ = savedCount;
                        reportFlags_ = savedFlags;
                        passFirst_ = savedFirst;
                        firstKept_ = savedFirstKept;
                        lastKept_ = savedLastKept;
                        keptCount_ = savedKept;

                        // 0x74DC30 drops the reports of dying COBs: none die here
                        lastIterations_ = 0;
                        ownerMatrix = o.cur.toMat4();
                        owner_ = nullptr;  // (the old transform is untouched: frameEnd sets it)

                        return;
                    }
                }
            }

            flags_ &= ~flag::Resting;
            flags_ &= ~flag::OnGround;
        }

        // A tiny move: every enabled shape moved less than 0.03·dt: back to the old transform, stop
        bool tiny = false;
        if (!(flags_ & flag::SkipRest)) {
            for (const Zdm& z : zdms_) {
                if (z.flags & 2) continue;
                tiny = true;
                const Vec3 oldC = LyN::Math::mulPoint(o.old, z.center);
                const Vec3 newC = LyN::Math::mulPoint(o.cur, z.center);
                moveLen = std::sqrt(LyN::Math::lengthSq(sub(newC, oldC)));
                if (frameDt_ * 0.03f < moveLen || (flags_ & flag::AlwaysCollide)) {
                    tiny = false;
                    break;
                }
            }
        }

        if (tiny) {
            o.cur = o.old;
            if (!groundLatch_) restoreRotation();
            break;
        }

        rep = collide(o, false, i, stop, colFlags);
        lastIterations_++;
        repIndex = rep ? i32(rep - reports_.data()) : -1;
        if (stop) break;
        if (!rep) {
            if (!hasFather || i != 0) break;
            speed_ = speedAfter;
            o.old.t = startCur.t;
            o.cur.t = startCur.t;
            first = true;

            continue;
        }

        const f32 vzBefore = speed_.z;  // local_50
        if (!(rep->flags & contact::Embedded)) {
            lastRep = repIndex;
            const f32 inv = 1.0f / dtLeft;
            speed_ = scale(disp, inv);
            const f32 moved = std::sqrt(LyN::Math::lengthSq(sub(o.cur.t, o.old.t)));
            if (moved != 0 && moveLen != 0) dtLeft = dtLeft - (moved / moveLen) * dtLeft;
            v0 = speed_;
            updateLinearSpeedAfterCollision(*rep);
            if (controlZ_ && 0 < speed_.z && vzBefore < speed_.z && (rep->flags & kWall)) speed_.z = vzBefore;
            if (stopOnReverse && (speed_.x * lastDisp.x + speed_.y * lastDisp.y) + speed_.z * lastDisp.z <= 0) {
                speed_ = {0, 0, 0};
                break;
            }
        }

        v0 = speed_;
        o.old = o.cur;  // 0x62FA10: the next pass sweeps from here
        if (!groundLatch_) restoreRotation();
    }

    if (i == recCount_) {
        if (lastRep == -1) {
            flags_ |= flag::IterationsExhausted;
            o.cur = startOld;
        } else if (repIndex != lastRep) {
            o.cur = reports_[size_t(lastRep)].matrix;
        }
    }

    o.old = startOld;  // 0x62FA10: the old transform is the frame's start again (old_ is untouched)
    ownerMatrix = o.cur.toMat4();
    owner_ = nullptr;
}

void Dyn::frameEnd(const Gear::Mat4& ownerMatrix) {
    // The world's 0x610BE0, after every object's update and the apply pass: old := current, with
    // whatever moved or turned the owner after its DYN applied.
    old_ = LyN::Math::TrMatrix::fromMat4(ownerMatrix);
    hasOld_ = true;
}

// 0x7BE260 DYN::Collide: gathers this pass's contacts and takes one.
const Dyn::Report* Dyn::collide(Owner& o, bool prePass, u32 iteration, bool& stop, u32& colFlags) {
    const Vec3 saved = o.old.t;  // local_30
    stop = false;
    colFlags = 0;
    if (!prePass) {
        passFirst_ = reportCount_;
    } else {
        initReportList();
    }

    collideCandidates(o, prePass, iteration, colFlags);
    if (reportCount_ == passFirst_) {
        if (prePass) o.old.t = saved;
        return nullptr;
    }

    i32 best = -1;
    f32 bestDist = kFar;  // local_1C: distance of the report's position from the old one
    auto dist = [&](const Report& r) { return std::sqrt(LyN::Math::lengthSq(sub(r.matrix.t, saved))); };

    if (!(colFlags & 1)) {
        f32 bestT = kFar;  // local_24
        for (u32 c = passFirst_; c < reportCount_; c++) {
            const Report& r = reports_[c];
            if (r.flags & contact::BackFace) continue;
            const f32 d = dist(r);
            const f32 t = r.distance;
            const bool bestEdge = best != -1 && (reports_[size_t(best)].flags & contact::Edge);

            if (!bestEdge) {
                if (best == -1 || !(r.flags & contact::Edge)) {
                    if (t < bestT) best = i32(c), bestT = t, bestDist = d;
                } else if (t < bestT - kSkin) {
                    best = i32(c), bestT = t, bestDist = d;
                }
            } else if (t - kSkin < bestT && d < bestDist) {
                best = i32(c), bestT = t, bestDist = d;
            }
        }
    } else {
        for (u32 c = passFirst_; c < reportCount_; c++) {
            const Report& r = reports_[c];
            if (!(r.flags & contact::Embedded)) continue;
            const f32 d = dist(r);
            if (d < bestDist) best = i32(c), bestDist = d;
        }
    }

    if (best == -1 && (colFlags & 4)) {
        for (u32 c = passFirst_; c < reportCount_; c++) {
            const Report& r = reports_[c];
            if (!(r.flags & contact::BackFace)) continue;
            const f32 d = dist(r);
            if (d < bestDist) best = i32(c), bestDist = d;
        }
    }

    if (best == -1) {
        stop = true;
        o.cur.t = saved;
        return nullptr;
    }

    Report& r = reports_[size_t(best)];
    o.cur = r.matrix;  // 0x62F880
    if (r.flags & kGround) groundLatch_ = true;
    r.taken = true;
    if (!(r.flags & kWall)) {
        reportFlags_ |= kGround;
        flags_ |= flag::OnGround;

        // A COB whose modifier has 0x20000 takes the character as its child (a lift, a secret
        // door); any other COB drops the father (docs/formats/physics.md, 2.4)
        const auto* inst = static_cast<const LyN::CollisionObject::Instance*>(r.cob);
        if (objects_ && inst) objects_->groundOn(*inst, (inst->cob.mdfFlags & 0x20000) != 0);
    } else {
        reportFlags_ |= kWall;
        if (prePass) o.cur.t = {o.cur.t.x, o.cur.t.y, saved.z};
    }

    if (prePass) o.old = r.matrix;
    keptCount_++;
    if (lastKept_ == -1) {
        lastKept_ = firstKept_ = best;
        r.link = -1;
    } else {
        r.link = lastKept_;
        lastKept_ = best;
    }

    return &r;
}

// 0x7B8F60: the COBs the DYN's broadphase pairs it with. The game reads the pairs of its
// sweep-and-prune reference; here, every COB whose world box overlaps the shapes' spheres at the
// old and current transforms (a superset of the pairs; the triangle tests decide).
void Dyn::collideCandidates(Owner& o, bool prePass, u32 iteration, u32& colFlags) {
    if (!world_ || zdms_.empty()) return;
    Vec3 lo{kFar, kFar, kFar}, hi{-kFar, -kFar, -kFar};
    for (const Zdm& z : zdms_) {
        f32 r = z.type == Zdm::kSphere ? z.radius : z.type == Zdm::kEllipsoid ? maxOf3(z.radii) : 0;
        if (z.type == Zdm::kBox) r = std::sqrt(LyN::Math::lengthSq(scale(sub(z.max, z.min), 0.5f)));
        if (o.cur.scaled() && !(z.flags & 1)) r *= maxOf3(LyN::Math::scaleOf(o.cur));
        r += 0.01f;
        for (const LyN::Math::TrMatrix* m : {&o.cur, &o.old}) {
            const Vec3 c = LyN::Math::mulPoint(*m, z.center);
            lo = {std::min(lo.x, c.x - r), std::min(lo.y, c.y - r), std::min(lo.z, c.z - r)};
            hi = {std::max(hi.x, c.x + r), std::max(hi.y, c.y + r), std::max(hi.z, c.z + r)};
        }
    }

    std::vector<const LyN::CollisionObject::Instance*> candidates;
    world_->query(lo, hi, candidates);
    for (const LyN::CollisionObject::Instance* inst : candidates) {
        // The pair filter: an active object, an applied modifier of type 0 whose object isn't in
        // the DYN's list (DYN_UnColAdd, 0x74F610); the father's COB only from the second pass
        if (!inst->active || !(inst->cob.mdfFlags & 2) || inst->cob.type != 0 || unCol(inst->objectKey)) continue;
        if (objects_ && !objects_->inRange(*inst)) continue;
        if (objects_ && objects_->isFather(*inst) && (prePass || iteration == 0)) continue;
        collideCob(o, *inst, prePass, colFlags);
    }
}

void Dyn::unColAdd(u32 objectKey) {
    // 0x74D940 (the array grows by 5)
    if (objectKey) unCol_.push_back(objectKey);
}

void Dyn::unColRemove(u32 objectKey) {
    // 0x74E4B0: the first match, the last entry moved into its place
    if (!objectKey) return;
    for (size_t i = 0; i < unCol_.size(); i++) {
        if (unCol_[i] != objectKey) continue;
        if (i != unCol_.size() - 1) unCol_[i] = unCol_.back();
        unCol_.pop_back();
        return;
    }
}

bool Dyn::unCol(u32 objectKey) const {
    // 0x74F610
    if (!objectKey) return false;
    for (u32 k : unCol_)
        if (k == objectKey) return true;

    return false;
}

// 0x7BAD20.
void Dyn::collideCob(Owner& o, const LyN::CollisionObject::Instance& inst, bool prePass, u32& colFlags) {
    if (!prePass) {
        // Every shape up to the first disabled one: a disabled shape ends the loop (the exe's
        // `while (i < n && !(flags & 2))`; known-bugs.md)
        for (u32 j = 0; j < zdms_.size() && !(zdms_[j].flags & 2); j++) {
            computeShapeGlobalVars(o, j, inst);
            collideShapeWithCob(j, colFlags);
        }

        return;
    }

    // The pre-pass: carry the character from the COB's old transform to its current one; collide
    // from there if that moves it more than 1 mm (doors pushing the player)
    const Vec3 d = sub(o.cur.t, inst.oldMatrix.t);
    const Vec3 local = LyN::Math::mulVector(LyN::Math::invert(inst.oldMatrix), d);  // 0xB65330
    const Vec3 carried = add(LyN::Math::mulVector(inst.matrix, local), inst.matrix.t);

    if (!LyN::Math::isNear(carried, o.cur.t, kSkin)) {
        o.old.t = carried;
        collideCob(o, inst, false, colFlags);
    }
}

// 0x7B90F0 ComputeShapeGlobalVars: the shape's old and new centres in the COB's space, the sweep
// and the swept cube.
void Dyn::computeShapeGlobalVars(Owner& o, u32 j, const LyN::CollisionObject::Instance& inst) {
    Sweep& s = sweep_;
    if (j == 0) {
        s.cobMatrix = inst.matrix;                                      // +0x1C8
        if (!LyN::Math::uniformScale(s.cobMatrix)) LyN::Math::dropScale(s.cobMatrix);
        s.cobInverse = LyN::Math::invert(s.cobMatrix);                        // +0x138
        s.cob = &inst;                                                  // +0xA4
    }

    const Zdm& z = zdms_[j];
    Vec3 c = z.center;
    f32 r = 0;

    if (z.type == Zdm::kSphere) {
        r = z.radius;
    } else if (z.type == Zdm::kEllipsoid) {
        r = maxOf3(z.radii);
    } else {
        // Box: the centre of its box and half its diagonal (not used by any shipped .dyn)
        c = add(scale(add(z.min, z.max), 0.5f), z.center);
        r = std::sqrt(LyN::Math::lengthSq(scale(sub(z.max, z.min), 0.5f)));
    }

    s.worldRadius = r;
    if (!(z.flags & 1) && o.cur.scaled()) s.worldRadius = s.worldRadius * maxOf3(LyN::Math::scaleOf(o.cur));
    const Vec3 wNew = LyN::Math::mulPoint(o.cur, c);
    s.newCenter = LyN::Math::mulPoint(s.cobInverse, wNew);
    const Vec3 wOld = LyN::Math::mulPoint(o.old, c);
    s.oldCenter = LyN::Math::mulPoint(s.cobInverse, wOld);
    s.disp = sub(s.newCenter, s.oldCenter);
    s.length = std::sqrt(LyN::Math::lengthSq(s.disp));
    s.dir = LyN::Math::isZero(s.disp) ? Vec3{0, 0, 0} : LyN::Math::normalized(s.disp);
    s.mid = add(scale(sub(s.newCenter, s.oldCenter), 0.5f), s.oldCenter);
    s.half = LyN::Math::distance(s.mid, s.oldCenter);
    s.radius = s.worldRadius;
    if (s.cobMatrix.scaled()) s.radius = (1.0f / maxOf3(LyN::Math::scaleOf(s.cobMatrix))) * s.radius;
    s.half = s.half + s.radius;
    if (z.type == Zdm::kEllipsoid) {
        s.sphereCenter = {s.oldCenter.x / z.radii.x, s.oldCenter.y / z.radii.y, s.oldCenter.z / z.radii.z};
        s.sphereRadius = 1.0f;
    } else {
        s.sphereCenter = s.oldCenter;
        s.sphereRadius = s.radius;
    }
}

// 0x7BB470: one shape against one COB, by its octree or every triangle.
void Dyn::collideShapeWithCob(u32 j, u32& colFlags) {
    const LyN::CollisionObject::Instance& inst = *sweep_.cob;
    if (inst.cob.crossable & crossable_) return;  // a crossable COB for this DYN
    const Vec3 hi = {sweep_.mid.x + sweep_.half, sweep_.mid.y + sweep_.half, sweep_.mid.z + sweep_.half};  // 0x7BA230
    const Vec3 lo = {sweep_.mid.x - sweep_.half, sweep_.mid.y - sweep_.half, sweep_.mid.z - sweep_.half};
    const LyN::CollisionObject::Geometry& g = *inst.geometry;
    static const bool brute = Gear::switchGet("ZD_DYN_BRUTE") != nullptr;  // debugging: skip the octree

    if (g.octree.nodes.empty() || brute) {
        for (u32 e = 0; e < g.elements.size(); e++) {
            const LyN::CollisionObject::Geometry::Element& el = g.elements[e];
            if (el.normals.empty()) continue;
            for (u32 t = 0; t < el.triangles.size(); t++) {
                if (crossable_ && !g.materials.empty()) {
                    // The layer-0 material's crossable mask (0x737480; the 4-entry cache doesn't change the result)
                    const LyN::CollisionObject::GameMaterial& m =
                        LyN::CollisionObject::findMaterial(inst.gml.get(), g.materialId(0, e, t));
                    if (m.crossable & crossable_) continue;
                }

                testAndCollideTriangle(j, e, t, lo, hi, colFlags);
            }
        }

        return;
    }

    visited_.assign((g.triangleCount >> 5) + 1, 0);
    collideOctreeNode(j, 0, colFlags);
}

// 0x7BB370 ZDMCollideOctreeNodeRecursive.
void Dyn::collideOctreeNode(u32 j, u16 node, u32& colFlags) {
    const LyN::K3D::Octree& o = sweep_.cob->geometry->octree;
    if (node >= o.nodes.size()) return;
    const LyN::K3D::Octree::Node& n = o.nodes[node];
    const Vec3 mn = nodeCorner(o, n.qmin);
    const Vec3 mx = nodeCorner(o, n.qmax);

    if (mn.x == 4294967296.0f) return;  // 0xCA9538
    if (!boxTouches(sweep_.mid, sweep_.half, mn, mx)) return;
    collideOctreeLeaf(j, node, colFlags);
    const u32 kind = n.info & 3;
    const u16 count = kind == 1 ? 2 : kind == 2 ? 4 : kind == 3 ? 8 : 0;  // 0x512290
    const u16 firstChild = kind ? u16(n.info >> 2) : 0;

    for (u16 k = 0; k < count; k++) collideOctreeNode(j, u16(firstChild + k), colFlags);
}

// 0x7BB010 ZDMCollideOctreeNode: a leaf's triangles, each once per shape (the visited bitset).
void Dyn::collideOctreeLeaf(u32 j, u16 node, u32& colFlags) {
    const LyN::CollisionObject::Instance& inst = *sweep_.cob;
    if (inst.cob.crossable & crossable_) return;
    const Vec3 hi = {sweep_.mid.x + sweep_.half, sweep_.mid.y + sweep_.half, sweep_.mid.z + sweep_.half};
    const Vec3 lo = {sweep_.mid.x - sweep_.half, sweep_.mid.y - sweep_.half, sweep_.mid.z - sweep_.half};
    const LyN::CollisionObject::Geometry& g = *inst.geometry;

    for (const LyN::K3D::Octree::List& list : g.octree.nodes[node].lists) {
        const u32 e = list.element;
        if (e >= g.elements.size()) continue;
        const LyN::CollisionObject::Geometry::Element& el = g.elements[e];
        if (el.triangles.empty() || el.normals.empty()) continue;
        const u32 base = g.firstTriangle[e];
        for (u16 t : list.triangles) {
            if (t >= el.triangles.size()) continue;
            if (crossable_ && !g.materials.empty()) {
                const LyN::CollisionObject::GameMaterial& m =
                    LyN::CollisionObject::findMaterial(inst.gml.get(), g.materialId(0, e, t));
                if (m.crossable & crossable_) continue;
            }

            const u32 bit = base + t;
            if (visited_[bit >> 5] & (1u << (bit & 31))) continue;  // 0x7BE220
            visited_[bit >> 5] |= 1u << (bit & 31);  // 0x7BA600
            testAndCollideTriangle(j, e, t, lo, hi, colFlags);
        }
    }
}

// 0x7BA650 TestAndCollideTriangleIfNeeded: the back-face bit, the swept cube against the
// triangle's box, then the shape's test.
void Dyn::testAndCollideTriangle(u32 j, u32 e, u32 t, Vec3 lo, Vec3 hi, u32& colFlags) {
    const LyN::CollisionObject::Geometry& g = *sweep_.cob->geometry;
    const Vec3 n = g.normalSnapped(e, t);  // 0x7BA650 snaps the face normal in place, on its first test
    if (LyN::Math::isZero(n)) return;
    if (1e-7f < (n.x * sweep_.dir.x + n.y * sweep_.dir.y) + n.z * sweep_.dir.z) colFlags |= 4;
    const auto& tri = g.elements[e].triangles[t];
    const Vec3 a = g.points[tri[0]], b = g.points[tri[1]], c = g.points[tri[2]];
    auto maxOf = [](f32 pa, f32 pb, f32 pc) {
        f32 m = pb;
        if (0 <= pa - m) m = pa;
        return 0 <= m - pc ? m : pc;
    };

    auto minOf = [](f32 pa, f32 pb, f32 pc) {
        f32 m = pb;
        if (0 <= m - pa) m = pa;
        return 0 <= pc - m ? m : pc;
    };

    if (!(lo.x <= maxOf(a.x, b.x, c.x)) || !(minOf(a.x, b.x, c.x) <= hi.x)) return;
    if (!(lo.y <= maxOf(a.y, b.y, c.y)) || !(minOf(a.y, b.y, c.y) <= hi.y)) return;
    if (!(lo.z <= maxOf(a.z, b.z, c.z)) || !(minOf(a.z, b.z, c.z) <= hi.z)) return;
    switch (zdms_[j].type) {
        case Zdm::kSphere:
            collideSphereTriangle(j, e, t, n, colFlags);
            break;
        default: {
            // Boxes (0x7BB9F0) and ellipsoids (0x7BD2D0): no shipped .dyn uses them
            static bool once = false;
            if (!once) LOG_WARN("DYN box and ellipsoid shapes aren't implemented");
            once = true;

            break;
        }
    }
}

// 0x7BD850: the sphere swept against a triangle (Wml's FindIntersection, 0xBBA750), then the
// contact: the centre stops 1 mm short, or is pushed out (666: along the face normal to r + 1 mm;
// 667: along it until it clears the edge point).
void Dyn::collideSphereTriangle(u32 j, u32 e, u32 t, Vec3 faceNormal, u32& colFlags) {
    const LyN::CollisionObject::Geometry& g = *sweep_.cob->geometry;
    const auto& tri = g.elements[e].triangles[t];
    const Vec3 a = g.points[tri[0]], b = g.points[tri[1]], c = g.points[tri[2]];
    const LyN::Math::Wml::Triangle wt{a, sub(b, a), sub(c, a)};  // 0xBBA5B0
    const Vec3 velocity = scale(sweep_.dir, sweep_.length);  // 0x7B8F10
    const LyN::Math::Wml::Sphere sphere{sweep_.sphereCenter, sweep_.sphereRadius};
    f32 time = 0;
    int quantity = 0;
    Vec3 points[6];

    if (!LyN::Math::Wml::findIntersection(wt, {0, 0, 0}, sphere, velocity, time, kTMax, quantity, points)) return;
    if (!(time <= 1.0f)) return;
    if (0 < time && 0.001f > time) time = 0;
    f32 dist = time * sweep_.length;
    dist = dist - kSkin;
    u32 local = 0;
    Report rep;

    if (f32(quantity) == 666.0f) {
        local |= 1;
        const Vec3 p = points[0];
        Vec3 push = LyN::Math::normalized(faceNormal);
        push = scale(push, sweep_.sphereRadius + kSkin);
        Vec3 newCenter = add(p, push);
        if (buildReport(rep, j, p, newCenter, faceNormal, t, e, dist, local)) {
            colFlags |= local;
            rep.flags |= contact::Embedded;
            pushReport(rep);
        }
    } else if (f32(quantity) == 667.0f) {
        local |= 2;
        const Vec3 p = points[0];
        Vec3 d;
        if (dist == -1.0f) {  // never true in practice: dist is already t·len − 1 mm here (known-bugs.md)
            local |= 1;
            d = sub(p, sweep_.sphereCenter);
        } else {
            d = sub(p, sweep_.newCenter);
        }

        const Vec3 n = faceNormal;
        const f32 lenSq = LyN::Math::lengthSq(d);
        const f32 rr = sweep_.radius * sweep_.radius;
        const f32 nd = (d.x * n.x + d.y * n.y) + d.z * n.z;
        const f32 s = std::sqrt((nd * nd + rr) - lenSq) + nd;
        const Vec3 push = scale(n, s + kSkin);

        if (0 > s || !std::isfinite(f64(s))) return;
        Vec3 newCenter = add(dist == -1.0f ? sweep_.sphereCenter : sweep_.newCenter, push);
        if (buildReport(rep, j, p, newCenter, faceNormal, t, e, dist, local)) {
            colFlags |= local;
            rep.flags |= contact::Edge;
            pushReport(rep);
        }
    } else {
        Vec3 newCenter = add(scale(sweep_.dir, dist), sweep_.oldCenter);
        for (int k = 0; k < quantity; k++) {
            if (buildReport(rep, j, points[k], newCenter, faceNormal, t, e, dist, local)) {
                pushReport(rep);
                colFlags |= local;
            }
        }
    }
}

// 0x7BBF60 b_ComputeReport: the report in world space, ground or wall, the max-step test, and the
// object's transform at the contact.
bool Dyn::buildReport(Report& rep, u32 j, Vec3 contactPoint, Vec3& newCenter, Vec3 faceNormal, u32 t, u32 e,
                      f32 distance, u32& local) {
    const Sweep& s = sweep_;
    const LyN::CollisionObject::Instance& inst = *s.cob;
    rep = Report{};
    rep.cob = &inst;
    rep.triangleNormal = LyN::Math::normalized(LyN::Math::mulVector(s.cobMatrix, faceNormal));
    rep.point = LyN::Math::mulPoint(s.cobMatrix, contactPoint);
    rep.speed = speed_;
    Vec3 g = LyN::Math::isZero(gravity_) ? Vec3{0, 0, -1.0f} : LyN::Math::normalized(gravity_);
    const Vec3 up{-g.x, -g.y, -g.z};
    const f32 u = (up.x * rep.triangleNormal.x + up.y * rep.triangleNormal.y) + up.z * rep.triangleNormal.z;
    const Zdm& z = zdms_[j];

    if (!(z.flags & 4)) {
        rep.flags |= wallCos_ <= std::fabs(u) ? kGround : kWall;  // a ceiling counts as ground
    } else {
        if (wallCos_ <= u) return false;  // wall-only shape: floor-like contacts are dropped
        rep.flags |= kWall;
    }

    if ((rep.flags & kWall) && maxStep_ != 0) {
        // Max step: walk the COB's surface up from the contact (RAY_ReaperParamSetI(2, 1, 1),
        // RAY_ReaperParamSetF(3, r, 1), F0 = √(1 − MaxStep²)); a wall whose top is less than
        // MaxStep above the bottom of the sphere at its old centre is no wall
        LyN::CollisionObject::ReaperParams params;
        params.floorValue = 1;
        params.floorFlag = 1;
        params.maxHeight = s.worldRadius;
        params.maxHeightFlag = 1;
        const f32 k = 1.0f - maxStep_ * maxStep_;
        params.floorCos = std::sqrt(k);
        const Vec3 negN{-rep.triangleNormal.x, -rep.triangleNormal.y, -rep.triangleNormal.z};
        LyN::CollisionObject::ReaperResult result;
        LyN::CollisionObject::reaperStartOnDynCol(inst.matrix, rep.point, negN, up, *inst.geometry, e, t, params,
                                                  result);
        const f32 down = -s.worldRadius;
        const Vec3 lift{up.x * down, up.y * down, up.z * down};
        const Vec3 foot = add(LyN::Math::mulPoint(s.cobMatrix, s.oldCenter), lift);
        const Vec3 d = sub(result.point, foot);

        if ((d.x * up.x + d.y * up.y) + d.z * up.z < maxStep_) return false;
    }

    rep.triangle = t;
    rep.element = e;
    rep.zdm = j;
    rep.link = -1;
    rep.distance = distance;
    const LyN::CollisionObject::Geometry& geo = *inst.geometry;
    rep.gmat0 = &LyN::CollisionObject::findMaterial(inst.gml.get(), geo.materialId(0, e, t));
    rep.gmat1 = &LyN::CollisionObject::findMaterial(inst.gml2.get(), geo.materialId(1, e, t));
    rep.material = i32(rep.gmat0->id);
    rep.soundMaterial = i32(rep.gmat1->soundId);
    if (local & 1) rep.flags |= contact::Embedded;
    if (local & 2) rep.flags |= contact::Edge;
    if (local & 4) rep.flags |= contact::BackFace;
    bool rotate = false;
    if (!groundLatch_) {
        f32 along = 0;
        if (LyN::Math::lengthSq(speed_) != 0) {
            const Vec3 vd = LyN::Math::normalized(speed_);
            const Vec3 vl = LyN::Math::normalized(LyN::Math::mulVector(s.cobInverse, vd));
            along = (vl.x * s.dir.x + vl.y * s.dir.y) + vl.z * s.dir.z;
        }

        const Vec3 off = LyN::Math::mulVector(owner_->cur, z.center);
        rotate = !((std::fabs(off.x) <= 0.1f && std::fabs(off.y) <= 0.1f) || 0.99f <= along);
    }

    rep.matrix = owner_->cur;
    const Vec3 delta = sub(newCenter, s.oldCenter);
    if (rotate) {
        // A shape off the object's Z axis turns the object about it (0x7BBF60's other branch);
        // no shipped .dyn has one
        static bool once = false;
        if (!once) LOG_WARN("DYN shape off the object's axis: the contact's turn isn't implemented");
        once = true;
    }

    const f32 len = std::sqrt(LyN::Math::lengthSq(delta));
    if (!(0.001f < len) && !(rep.flags & contact::Embedded)) {
        newCenter = s.oldCenter;  // the caller's centre too
        rep.flags |= contact::NoMove;
        local |= 8;
        rep.matrix = owner_->old;
    } else {
        const Vec3 w = LyN::Math::mulVector(s.cobMatrix, delta);
        rep.matrix = owner_->old;
        rep.matrix.t = add(w, owner_->old.t);
    }

    if (z.type == Zdm::kBox) {
        rep.responseNormal = rep.triangleNormal;
        return true;
    }

    if (z.type != Zdm::kSphere && z.type != Zdm::kEllipsoid) return true;
    rep.responseNormal = LyN::Math::normalized(LyN::Math::mulVector(s.cobMatrix, sub(newCenter, contactPoint)));
    return true;
}

// 0x7C1B30 UpdateLinearSpeedAfterCollision: keep the tangential part × slide and the normal part
// × bounce; on the ground, slow contacts fade the slide over TimeToStop.
void Dyn::updateLinearSpeedAfterCollision(const Report& rep) {
    f32 slide = rep.gmat0 ? rep.gmat0->slide : 1.0f;
    const f32 bounce = rep.gmat0 ? rep.gmat0->bounce : 0.0f;
    const Vec3 n = (rep.flags & contact::Edge) ? rep.triangleNormal : rep.responseNormal;
    const f32 speedLen = std::sqrt(LyN::Math::lengthSq(speed_));

    if (!(rep.flags & kWall)) {
        const f32 tractionLen = std::sqrt(LyN::Math::lengthSq(traction_));
        if (minSpeed_ < speedLen || minTraction_ < tractionLen) {
            stopTimer_ = 0;
        } else {
            stopTimer_ = stopTimer_ + frameDt_;
            if (timeToStop_ < stopTimer_) stopTimer_ = timeToStop_;
            slide = ((timeToStop_ - stopTimer_) / timeToStop_) * slide;
        }
    }

    const f32 vn = -((n.x * speed_.x + n.y * speed_.y) + n.z * speed_.z);
    const f32 b = 0.0f <= vn ? bounce : 1.0f;
    const Vec3 nv{n.x * vn, n.y * vn, n.z * vn};
    const Vec3 tangential{speed_.x + nv.x, speed_.y + nv.y, speed_.z + nv.z};
    const Vec3 normalPart{nv.x * b, nv.y * b, nv.z * b};
    const Vec3 slid{tangential.x * slide, tangential.y * slide, tangential.z * slide};

    speed_ = {normalPart.x + slid.x, normalPart.y + slid.y, normalPart.z + slid.z};
}

}  // namespace LyN::Dynamics
