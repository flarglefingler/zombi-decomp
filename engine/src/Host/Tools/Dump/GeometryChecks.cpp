#include "Tools/Dump/GeometryChecks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "Camera/View.h"
#include "EdgeAnimation/AnimationTrackList.h"
#include "Gear/Math/Random.h"
#include "Input/Input.h"
#include "K3D/Occluder/Occluder.h"
#include "K3D/Occluder/OccluderFile.h"
#include "K3D/Occluder/OccluderSelect.h"
#include "K3D/SectorItems.h"
#include "K3D/ShadowMapPool.h"
#include "K3D/SunCascades.h"
#include "K3D/VolumeTest.h"
#include "K3D/WorldVisuals.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleVolume.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/Skeleton.h"

// GeometryChecks (source): the zd_dump checks of geometry the engine computes, each compared with what the exe
// (or the data) gives for the same input:
//   edgeWeightsCheck     --check-edge-weights: per-joint animation weights, in doubles from the exe's rules
//   occluderCheck        --check-occluders: the occluder code against golden lines made by the exe's routines
//   renderSortCheck      --check-render-sort: the view's draw-list sort against the exe's order
//   sectorItemsCheck     --check-sector-items: a sector's item array against the exe's order
//   shadowPoolCheck      --check-shadow-pool: the spot shadow maps' pool against the exe's choices
//   viewPointerCheck     --check-view-pointer: the viewport and the IO pointer agree in boxed windows
//   viewRectCheck        --check-view-rect: a view's rectangle in the display's pixels (0x48CDA0) and its place in clip space
//   particleFollowCheck  --check-particle-follow: a moved emitter carries its live particles (flag 0x1000)
//   particleSpawnCheck   --check-particle-spawn: the spawn's flags, speed type 0xF, orientation 0x10, a mesh's angles
//   particleVolumeCheck  --check-particle-volume: a particle item's box and volume object against the exe's
// Specified by docs/formats/census.md 3, docs/formats/postprocess.md (The game's viewport) and the headers of
// the code each check runs (K3D/Occluder, K3D/WorldVisuals.h, Particles/ParticleVolume.h); each part keeps its own
// comments, addresses and markers below.
// Was: edge_weights_check.cpp, occluder_check.cpp, render_sort_check.cpp, view_pointer_check.cpp,
// particle_follow_check.cpp, particle_volume_check.cpp (and their headers).

