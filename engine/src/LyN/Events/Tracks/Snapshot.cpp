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

namespace LyN::Events {
namespace {

// 0x842CB0 works on transform blocks (mth::TrMatrix: the axes with their scale, and without). The
// engine keeps an object's axes with their scale: unscaled (fromMat4's test) they're both blocks
// as they are, scaled fromMat4's normalised rotation block is the second. [I] The exe's block
// keeps its scale flag rather than detecting it.
LyN::Math::TrMatrix snapshotBlock(const Gear::Mat4& m) {
    LyN::Math::TrMatrix t = LyN::Math::TrMatrix::fromMat4(m);
    if (!t.scaled())
        for (int i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) t.m[4 * i + c] = t.r[4 * i + c] = m.at(c, i);

    return t;
}

using Rows = std::array<f32, 9>;  // a 3x3 by rows (row i = m[3i..3i+2])

// 0x4B0D20 / 0x4B0EE0's 3x3: out[i][j] = (a[i][0]·b[0][j] + a[i][1]·b[1][j]) + a[i][2]·b[2][j]
Rows mul3(const Rows& a, const f32* b, size_t stride) {
    Rows out{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out[size_t(3 * i + j)] = (a[size_t(3 * i)] * b[j] + a[size_t(3 * i + 1)] * b[stride + j]) +
                                     a[size_t(3 * i + 2)] * b[2 * stride + j];

    return out;
}

// 0x4B5C50: the block's scale (0xB637A0: s[i][j] = (m_i·r_j), each dot (x + y) + z), the
// identity unscaled (0x4791A0)
Rows scaleMatrix(const LyN::Math::TrMatrix& t) {
    if (!t.scaled()) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    Rows s{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            s[size_t(3 * i + j)] =
                (t.m[4 * i] * t.r[4 * j] + t.m[4 * i + 1] * t.r[4 * j + 1]) + t.m[4 * i + 2] * t.r[4 * j + 2];

    return s;
}

// 0x4B5EF0: the rotation set, a scaled block keeping its scale (its axes the scale times the
// new rotation, 0x4B0EE0)
void rotationSet(LyN::Math::TrMatrix& t, const Rows& rotation) {
    const Rows scale = scaleMatrix(t);
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.r[4 * i + c] = rotation[size_t(3 * i + c)];
    const Rows axes = t.scaled() ? mul3(scale, t.r, 4) : rotation;
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.m[4 * i + c] = axes[size_t(3 * i + c)];
}

// 0x62FD60: a scale within 0.0001 of the identity drops the block's (0x62FD20), any other makes
// its axes the scale times its rotation (0x4B0D20) and sets its flag
void scaleSet(LyN::Math::TrMatrix& t, const Rows& s) {
    auto near = [](f32 v, f32 to) { return std::fabs(v - to) < 0.0001f; };
    if (near(s[0], 1) && near(s[4], 1) && near(s[8], 1) && near(s[1], 0) && near(s[2], 0) && near(s[3], 0) &&
        near(s[5], 0) && near(s[6], 0) && near(s[7], 0)) {
        LyN::Math::dropScale(t);
        return;
    }

    const Rows axes = mul3(s, t.r, 4);
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.m[4 * i + c] = axes[size_t(3 * i + c)];
    t.flags |= 1;
}

Rows rotationRows(const LyN::Math::TrMatrix& t) {
    return {t.r[0], t.r[1], t.r[2], t.r[4], t.r[5], t.r[6], t.r[8], t.r[9], t.r[10]};
}

Rows quatRows(LyN::Math::Quat q) {
    const Gear::Mat4 m = LyN::Math::quatMatrix(q);  // 0xBB5C90
    return {m.at(0, 0), m.at(1, 0), m.at(2, 0), m.at(0, 1), m.at(1, 1), m.at(2, 1), m.at(0, 2), m.at(1, 2), m.at(2, 2)};
}

LyN::Math::Quat rowsQuat(const Rows& r) {  // 0xBB53F0
    Gear::Mat4 m;
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) m.at(c, i) = r[size_t(3 * i + c)];
    return LyN::Math::matrixQuat(m);
}

}  // namespace

Gear::Mat4 snapshotMatrix(const LyN::Math::TrMatrix& t) { return t.toMat4(); }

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
    if (!(interpolate && (flags & 0x20))) {
        // The source's transform, or its bone's world transform (0x6379F0 -> 0xB64820); the
        // menu's CineEVT_CamsSnap names CineCAM_Bone (0x36B0CEC4), whose animated pose
        // supplies the idle camera sway.
        Gear::Mat4 from = *sourceMatrix;
        if (flags & 1) {
            // 0x4E41F0(the cue's offset, source) before the position and rotation are taken
            if (!key.offset) return std::nullopt;
            from = LyN::Math::mul(key.offset->toMat4(), from);
        }

        const LyN::Math::TrMatrix src = snapshotBlock(from);
        LyN::Math::TrMatrix out = snapshotBlock(target);           // 0x48F550 of the bound object's block
        if (flags & 4) out.t = src.t;                        // the position
        if (flags & 8) rotationSet(out, rotationRows(src));  // the rotation (0x4B5EF0)
        if (flags & 0x10) scaleSet(out, scaleMatrix(src));   // the scale (0x4B5C50, 0x62FD60)

        return out;
    }

