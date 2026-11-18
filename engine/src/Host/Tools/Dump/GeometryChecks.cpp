#include "Tools/Dump/GeometryChecks.h"


#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "EdgeAnimation/AnimationTrackList.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/Skeleton.h"
#include "K3D/Occluder/OccluderFile.h"
#include "K3D/Occluder/Occluder.h"
#include "K3D/Occluder/OccluderSelect.h"
#include "K3D/WorldVisuals.h"
#include "Input/Input.h"
#include "Camera/View.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleVolume.h"

// GeometryChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   edge_weights_check.cpp        (no class of its own)
//   occluder_check.cpp            (no class of its own)
//   render_sort_check.cpp         (no class of its own)
//   view_pointer_check.cpp        (no class of its own)
//   particle_follow_check.cpp     (no class of its own)
//   particle_volume_check.cpp     (no class of its own)

namespace Host::Tools {

// The per-joint weights of the first-person take-in animations (docs/formats/census.md 3): the two
// animations that carry them (MC1_FGH_W01_STD_Select_In AF000D40, MC1_FGH_W02_STD_Select_In 1A200E97)
// through the animation job. The expected matrices are computed here in double precision from the
// rules of 0xC2E3A0 (a joint weighed 0 is the skeleton's bind pose, 0xFF the pose's, any other the pose
// towards the bind pose by weight / 255) and of 0xC35410 (the blend's alpha rescaled by the two poses'
// weights).
namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

using Matrix = LyN::EdgeAnimation::Matrix;

struct Pose {
    double q[4], t[3], s[3];
};

Pose pose(const LyN::EdgeAnimation::JointPose& j) {
    return {{j.rotation.x, j.rotation.y, j.rotation.z, j.rotation.w},
            {j.translation[0], j.translation[1], j.translation[2]},
            {j.scale[0], j.scale[1], j.scale[2]}};
}

// 0xC2E3A0's matrix: rows X, Y, Z (scaled) from the normalised quaternion, T the translation
Matrix matrixOf(const Pose& p) {
    const double n = std::sqrt(p.q[0] * p.q[0] + p.q[1] * p.q[1] + p.q[2] * p.q[2] + p.q[3] * p.q[3]);
    const double x = p.q[0] / n, y = p.q[1] / n, z = p.q[2] / n, w = p.q[3] / n;
    const double m[16] = {p.s[0] * (1 - 2 * (y * y + z * z)),
                          p.s[0] * 2 * (x * y + z * w),
                          p.s[0] * 2 * (x * z - y * w),
                          0,
                          p.s[1] * 2 * (x * y - z * w),
                          p.s[1] * (1 - 2 * (x * x + z * z)),
                          p.s[1] * 2 * (y * z + x * w),
                          0,
                          p.s[2] * 2 * (x * z + y * w),
                          p.s[2] * 2 * (y * z - x * w),
                          p.s[2] * (1 - 2 * (x * x + y * y)),
                          0,
                          p.t[0],
                          p.t[1],
                          p.t[2],
                          1};
    Matrix out;

    for (int i = 0; i < 16; i++) out[i] = float(m[i]);
    return out;
}

// The pose towards the bind pose: the bind pose's coefficient first (0xC2E3A0's branch)
Pose towards(const Pose& pose, const Pose& bind, double t) {
    double b[4] = {bind.q[0], bind.q[1], bind.q[2], bind.q[3]};
    double d = b[0] * pose.q[0] + b[1] * pose.q[1] + b[2] * pose.q[2] + b[3] * pose.q[3];
    if (d < 0) {
        d = -d;
        for (double& v : b) v = -v;
    }

    double cb = 1 - t, cp = t;
    if (d < 0.999) {
        const double theta = std::acos(d);
        cb = std::sin((1 - t) * theta) / std::sin(theta);
        cp = std::sin(t * theta) / std::sin(theta);
    }

    Pose out;
    for (int i = 0; i < 4; i++) out.q[i] = pose.q[i] * cp + b[i] * cb;
    for (int i = 0; i < 3; i++) {
        out.t[i] = bind.t[i] + (pose.t[i] - bind.t[i]) * t;
        out.s[i] = bind.s[i] + (pose.s[i] - bind.s[i]) * t;
    }

    return out;
}

double distance(const Matrix& a, const Matrix& b) {
    double worst = 0;
    for (int i = 0; i < 16; i++) worst = std::max(worst, std::fabs(double(a[i]) - double(b[i])));
    return worst;
}

}  // namespace