namespace Host::Tools {

namespace {

// The bits of a float in a golden line, and back (the golden files hold the exe's floats as hex words)
f32 floatOf(u32 bits) {
    f32 value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

u32 bitsOf(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

constexpr int kHexBase = 16;  // the golden files write floats and ids in hex
constexpr int kDecimalBase = 10;

constexpr int kMatrixFloats = 16;  // a 4x4 matrix
constexpr int kPlaneFloats = 4;  // a plane (a, b, c, d)
constexpr int kVec3Floats = 3;  // a point or a direction
constexpr int kBoxFloats = 6;  // a box: lo x, y, z then hi x, y, z (or centre then half-size)
constexpr u32 kSunCascadeLimit = 4;  // a sun has at most four cascades
constexpr int kSunCascadeBoxFloats = 6;
constexpr size_t kSunHullInputPoints =
    8;  // the hull's input: the near quad and the last cascade's far quad  // a cascade's left, right, bottom, top, zNear and zFar

}  // namespace

// ---- --check-edge-weights ----

// The per-joint weights of the first-person take-in animations (docs/formats/census.md 3): the two
// animations that carry them (MC1_FGH_W01_STD_Select_In AF000D40, MC1_FGH_W02_STD_Select_In 1A200E97)
// through the animation job. The expected matrices are computed here in double precision from the
// rules of 0xC2E3A0 (a joint weighed 0 is the skeleton's bind pose, 0xFF the pose's, any other the pose
// towards the bind pose by weight / 255) and of 0xC35410 (the blend's alpha rescaled by the two poses'
// weights).
namespace {

// the archive keys of the data the check reads
constexpr u32 kSkeletonKey = 0x05D190B2;  // H_M_reg_Skelet.skn
constexpr u32 kWeightedAnimationKey = 0xAF000D40;  // MC1_FGH_W01_STD_Select_In: weights 0, 51, 153, 204, 255
constexpr u32 kPlainAnimationKey = 0x0A1043C9;  // MC1_FGH_W02_STD_Select_In_Remigton770: none

// the weight of a joint is a byte: 0 is the bind pose, 0xFF the animation's pose (0xC2E3A0)
constexpr int kFullWeight = 255;
constexpr double kWeightScale = 255.0;  // a byte weight as a fraction of 1

// the largest matrix difference each comparison allows (the expected values are in doubles, the engine's in floats)
constexpr double kBindPoseTolerance = 1e-5;  // a joint weighed 0, alone
constexpr double kFullPoseTolerance = 1e-5;  // a joint weighed 0xFF, alone
constexpr double kPartialTolerance = 2e-4;  // a joint weighed between, alone
constexpr double kLeftOnlyTolerance = 1e-6;  // a joint the right weighs 0 on, in the blend
constexpr double kBlendTolerance = 5e-4;  // a blended joint

// the slerp of 0xC2E3A0 turns to a straight blend of the two quaternions above this dot product
constexpr double kSlerpLinearLimit = 0.999;

int failureCount = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failureCount++;
}

using Matrix = LyN::EdgeAnimation::Matrix;

struct Pose {
    double rotation[4];
    double translation[3];
    double scale[3];
};

Pose poseOf(const LyN::EdgeAnimation::JointPose& joint) {
    return {{joint.rotation.x, joint.rotation.y, joint.rotation.z, joint.rotation.w},
            {joint.translation[0], joint.translation[1], joint.translation[2]},
            {joint.scale[0], joint.scale[1], joint.scale[2]}};
}

// 0xC2E3A0's matrix: rows X, Y, Z (scaled) from the normalised quaternion, T the translation
Matrix matrixOf(const Pose& pose) {
    const double length = std::sqrt(pose.rotation[0] * pose.rotation[0] + pose.rotation[1] * pose.rotation[1] +
                                    pose.rotation[2] * pose.rotation[2] + pose.rotation[3] * pose.rotation[3]);
    const double x = pose.rotation[0] / length;
    const double y = pose.rotation[1] / length;
    const double z = pose.rotation[2] / length;
    const double w = pose.rotation[3] / length;
    const double elements[kMatrixFloats] = {pose.scale[0] * (1 - 2 * (y * y + z * z)),
                                            pose.scale[0] * 2 * (x * y + z * w),
                                            pose.scale[0] * 2 * (x * z - y * w),
                                            0,
                                            pose.scale[1] * 2 * (x * y - z * w),
                                            pose.scale[1] * (1 - 2 * (x * x + z * z)),
                                            pose.scale[1] * 2 * (y * z + x * w),
                                            0,
                                            pose.scale[2] * 2 * (x * z + y * w),
                                            pose.scale[2] * 2 * (y * z - x * w),
                                            pose.scale[2] * (1 - 2 * (x * x + y * y)),
                                            0,
                                            pose.translation[0],
                                            pose.translation[1],
                                            pose.translation[2],
                                            1};
    Matrix matrix;

    for (int i = 0; i < kMatrixFloats; i++) matrix[i] = float(elements[i]);
    return matrix;
}

// The pose towards the bind pose: the bind pose's coefficient first (0xC2E3A0's branch)
Pose towards(const Pose& pose, const Pose& bind, double t) {
    double bindRotation[4] = {bind.rotation[0], bind.rotation[1], bind.rotation[2], bind.rotation[3]};
    double dot = bindRotation[0] * pose.rotation[0] + bindRotation[1] * pose.rotation[1] +
                 bindRotation[2] * pose.rotation[2] + bindRotation[3] * pose.rotation[3];

    if (dot < 0) {
        dot = -dot;
        for (double& component : bindRotation) component = -component;
    }

    double bindCoefficient = 1 - t;
    double poseCoefficient = t;
    if (dot < kSlerpLinearLimit) {
        const double theta = std::acos(dot);
        bindCoefficient = std::sin((1 - t) * theta) / std::sin(theta);
        poseCoefficient = std::sin(t * theta) / std::sin(theta);
    }

    Pose result;
    for (int i = 0; i < 4; i++)
        result.rotation[i] = pose.rotation[i] * poseCoefficient + bindRotation[i] * bindCoefficient;
    for (int i = 0; i < 3; i++) {
        result.translation[i] = bind.translation[i] + (pose.translation[i] - bind.translation[i]) * t;
        result.scale[i] = bind.scale[i] + (pose.scale[i] - bind.scale[i]) * t;
    }

    return result;
}

// The largest difference between two matrices' elements
double distance(const Matrix& first, const Matrix& second) {
    double largest = 0;
    for (int i = 0; i < kMatrixFloats; i++)
        largest = std::max(largest, std::fabs(double(first[i]) - double(second[i])));
    return largest;
}

}  // namespace

int edgeWeightsCheck(const LyN::BigFile::Library& library) {
    auto load = [&](u32 key) {
        auto bytes = library.read(key);
        if (!bytes) {
            std::printf("FAIL  %08X: not in the archives\n", key);
            failureCount++;
            return LyN::EdgeAnimation::AnimationTrackList();
        }

        return LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes)));
    };

    auto skeletonBytes = library.read(kSkeletonKey);
    if (!skeletonBytes) {
        std::printf("FAIL  the skeleton isn't in the archives\n");
        return 1;
    }

    const LyN::Skeleton::Skeleton skeleton =
        LyN::Skeleton::Skeleton::load(LyN::Resource::Resource(std::move(*skeletonBytes)));
    const LyN::EdgeAnimation::Skeleton& edgeSkeleton = *skeleton.edge();
    const LyN::EdgeAnimation::AnimationTrackList weighted = load(kWeightedAnimationKey);
    const LyN::EdgeAnimation::AnimationTrackList plain = load(kPlainAnimationKey);
    const std::span<const u8> weights = weighted.animation().jointWeights();

    expect(weighted.animation().hasJointWeights() && !plain.animation().hasJointWeights(),
           "AF000D40 has per-joint weights, 0A1043C9 (the same family) none");
    const u32 joints = edgeSkeleton.numJoints();
    expect(weights.size() >= joints, "the weights cover the skeleton's joints");

    // how many joints are weighed 0, between, and 0xFF
    size_t zero = 0;
    size_t partial = 0;
    size_t full = 0;

    for (u32 j = 0; j < joints; j++) {
        // a nested ternary on purpose: the if chain and the pointer version compile to other instructions
        size_t& counter = weights[j] == 0 ? zero : (weights[j] == kFullWeight ? full : partial);
        counter++;
    }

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

        double worstZero = 0;
        double worstFull = 0;
        double worstPartial = 0;

        for (u32 j = 0; j < joints; j++) {
            const Pose bind = poseOf(edgeSkeleton.bindPose()[j]);
            const Pose animated = poseOf(raw[j]);
            if (weights[j] == 0)
                worstZero = std::max(worstZero, distance(local[j], matrixOf(bind)));
            else if (weights[j] == kFullWeight)
                worstFull = std::max(worstFull, distance(local[j], matrixOf(animated)));
            else
                worstPartial = std::max(
                    worstPartial, distance(local[j], matrixOf(towards(animated, bind, weights[j] / kWeightScale))));
        }

        std::printf("      alone: largest matrix difference %.2g (weight 0), %.2g (0xFF), %.2g (between)\n", worstZero,
                    worstFull, worstPartial);
        expect(worstZero < kBindPoseTolerance, "alone: a joint weighed 0 is the skeleton's bind pose");
        expect(worstFull < kFullPoseTolerance, "alone: a joint weighed 0xFF is the animation's pose");
        expect(worstPartial < kPartialTolerance,
               "alone: a joint weighed between is the pose towards the bind pose by weight / 255");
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
        std::vector<LyN::EdgeAnimation::JointPose> plainPoses;
        plain.animation().evaluate(time, edgeSkeleton, plainPoses);

        double worstLeft = 0;
        double worstBlend = 0;
        size_t leftOnly = 0;
        size_t blends = 0;
        size_t towardsBind = 0;

        for (u32 j = 0; j < joints; j++) {
            if (weights[j] == 0) {
                // Weighed 0 on the right: the left joint, its weight 0xFF
                worstLeft = std::max(worstLeft, distance(blended[j], left[j]));
                leftOnly++;
                continue;
            }

            // Both weigh: alpha' = (fB * alpha) / max(1, fB) = fB * alpha (fB <= 1), the new weight
            // int((alpha' * fB + (1 - alpha') * 1) * 255) (0xFF unless fB is less than 1 and alpha > 0)
            const double rightFactor = weights[j] / kWeightScale;
            const double blendAlpha = rightFactor * alpha;
            const double newWeightScaled = (blendAlpha * rightFactor + (1 - blendAlpha)) * kWeightScale;
            const int newWeight = int(newWeightScaled > kFullWeight ? kFullWeight : newWeightScaled);
            const Pose leftPose = poseOf(plainPoses[j]);
            const Pose rightPose = poseOf(raw[j]);

            // The blended joint (the slerp is Edge's: the engine's own function), then towards the bind pose
            const LyN::EdgeAnimation::Quat blendedRotation =
                LyN::EdgeAnimation::slerp({float(leftPose.rotation[0]), float(leftPose.rotation[1]),
                                           float(leftPose.rotation[2]), float(leftPose.rotation[3])},
                                          {float(rightPose.rotation[0]), float(rightPose.rotation[1]),
                                           float(rightPose.rotation[2]), float(rightPose.rotation[3])},
                                          float(blendAlpha));
            Pose blendedPose;

            blendedPose.rotation[0] = blendedRotation.x;
            blendedPose.rotation[1] = blendedRotation.y;
            blendedPose.rotation[2] = blendedRotation.z;
            blendedPose.rotation[3] = blendedRotation.w;
            for (int i = 0; i < 3; i++) {
                blendedPose.translation[i] =
                    leftPose.translation[i] * (1 - blendAlpha) + rightPose.translation[i] * blendAlpha;
                blendedPose.scale[i] = leftPose.scale[i] * (1 - blendAlpha) + rightPose.scale[i] * blendAlpha;
            }

            if (newWeight != kFullWeight) {
                blendedPose = towards(blendedPose, poseOf(edgeSkeleton.bindPose()[j]), newWeight / kWeightScale);
                towardsBind++;
            }

            worstBlend = std::max(worstBlend, distance(blended[j], matrixOf(blendedPose)));
            blends++;
        }

        std::printf(
            "      blended with an unweighted animation: %zu left only, %zu blends (%zu then towards the bind pose); "
            "largest difference %.2g, %.2g\n",
            leftOnly, blends, towardsBind, worstLeft, worstBlend);
        expect(worstLeft < kLeftOnlyTolerance, "blend: a joint the right weighs 0 on is the left's, exactly");
        expect(worstBlend < kBlendTolerance,
               "blend: alpha rescaled by the weights, the new weight applied towards the bind pose");
        expect(towardsBind > 0, "blend: some joints end with a weight below 0xFF (partial weights survive a blend)");
    }

    return failureCount ? 1 : 0;
}

// ---- --check-occluders ----

namespace {

// A golden line read word by word: floats are the exe's bits in hex, counts and flags decimal
struct Reader {
    std::istringstream ss;
    explicit Reader(const std::string& line) : ss(line) {}

    u32 hex() {
        std::string word;
        ss >> word;
        return u32(std::strtoul(word.c_str(), nullptr, kHexBase));
    }

    f32 flt() { return floatOf(hex()); }

    i64 num() {
        i64 value = 0;
        ss >> value;
        return value;
    }

    void floats(f32* out, size_t count) {
        for (size_t i = 0; i < count; i++) out[i] = flt();
    }

    std::string word() {
        std::string text;
        ss >> text;
        return text;
    }
};

// How many cases were compared and how many differ from the exe's; the first few differences are printed
struct Tally {
    int cases = 0;
    int bad = 0;

    void note(bool ok, const char* kind, int line) {
        cases++;
        if (!ok && bad++ < kMaxReportedDifferences)
            std::printf("occluders: %s case on line %d differs from the exe's\n", kind, line);
    }

