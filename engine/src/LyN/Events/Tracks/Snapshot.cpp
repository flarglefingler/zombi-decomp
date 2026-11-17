#include "Events/Tracks/Snapshot.h"

#include <array>
#include <cmath>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Math/matrix.h"
#include "Math/quaternion.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

// The snapshot track (type 20): the bound object follows a source object, or one of its bones, over the cue. The file
// holds the track itself (SnapshotTrack), snapshotTransform (0x842CB0: the transform one cue gives, taking the source's
// position, rotation and scale as the cue's flags say, or blending between two keys with flag 0x20) and the small
// transform-block helpers it works with (snapshotBlock, mul3, scaleMatrix, rotationSet, scaleSet and the conversions
// between a rotation's 3x3 rows and a matrix or a quaternion). The Bink tool also calls snapshotTransform, with its own
// source.
// Was: Snapshot.h / Snapshot.cpp (this file only keeps its name; nothing was folded into it).
// Specs: docs/formats/video.md, docs/formats/animation.md (the menu's idle camera sway), docs/known-bugs.md #140, #141.
//
// Both the unit and the float math in it are built with fused multiply-adds (no -ffp-contract=off): every float
// expression here stays exactly as it was written, and no function is cut.

namespace LyN::Events {
namespace {

// A snapshot cue's payload (0x842CB0): the source object's key (+0), its bone (+4), the m_snapFlags (+8), and with
// flag 1 the offset transform block (+12, 0x90 bytes)
constexpr size_t kSourceBoneOffset = 4;
constexpr size_t kSnapFlagsOffset = 8;
constexpr size_t kOffsetBlockOffset = 12;
constexpr size_t kOffsetBlockSize = 0x90;
constexpr size_t kSnapshotKeySize = 12;  // a cue shorter than this carries no key

constexpr u32 kNoBone = 0xff;  // the cue's bone when it follows the object itself (0x842CB0)

// A cue's flags (EventCueRef::flags)
constexpr u16 kCueFlagOff = 2;  // an off cue: nothing is applied

// The snapshot's flags (m_snapFlags, 0x842CB0)
constexpr u32 kSnapOffset = 1;          // the offset block applies to the source first (0x4E41F0)
constexpr u32 kSnapPosition = 4;        // the bound object takes the source's position
constexpr u32 kSnapRotation = 8;        // ... its rotation
constexpr u32 kSnapScale = 0x10;        // ... its scale
constexpr u32 kSnapInterpolate = 0x20;  // between this cue's key and the next ones

// A transform block (mth::TrMatrix, Math/Trmatrix.h): its rows are four floats wide; flag 1 says it is scaled
constexpr int kBlockStride = 4;
constexpr u32 kBlockScaledFlag = 1;

// 0x62FD60: a scale matrix this near the identity is no scale
constexpr f32 kScaleIdentityTolerance = 0.0001f;

// A key time no cue has: this channel has no key yet (the largest float, as the original's marker)
constexpr f32 kNoKeyTime = 3.402822e+38f;

// 0x842CB0 works on transform blocks (mth::TrMatrix: the axes with their scale, and without). The
// engine keeps an object's axes with their scale: unscaled (fromMat4's test) they're both blocks
// as they are, scaled fromMat4's normalised rotation block is the second. [I] The exe's block
// keeps its scale flag rather than detecting it.
LyN::Math::TrMatrix snapshotBlock(const Gear::Mat4& matrix) {
    LyN::Math::TrMatrix block = LyN::Math::TrMatrix::fromMat4(matrix);
    if (!block.scaled()) {
        for (int i = 0; i < 3; ++i) {
            for (int c = 0; c < 3; ++c) {
                const f32 value = matrix.at(c, i);
                block.r[kBlockStride * i + c] = value;
                block.m[kBlockStride * i + c] = value;
            }
        }
    }

    return block;
}

constexpr size_t kRowsElementCount = 9;

using Rows = std::array<f32, kRowsElementCount>;  // a 3x3 by rows (row i = m[3i..3i+2])

// 0x4B0D20 / 0x4B0EE0's 3x3: out[i][j] = (a[i][0]·b[0][j] + a[i][1]·b[1][j]) + a[i][2]·b[2][j]
Rows mul3(const Rows& left, const f32* right, size_t stride) {
    Rows out{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[size_t(3 * i + j)] = (left[size_t(3 * i)] * right[j] + left[size_t(3 * i + 1)] * right[stride + j]) +
                                     left[size_t(3 * i + 2)] * right[2 * stride + j];
        }
    }