int edgeWeightsCheck(const LyN::BigFile::Library& lib) {
    auto load = [&](u32 key) {
        auto bytes = lib.read(key);
        if (!bytes) {
            std::printf("FAIL  %08X: not in the archives\n", key);
            failures++;
            return LyN::EdgeAnimation::AnimationTrackList();
        }

        return LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes)));
    };

    auto bytes = lib.read(0x05D190B2);  // H_M_reg_Skelet.skn
    if (!bytes) {
        std::printf("FAIL  the skeleton isn't in the archives\n");
        return 1;
    }

    const LyN::Skeleton::Skeleton skeleton = LyN::Skeleton::Skeleton::load(LyN::Resource::Resource(std::move(*bytes)));
    const LyN::EdgeAnimation::Skeleton& edgeSkeleton = *skeleton.edge();
    const LyN::EdgeAnimation::AnimationTrackList weighted =
        load(0xAF000D40);   // MC1_FGH_W01_STD_Select_In: weights 0, 51, 153, 204, 255
    const LyN::EdgeAnimation::AnimationTrackList plain =
        load(0x0A1043C9);      // MC1_FGH_W02_STD_Select_In_Remigton770: none
    const std::span<const u8> weights = weighted.animation().jointWeights();

    expect(weighted.animation().hasJointWeights() && !plain.animation().hasJointWeights(),
           "AF000D40 has per-joint weights, 0A1043C9 (the same family) none");
    const u32 joints = edgeSkeleton.numJoints();
    expect(weights.size() >= joints, "the weights cover the skeleton's joints");

    size_t zero = 0, partial = 0, full = 0;
    for (u32 j = 0; j < joints; j++) (weights[j] == 0 ? zero : weights[j] == 255 ? full : partial)++;
    std::printf("      %u joints: %zu weighed 0, %zu between, %zu weighed 0xFF\n", joints, zero, partial, full);
    expect(zero > 0 && partial > 0 && full > 0, "all three kinds of joint are present");

    const f32 time = 0.3f;
    std::vector<LyN::EdgeAnimation::JointPose> raw;
    weighted.animation().evaluate(time, edgeSkeleton, raw);

    // 1. The weighted animation alone
    {
        const LyN::EdgeAnimation::Leaf leaf{&weighted.animation(), weighted.animation().headerSize(), 0, time};
        std::vector<LyN::EdgeAnimation::Matrix> local, owner;
        LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(&leaf, 1), edgeSkeleton,
                                     skeleton.parents(), local, owner);
        double worstZero = 0, worstFull = 0, worstPartial = 0;
        for (u32 j = 0; j < joints; j++) {
            const Pose bind = pose(edgeSkeleton.bindPose()[j]), p = pose(raw[j]);
            if (weights[j] == 0)
                worstZero = std::max(worstZero, distance(local[j], matrixOf(bind)));
            else if (weights[j] == 255)
                worstFull = std::max(worstFull, distance(local[j], matrixOf(p)));
            else
                worstPartial =
                    std::max(worstPartial, distance(local[j], matrixOf(towards(p, bind, weights[j] / 255.0))));
        }

        std::printf("      alone: largest matrix difference %.2g (weight 0), %.2g (0xFF), %.2g (between)\n", worstZero,
                    worstFull, worstPartial);
        expect(worstZero < 1e-5, "alone: a joint weighed 0 is the skeleton's bind pose");
        expect(worstFull < 1e-5, "alone: a joint weighed 0xFF is the animation's pose");
        expect(worstPartial < 2e-4, "alone: a joint weighed between is the pose towards the bind pose by weight / 255");
    }

    // 2. Blended with an animation without weights (the left, 0xFF everywhere) by alpha 0.5
    {
        const f32 alpha = 0.5f;
        const LyN::EdgeAnimation::Leaf leaves[2] = {
            {&plain.animation(), plain.animation().headerSize(), 0, time},
            {&weighted.animation(), weighted.animation().headerSize(), 0, time}};
        const LyN::EdgeAnimation::Branch branch{0, u16(LyN::EdgeAnimation::kLeaf | 0),
                                                u16(LyN::EdgeAnimation::kLeaf | 1), 0, alpha};
        std::vector<LyN::EdgeAnimation::Matrix> blended, owner, left;

        LyN::EdgeAnimation::evaluate(std::span<const LyN::EdgeAnimation::Branch>(&branch, 1), leaves, edgeSkeleton,
                                     skeleton.parents(), blended, owner);
        LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(leaves, 1), edgeSkeleton,
                                     skeleton.parents(), left, owner);
        std::vector<LyN::EdgeAnimation::JointPose> a;
        plain.animation().evaluate(time, edgeSkeleton, a);
        double worstLeft = 0, worstBlend = 0;
        size_t leftOnly = 0, blends = 0, towardsBind = 0;
        for (u32 j = 0; j < joints; j++) {
            if (weights[j] == 0) {
                // Weighed 0 on the right: the left joint, its weight 0xFF
                worstLeft = std::max(worstLeft, distance(blended[j], left[j]));
                leftOnly++;
                continue;
            }

            // Both weigh: alpha' = (fB * alpha) / max(1, fB) = fB * alpha (fB <= 1), the new weight
            // int((alpha' * fB + (1 - alpha') * 1) * 255) (0xFF unless fB is less than 1 and alpha > 0)
            const double fB = weights[j] / 255.0, ap = fB * alpha;
            const double fw = (ap * fB + (1 - ap)) * 255.0;
            const int w = int(fw > 255 ? 255 : fw);
            const Pose pa = pose(a[j]), pb = pose(raw[j]);

            // The blended joint (the slerp is Edge's: the engine's own function), then towards the bind pose
            const LyN::EdgeAnimation::Quat q =
                LyN::EdgeAnimation::slerp({float(pa.q[0]), float(pa.q[1]), float(pa.q[2]), float(pa.q[3])},
                                          {float(pb.q[0]), float(pb.q[1]), float(pb.q[2]), float(pb.q[3])}, float(ap));
            Pose p;

            p.q[0] = q.x, p.q[1] = q.y, p.q[2] = q.z, p.q[3] = q.w;
            for (int i = 0; i < 3; i++) {
                p.t[i] = pa.t[i] * (1 - ap) + pb.t[i] * ap;
                p.s[i] = pa.s[i] * (1 - ap) + pb.s[i] * ap;
            }

            if (w != 255) {
                p = towards(p, pose(edgeSkeleton.bindPose()[j]), w / 255.0);
                towardsBind++;
            }

            worstBlend = std::max(worstBlend, distance(blended[j], matrixOf(p)));
            blends++;
        }

        std::printf(
            "      blended with an unweighted animation: %zu left only, %zu blends (%zu then towards the bind pose); "
            "largest difference %.2g, %.2g\n",
            leftOnly, blends, towardsBind, worstLeft, worstBlend);
        expect(worstLeft < 1e-6, "blend: a joint the right weighs 0 on is the left's, exactly");
        expect(worstBlend < 5e-4, "blend: alpha rescaled by the weights, the new weight applied towards the bind pose");
        expect(towardsBind > 0, "blend: some joints end with a weight below 0xFF (partial weights survive a blend)");
    }

    return failures ? 1 : 0;
}