    static constexpr int kMaxReportedDifferences = 8;
};

// Whether two float arrays hold the same bits (the check compares to the bit)
bool sameBits(const f32* first, const f32* second, size_t count) {
    for (size_t i = 0; i < count; i++)
        if (bitsOf(first[i]) != bitsOf(second[i])) return false;
    return true;
}

// H: the convex polygon (hull) of a welded point set (0xB72F10)
void checkHull(Reader& reader, Tally& tally, int line) {
    const f32 weld = reader.flt();
    const size_t pointCount = size_t(reader.num());
    std::vector<Gear::Vec3> points(pointCount);

    for (auto& point : points) {
        point.x = reader.flt();
        point.y = reader.flt();
        point.z = reader.flt();
    }

    reader.word();  // |
    const size_t wantCount = size_t(reader.num());
    std::vector<Gear::Vec3> want(wantCount);
    for (auto& point : want) {
        point.x = reader.flt();
        point.y = reader.flt();
        point.z = reader.flt();
    }

    const std::vector<Gear::Vec3> got = LyN::K3D::convexHull(points, weld);
    bool ok = got.size() == want.size();
    for (size_t i = 0; ok && i < got.size(); i++) ok = sameBits(&got[i].x, &want[i].x, kVec3Floats);
    tally.note(ok, "hull", line);
}

// V: the manager's view matrices from a device camera (0x4A5860)
void checkView(Reader& reader, Tally& tally, int line) {
    LyN::K3D::DeviceCamera device;
    reader.floats(device.projection, kMatrixFloats);
    reader.floats(device.cameraToWorld, kMatrixFloats);
    reader.word();
    f32 toClip[kMatrixFloats];
    f32 fromClip[kMatrixFloats];
    reader.floats(toClip, kMatrixFloats);
    reader.floats(fromClip, kMatrixFloats);
    const f32 noNearPlane[kPlaneFloats] = {0, 0, 0, 0};
    const LyN::K3D::OcclusionView view = LyN::K3D::makeOcclusionView(device, noNearPlane, 0);
    tally.note(sameBits(view.toClip, toClip, kMatrixFloats) && sameBits(view.fromClip, fromClip, kMatrixFloats),
               "view matrices", line);
}

// S: a sector entry's gather, prune, planes and groups (0x4A1E60, 0x4A52E0, 0x4A4C80, 0x4A3A40, 0x4A5D60, 0x4A3960)
void checkSector(Reader& reader, Tally& tally, int line) {
    LyN::K3D::OcclusionView view;
    reader.floats(view.toClip, kMatrixFloats);
    reader.floats(view.fromClip, kMatrixFloats);
    reader.floats(view.viewProj, kMatrixFloats);
    reader.floats(view.nearPlane, kPlaneFloats);
    view.farDistance = reader.flt();
    reader.floats(view.direction, kVec3Floats);
    reader.floats(view.eye, kVec3Floats);
    view.merge = reader.num() != 0;
    const bool gathers = reader.num() != 0;
    const u32 stamp = u32(reader.num());
    LyN::K3D::VolumePlanes volume;
    std::vector<std::array<f32, 4>> planes;

    volume.skip = u8(reader.num());
    const size_t planeCount = size_t(reader.num());
    planes.resize(planeCount);
    for (auto& plane : planes) reader.floats(plane.data(), kPlaneFloats);
    volume.planes = &planes;

    std::vector<size_t> carried(size_t(reader.num()));
    for (size_t& index : carried) index = size_t(reader.num());

    std::vector<LyN::K3D::Occluder> occluders;
    const size_t polygonCount = size_t(reader.num());
    for (size_t i = 0; i < polygonCount; i++) {
        std::vector<Gear::Vec3> polygon(size_t(reader.num()));
        for (auto& point : polygon) {
            point.x = reader.flt();
            point.y = reader.flt();
            point.z = reader.flt();
        }

        occluders.push_back(LyN::K3D::Occluder::make(polygon));
    }

    reader.word();  // |
    std::vector<size_t> want(size_t(reader.num()));
    for (size_t& index : want) index = size_t(reader.num());

    std::vector<std::vector<f32>> wantGroups(size_t(reader.num()));
    for (auto& group : wantGroups) {
        group.resize(kPlaneFloats * size_t(reader.num()));
        reader.floats(group.data(), group.size());
    }

    struct EntryState {
        f32 area, key;
        int planes;
    };

    std::vector<EntryState> wantState(want.size());
    for (auto& entry : wantState) {
        entry.area = reader.flt();
        entry.planes = int(reader.num());
        entry.key = reader.flt();
    }

    // the carried ones were gathered by an earlier entry: projected, and not stamped for this one
    std::vector<LyN::K3D::Occluder*> gatherList;
    for (size_t index : carried) {
        occluders[index].project(view);
        occluders[index].stamp = stamp - 1;
        gatherList.push_back(&occluders[index]);
    }

    std::vector<LyN::K3D::Occluder*> inSector;
    for (auto& occluder : occluders) inSector.push_back(&occluder);
    const std::vector<LyN::K3D::PlaneGroup> groups =
        LyN::K3D::enterSector(view, inSector, gathers, volume, stamp, gatherList);
    bool ok = gatherList.size() == want.size();

    for (size_t i = 0; ok && i < gatherList.size(); i++) {
        ok = size_t(gatherList[i] - occluders.data()) == want[i] &&
             bitsOf(gatherList[i]->area) == bitsOf(wantState[i].area) &&
             gatherList[i]->planeCount == wantState[i].planes && bitsOf(gatherList[i]->key) == bitsOf(wantState[i].key);
    }

    ok = ok && groups.size() == wantGroups.size();
    for (size_t g = 0; ok && g < groups.size(); g++) {
        ok = groups[g].planes.size() * kPlaneFloats == wantGroups[g].size();
        for (size_t p = 0; ok && p < groups[g].planes.size(); p++)
            ok = sameBits(groups[g].planes[p].data(), &wantGroups[g][kPlaneFloats * p], kPlaneFloats);
    }

    tally.note(ok, "sector entry", line);
}

// G: the sphere test against plane groups (0xB65A20)
void checkGroups(Reader& reader, Tally& tally, int line) {
    Gear::Vec3 centre;
    centre.x = reader.flt();
    centre.y = reader.flt();
    centre.z = reader.flt();
    const f32 radius = reader.flt();
    f32 matrix[kMatrixFloats];
    reader.floats(matrix, kMatrixFloats);
    f32 nearPlane[kPlaneFloats];
    reader.floats(nearPlane, kPlaneFloats);
    reader.flt();  // the far distance
    reader.num();  // no volume planes
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(reader.num()));
    for (auto& group : groups) {
        group.planes.resize(size_t(reader.num()));
        for (auto& plane : group.planes) reader.floats(plane.data(), kPlaneFloats);
    }

    reader.word();  // |
    const bool accepted = reader.num() != 0;

    // the centre under the matrix (0xB65A20: ((m8 z + m4 y) + m0 x) + m12)
    const Gear::Vec3 transformedCentre{matrix[8] * centre.z + matrix[4] * centre.y + matrix[0] * centre.x + matrix[12],
                                       matrix[9] * centre.z + matrix[5] * centre.y + matrix[1] * centre.x + matrix[13],
                                       matrix[10] * centre.z + matrix[6] * centre.y + matrix[2] * centre.x +
                                           matrix[14]};

    tally.note(!LyN::K3D::groupsHideSphere(groups, transformedCentre, radius) == accepted, "sphere groups", line);
}

// B: the oriented-box test against plane groups
void checkBoxGroups(Reader& reader, Tally& tally, int line) {
    Gear::Vec3 centre, half;
    centre.x = reader.flt();
    centre.y = reader.flt();
    centre.z = reader.flt();
    half.x = reader.flt();
    half.y = reader.flt();
    half.z = reader.flt();
    Gear::Mat4 world;
    reader.floats(world.m, kMatrixFloats);
    std::vector<LyN::K3D::PlaneGroup> groups(size_t(reader.num()));
    for (auto& group : groups) {
        group.planes.resize(size_t(reader.num()));
        for (auto& plane : group.planes) reader.floats(plane.data(), kPlaneFloats);
    }

    reader.word();  // |
    const bool accepted = reader.num() != 0;
    tally.note(!LyN::K3D::groupsHideOrientedBox(groups, world, centre, half) == accepted, "box groups", line);
}