    return out;
}

// 0x4B5C50: the block's scale (0xB637A0: s[i][j] = (m_i·r_j), each dot (x + y) + z), the
// identity unscaled (0x4791A0)
Rows scaleMatrix(const LyN::Math::TrMatrix& block) {
    if (!block.scaled()) return {1, 0, 0, 0, 1, 0, 0, 0, 1};

    Rows scale{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            scale[size_t(3 * i + j)] = (block.m[kBlockStride * i] * block.r[kBlockStride * j] +
                                        block.m[kBlockStride * i + 1] * block.r[kBlockStride * j + 1]) +
                                       block.m[kBlockStride * i + 2] * block.r[kBlockStride * j + 2];
        }
    }

    return scale;
}

// 0x4B5EF0: the rotation set, a scaled block keeping its scale (its axes the scale times the
// new rotation, 0x4B0EE0)
void rotationSet(LyN::Math::TrMatrix& block, const Rows& rotation) {
    const Rows scale = scaleMatrix(block);
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) block.r[kBlockStride * i + c] = rotation[size_t(3 * i + c)];
    }

    const Rows axes = block.scaled() ? mul3(scale, block.r, kBlockStride) : rotation;
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) block.m[kBlockStride * i + c] = axes[size_t(3 * i + c)];
    }
}

// 0x62FD60: a scale within 0.0001 of the identity drops the block's (0x62FD20), any other makes
// its axes the scale times its rotation (0x4B0D20) and sets its flag
void scaleSet(LyN::Math::TrMatrix& block, const Rows& scale) {
    auto near = [](f32 value, f32 target) { return std::fabs(value - target) < kScaleIdentityTolerance; };
    if (near(scale[0], 1) && near(scale[4], 1) && near(scale[8], 1) && near(scale[1], 0) && near(scale[2], 0) &&
        near(scale[3], 0) && near(scale[5], 0) && near(scale[6], 0) && near(scale[7], 0)) {
        LyN::Math::dropScale(block);
        return;
    }

    const Rows axes = mul3(scale, block.r, kBlockStride);
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) block.m[kBlockStride * i + c] = axes[size_t(3 * i + c)];
    }

    block.flags |= kBlockScaledFlag;
}

Rows rotationRows(const LyN::Math::TrMatrix& block) {
    return {block.r[0], block.r[1], block.r[2], block.r[4], block.r[5],
            block.r[6], block.r[8], block.r[9], block.r[10]};
}

Rows quatRows(LyN::Math::Quat quaternion) {
    const Gear::Mat4 matrix = LyN::Math::quatMatrix(quaternion);  // 0xBB5C90
    return {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0), matrix.at(0, 1), matrix.at(1, 1),
            matrix.at(2, 1), matrix.at(0, 2), matrix.at(1, 2), matrix.at(2, 2)};
}

LyN::Math::Quat rowsQuat(const Rows& rows) {  // 0xBB53F0
    Gear::Mat4 matrix;
    for (int i = 0; i < 3; ++i) {
        for (int c = 0; c < 3; ++c) matrix.at(c, i) = rows[size_t(3 * i + c)];
    }

    return LyN::Math::matrixQuat(matrix);
}

}  // namespace

Gear::Mat4 snapshotMatrix(const LyN::Math::TrMatrix& block) { return block.toMat4(); }