namespace {

f32 floatOf(u32 bits) {
    f32 f;
    std::memcpy(&f, &bits, 4);
    return f;
}

u32 bitsOf(f32 f) {
    u32 b;
    std::memcpy(&b, &f, 4);
    return b;
}

struct Reader {
    std::istringstream ss;
    explicit Reader(const std::string& line) : ss(line) {}
    u32 hex() {
        std::string t;
        ss >> t;
        return u32(std::strtoul(t.c_str(), nullptr, 16));
    }

    f32 flt() { return floatOf(hex()); }
    i64 num() {
        i64 v = 0;
        ss >> v;
        return v;
    }

    void floats(f32* out, size_t n) {
        for (size_t i = 0; i < n; i++) out[i] = flt();
    }

    std::string word() {
        std::string t;
        ss >> t;
        return t;
    }
};

struct Tally {
    int cases = 0, bad = 0;
    void note(bool ok, const char* kind, int line) {
        cases++;
        if (!ok && bad++ < 8) std::printf("occluders: %s case on line %d differs from the exe's\n", kind, line);
    }
};

bool sameBits(const f32* a, const f32* b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (bitsOf(a[i]) != bitsOf(b[i])) return false;
    return true;
}

void checkHull(Reader& r, Tally& t, int line) {
    const f32 weld = r.flt();
    const size_t n = size_t(r.num());
    std::vector<Gear::Vec3> pts(n);

    for (auto& p : pts) {
        p.x = r.flt();
        p.y = r.flt();
        p.z = r.flt();
    }

    r.word();  // |
    const size_t count = size_t(r.num());
    std::vector<Gear::Vec3> want(count);
    for (auto& p : want) {
        p.x = r.flt();
        p.y = r.flt();
        p.z = r.flt();
    }

    const std::vector<Gear::Vec3> got = LyN::K3D::convexHull(pts, weld);
    bool ok = got.size() == want.size();
    for (size_t i = 0; ok && i < got.size(); i++) ok = sameBits(&got[i].x, &want[i].x, 3);
    t.note(ok, "hull", line);
}

void checkView(Reader& r, Tally& t, int line) {
    LyN::K3D::DeviceCamera dev;
    r.floats(dev.projection, 16);
    r.floats(dev.cameraToWorld, 16);
    r.word();
    f32 toClip[16], fromClip[16];
    r.floats(toClip, 16);
    r.floats(fromClip, 16);
    const f32 near[4] = {0, 0, 0, 0};
    const LyN::K3D::OcclusionView v = LyN::K3D::makeOcclusionView(dev, near, 0);
    t.note(sameBits(v.toClip, toClip, 16) && sameBits(v.fromClip, fromClip, 16), "view matrices", line);
}

void checkSector(Reader& r, Tally& t, int line) {
    LyN::K3D::OcclusionView view;
    r.floats(view.toClip, 16);
    r.floats(view.fromClip, 16);
    r.floats(view.viewProj, 16);
    r.floats(view.nearPlane, 4);
    view.farDistance = r.flt();
    r.floats(view.direction, 3);
    r.floats(view.eye, 3);
    view.merge = r.num() != 0;
    const bool gathers = r.num() != 0;
    const u32 stamp = u32(r.num());
    LyN::K3D::VolumePlanes vol;
    std::vector<std::array<f32, 4>> planes;

    vol.skip = u8(r.num());
    const size_t np = size_t(r.num());
    planes.resize(np);
    for (auto& p : planes) r.floats(p.data(), 4);
    vol.planes = &planes;
    std::vector<size_t> carried(size_t(r.num()));
    for (size_t& c : carried) c = size_t(r.num());
    std::vector<LyN::K3D::Occluder> occ;
    const size_t npoly = size_t(r.num());
    for (size_t i = 0; i < npoly; i++) {
        std::vector<Gear::Vec3> poly(size_t(r.num()));
        for (auto& p : poly) {
            p.x = r.flt();
            p.y = r.flt();
            p.z = r.flt();
        }

        occ.push_back(LyN::K3D::Occluder::make(poly));
    }

    r.word();  // |
    std::vector<size_t> want(size_t(r.num()));
    for (size_t& w : want) w = size_t(r.num());
    std::vector<std::vector<f32>> wantGroups(size_t(r.num()));
    for (auto& g : wantGroups) {
        g.resize(4 * size_t(r.num()));
        r.floats(g.data(), g.size());
    }

    struct EntryState {
        f32 area, key;
        int planes;
    };

    std::vector<EntryState> wantState(want.size());
    for (auto& e : wantState) {
        e.area = r.flt();
        e.planes = int(r.num());
        e.key = r.flt();
    }

    // the carried ones were gathered by an earlier entry: projected, and not stamped for this one
    std::vector<LyN::K3D::Occluder*> list;
    for (size_t c : carried) {
        occ[c].project(view);
        occ[c].stamp = stamp - 1;
        list.push_back(&occ[c]);
    }

    std::vector<LyN::K3D::Occluder*> inSector;
    for (auto& o : occ) inSector.push_back(&o);
    const std::vector<LyN::K3D::PlaneGroup> groups = LyN::K3D::enterSector(view, inSector, gathers, vol, stamp, list);
    bool ok = list.size() == want.size();
    for (size_t i = 0; ok && i < list.size(); i++) {
        ok = size_t(list[i] - occ.data()) == want[i] && bitsOf(list[i]->area) == bitsOf(wantState[i].area) &&
             list[i]->planeCount == wantState[i].planes && bitsOf(list[i]->key) == bitsOf(wantState[i].key);
    }

    ok = ok && groups.size() == wantGroups.size();
    for (size_t g = 0; ok && g < groups.size(); g++) {
        ok = groups[g].planes.size() * 4 == wantGroups[g].size();
        for (size_t p = 0; ok && p < groups[g].planes.size(); p++)
            ok = sameBits(groups[g].planes[p].data(), &wantGroups[g][4 * p], 4);
    }

    t.note(ok, "sector entry", line);
}

void checkGroups(Reader& r, Tally& t, int line) {
    Gear::Vec3 centre;
    centre.x = r.flt();
    centre.y = r.flt();
    centre.z = r.flt();
    const f32 radius = r.flt();
    f32 M[16];
    r.floats(M, 16);
    f32 near[4];
    r.floats(near, 4);
    r.flt();  // the far distance
    r.num();  // no volume planes
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(r.num()));
    for (auto& g : groups) {
        g.planes.resize(size_t(r.num()));
        for (auto& p : g.planes) r.floats(p.data(), 4);
    }