// F, Q and K: a volume's whole test (0xB70D30 the box, 0xB65A20 the sphere, 0xB79080 a spot light's cone): the hull's
// planes, the far distance along the near plane, then the plane groups (K3D/VolumeTest.h)
void checkVolume(Reader& reader, Tally& tally, int line, char kind) {
    LyN::K3D::CullVolume volume;
    Gear::Vec3 centre, half;
    f32 radius = 0;
    f32 length = 0, angle = 0;
    if (kind == 'K') {
        length = reader.flt();
        angle = reader.flt();
    } else {
        centre.x = reader.flt();
        centre.y = reader.flt();
        centre.z = reader.flt();
        if (kind == 'F') {
            half.x = reader.flt();
            half.y = reader.flt();
            half.z = reader.flt();
        } else {
            radius = reader.flt();
        }
    }

    Gear::Mat4 world;
    reader.floats(world.m, kMatrixFloats);
    std::array<f32, 4> nearPlane;
    reader.floats(nearPlane.data(), kPlaneFloats);
    const f32 farDistance = reader.flt();

    LyN::K3D::PlaneList planes(size_t(reader.num()));
    for (auto& plane : planes) reader.floats(plane.data(), kPlaneFloats);

    std::vector<LyN::K3D::PlaneGroup> groups(size_t(reader.num()));
    for (auto& group : groups) {
        group.planes.resize(size_t(reader.num()));
        for (auto& plane : group.planes) reader.floats(plane.data(), kPlaneFloats);
    }

    reader.word();  // |
    const bool accepted = reader.num() != 0;

    if (kind == 'F') {
        volume = LyN::K3D::CullVolume::box(world, centre, half);
    } else if (kind == 'Q') {
        volume = LyN::K3D::CullVolume::sphere(world, centre, radius);
    } else {
        volume = LyN::K3D::CullVolume::spot(world, LyN::K3D::ConeShape::make(length, angle));
    }

    tally.note(LyN::K3D::volumeAccepted(volume, planes, groups, nearPlane, farDistance) == accepted,
               kind == 'F'   ? "box volume"
               : kind == 'Q' ? "sphere volume"
                             : "cone volume",
               line);
}

// W: a sun's cascades placed over the view frustum (0x49DA40 whole): the light's view, each cascade's box and the hull
// record the collecting view's +0x230 points at, and the hull routine on the points the exe fed it (K3D/SunCascades.h).
// A case that differs says which part (the first few are printed).
void checkSunCascades(Reader& reader, Tally& tally, int line) {
    const u32 cascadeCount = u32(reader.num());
    const u32 viewWidth = u32(reader.num());
    const u32 viewHeight = u32(reader.num());
    const u32 bufferWidth = u32(reader.num());

    LyN::K3D::SunView view;
    view.fieldOfView = reader.flt();
    view.nearPlane = reader.flt();
    view.aspect = f32(viewWidth) / f32(viewHeight);
    reader.floats(&view.right.x, kVec3Floats);
    reader.floats(&view.second.x, kVec3Floats);
    reader.floats(&view.forward.x, kVec3Floats);
    reader.floats(&view.position.x, kVec3Floats);

    const f32 maxShadowDistance = reader.flt();
    const f32 cascadeFactor = reader.flt();
    f32 cascadeSplit[kSunCascadeLimit];
    reader.floats(cascadeSplit, kSunCascadeLimit);
    Gear::Vec3 volumeMin, volumeMax, axisX, axisZ, axisY, position;
    reader.floats(&volumeMin.x, kVec3Floats);
    reader.floats(&volumeMax.x, kVec3Floats);
    reader.floats(&axisX.x, kVec3Floats);
    reader.floats(&axisZ.x, kVec3Floats);
    reader.floats(&axisY.x, kVec3Floats);
    reader.floats(&position.x, kVec3Floats);
    f32 wantView[kMatrixFloats];
    reader.floats(wantView, kMatrixFloats);
    reader.word();  // |

    f32 splits[kSunCascadeLimit + 1] = {};
    LyN::K3D::sunCascadeSplits(cascadeCount, cascadeFactor, cascadeSplit, splits);
    const LyN::K3D::SunSlices slices(view, maxShadowDistance);
    const LyN::K3D::SunLightSpace light =
        LyN::K3D::SunLightSpace::make(axisX, axisZ, axisY, position, volumeMin, volumeMax);
    const bool report = tally.bad < Tally::kMaxReportedDifferences;

    // the light's view: 0x49DA40's first sixteen floats (x' = x P0 + y P4 + z P8 + P12)
    bool ok = true;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) ok = ok && bitsOf(light.view.at(r, c)) == bitsOf(wantView[c * 4 + r]);
    }

    if (!ok && report) std::printf("  line %d: the light's view differs\n", line);

    for (u32 index = 0; index < cascadeCount; index++) {
        f32 want[kSunCascadeBoxFloats];
        reader.floats(want, kSunCascadeBoxFloats);
        const size_t planeCount = size_t(reader.num());
        const size_t skipped = size_t(reader.num());
        std::vector<std::array<f32, 4>> wantPlanes(planeCount);
        for (auto& plane : wantPlanes) reader.floats(plane.data(), kPlaneFloats);

        // what the exe fed its hull (0xB72F10, called at the stack of 0x49DA40) and got back
        std::vector<Gear::Vec3> hullInput(kSunHullInputPoints);
        for (auto& point : hullInput) reader.floats(&point.x, kVec3Floats);
        std::vector<Gear::Vec3> wantHull(size_t(reader.num()));
        for (auto& point : wantHull) reader.floats(&point.x, kVec3Floats);

        const LyN::K3D::SunCascadePlacement placement =
            LyN::K3D::placeSunCascade(slices, splits, cascadeCount, index, light, 1.0f / f32(bufferWidth));
        const f32 got[kSunCascadeBoxFloats] = {placement.left, placement.right, placement.bottom,
                                               placement.top,  light.zNear,     light.zFar};
        const bool boxOk = sameBits(got, want, kSunCascadeBoxFloats);
        bool planesOk = placement.hull.planes.size() == planeCount && placement.hull.skip == skipped;
        for (size_t i = 0; planesOk && i < planeCount; i++)
            planesOk = sameBits(placement.hull.planes[i].data(), wantPlanes[i].data(), kPlaneFloats);

        const std::vector<Gear::Vec3> hull = LyN::K3D::convexHull(hullInput, LyN::K3D::kPolygonWeld);
        bool hullOk = hull.size() == wantHull.size();
        for (size_t i = 0; hullOk && i < hull.size(); i++) hullOk = sameBits(&hull[i].x, &wantHull[i].x, kVec3Floats);

        if (report && (!boxOk || !planesOk || !hullOk))
            std::printf("  line %d cascade %u of %u: box %s, planes %s, hull %s\n", line, index, cascadeCount,
                        boxOk ? "same" : "differs", planesOk ? "same" : "differs", hullOk ? "same" : "differs");

        ok = ok && boxOk && planesOk && hullOk;
    }

    tally.note(ok, "sun cascades", line);
}

}  // namespace

int occluderCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("occluders: cannot read %s\n", path);
        return 1;
    }

    Tally tally;
    std::string text;
    int line = 0;
    int hulls = 0;
    int views = 0;
    int sectors = 0;
    int groupTests = 0;
    int volumeTests = 0;
    int sunTests = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;

        Reader reader(text);
        const std::string kind = reader.word();
        if (kind == "H") {
            checkHull(reader, tally, line);
            hulls++;
        } else if (kind == "V") {
            checkView(reader, tally, line);
            views++;
        } else if (kind == "S") {
            checkSector(reader, tally, line);
            sectors++;
        } else if (kind == "G") {
            checkGroups(reader, tally, line);
            groupTests++;
        } else if (kind == "B") {
            checkBoxGroups(reader, tally, line);
            groupTests++;
        } else if (kind == "F" || kind == "Q" || kind == "K") {
            checkVolume(reader, tally, line, kind[0]);
            volumeTests++;
        } else if (kind == "W") {
            checkSunCascades(reader, tally, line);
            sunTests++;
        }
    }

    std::printf(
        "occluders: %d cases (%d hulls, %d view matrices, %d sector entries, %d group tests, %d volume tests, %d sun "
        "cascade placements), %d differ from the exe's\n",
        tally.cases, hulls, views, sectors, groupTests, volumeTests, sunTests, tally.bad);
    return tally.bad == 0 && tally.cases > 0 ? 0 : 1;
}