    // Flag 0x20: between keys. The keys are the cues from this one on that carry each channel
    // (4 position, 8 rotation, 0x10 scale): the first such at or after it (`from`), then the
    // first after it (`to`), each sampled by the same snapshot without interpolation at its own
    // cue. Times are cue frames × the list's frame delay; now is this cue's start plus its time.
    constexpr f32 none = 3.402822e+38f;
    const f32 delay = frameDelay;
    const f32 now = f32(key.frame) * delay + cueTime;
    f32 posFrom = none, rotFrom = none, scaleFrom = none, posTo = none, rotTo = none, scaleTo = none;
    Gear::Vec3 posA, posB;
    LyN::Math::Quat rotA{}, rotB{};
    Rows scaleA{}, scaleB{};

    // The snapshot buffer the sampled keys share (local_23c): a key that reuses another's
    // time reads the buffer as the last sample left it.
    LyN::Math::TrMatrix buffer = snapshotBlock(target);
    auto sample = [&](size_t c) {
        if (auto s = snapshotTransform(cues, source, c, target, frameDelay, cueTime, false)) buffer = *s;
    };

    const size_t last = cues.size() - 1;  // vt+0x4C - 1: the terminal cue
    for (size_t c = cue; c < last && (posFrom == none || rotFrom == none || scaleFrom == none); ++c) {
        const SnapshotCue& k = cues[c];
        if (!k.keyed) break;
        const u32 f = k.flags;
        bool sampled = false;
        const f32 time = f32(k.frame) * delay;

        if (posFrom == none && (f & 4)) {
            posFrom = time;
            if (!sampled) {
                sample(c);
                sampled = true;
            }

            posA = buffer.t;
        }

        if (rotFrom == none && (f & 8)) {
            rotFrom = time;
            if (!sampled) {
                sample(c);
                sampled = true;
            }

            rotA = rowsQuat(rotationRows(buffer));
        }

        if (scaleFrom == none && (f & 0x10)) {
            scaleFrom = time;
            if (!sampled) {
                sample(c);
                sampled = true;
            }

            scaleA = scaleMatrix(buffer);
        }
    }