    r.word();  // |
    const bool accepted = r.num() != 0;

    // the centre under the matrix (0xB65A20: ((m8 z + m4 y) + m0 x) + m12)
    const Gear::Vec3 c{M[8] * centre.z + M[4] * centre.y + M[0] * centre.x + M[12],
                       M[9] * centre.z + M[5] * centre.y + M[1] * centre.x + M[13],
                       M[10] * centre.z + M[6] * centre.y + M[2] * centre.x + M[14]};

    t.note(!LyN::K3D::groupsHideSphere(groups, c, radius) == accepted, "sphere groups", line);
}

void checkBoxGroups(Reader& r, Tally& t, int line) {
    Gear::Vec3 centre, half;
    centre.x = r.flt();
    centre.y = r.flt();
    centre.z = r.flt();
    half.x = r.flt();
    half.y = r.flt();
    half.z = r.flt();
    Gear::Mat4 world;
    r.floats(world.m, 16);
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(r.num()));
    for (auto& g : groups) {
        g.planes.resize(size_t(r.num()));
        for (auto& p : g.planes) r.floats(p.data(), 4);
    }

    r.word();  // |
    const bool accepted = r.num() != 0;
    t.note(!LyN::K3D::groupsHideOrientedBox(groups, world, centre, half) == accepted, "box groups", line);
}

}  // namespace

int occluderCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("occluders: cannot read %s\n", path);
        return 1;
    }

    Tally t;
    std::string text;
    int line = 0, hulls = 0, views = 0, sectors = 0, groupsN = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;
        Reader r(text);
        const std::string kind = r.word();
        if (kind == "H") {
            checkHull(r, t, line);
            hulls++;
        } else if (kind == "V") {
            checkView(r, t, line);
            views++;
        } else if (kind == "S") {
            checkSector(r, t, line);
            sectors++;
        } else if (kind == "G") {
            checkGroups(r, t, line);
            groupsN++;
        } else if (kind == "B") {
            checkBoxGroups(r, t, line);
            groupsN++;
        }
    }

    std::printf(
        "occluders: %d cases (%d hulls, %d view matrices, %d sector entries, %d group tests), %d differ from the exe's\n",
        t.cases, hulls, views, sectors, groupsN, t.bad);
    return t.bad == 0 && t.cases > 0 ? 0 : 1;
}

int renderSortCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("render sort: cannot read %s\n", path);
        return 1;
    }

    std::string line;
    int cases = 0, bad = 0, exchange = 0, radix = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream ss(line);
        size_t n = 0;
        ss >> n;
        std::vector<u32> keys(n), expected;
        for (u32& k : keys) {
            std::string hex;
            ss >> hex;
            k = u32(std::strtoul(hex.c_str(), nullptr, 16));
        }

        std::string bar;
        ss >> bar;
        for (u32 i; ss >> i;) expected.push_back(i);
        const std::vector<u32> got = LyN::K3D::renderListSort(keys);
        cases++;
        (n < 60 ? exchange : radix)++;
        if (got != expected) {
            if (bad++ < 5) std::printf("render sort: case %d (%zu entries) differs from the exe's order\n", cases, n);
        }
    }

    std::printf("render sort: %d cases (%d exchange sorts, %d radix sorts), %d differ from the exe's\n", cases,
                exchange, radix, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

int viewPointerCheck() {
    struct Size {
        i32 w, h;
    };

    // 16:9 (identity), taller (letterboxed), wider (pillarboxed), and the shapes between
    const Size sizes[] = {{1280, 720},  {1440, 900}, {2560, 1080}, {1920, 1200}, {3440, 1440},
                          {1000, 1000}, {1366, 768}, {800, 600},   {2880, 1800}, {1728, 1117}};
    const f32 fractions[] = {0.05f, 0.1f, 0.25f, 0.4f, 0.5f, 0.6f, 0.75f, 0.9f, 0.95f};
    int bad = 0;

    for (const Size& s : sizes) {
        const LyN::K3D::Viewport vp = LyN::K3D::displayViewport(3, u32(s.w), u32(s.h));
        f32 worst = 0;
        for (f32 f : fractions) {
            // the cursor at fraction f down and across the viewport (whole pixels, as a cursor is)
            const f32 cx = std::floor(f32(vp.x) + f * f32(vp.width)), cy = std::floor(f32(vp.y) + f * f32(vp.height));
            f32 px = 0, py = 0;
            LyN::Input::pointerInWindow(cx, cy, s.w, s.h, px, py);

            // what the menus see, in viewport pixels, against where the cursor is in the viewport
            const f32 ex = std::fabs(px * f32(vp.width) - (cx - f32(vp.x)));
            const f32 ey = std::fabs(py * f32(vp.height) - (cy - f32(vp.y)));
            worst = std::max(worst, std::max(ex, ey));
        }

        // a cursor in a bar reads outside 0..1 (the window's corner, when there are bars)
        f32 bx = 0, by = 0;
        LyN::Input::pointerInWindow(0, 0, s.w, s.h, bx, by);
        const bool bars = !vp.covers(u32(s.w), u32(s.h));
        const bool barOut = !bars || bx < 0 || by < 0;

        // The exe's two rectangles differ by their own roundings: the pointer's is the window's height / 9 x 16
        // and width >> 4 x 9 in integers (0x45EE70), the viewport's round(H x A + 0.5) (0x48D2D0), so the
        // sizes that aren't multiples of 16 and 9 differ by up to that many pixels, plus the origin's pixel
        const i32 rectW = std::min((s.h / 9) * 16, s.w), rectH = std::min((s.w >> 4) * 9, s.h);
        const f32 bound = f32(std::max(std::abs(i32(vp.width) - rectW), std::abs(i32(vp.height) - rectH))) + 1.0f;
        std::printf(
            "view pointer %dx%d: viewport %u,%u %ux%u, pointer rectangle %dx%d: a cursor on its rows and columns "
            "reads within %.2f px (the exe's own roundings allow %.0f)%s\n",
            s.w, s.h, vp.x, vp.y, vp.width, vp.height, rectW, rectH, worst, bound,
            barOut ? "" : " (the corner isn't read as in a bar)");
        if (worst > bound + 0.01f || !barOut) bad++;
    }

    std::printf("view pointer: %d of %zu window sizes beyond what the exe's roundings allow\n", bad,
                sizeof(sizes) / sizeof(sizes[0]));
    return bad == 0 ? 0 : 1;
}

int particleFollowCheck() {
    // 0x4E6FD0: the 0x1000-only branch follows translation without rotating velocity.
    // Move and turn a live emitter, comparing against an otherwise identical stationary one.
    for (u32 flags : {0u, 0x1000u}) {
        auto def = std::make_shared<LyN::Particles::EmitterDef>();
        def->parFlags = flags;
        def->phases.emplace_back();
        def->phases[0].timeMin = def->phases[0].timeMax = 10;
        LyN::Particles::ParticleSystem stationary;
        LyN::Particles::Emitter emitter;
        emitter.def = def;
        emitter.element.flags = LyN::Particles::ElementFlags::kUpdated | LyN::Particles::ElementFlags::kFollowObject;
        emitter.matrix = emitter.steppedMatrix = Gear::Mat4::identity();
        emitter.state = 1;
        LyN::Particles::Particle particle;
        particle.fresh = false;
        particle.pos = {1, 2, 3};
        particle.vel = {0.2f, 0.3f, 0.4f};
        particle.remaining = 10;
        particle.invLife = 0.1f;
        emitter.particles.push_back(particle);
        stationary.emitters.push_back(emitter);
        LyN::Particles::ParticleSystem moved = stationary;
        Gear::Mat4 transform = Gear::Mat4::identity();
        transform.m[0] = transform.m[5] = 0;
        transform.m[1] = 1;
        transform.m[4] = -1;
        transform.m[12] = 10;
        transform.m[13] = 20;
        transform.m[14] = 30;
        LyN::Particles::systemPlace(moved, transform);
        LyN::Particles::systemStep(stationary, 1.0f / 60.0f);
        LyN::Particles::systemStep(moved, 1.0f / 60.0f);
        const auto& a = stationary.emitters[0].particles.at(0);
        const auto& b = moved.emitters[0].particles.at(0);
        const Gear::Vec3 delta = b.pos - a.pos;
        const Gear::Vec3 expected = flags ? Gear::Vec3{10, 20, 30} : Gear::Vec3{};

        if (Gear::length(delta - expected) > 1e-5f || Gear::length(b.vel - a.vel) > 1e-6f) {
            std::fprintf(stderr, "FAIL particle follow %X: displacement %.6f %.6f %.6f\n", flags, delta.x, delta.y,
                         delta.z);
            return 1;
        }
    }

    std::puts("ok  PAM 0x1000 carries existing particles by emitter translation without turning velocity");
    std::puts("ok  particles without follow flags remain in world space");
    return 0;
}

namespace {


struct ParticleVolumeReader {
    std::istringstream ss;
    explicit ParticleVolumeReader(const std::string& line) : ss(line) {}
    std::string word() {
        std::string t;
        ss >> t;
        return t;
    }

    f32 flt() { return floatOf(u32(std::strtoul(word().c_str(), nullptr, 16))); }
};

}  // namespace

int particleVolumeCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("particle volume: cannot read %s\n", path);
        return 1;
    }

    int cases = 0, bad = 0, lists = 0, empty = 0, nulls = 0, emitters = 0;
    std::string text;
    int line = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;
        ParticleVolumeReader r(text);
        if (r.word() != "B") continue;
        const size_t slots = size_t(std::strtoul(r.word().c_str(), nullptr, 10));
        std::vector<LyN::Particles::VolumeEmitter> list;
        for (size_t i = 0; i < slots; i++) {
            const std::string kind = r.word();
            if (kind == "-") {
                empty++;
            } else if (kind == "N") {  // an emitter without a .pam: not in the engine's list (0x538730 skips it)
                nulls++;
            } else {
                LyN::Particles::VolumeEmitter e;
                for (auto& row : e.rows)
                    for (f32& v : row) v = r.flt();
                e.translation = {r.flt(), r.flt(), r.flt()};
                e.lo = {r.flt(), r.flt(), r.flt()};
                e.hi = {r.flt(), r.flt(), r.flt()};
                list.push_back(e);
                emitters++;
            }
        }

        r.word();  // |
        f32 want[6], wantVolume[6];
        for (f32& v : want) v = r.flt();
        r.word();  // |
        for (f32& v : wantVolume) v = r.flt();
        const LyN::Particles::ParticleBox box = LyN::Particles::itemBox(slots, list);
        const LyN::K3D::ObjectVolume volume = LyN::Particles::boxVolume(box);
        const f32 got[6] = {box.lo.x, box.lo.y, box.lo.z, box.hi.x, box.hi.y, box.hi.z};
        const f32 gotVolume[6] = {volume.center.x, volume.center.y, volume.center.z,
                                  volume.half.x,   volume.half.y,   volume.half.z};
        bool same = true;

        for (int i = 0; i < 6; i++)
            same = same && bitsOf(got[i]) == bitsOf(want[i]) && bitsOf(gotVolume[i]) == bitsOf(wantVolume[i]);
        cases++;
        lists += slots != 0;
        if (!same && bad++ < 8) std::printf("particle volume: case on line %d differs from the exe's\n", line);
    }

    std::printf(
        "particle volume: %d cases (%d lists with %d emitters, %d empty slots, %d emitters without a .pam), %d differ from the exe's\n",
        cases, lists, emitters, empty, nulls, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace Host::Tools