// ---- --check-render-sort ----

namespace {

// 0x4A6BA0: fewer entries than this go through the exchange sort (0x4A6C30), this many or more through the
// radix sort (K3D/WorldVisuals.h); the check only counts which one each case took
constexpr size_t kExchangeSortLimit = 60;

constexpr int kMaxReportedOrders = 5;  // the differing cases printed

}  // namespace

int renderSortCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("render sort: cannot read %s\n", path);
        return 1;
    }

    std::string line;
    int cases = 0;
    int bad = 0;
    int exchange = 0;
    int radix = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;

        std::istringstream words(line);
        size_t keyCount = 0;
        words >> keyCount;
        std::vector<u32> keys(keyCount), expected;
        for (u32& key : keys) {
            std::string hex;
            words >> hex;
            key = u32(std::strtoul(hex.c_str(), nullptr, kHexBase));
        }

        std::string bar;
        words >> bar;
        for (u32 index; words >> index;) expected.push_back(index);

        const std::vector<u32> got = LyN::K3D::renderListSort(keys);
        cases++;
        (keyCount < kExchangeSortLimit ? exchange : radix)++;

        if (got != expected) {
            if (bad++ < kMaxReportedOrders)
                std::printf("render sort: case %d (%zu entries) differs from the exe's order\n", cases, keyCount);
        }
    }

    std::printf("render sort: %d cases (%d exchange sorts, %d radix sorts), %d differ from the exe's\n", cases,
                exchange, radix, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

// ---- --check-sector-items ----

// A sector's item array (K3D/SectorItems.h) on the operations of each golden line: `i<item>:<distance bits>` adds
// (0x4A1CC0), `r<item>` removes (0x4A2100), `d<item>:<distance bits>` changes the distance (0x4A25C0); the line
// ends with the items in the order the exe's array held them.
int sectorItemsCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("sector items: cannot read %s\n", path);
        return 1;
    }

    constexpr u16 kSector = 1;
    std::string line;
    int cases = 0;
    int bad = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;

        std::istringstream words(line);
        size_t operationCount = 0;
        words >> operationCount;

        LyN::K3D::SectorItems items;
        for (size_t i = 0; i < operationCount; i++) {
            std::string operation;
            words >> operation;

            const u64 item = std::strtoull(operation.c_str() + 1, nullptr, kDecimalBase);
            const size_t colon = operation.find(':');
            const f32 distance = colon == std::string::npos
                                     ? 0.0f
                                     : floatOf(u32(std::strtoul(operation.c_str() + colon + 1, nullptr, kHexBase)));

            if (operation[0] == 'i') {
                items.place(item, distance, &kSector, 1, nullptr);
            } else if (operation[0] == 'r') {
                items.remove(item);
            } else {
                items.distanceChanged(item, distance);
            }
        }

        std::string bar;
        words >> bar;
        std::vector<u64> expected;
        for (u64 item; words >> item;) expected.push_back(item);

        std::vector<u64> got;
        for (const LyN::K3D::SectorItems::Entry& entry : items.array(kSector)) got.push_back(entry.item);

        cases++;
        if (got != expected) {
            if (bad++ < kMaxReportedOrders)
                std::printf("sector items: case %d (%zu operations) differs from the exe's order\n", cases,
                            operationCount);
        }
    }

    std::printf("sector items: %d cases, %d differ from the exe's\n", cases, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

// ---- --check-shadow-pool ----

// The spot shadow maps' pool (K3D/ShadowMapPool.h) on the operations of each golden line: `T` the update tick
// (0x476DD0 -> 0x49D5C0), `F` a draw frame (0x47F210), `A<light>:<level>` the light's map (0x4A0500), `W<light>` its
// map drawn (0x4AF9E0); the line ends with the map each A got (`<pool>.<index>`) or `-`.
int shadowPoolCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("shadow pool: cannot read %s\n", path);
        return 1;
    }

    std::string line;
    int cases = 0;
    int bad = 0;
    int acquired = 0;
    int refused = 0;
    while (std::getline(in, line)) {
        if (line.empty()) continue;

        std::istringstream words(line);
        size_t operationCount = 0;
        words >> operationCount;

        LyN::K3D::ShadowMapPool pool;
        std::vector<std::string> got;
        for (size_t i = 0; i < operationCount; i++) {
            std::string operation;
            words >> operation;

            const u64 light = std::strtoull(operation.c_str() + 1, nullptr, kDecimalBase);
            if (operation[0] == 'T') {
                pool.updateTick();
            } else if (operation[0] == 'F') {
                pool.drawFrame();
            } else if (operation[0] == 'W') {
                bool stale = false;
                pool.drawn(light, stale);
            } else {
                const size_t colon = operation.find(':');
                const int level = int(std::strtol(operation.c_str() + colon + 1, nullptr, kDecimalBase));
                LyN::K3D::ShadowMapPool::Map map;
                if (pool.acquire(light, level, map)) {
                    got.push_back(std::to_string(map.pool) + "." + std::to_string(map.index));
                    acquired++;
                } else {
                    got.push_back("-");
                    refused++;
                }
            }
        }

        std::string bar;
        words >> bar;
        std::vector<std::string> expected;
        for (std::string result; words >> result;) expected.push_back(result);

        cases++;
        if (got != expected) {
            if (bad++ < kMaxReportedOrders)
                std::printf("shadow pool: case %d (%zu operations) differs from the exe's maps\n", cases,
                            operationCount);
        }
    }

    std::printf("shadow pool: %d cases (%d maps given, %d lights without), %d differ from the exe's\n", cases, acquired,
                refused, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

// ---- --check-view-pointer ----

namespace {

constexpr u32 kScreenRatio16By9 = 3;  // the display's screen ratio value for 16:9 (0x48D240)

// the pointer's rectangle is the window's height / 9 x 16 and width >> 4 x 9 (0x45EE70)
constexpr i32 kAspectWidth = 16;
constexpr i32 kAspectHeight = 9;

constexpr f32 kBoundSlack = 0.01f;  // what a measured error may exceed its bound by

}  // namespace

int viewPointerCheck() {
    struct Size {
        i32 width, height;
    };

    // 16:9 (identity), taller (letterboxed), wider (pillarboxed), and the shapes between
    const Size sizes[] = {{1280, 720},  {1440, 900}, {2560, 1080}, {1920, 1200}, {3440, 1440},
                          {1000, 1000}, {1366, 768}, {800, 600},   {2880, 1800}, {1728, 1117}};
    const f32 fractions[] = {0.05f, 0.1f, 0.25f, 0.4f, 0.5f, 0.6f, 0.75f, 0.9f, 0.95f};
    int bad = 0;

    for (const Size& size : sizes) {
        const LyN::K3D::Viewport viewport =
            LyN::K3D::displayViewport(kScreenRatio16By9, u32(size.width), u32(size.height));
        f32 worst = 0;

        for (f32 fraction : fractions) {
            // the cursor at fraction f down and across the viewport (whole pixels, as a cursor is)
            const f32 cursorX = std::floor(f32(viewport.x) + fraction * f32(viewport.width));
            const f32 cursorY = std::floor(f32(viewport.y) + fraction * f32(viewport.height));
            f32 pointerX = 0;
            f32 pointerY = 0;

            LyN::Input::pointerInWindow(cursorX, cursorY, size.width, size.height, pointerX, pointerY);

            // what the menus see, in viewport pixels, against where the cursor is in the viewport
            const f32 errorX = std::fabs(pointerX * f32(viewport.width) - (cursorX - f32(viewport.x)));
            const f32 errorY = std::fabs(pointerY * f32(viewport.height) - (cursorY - f32(viewport.y)));
            worst = std::max(worst, std::max(errorX, errorY));
        }

        // a cursor in a bar reads outside 0..1 (the window's corner, when there are bars)
        f32 cornerX = 0;
        f32 cornerY = 0;
        LyN::Input::pointerInWindow(0, 0, size.width, size.height, cornerX, cornerY);
        const bool bars = !viewport.covers(u32(size.width), u32(size.height));
        const bool barOut = !bars || cornerX < 0 || cornerY < 0;

        // The exe's two rectangles differ by their own roundings: the pointer's is the window's height / 9 x 16
        // and width >> 4 x 9 in integers (0x45EE70), the viewport's round(H x A + 0.5) (0x48D2D0), so the
        // sizes that aren't multiples of 16 and 9 differ by up to that many pixels, plus the origin's pixel
        const i32 rectWidth = std::min((size.height / kAspectHeight) * kAspectWidth, size.width);
        const i32 rectHeight = std::min((size.width >> 4) * kAspectHeight, size.height);
        const f32 bound =
            f32(std::max(std::abs(i32(viewport.width) - rectWidth), std::abs(i32(viewport.height) - rectHeight))) +
            1.0f;

        std::printf(
            "view pointer %dx%d: viewport %u,%u %ux%u, pointer rectangle %dx%d: a cursor on its rows and columns "
            "reads within %.2f px (the exe's own roundings allow %.0f)%s\n",
            size.width, size.height, viewport.x, viewport.y, viewport.width, viewport.height, rectWidth, rectHeight,
            worst, bound, barOut ? "" : " (the corner isn't read as in a bar)");
        if (worst > bound + kBoundSlack || !barOut) bad++;
    }

    std::printf("view pointer: %d of %zu window sizes beyond what the exe's roundings allow\n", bad,
                sizeof(sizes) / sizeof(sizes[0]));
    return bad == 0 ? 0 : 1;
}

// ---- --check-view-rect ----

namespace {

constexpr f32 kViewRectFocal = 1.05f;  // a field of view the projection is built at
constexpr f32 kViewRectNear = 0.1f;
constexpr f32 kViewRectFar = 100.0f;
constexpr f32 kViewRectEdgeTolerance = 5e-4f;  // pixels: the corner's float error

}  // namespace

int viewRectCheck() {
    // 0x48CDA0 and 0x48C9F0: a view's rectangle (CAM_ViewRectSet's fractions) in a display's pixels, and the projection
    // that puts the view into it. The standalone projection's clip-space corners (+-1) must land on the rectangle's
    // edges, in pixels of the display, through the scale and the offset: that is what draws the minimap's picture in
    // picture at the display's own pixel scale
    struct Size {
        u32 width, height;
    };

    const Size sizes[] = {{1280, 720}, {1281, 721}, {1920, 1080}, {1000, 562}, {2560, 1440}, {854, 480}};
    const f32 rectangles[][4] = {{0.68f, 0.68f, 0.28f, 0.28f}, {0, 0, 1, 1},
                                 {0.5f, 0, 0.5f, 1},           {0.35f, 0, 0.3f, 0.15f},
                                 {0.87f, 0.8f, 0.13f, 0.2f},   {0.7f, 0.7f, 0.5f, 0.5f}};
    int bad = 0;
    int cases = 0;

    for (const Size& size : sizes) {
        for (const f32* fractions : rectangles) {
            const LyN::Camera::ViewRect rect = LyN::Camera::viewRect(fractions, size.width, size.height);
            const LyN::Camera::ViewProjection projection = LyN::Camera::viewProjection(rect, size.width, size.height);

            // The standalone projection over the rectangle's own aspect, and the exe's through the display
            const Gear::Mat4 standalone =
                Gear::Mat4::perspective(kViewRectFocal, projection.aspect, kViewRectNear, kViewRectFar);
            f32 worst = 0;
            for (f32 cornerX : {-1.0f, 1.0f}) {
                for (f32 cornerY : {-1.0f, 1.0f}) {
                    const f32 clipX = cornerX * projection.scale[0] + projection.offset[0];
                    const f32 clipY = cornerY * projection.scale[1] + projection.offset[1];
                    const f32 pixelX = (clipX + 1.0f) * 0.5f * f32(size.width);
                    const f32 pixelY = (1.0f - clipY) * 0.5f * f32(size.height);
                    const f32 wantX = f32(rect.x) + (cornerX > 0 ? f32(rect.width) : 0.0f);
                    const f32 wantY = f32(rect.y) + (cornerY < 0 ? f32(rect.height) : 0.0f);
                    worst = std::max(worst, std::max(std::fabs(pixelX - wantX), std::fabs(pixelY - wantY)));
                }
            }

            // The finding of M019: the exe's `_11` is cot(f / 2) x H / Wd and its `_22` cot(f / 2) x H / Hd
            const f32 cotangent = 1.0f / std::tan(kViewRectFocal * 0.5f);
            const f32 wantFirst = cotangent * f32(rect.height) / f32(size.width);
            const f32 wantSecond = cotangent * f32(rect.height) / f32(size.height);
            const f32 first = standalone.at(0, 0) * projection.scale[0];
            const f32 second = standalone.at(1, 1) * projection.scale[1];
            const bool scales = std::fabs(first - wantFirst) < 1e-5f && std::fabs(second - wantSecond) < 1e-5f;

            std::printf(
                "view rect %ux%u (%.2f, %.2f, %.2f, %.2f): %d,%d %dx%d, aspect %.4f, _11 %.5f _22 %.5f, corners "
                "within %.4f px%s\n",
                size.width, size.height, fractions[0], fractions[1], fractions[2], fractions[3], rect.x, rect.y,
                rect.width, rect.height, projection.aspect, first, second, worst,
                scales ? "" : " (the scales are not the exe's)");
            if (worst > kViewRectEdgeTolerance || !scales) bad++;
            cases++;
        }
    }

    std::printf("view rect: %d of %d cases off the rectangle or the exe's scales\n", bad, cases);
    return bad == 0 ? 0 : 1;
}

// ---- --check-particle-follow ----

namespace {

constexpr u32 kFollowTranslationFlags = 0x1000;  // the emitter definition's flag the 0x4E6FD0 branch tests
constexpr int kParticleLifetime = 10;  // the emitter's phase time and the particle's remaining time
constexpr f32 kStepSeconds = 1.0f / 60.0f;  // one tick
constexpr f32 kDisplacementTolerance = 1e-5f;
constexpr f32 kVelocityTolerance = 1e-6f;

}  // namespace

int particleFollowCheck() {
    // 0x4E6FD0: the 0x1000-only branch follows translation without rotating velocity.
    // Move and turn a live emitter, comparing against an otherwise identical stationary one.
    for (u32 flags : {0u, kFollowTranslationFlags}) {
        auto definition = std::make_shared<LyN::Particles::EmitterDef>();
        definition->parFlags = flags;
        definition->phases.emplace_back();
        definition->phases[0].timeMax = kParticleLifetime;
        definition->phases[0].timeMin = definition->phases[0].timeMax;

        LyN::Particles::ParticleSystem stationary;
        LyN::Particles::Emitter emitter;
        emitter.def = definition;
        emitter.element.flags = LyN::Particles::ElementFlags::kUpdated | LyN::Particles::ElementFlags::kFollowObject;
        emitter.steppedMatrix = Gear::Mat4::identity();
        emitter.matrix = emitter.steppedMatrix;
        emitter.state = 1;

        LyN::Particles::Particle particle;
        particle.fresh = false;
        particle.pos = {1, 2, 3};
        particle.vel = {0.2f, 0.3f, 0.4f};
        particle.remaining = kParticleLifetime;
        particle.invLife = 0.1f;
        emitter.particles.push_back(particle);
        stationary.emitters.push_back(emitter);
        LyN::Particles::ParticleSystem moved = stationary;

        // a quarter turn about z, then moved by (10, 20, 30)
        Gear::Mat4 transform = Gear::Mat4::identity();
        transform.m[5] = 0;
        transform.m[0] = transform.m[5];
        transform.m[1] = 1;
        transform.m[4] = -1;
        transform.m[12] = 10;
        transform.m[13] = 20;
        transform.m[14] = 30;
        LyN::Particles::systemPlace(moved, transform);
        LyN::Particles::systemStep(stationary, kStepSeconds);
        LyN::Particles::systemStep(moved, kStepSeconds);

        const auto& stationaryParticle = stationary.emitters[0].particles.at(0);
        const auto& movedParticle = moved.emitters[0].particles.at(0);
        const Gear::Vec3 delta = movedParticle.pos - stationaryParticle.pos;
        const Gear::Vec3 expected = flags ? Gear::Vec3{10, 20, 30} : Gear::Vec3{};

        if (Gear::length(delta - expected) > kDisplacementTolerance ||
            Gear::length(movedParticle.vel - stationaryParticle.vel) > kVelocityTolerance) {
            std::fprintf(stderr, "FAIL particle follow %X: displacement %.6f %.6f %.6f\n", flags, delta.x, delta.y,
                         delta.z);
            return 1;
        }
    }

    std::puts("ok  PAM 0x1000 carries existing particles by emitter translation without turning velocity");
    std::puts("ok  particles without follow flags remain in world space");
    return 0;
}

// ---- --check-particle-spawn ----

namespace {

constexpr f32 kSpawnStep = 1.0f / 30.0f;  // one step: with 30 particles a second, exactly one spawns in it
constexpr f32 kSpawnTolerance = 1e-4f;
constexpr f32 kQuarterTurnAngle = 1.5707964f;
int spawnFailures = 0;

void spawnExpect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) spawnFailures++;
}