    // The original's loop ends once the next position and scale and the first rotation
    // (not the next one) are found (docs/known-bugs.md #140)
    for (size_t c = cue + 1; c < last && !(posTo != none && rotFrom != none && scaleTo != none); ++c) {
        const SnapshotCue& k = cues[c];
        if (!k.keyed) break;
        const u32 f = k.flags;
        bool sampled = false;
        const f32 time = f32(k.frame) * delay;

        if (posTo == none && (f & 4)) {
            posTo = time;
            if (!sampled && posTo != posFrom) {
                sample(c);
                sampled = true;
            }

            posB = buffer.t;
        }

        if (rotTo == none && (f & 8)) {
            rotTo = time;
            if (!sampled && rotTo != rotFrom) {
                sample(c);
                sampled = true;
            }

            rotB = rowsQuat(rotationRows(buffer));
        }

        if (scaleTo == none && (f & 0x10)) {
            scaleTo = time;
            if (!sampled && scaleTo != scaleFrom) {
                sample(c);
                sampled = true;
            }

            scaleB = scaleMatrix(buffer);
        }
    }

    LyN::Math::TrMatrix out = snapshotBlock(target);
    if (posFrom != none) {
        if (posTo == none || posTo == posFrom) {
            out.t = posA;
        } else {
            // a·(1 − u) then + b·u (0x4BC970)
            const f32 u = (now - posFrom) / (posTo - posFrom);
            const f32 w = 1.0f - u;
            out.t = {posA.x * w + posB.x * u, posA.y * w + posB.y * u, posA.z * w + posB.z * u};
        }
    }

    if (rotFrom != none) {
        if (rotTo == none || rotTo == rotFrom) {
            rotationSet(out, quatRows(rotA));  // 0xBB5C90, 0x4B5EF0
        } else {
            const f32 u = (now - rotFrom) / (rotTo - rotFrom);
            rotationSet(out, quatRows(LyN::Math::slerp(rotA, rotB, u)));  // 0xBB5810, 0x7BEAD0
        }
    }

    if (scaleFrom != none) {
        if (scaleTo == none || scaleTo == scaleFrom) {
            scaleSet(out, scaleA);
        } else {
            f32 u = (now - scaleFrom) / (scaleTo - scaleFrom);
            u = u - 0.0f < 0.0f ? 0.0f : 1.0f - u < 0.0f ? 1.0f : u;
            Rows s{};
            for (size_t i = 0; i < 9; ++i) s[i] = (scaleB[i] - scaleA[i]) * u + scaleA[i];
            scaleSet(out, s);
        }
    }

    return out;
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
    if (!target || cue >= ref.cues.size() || (ref.cues[cue].flags & 2)) return;
    const auto data = file.trackList.data();
    std::vector<SnapshotCue> cues(ref.cues.size());
    for (size_t c = 0; c < cues.size(); ++c) {
        const EventCueRef& k = ref.cues[c];
        cues[c].frame = k.frame;
        if (k.payloadSize < 12) continue;
        cues[c].keyed = true;
        cues[c].flags = Gear::readU32(data.data() + k.payload + 8);
        if ((cues[c].flags & 1) && k.payloadSize >= 12 + 0x90) {
            LyN::Math::TrMatrix offset;
            std::memcpy(&offset, data.data() + k.payload + 12, sizeof(offset));
            cues[c].offset = offset;
        }
    }

    auto source = [&](size_t c) -> std::optional<Gear::Mat4> {
        const size_t at = ref.cues[c].payload;
        LyN::Objects::GameObject* object =
            event.owner()->world().loadedObject(file.trackList.keyAt(at, Gear::readU32(data.data() + at)));
        if (!object) return std::nullopt;
        const u32 bone = Gear::readU32(data.data() + at + 4);
        Gear::Mat4 from = object->matrix;
        if (bone != 0xff) {
            auto* skeleton = dynamic_cast<LyN::Skeleton::Modifier*>(object->modifier(LyN::Skeleton::kComponent, 0));
            if (!skeleton || skeleton->skeleton().find(bone) < 0) return std::nullopt;
            from = LyN::Math::mul(skeleton->bone(bone), from);
        }
        return from;
    };
    const f32 cueTime = event.transport().state(track).cueTime;
    if (const auto out =
            snapshotTransform(cues, source, cue, target->matrix, file.timeline.frameDelay, cueTime, true)) {
        const Gear::Mat4 m = snapshotMatrix(*out);
        target->matrixSetM44(&m);
    }
}

}  // namespace LyN::Events