std::optional<LyN::Math::TrMatrix> snapshotTransform(std::span<const SnapshotCue> cues, const SnapshotSource& source,
                                                     size_t cue, const Gear::Mat4& target, f32 frameDelay, f32 cueTime,
                                                     bool interpolate) {
    // 0x842CB0(cue, interpolate = the cue's snap flag 0x20, passed as param_7). The cue's source
    // object (+8, OBJRef) and, unless 0xFF, its bone (+0xC, 0x635660 in the class-6 skeleton)
    // must resolve, or it returns without writing. [I] 0x843DF0 then sets the bound object's
    // transform from its uninitialised block (docs/known-bugs.md #141); the engine leaves it.
    const SnapshotCue& key = cues[cue];
    if (!key.keyed) return std::nullopt;

    const std::optional<Gear::Mat4> sourceMatrix = source(cue);
    if (!sourceMatrix) return std::nullopt;

    const u32 flags = key.flags;
    if (!(interpolate && (flags & kSnapInterpolate))) {
        // The source's transform, or its bone's world transform (0x6379F0 -> 0xB64820); the
        // menu's CineEVT_CamsSnap names CineCAM_Bone (0x36B0CEC4), whose animated pose
        // supplies the idle camera sway.
        Gear::Mat4 from = *sourceMatrix;
        if (flags & kSnapOffset) {
            // 0x4E41F0(the cue's offset, source) before the position and rotation are taken
            if (!key.offset) return std::nullopt;
            from = LyN::Math::mul(key.offset->toMat4(), from);
        }

        const LyN::Math::TrMatrix sourceBlock = snapshotBlock(from);

        // 0x48F550 of the bound object's block
        LyN::Math::TrMatrix result = snapshotBlock(target);

        // the position
        if (flags & kSnapPosition) result.t = sourceBlock.t;

        // the rotation (0x4B5EF0)
        if (flags & kSnapRotation) rotationSet(result, rotationRows(sourceBlock));

        // the scale (0x4B5C50, 0x62FD60)
        if (flags & kSnapScale) scaleSet(result, scaleMatrix(sourceBlock));

        return result;
    }

    // Flag 0x20: between keys. The keys are the cues from this one on that carry each channel
    // (4 position, 8 rotation, 0x10 scale): the first such at or after it (`from`), then the
    // first after it (`to`), each sampled by the same snapshot without interpolation at its own
    // cue. Times are cue frames × the list's frame delay; now is this cue's start plus its time.
    const f32 delay = frameDelay;
    const f32 now = f32(key.frame) * delay + cueTime;
    f32 posFrom = kNoKeyTime;
    f32 rotFrom = kNoKeyTime;
    f32 scaleFrom = kNoKeyTime;
    f32 posTo = kNoKeyTime;
    f32 rotTo = kNoKeyTime;
    f32 scaleTo = kNoKeyTime;
    Gear::Vec3 posA, posB;
    LyN::Math::Quat rotA{}, rotB{};
    Rows scaleA{}, scaleB{};

    // The snapshot buffer the sampled keys share (local_23c): a key that reuses another's
    // time reads the buffer as the last sample left it.
    LyN::Math::TrMatrix buffer = snapshotBlock(target);
    auto sample = [&](size_t sampleCue) {
        if (auto sampledBlock = snapshotTransform(cues, source, sampleCue, target, frameDelay, cueTime, false)) {
            buffer = *sampledBlock;
        }
    };

    const size_t last = cues.size() - 1;  // vt+0x4C - 1: the terminal cue
    for (size_t cueAt = cue;
         cueAt < last && (posFrom == kNoKeyTime || rotFrom == kNoKeyTime || scaleFrom == kNoKeyTime); ++cueAt) {
        const SnapshotCue& candidate = cues[cueAt];
        if (!candidate.keyed) break;

        const u32 candidateFlags = candidate.flags;
        bool sampled = false;
        const f32 time = f32(candidate.frame) * delay;

        if (posFrom == kNoKeyTime && (candidateFlags & kSnapPosition)) {
            posFrom = time;
            if (!sampled) {
                sample(cueAt);
                sampled = true;
            }

            posA = buffer.t;
        }

        if (rotFrom == kNoKeyTime && (candidateFlags & kSnapRotation)) {
            rotFrom = time;
            if (!sampled) {
                sample(cueAt);
                sampled = true;
            }

            rotA = rowsQuat(rotationRows(buffer));
        }

        if (scaleFrom == kNoKeyTime && (candidateFlags & kSnapScale)) {
            scaleFrom = time;
            if (!sampled) {
                sample(cueAt);
                sampled = true;
            }

            scaleA = scaleMatrix(buffer);
        }
    }

    // The original's loop ends once the next position and scale and the first rotation
    // (not the next one) are found (docs/known-bugs.md #140)
    for (size_t cueAt = cue + 1;
         cueAt < last && !(posTo != kNoKeyTime && rotFrom != kNoKeyTime && scaleTo != kNoKeyTime); ++cueAt) {
        const SnapshotCue& candidate = cues[cueAt];
        if (!candidate.keyed) break;

        const u32 candidateFlags = candidate.flags;
        bool sampled = false;
        const f32 time = f32(candidate.frame) * delay;

        if (posTo == kNoKeyTime && (candidateFlags & kSnapPosition)) {
            posTo = time;
            if (!sampled && posTo != posFrom) {
                sample(cueAt);
                sampled = true;
            }

            posB = buffer.t;
        }

        if (rotTo == kNoKeyTime && (candidateFlags & kSnapRotation)) {
            rotTo = time;
            if (!sampled && rotTo != rotFrom) {
                sample(cueAt);
                sampled = true;
            }

            rotB = rowsQuat(rotationRows(buffer));
        }

        if (scaleTo == kNoKeyTime && (candidateFlags & kSnapScale)) {
            scaleTo = time;
            if (!sampled && scaleTo != scaleFrom) {
                sample(cueAt);
                sampled = true;
            }

            scaleB = scaleMatrix(buffer);
        }
    }

    LyN::Math::TrMatrix result = snapshotBlock(target);
    if (posFrom != kNoKeyTime) {
        if (posTo == kNoKeyTime || posTo == posFrom) {
            result.t = posA;
        } else {
            // a·(1 − t) then + b·t (0x4BC970)
            const f32 t = (now - posFrom) / (posTo - posFrom);
            const f32 one = 1.0f - t;
            result.t = {posA.x * one + posB.x * t, posA.y * one + posB.y * t, posA.z * one + posB.z * t};
        }
    }

    if (rotFrom != kNoKeyTime) {
        if (rotTo == kNoKeyTime || rotTo == rotFrom) {
            rotationSet(result, quatRows(rotA));  // 0xBB5C90, 0x4B5EF0
        } else {
            const f32 t = (now - rotFrom) / (rotTo - rotFrom);
            rotationSet(result, quatRows(LyN::Math::slerp(rotA, rotB, t)));  // 0xBB5810, 0x7BEAD0
        }
    }

    if (scaleFrom != kNoKeyTime) {
        if (scaleTo == kNoKeyTime || scaleTo == scaleFrom) {
            scaleSet(result, scaleA);
        } else {
            f32 t = (now - scaleFrom) / (scaleTo - scaleFrom);

            // A nested ternary on purpose: an if chain here compiles to other instructions (checked).
            t = t - 0.0f < 0.0f ? 0.0f : 1.0f - t < 0.0f ? 1.0f : t;

            Rows blended{};
            for (size_t i = 0; i < kRowsElementCount; ++i) blended[i] = (scaleB[i] - scaleA[i]) * t + scaleA[i];
            scaleSet(result, blended);
        }
    }

    return result;
}

void SnapshotTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x843DF0 -> 0x842CB0: a snapshot follows its referenced source object for the
    // duration of the cue, and 0x62F880 sets the result as the bound object's transform.
    // CineEVT_CamsSnap binds CineCAM.obj to the animated CineCAM_mesh.obj for its looping
    // 76-frame track.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    LyN::Objects::GameObject* target = event.targetObject(track);

    if (Gear::traceOn(Gear::Channel::Eve) && fraction < 0.03f)
        Gear::trace(Gear::Channel::Eve, "EVE snapshot %08X target %08X\n", event.fileKey(), target ? target->key() : 0);
    if (!target || cue >= ref.cues.size() || (ref.cues[cue].flags & kCueFlagOff)) return;

    const auto data = file.trackList.data();
    std::vector<SnapshotCue> cues(ref.cues.size());
    for (size_t index = 0; index < cues.size(); ++index) {
        const EventCueRef& cueRef = ref.cues[index];
        cues[index].frame = cueRef.frame;
        if (cueRef.payloadSize < kSnapshotKeySize) continue;

        cues[index].keyed = true;
        cues[index].flags = Gear::readU32(data.data() + cueRef.payload + kSnapFlagsOffset);
        if ((cues[index].flags & kSnapOffset) && cueRef.payloadSize >= kOffsetBlockOffset + kOffsetBlockSize) {
            LyN::Math::TrMatrix offset;
            std::memcpy(&offset, data.data() + cueRef.payload + kOffsetBlockOffset, sizeof(offset));
            cues[index].offset = offset;
        }
    }

    auto source = [&](size_t index) -> std::optional<Gear::Mat4> {
        const size_t payload = ref.cues[index].payload;
        LyN::Objects::GameObject* object =
            event.owner()->world().loadedObject(file.trackList.keyAt(payload, Gear::readU32(data.data() + payload)));
        if (!object) return std::nullopt;

        const u32 bone = Gear::readU32(data.data() + payload + kSourceBoneOffset);
        Gear::Mat4 transform = object->matrix;
        if (bone != kNoBone) {
            auto* skeleton = dynamic_cast<LyN::Skeleton::Modifier*>(object->modifier(LyN::Skeleton::kComponent, 0));
            if (!skeleton || skeleton->skeleton().find(bone) < 0) return std::nullopt;
            transform = LyN::Math::mul(skeleton->bone(bone), transform);
        }

        return transform;
    };

    const f32 cueTime = event.transport().state(track).cueTime;
    if (const auto result =
            snapshotTransform(cues, source, cue, target->matrix, file.timeline.frameDelay, cueTime, true)) {
        const Gear::Mat4 matrix = snapshotMatrix(*result);
        target->matrixSetM44(&matrix);
    }
}

}  // namespace LyN::Events