bool spawnNear(Gear::Vec3 value, Gear::Vec3 expected) { return Gear::length(value - expected) <= kSpawnTolerance; }

// A system of one emitter that spawns one particle in its first step (30 a second over a 1/30 s step) at the origin,
// along the given axes, with the .pam fields the check sets
struct SpawnCase {
    std::shared_ptr<LyN::Particles::EmitterDef> def = std::make_shared<LyN::Particles::EmitterDef>();
    LyN::Particles::ParticleSystem system;

    SpawnCase() {
        def->nbPerSec = 30.0f;
        def->phases.emplace_back();
        def->phases[0].timeMin = 10.0f;
        def->phases[0].timeMax = 10.0f;
    }

    // Makes the emitter, steps the system once and returns the emitter
    LyN::Particles::Emitter& step(Gear::Vec3 axisX = {1, 0, 0}, Gear::Vec3 axisY = {0, 1, 0},
                                  Gear::Vec3 axisZ = {0, 0, 1}, f32 scale = 1.0f) {
        LyN::Particles::Emitter emitter;
        emitter.def = def;
        emitter.element.flags = LyN::Particles::ElementFlags::kUpdated | LyN::Particles::ElementFlags::kEmitting;
        emitter.matrix = Gear::Mat4::identity();
        emitter.steppedMatrix = emitter.matrix;
        emitter.axes[0] = axisX;
        emitter.axes[1] = axisY;
        emitter.axes[2] = axisZ;
        emitter.capacity = 4;
        emitter.scale = scale;
        system.emitters.push_back(emitter);
        LyN::Particles::systemStep(system, kSpawnStep);

        return system.emitters.back();
    }
};

// A view with a camera for a check, and the one it replaced given back
struct ViewForCheck {
    LyN::Camera::View* view = LyN::Camera::viewMutable(0);
    LyN::Camera::View before = *view;

    ViewForCheck() {
        view->hasCamera = true;
        view->matrix = Gear::Mat4::identity();
    }

    ~ViewForCheck() { *view = before; }
};

}  // namespace

int particleSpawnCheck() {
    // PARFlags 0x40000 (0x4E12A0, 0x4E4B10): the particle is put back along the item's movement since its last step and
    // given that movement as velocity, both times OBJTFactor. The emitter's scale 2 makes the update's move (the
    // velocity times 2 / 30) show the placement: position = -k D + 2 k D = k D, velocity = k D / dt
    {
        SpawnCase spawn;
        spawn.def->parFlags = LyN::Particles::ParFlags::kInheritVelocity;
        spawn.def->objtFactor = 0.5f;
        spawn.system.position = {1, 2, 3};
        spawn.system.previousPosition = {0, 0, 0};
        const LyN::Particles::Particle& particle = spawn.step({1, 0, 0}, {0, 1, 0}, {0, 0, 1}, 2.0f).particles.at(0);
        spawnExpect(spawnNear(particle.vel, {15, 30, 45}),
                    "PARFlags 0x40000 adds the item's movement x OBJTFactor / dt to the velocity");
        spawnExpect(spawnNear(particle.pos, {0.5f, 1.0f, 1.5f}),
                    "PARFlags 0x40000 puts the particle back by the item's movement x OBJTFactor");
        spawnExpect(spawnNear(spawn.system.previousPosition, {1, 2, 3}),
                    "the item's previous position becomes its position after a step that found it moved");
    }

    // speed type 0xF (0x4E4B10): towards the eye of the nearest view, at the emitter's speed
    {
        ViewForCheck view;
        view.view->matrix.m[12] = 10.0f;
        SpawnCase first;
        first.def->speedType = 0xF;
        first.def->speedMin = 4.0f;
        first.def->speedMax = 4.0f;
        spawnExpect(spawnNear(first.step().particles.at(0).vel, {4, 0, 0}),
                    "speed type 0xF goes to the nearest view's eye (10, 0, 0) at the speed");

        view.view->matrix.m[12] = 0.0f;
        view.view->matrix.m[13] = -5.0f;
        SpawnCase second;
        second.def->speedType = 0xF;
        second.def->speedMin = 4.0f;
        second.def->speedMax = 4.0f;
        spawnExpect(spawnNear(second.step().particles.at(0).vel, {0, -4, 0}),
                    "speed type 0xF follows the eye (0, -5, 0)");
    }

    // a mesh emitter's start angles take the Euler angles of the emitter's axes (0xB62440): a quarter turn about z
    {
        SpawnCase spawn;
        spawn.def->renderType = 2;
        spawn.def->meshes.push_back(1);
        spawn.def->parFlags = LyN::Particles::ParFlags::kTumble;
        const LyN::Particles::Particle& particle = spawn.step({0, 1, 0}, {-1, 0, 0}, {0, 0, 1}).particles.at(0);
        spawnExpect(std::fabs(particle.tumble[1] - kQuarterTurnAngle) <= kSpawnTolerance &&
                        std::fabs(particle.angle) <= kSpawnTolerance &&
                        std::fabs(particle.tumble[0]) <= kSpawnTolerance,
                    "a mesh particle starts with the emitter's Euler angles (0, 0, a quarter turn about z)");
    }

    // orientation 0x10: two unit vectors from the spawn, which the quad takes as its normal and up
    {
        SpawnCase spawn;
        spawn.def->orientation = 0x10;
        LyN::Particles::Emitter& emitter = spawn.step();
        emitter.materialKey = 1;
        const LyN::Particles::Particle& particle = emitter.particles.at(0);
        spawnExpect(std::fabs(Gear::length(particle.fixedNormal) - 1.0f) <= kSpawnTolerance &&
                        std::fabs(Gear::length(particle.fixedUp) - 1.0f) <= kSpawnTolerance,
                    "orientation 0x10 draws two unit vectors at the spawn");

        std::vector<LyN::Particles::ParticleVertex> vertices;
        std::vector<LyN::Particles::ParticleBatch> batches;
        LyN::Particles::quadsBuild({&spawn.system}, {0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 1, 0}, vertices, batches);
        spawnExpect(
            vertices.size() == 4 &&
                spawnNear({vertices[0].normal[0], vertices[0].normal[1], vertices[0].normal[2]}, particle.fixedNormal),
            "orientation 0x10 draws the quad with the particle's own normal");
    }

    // PARFlags 0x8000: the angular speed's sign by the direction against the view's right (and 0x20000: V mirrored)
    {
        ViewForCheck view;
        SpawnCase left;
        left.def->parFlags = LyN::Particles::ParFlags::kSignByFacing | LyN::Particles::ParFlags::kSwapUvMirrored;
        left.def->speedType = 3;  // along -X
        left.def->speedMin = 1.0f;
        left.def->speedMax = 1.0f;
        left.def->angleMin = 2.0f;
        left.def->angleMax = 2.0f;
        const LyN::Particles::Particle& leftParticle = left.step().particles.at(0);
        spawnExpect(
            leftParticle.angularSpeed == -2.0f && leftParticle.uv[1] == 1.0f && leftParticle.uv[3] == 0.0f,
            "PARFlags 0x8000 turns a particle moving against the view's right the other way, 0x20000 mirrors V");

        SpawnCase right;
        right.def->parFlags = LyN::Particles::ParFlags::kSignByFacing | LyN::Particles::ParFlags::kSwapUvMirrored;
        right.def->speedType = 0;  // along +X
        right.def->speedMin = 1.0f;
        right.def->speedMax = 1.0f;
        right.def->angleMin = 2.0f;
        right.def->angleMax = 2.0f;
        const LyN::Particles::Particle& rightParticle = right.step().particles.at(0);
        spawnExpect(rightParticle.angularSpeed == 2.0f && rightParticle.uv[1] == 0.0f && rightParticle.uv[3] == 1.0f,
                    "PARFlags 0x8000 keeps the angular speed of a particle moving with the view's right");
    }

    // a position ring (+0x54, 0x4E12A0): the first spawn positions of an emitter on a shape are kept and, once the ring
    // is full, replayed in turn
    {
        SpawnCase spawn;
        spawn.def->shape = 3;
        spawn.def->oldShape = 8;
        spawn.def->radius = 1.0f;
        spawn.def->positionRingSize = 2;
        spawn.step();
        for (int step = 0; step < 3; step++) LyN::Particles::systemStep(spawn.system, kSpawnStep);
        const auto& particles = spawn.system.emitters[0].particles;

        spawnExpect(particles.size() == 4 && spawnNear(particles[2].pos, particles[0].pos) &&
                        spawnNear(particles[3].pos, particles[1].pos) && !spawnNear(particles[1].pos, particles[0].pos),
                    "a position ring of 2 replays the first two spawn positions for the third and fourth");
    }

    // the shared sources (0x4E12A0): which generator the numbers of one spawn come from, and how many, in the exe's
    // order (the 17-bit generator for the lifetime, a mesh pick, a random tile and the shape's bits; the four-lane one
    // for the palette; the shared table for the rest); the step's update draws nothing for these emitters
    {
        struct Counts {
            u32 table = 0, lcg = 0, lanes = 0;
        };

        auto count = [](SpawnCase& spawn) {
            Gear::RandomTable& table = Gear::randomTable();
            const u32 cursor = table.cursor;
            const Gear::Rand17 lcgBefore = Gear::rand17();
            const Gear::Rand16x4 lanesBefore = Gear::rand16x4();
            spawn.step();

            Counts counts;
            counts.table = table.cursor - cursor;
            Gear::Rand17 lcg = lcgBefore;
            while (lcg.state != Gear::rand17().state && counts.lcg < 16) {
                lcg.step();
                counts.lcg++;
            }

            Gear::Rand16x4 lanes = lanesBefore;
            auto same = [&]() {
                for (int lane = 0; lane < 4; lane++)
                    if (lanes.state[lane] != Gear::rand16x4().state[lane]) return false;
                return true;
            };

            while (!same() && counts.lanes < 16) {
                lanes.step();
                counts.lanes++;
            }

            return counts;
        };

        auto expectCounts = [&](SpawnCase& spawn, u32 table, u32 lcg, u32 lanes, const char* what) {
            const Counts counts = count(spawn);
            std::printf("     %s: table %u, 17-bit %u, four-lane %u\n", what, counts.table, counts.lcg, counts.lanes);
            spawnExpect(counts.table == table && counts.lcg == lcg && counts.lanes == lanes, what);
        };

        // a point, along x, no cone: the lifetime and the shape's bits (17-bit); the size's x and y, the two mirror
        // entries, the speed, the three angular speeds, the start angle and the three accelerations (table)
        SpawnCase plain;
        expectCounts(plain, 12, 2, 0, "a plain spawn draws 12 table entries and 2 of the 17-bit generator");

        SpawnCase colours;
        colours.def->parFlags = LyN::Particles::ParFlags::kRandomColor;
        expectCounts(
            colours, 13, 2, 2,
            "random colours: the palette steps the four-lane generator twice, the start colour draws one entry");

        SpawnCase cone;
        cone.def->speedAngle1 = 0.1f;
        expectCounts(cone, 14, 2, 0, "a cone draws its two angles");

        SpawnCase sphere;
        sphere.def->oldShape = 8;
        sphere.def->shape = 3;
        expectCounts(sphere, 15, 2, 0, "a sphere draws the azimuth, the elevation and the radius");

        SpawnCase sphereSurface;
        sphereSurface.def->shape = 3;
        sphereSurface.def->parFlags = LyN::Particles::ParFlags::kSurface;
        expectCounts(sphereSurface, 14, 2, 0, "a sphere on its surface draws no radius");

        SpawnCase mesh;
        mesh.def->renderType = 2;
        mesh.def->meshes.push_back(1);
        expectCounts(mesh, 15, 3, 0,
                     "a mesh emitter picks its mesh (17-bit) and draws the size's z and two more start angles");

        SpawnCase facing;
        facing.def->parFlags = LyN::Particles::ParFlags::kSignByFacing;
        expectCounts(facing, 10, 2, 0, "PARFlags 0x8000 draws the angular speed once");

        SpawnCase tile;
        tile.def->phases[0].uvMode = 2;
        tile.def->phases[0].uvDivX = 4;
        tile.def->phases[0].uvDivY = 4;
        expectCounts(tile, 12, 3, 0, "a random UV tile is drawn from the 17-bit generator");

        SpawnCase axes;
        axes.def->orientation = 0x10;
        expectCounts(axes, 18, 2, 0, "orientation 0x10 draws six entries");
    }

    return spawnFailures ? 1 : 0;
}

// ---- --check-particle-volume ----

namespace {

// A golden line of the particle volume file: the same words as the occluder lines' Reader, but only floats and words
struct ParticleVolumeReader {
    std::istringstream ss;
    explicit ParticleVolumeReader(const std::string& line) : ss(line) {}

    std::string word() {
        std::string text;
        ss >> text;
        return text;
    }

    f32 flt() { return floatOf(u32(std::strtoul(word().c_str(), nullptr, kHexBase))); }
};

constexpr int kMaxReportedVolumes = 8;  // the differing cases printed

}  // namespace

int particleVolumeCheck(const char* path) {
    std::ifstream in(path);
    if (!in) {
        std::printf("particle volume: cannot read %s\n", path);
        return 1;
    }

    int cases = 0;
    int bad = 0;
    int lists = 0;
    int empty = 0;
    int nulls = 0;
    int emitters = 0;
    std::string text;
    int line = 0;
    while (std::getline(in, text)) {
        line++;
        if (text.empty()) continue;

        ParticleVolumeReader reader(text);
        if (reader.word() != "B") continue;

        const size_t slots = size_t(std::strtoul(reader.word().c_str(), nullptr, kDecimalBase));
        std::vector<LyN::Particles::VolumeEmitter> list;
        for (size_t i = 0; i < slots; i++) {
            const std::string kind = reader.word();
            if (kind == "-") {
                empty++;
            } else if (kind == "N") {  // an emitter without a .pam: not in the engine's list (0x538730 skips it)
                nulls++;
            } else {
                LyN::Particles::VolumeEmitter emitter;
                for (auto& row : emitter.rows)
                    for (f32& value : row) value = reader.flt();
                emitter.translation = {reader.flt(), reader.flt(), reader.flt()};
                emitter.lo = {reader.flt(), reader.flt(), reader.flt()};
                emitter.hi = {reader.flt(), reader.flt(), reader.flt()};
                list.push_back(emitter);
                emitters++;
            }
        }

        reader.word();  // |
        f32 want[kBoxFloats];
        f32 wantVolume[kBoxFloats];
        for (f32& value : want) value = reader.flt();
        reader.word();  // |
        for (f32& value : wantVolume) value = reader.flt();

        const LyN::Particles::ParticleBox box = LyN::Particles::itemBox(slots, list);
        const LyN::K3D::ObjectVolume volume = LyN::Particles::boxVolume(box);
        const f32 got[kBoxFloats] = {box.lo.x, box.lo.y, box.lo.z, box.hi.x, box.hi.y, box.hi.z};
        const f32 gotVolume[kBoxFloats] = {volume.center.x, volume.center.y, volume.center.z,
                                           volume.half.x,   volume.half.y,   volume.half.z};
        bool same = true;

        for (int i = 0; i < kBoxFloats; i++)
            same = same && bitsOf(got[i]) == bitsOf(want[i]) && bitsOf(gotVolume[i]) == bitsOf(wantVolume[i]);
        cases++;
        lists += slots != 0;
        if (!same && bad++ < kMaxReportedVolumes)
            std::printf("particle volume: case on line %d differs from the exe's\n", line);
    }

    std::printf("particle volume: %d cases (%d lists with %d emitters, %d empty slots, %d emitters without a .pam), "
                "%d differ from the exe's\n",
                cases, lists, emitters, empty, nulls, bad);
    return bad == 0 && cases > 0 ? 0 : 1;
}

}  // namespace Host::Tools
