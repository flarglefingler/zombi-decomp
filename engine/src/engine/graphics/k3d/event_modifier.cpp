#include "k3d/event_modifier.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <span>

#include "core/log.h"
#include "cam/modifier.h"
#include "anim/track_list.h"
#include "edge/blend.h"
#include "obj/object.h"
#include "obj/modifier_header.h"
#include "obj/game_object.h"
#include "skl/modifier.h"
#include "mth/matrix.h"
#include "mth/trmatrix.h"
#include "snd/slib/system.h"
#include "snd/snk/kit_modifier.h"
#include "bink/player.h"
#include "scr/evaluator.h"
#include "scr/native_host.h"
#include "wor/objects.h"
#include "ai/class_registrator.h"

namespace k3d {

struct EventModifier::NestedCina {
    u32 key;
    res::Resource file;
    EventTimeline timeline;
    EventTransport transport;
    core::Vec3 position;
    core::Mat4 rotation;
    core::Mat4 scale;
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;

    NestedCina(u32 k, res::Resource source, EventTimeline parsed)
        : key(k), file(std::move(source)), timeline(std::move(parsed)), transport(timeline) {}
};

namespace {
struct Quat { f32 x, y, z, w; };

Quat readQuat(const u8* p) {
    return {core::readF32(p), core::readF32(p + 4), core::readF32(p + 8), core::readF32(p + 12)};
}

// 0xBB5810/0xBB5AA0: choose the shortest arc, slerp, then normalize.
Quat slerp(Quat a, Quat b, f32 t) {
    f32 d = a.x*b.x + a.y*b.y + a.z*b.z + a.w*b.w;
    d = std::clamp(d, -1.0f, 1.0f);
    if (d < 0) { b = {-b.x, -b.y, -b.z, -b.w}; d = -d; }
    f32 wa = 1 - t, wb = t;
    if (std::abs(d - 1.0f) > 1e-7f) {
        const f32 angle = std::acos(d);
        const f32 invSin = 1.0f / std::sqrt(1.0f - d*d);
        wa = std::sin((1 - t) * angle) * invSin;
        wb = std::sin(t * angle) * invSin;
    }
    Quat q{a.x*wa + b.x*wb, a.y*wa + b.y*wb, a.z*wa + b.z*wb, a.w*wa + b.w*wb};
    const f32 length = std::sqrt(q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w);
    if (length > 0) { q.x /= length; q.y /= length; q.z /= length; q.w /= length; }
    return q;
}

// 0xBB5C90 writes these nine elements to the transform's rotation matrix.
core::Mat4 quatMatrix(Quat q) {
    const f32 x = q.x, y = q.y, z = q.z, w = q.w;
    core::Mat4 m;
    m.at(0,0) = 1 - 2*(y*y + z*z); m.at(0,1) = 2*(x*y - z*w); m.at(0,2) = 2*(x*z + y*w);
    m.at(1,0) = 2*(x*y + z*w); m.at(1,1) = 1 - 2*(x*x + z*z); m.at(1,2) = 2*(y*z - x*w);
    m.at(2,0) = 2*(x*z - y*w); m.at(2,1) = 2*(y*z + x*w); m.at(2,2) = 1 - 2*(x*x + y*y);
    return m;
}

// 0xBB53F0: the local bone matrix becomes a normalized quaternion before
// 0xB61D70 blends its rotation with 0xBB57D0.
Quat matrixQuat(const core::Mat4& m) {
    const f32 x = m.at(0,0), y = m.at(1,1), z = m.at(2,2);
    Quat q{};
    if (x + y + z > 0) {
        const f32 s = std::sqrt(x+y+z+1);
        const f32 k = 0.5f / s;
        q = {(m.at(2,1)-m.at(1,2))*k, (m.at(0,2)-m.at(2,0))*k,
             (m.at(1,0)-m.at(0,1))*k, s*0.5f};
    } else if (x >= y && x >= z) {
        const f32 s = std::sqrt(x+1-y-z), k = 0.5f/s;
        q = {s*0.5f, (m.at(1,0)+m.at(0,1))*k,
             (m.at(2,0)+m.at(0,2))*k, (m.at(2,1)-m.at(1,2))*k};
    } else if (y >= z) {
        const f32 s = std::sqrt(1-x+y-z), k = 0.5f/s;
        q = {(m.at(0,1)+m.at(1,0))*k, s*0.5f,
             (m.at(2,1)+m.at(1,2))*k, (m.at(0,2)-m.at(2,0))*k};
    } else {
        const f32 s = std::sqrt(1-x-y+z), k = 0.5f/s;
        q = {(m.at(0,2)+m.at(2,0))*k, (m.at(1,2)+m.at(2,1))*k,
             s*0.5f, (m.at(1,0)-m.at(0,1))*k};
    }
    const f32 len = std::sqrt(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w);
    if (len > 0) { q.x/=len; q.y/=len; q.z/=len; q.w/=len; }
    return q;
}

void animationPose(const anim::TrackList& list, const skl::Skeleton& skeleton, f32 time,
                   std::vector<core::Mat4>& locals, std::vector<core::Mat4>& owners) {
    if (!list.hasAnimation() || !skeleton.edge()) return;
    const f32 duration = list.duration();
    if (duration > 1e-7f) {
        time = std::fmod(time, duration);
        if (time < 0) time += duration;
    }
    const edge::Leaf leaf{&list.animation(), list.animation().headerSize(), 0, time};
    std::vector<edge::Matrix> l, o;
    edge::evaluate({}, std::span<const edge::Leaf>(&leaf, 1), *skeleton.edge(), skeleton.parents(), l, o);
    if (l.size() != skeleton.bones().size() || o.size() != l.size()) return;
    locals.resize(l.size()); owners.resize(o.size());
    for (size_t j = 0; j < l.size(); ++j)
        for (int i = 0; i < 16; ++i) {
            locals[j].m[i] = l[j][size_t(i)];
            owners[j].m[i] = o[j][size_t(i)];
        }
}

// 0x841C70 blends each local bone's 3x3 through 0xB61D70, and its
// translation through 0x4A0830. Parent-owner matrices are rebuilt afterward.
void animationBlend(std::vector<core::Mat4>& locals, std::vector<core::Mat4>& owners,
                    const std::vector<core::Mat4>& previous, const skl::Skeleton& skeleton, f32 alpha) {
    if (previous.size() != locals.size()) return;
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    for (size_t j = 0; j < locals.size(); ++j) {
        const core::Mat4 rotation = quatMatrix(slerp(matrixQuat(previous[j]), matrixQuat(locals[j]), alpha));
        core::Mat4 blended = rotation;
        for (int i = 0; i < 3; ++i)
            blended.at(i,3) = previous[j].at(i,3) * (1-alpha) + locals[j].at(i,3) * alpha;
        locals[j] = blended;
        const i32 father = skeleton.parents()[j];
        owners[j] = father < 0 ? blended : mth::mul(blended, owners[size_t(father)]);
    }
}

// A position cue's value (0x83E3B0); with cue flag 0x20 its spline (the cue's vt+0x10 for
// 0x858630) comes first: its type, its control points' count and the points. [V data] The 202
// shipped spline cues (the rats', the Safe House sleep's, the zombie closet's) are of types 1 and 2
// and end with the value the cue before them holds.
struct PositionKey {
    core::Vec3 value;
    u32 spline = 0;
    std::vector<core::Vec3> controls;
};

std::optional<PositionKey> positionKey(std::span<const u8> data, const EventCueRef& cue) {
    if (cue.payload > data.size() || cue.payloadSize > data.size() - cue.payload) return std::nullopt;
    const u8* p = data.data() + cue.payload;
    PositionKey key;
    size_t at = 0;
    if (cue.flags & 0x20) {
        if (cue.payloadSize < 20) return std::nullopt;
        key.spline = core::readU32(p);
        const u32 count = core::readU32(p + 4);
        if (count > 64 || cue.payloadSize != 8 + size_t(count) * 12 + 12) return std::nullopt;
        for (u32 i = 0; i < count; ++i)
            key.controls.push_back({core::readF32(p + 8 + i * 12), core::readF32(p + 12 + i * 12),
                                    core::readF32(p + 16 + i * 12)});
        at = 8 + size_t(count) * 12;
    } else if (cue.payloadSize != 12) {
        return std::nullopt;
    }
    key.value = {core::readF32(p + at), core::readF32(p + at + 4), core::readF32(p + at + 8)};
    return key;
}

// 0x858630: type 2, a·(1−t)³ + c0·3t(1−t)² + c1·3t²(1−t) + b·t³; type 1, a·(1−t)² + c0·2t(1−t)
// + b·t² (each term added by 0x47EBF0). [I] Type 3 (0x8584A0) has no shipped position cue; it,
// and a spline short of its points, keep the cue's value.
core::Vec3 positionSpline(const PositionKey& from, core::Vec3 to, f32 t) {
    const f32 one = 1.0f - t;
    auto add = [](core::Vec3 out, core::Vec3 v, f32 s) {
        return core::Vec3{out.x + v.x * s, out.y + v.y * s, out.z + v.z * s};
    };
    if (from.spline == 2 && from.controls.size() >= 2) {
        const f32 w = one * one * one;
        core::Vec3 out{from.value.x * w, from.value.y * w, from.value.z * w};
        out = add(out, from.controls[0], t * 3.0f * one * one);
        out = add(out, from.controls[1], t * 3.0f * t * one);
        return add(out, to, t * t * t);
    }
    if (from.spline == 1 && !from.controls.empty()) {
        const f32 w = one * one;
        core::Vec3 out{from.value.x * w, from.value.y * w, from.value.z * w};
        out = add(out, from.controls[0], t * 2.0f * one);
        return add(out, to, t * t);
    }
    return from.value;
}

// 0x4B0EE0(rotation, base's unscaled rotation block): a key's rotation in its base's space
// (0x83FBB0, 0x83F8B0); no base is the identity
core::Mat4 baseRotation(const core::Mat4& rotation, const core::Mat4* base) {
    if (!base) return rotation;
    const mth::TrMatrix block = mth::TrMatrix::fromMat4(*base);
    core::Mat4 r;
    for (int axis = 0; axis < 3; ++axis)
        for (int c = 0; c < 3; ++c) r.at(c, axis) = block.r[4 * axis + c];
    return mth::mul(rotation, r);
}

// 0xBB5280: three Euler degree channels become a quaternion before the
// rotation setter.
Quat eulerQuaternion(core::Vec3 degrees) {
    constexpr f32 halfRadians = 0.017453292f * 0.5f;
    const f32 sx = std::sin(degrees.x * halfRadians), cx = std::cos(degrees.x * halfRadians);
    const f32 sy = std::sin(degrees.y * halfRadians), cy = std::cos(degrees.y * halfRadians);
    const f32 sz = std::sin(degrees.z * halfRadians), cz = std::cos(degrees.z * halfRadians);
    return {sx*cy*cz - cx*sy*sz, cx*sy*cz + sx*cy*sz,
            cx*cy*sz - sx*sy*cz, cx*cy*cz + sx*sy*sz};
}

// 0x845900 converts the interpolated degree channels to radians and calls
// 0xB629A0. The EXE's row axes map directly to Mat4's three local columns.
core::Mat4 cameraEuler(core::Vec3 degrees, core::Vec3 position) {
    constexpr f32 toRadians = 0.017453292f;
    const f32 sx = std::sin(degrees.x * toRadians), cx = std::cos(degrees.x * toRadians);
    const f32 sy = std::sin(degrees.y * toRadians), cy = std::cos(degrees.y * toRadians);
    const f32 sz = std::sin(degrees.z * toRadians), cz = std::cos(degrees.z * toRadians);
    core::Mat4 m;
    m.at(0, 0) = cy * cz;
    m.at(1, 0) = cy * sz;
    m.at(2, 0) = -sy;
    m.at(0, 1) = sx * sy * cz - cx * sz;
    m.at(1, 1) = sx * sy * sz + cx * cz;
    m.at(2, 1) = sx * cy;
    m.at(0, 2) = cx * sy * cz + sx * sz;
    m.at(1, 2) = cx * sy * sz - sx * cz;
    m.at(2, 2) = cx * cy;
    m.at(0, 3) = position.x;
    m.at(1, 3) = position.y;
    m.at(2, 3) = position.z;
    return m;
}

void applyCameraOrder(const res::Resource& file, const EventTrackRef& track,
                      size_t cueIndex, f32 fraction, obj::GameObject& target) {
    // 0x845900: neither an off cue (2) nor the terminal one
    if (cueIndex + 1 >= track.cues.size() || track.cues[cueIndex].flags & 2) return;
    auto current = eventCameraValue(file, track.cues[cueIndex]);
    if (!current || current->flags != 0) return;
    // It moves toward the next order (cue zero after the last active one) unless this cue
    // holds (0x10: a cut) or that one is off (eventCameraNextKey). The shipped lists end in a
    // type-zero terminal order at their last key's frame, so the wrap takes no time there.
    if (const auto nextKey = eventCameraNextKey(track, cueIndex)) {
        if (auto next = eventCameraValue(file, track.cues[*nextKey]);
            next && next->flags == 0) {
            const f32 t = std::clamp(fraction, 0.0f, 1.0f);
            if (current->translationSplineType == 2 && current->translationControls.size() == 2) {
                // 0x845900 -> 0x858630, type 2: two stored Bezier handles
                // between this cue and the next camera order.
                const f32 one = 1.0f - t;
                current->position = current->position*(one*one*one) +
                    current->translationControls[0]*(3.0f*t*one*one) +
                    current->translationControls[1]*(3.0f*t*t*one) + next->position*(t*t*t);
            } else {
                current->position = current->position * (1.0f - t) + next->position * t;
            }
            // 0x6FE7E0/0x6FE890: the stored channel type, not the track
            // type, chooses linear, held or cubic interpolation.
            auto channel = [t](u32 kind, f32 a, f32 b, f32 p0, f32 p1) {
                if (kind == 2) return a;
                if (kind == 3) {
                    const f32 one = 1.0f - t;
                    return b*t*t*t + p1*3.0f*t*t*one + p0*3.0f*t*one*one + a*one*one*one;
                }
                return a*(1.0f-t) + b*t;
            };
            f32* angles[] = {&current->rotationDegrees.x, &current->rotationDegrees.y,
                             &current->rotationDegrees.z};
            const f32 nextAngles[] = {next->rotationDegrees.x, next->rotationDegrees.y,
                                      next->rotationDegrees.z};
            for (size_t axis = 0; axis < 3; ++axis)
                *angles[axis] = channel(current->rotationType[axis], *angles[axis],
                                        nextAngles[axis], current->rotationParam0[axis],
                                        current->rotationParam1[axis]);
            current->focal = channel(current->focalType, current->focal, next->focal,
                                     current->focalParam0, current->focalParam1);
        }
    }
    // 0x844ED0's base is identity for the shipped zero-flag orders.
    const core::Mat4 m = cameraEuler(current->rotationDegrees, current->position);
    target.zd_MatrixSetM44(&m);
    if (auto* camera = dynamic_cast<cam::Modifier*>(target.modifier(0x34, 0)))
        camera->focalSet(current->focal);
}
}  // namespace

EventModifier::EventModifier(u32 fileKey, u32 objectKey, std::shared_ptr<const EventComponent> file)
    : obj::Modifier(obj::kComponentEvents, fileKey, objectKey), file_(std::move(file)), transport_(file_->timeline),
      soundInstances_(transport_.size()), videoPlayers_(transport_.size()), videoCueTimes_(transport_.size()),
      nestedCina_(transport_.size()), animationKeys_(transport_.size()), animationLists_(transport_.size()),
      previousAnimationKeys_(transport_.size()), previousAnimationLists_(transport_.size()),
      animationTimes_(transport_.size()),
      animationSounds_(transport_.size()) {
    appliedSet((file_->modifierFlags & 1) != 0);
    renderedSet((file_->modifierFlags & 4) != 0);
}

EventModifier::~EventModifier() { stopAll(); }

void EventModifier::zd_Reinit() {
    // 0x6DFF10 -> 0x6FF5E0 -> 0x6FFA40 / 0x6FF6B0: each retained
    // event rewinds its cue indices and clocks at WOR_Reinit. In particular,
    // the next loading cinematic must start at frame zero after a skip.
    // The base MDF init (0x63EBC0) restores its apply/render bits first.
    appliedSet((file_->modifierFlags & 1) != 0);
    renderedSet((file_->modifierFlags & 4) != 0);
    reinitAll();
}

void EventModifier::enterWorld() {
    callbacksSet([this](size_t track, size_t cue, f32 fraction) { applyCue(track, cue, fraction); },
                 [this](size_t track) { stopTrack(track); });
}

void EventModifier::stopTrack(size_t track) {
    if (track >= soundInstances_.size()) return;
    nestedCina_[track].reset();
    if (snd::System* sound = owner() ? owner()->world().eventSound() : nullptr)
        for (const auto& [signal, instance] : animationSounds_[track]) {
            if (signal->flags & 2) sound->stop(instance);
        }
    animationSounds_[track].clear();
    animationKeys_[track] = 0;
    animationLists_[track].reset();
    previousAnimationKeys_[track] = 0;
    previousAnimationLists_[track].reset();
    animationTimes_[track] = 0;
    if (!owner()) return;
    if (snd::System* sound = owner()->world().eventSound(); sound && soundInstances_[track])
        sound->stop(soundInstances_[track]);
    soundInstances_[track] = 0;
    if (videoPlayers_[track]) videoPlayers_[track]->close();
    videoPlayers_[track].reset();
    videoCueTimes_[track] = 0;
}

namespace {

// 0x842CB0 works on transform blocks (mth::TrMatrix: the axes with their scale, and without). The
// engine keeps an object's axes with their scale: unscaled (fromMat4's test) they're both blocks
// as they are, scaled fromMat4's normalised rotation block is the second. [I] The exe's block
// keeps its scale flag rather than detecting it.
mth::TrMatrix snapshotBlock(const core::Mat4& m) {
    mth::TrMatrix t = mth::TrMatrix::fromMat4(m);
    if (!t.scaled())
        for (int i = 0; i < 3; ++i)
            for (int c = 0; c < 3; ++c) t.m[4 * i + c] = t.r[4 * i + c] = m.at(c, i);
    return t;
}

core::Mat4 snapshotMatrix(const mth::TrMatrix& t) { return t.toMat4(); }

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
Rows scaleMatrix(const mth::TrMatrix& t) {
    if (!t.scaled()) return {1, 0, 0, 0, 1, 0, 0, 0, 1};
    Rows s{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            s[size_t(3 * i + j)] = (t.m[4 * i] * t.r[4 * j] + t.m[4 * i + 1] * t.r[4 * j + 1]) +
                                   t.m[4 * i + 2] * t.r[4 * j + 2];
    return s;
}

// 0x4B5EF0: the rotation set, a scaled block keeping its scale (its axes the scale times the
// new rotation, 0x4B0EE0)
void rotationSet(mth::TrMatrix& t, const Rows& rotation) {
    const Rows scale = scaleMatrix(t);
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.r[4 * i + c] = rotation[size_t(3 * i + c)];
    const Rows axes = t.scaled() ? mul3(scale, t.r, 4) : rotation;
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.m[4 * i + c] = axes[size_t(3 * i + c)];
}

// 0x62FD60: a scale within 0.0001 of the identity drops the block's (0x62FD20), any other makes
// its axes the scale times its rotation (0x4B0D20) and sets its flag
void scaleSet(mth::TrMatrix& t, const Rows& s) {
    auto near = [](f32 v, f32 to) { return std::fabs(v - to) < 0.0001f; };
    if (near(s[0], 1) && near(s[4], 1) && near(s[8], 1) && near(s[1], 0) && near(s[2], 0) &&
        near(s[3], 0) && near(s[5], 0) && near(s[6], 0) && near(s[7], 0)) {
        mth::dropScale(t);
        return;
    }
    const Rows axes = mul3(s, t.r, 4);
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) t.m[4 * i + c] = axes[size_t(3 * i + c)];
    t.flags |= 1;
}

Rows rotationRows(const mth::TrMatrix& t) {
    return {t.r[0], t.r[1], t.r[2], t.r[4], t.r[5], t.r[6], t.r[8], t.r[9], t.r[10]};
}

Rows quatRows(Quat q) {
    const core::Mat4 m = quatMatrix(q);  // 0xBB5C90
    return {m.at(0, 0), m.at(1, 0), m.at(2, 0), m.at(0, 1), m.at(1, 1), m.at(2, 1),
            m.at(0, 2), m.at(1, 2), m.at(2, 2)};
}

Quat rowsQuat(const Rows& r) {  // 0xBB53F0
    core::Mat4 m;
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) m.at(c, i) = r[size_t(3 * i + c)];
    return matrixQuat(m);
}

}  // namespace

std::optional<mth::TrMatrix> EventModifier::snapshot(const EventTrackRef& ref, size_t cue,
                                                     obj::GameObject& target, bool interpolate) const {
    // 0x842CB0(cue, interpolate = the cue's snap flag 0x20, passed as param_7). The cue's source
    // object (+8, OBJRef) and, unless 0xFF, its bone (+0xC, 0x635660 in the class-6 skeleton)
    // must resolve, or it returns without writing. [I] 0x843DF0 then sets the bound object's
    // transform from its uninitialised block (docs/known-bugs.md #141); the engine leaves it.
    const auto data = file_->trackList.data();
    const EventCueRef& key = ref.cues[cue];
    if (key.payloadSize < 12) return std::nullopt;
    const size_t at = key.payload;
    obj::GameObject* source = owner()->world().loadedObject(
        file_->trackList.keyAt(at, core::readU32(data.data() + at)));
    if (!source) return std::nullopt;
    const u32 sourceBone = core::readU32(data.data() + at + 4);
    skl::Modifier* skeleton = nullptr;
    if (sourceBone != 0xff) {
        skeleton = dynamic_cast<skl::Modifier*>(source->modifier(skl::kComponent, 0));
        if (!skeleton || skeleton->skeleton().find(sourceBone) < 0) return std::nullopt;
    }
    const u32 flags = core::readU32(data.data() + at + 8);
    if (!(interpolate && (flags & 0x20))) {
        // The source's transform, or its bone's world transform (0x6379F0 -> 0xB64820); the
        // menu's CineEVT_CamsSnap names CineCAM_Bone (0x36B0CEC4), whose animated pose
        // supplies the idle camera sway.
        core::Mat4 from = source->matrix;
        if (skeleton) from = mth::mul(skeleton->bone(sourceBone), from);
        if (flags & 1) {
            // 0x4E41F0(the cue's offset, source) before the position and rotation are taken
            if (key.payloadSize < 12 + 0x90) return std::nullopt;
            mth::TrMatrix offset;
            std::memcpy(&offset, data.data() + at + 12, sizeof(offset));
            from = mth::mul(offset.toMat4(), from);
        }
        const mth::TrMatrix src = snapshotBlock(from);
        mth::TrMatrix out = snapshotBlock(target.matrix);  // 0x48F550 of the bound object's block
        if (flags & 4) out.t = src.t;                      // the position
        if (flags & 8) rotationSet(out, rotationRows(src));  // the rotation (0x4B5EF0)
        if (flags & 0x10) scaleSet(out, scaleMatrix(src));   // the scale (0x4B5C50, 0x62FD60)
        return out;
    }
    // Flag 0x20: between keys. The keys are the cues from this one on that carry each channel
    // (4 position, 8 rotation, 0x10 scale): the first such at or after it (`from`), then the
    // first after it (`to`), each sampled by the same snapshot without interpolation at its own
    // cue. Times are cue frames × the list's frame delay; now is this cue's start plus its time.
    constexpr f32 none = 3.402822e+38f;
    const f32 delay = file_->timeline.frameDelay;
    const f32 now = f32(key.frame) * delay + transport_.state(trackOf(ref)).cueTime;
    f32 posFrom = none, rotFrom = none, scaleFrom = none, posTo = none, rotTo = none, scaleTo = none;
    core::Vec3 posA, posB;
    Quat rotA{}, rotB{};
    Rows scaleA{}, scaleB{};
    // The snapshot buffer the sampled keys share (local_23c): a key that reuses another's
    // time reads the buffer as the last sample left it.
    mth::TrMatrix buffer = snapshotBlock(target.matrix);
    auto sample = [&](size_t c) {
        if (auto s = snapshot(ref, c, target, false)) buffer = *s;
    };
    const size_t last = ref.cues.size() - 1;  // vt+0x4C - 1: the terminal cue
    for (size_t c = cue; c < last && (posFrom == none || rotFrom == none || scaleFrom == none); ++c) {
        const EventCueRef& k = ref.cues[c];
        if (k.payloadSize < 12) break;
        const u32 f = core::readU32(data.data() + k.payload + 8);
        bool sampled = false;
        const f32 time = f32(k.frame) * delay;
        if (posFrom == none && (f & 4)) {
            posFrom = time;
            if (!sampled) { sample(c); sampled = true; }
            posA = buffer.t;
        }
        if (rotFrom == none && (f & 8)) {
            rotFrom = time;
            if (!sampled) { sample(c); sampled = true; }
            rotA = rowsQuat(rotationRows(buffer));
        }
        if (scaleFrom == none && (f & 0x10)) {
            scaleFrom = time;
            if (!sampled) { sample(c); sampled = true; }
            scaleA = scaleMatrix(buffer);
        }
    }
    // The original's loop ends once the next position and scale and the first rotation
    // (not the next one) are found (docs/known-bugs.md #140)
    for (size_t c = cue + 1; c < last && !(posTo != none && rotFrom != none && scaleTo != none); ++c) {
        const EventCueRef& k = ref.cues[c];
        if (k.payloadSize < 12) break;
        const u32 f = core::readU32(data.data() + k.payload + 8);
        bool sampled = false;
        const f32 time = f32(k.frame) * delay;
        if (posTo == none && (f & 4)) {
            posTo = time;
            if (!sampled && posTo != posFrom) { sample(c); sampled = true; }
            posB = buffer.t;
        }
        if (rotTo == none && (f & 8)) {
            rotTo = time;
            if (!sampled && rotTo != rotFrom) { sample(c); sampled = true; }
            rotB = rowsQuat(rotationRows(buffer));
        }
        if (scaleTo == none && (f & 0x10)) {
            scaleTo = time;
            if (!sampled && scaleTo != scaleFrom) { sample(c); sampled = true; }
            scaleB = scaleMatrix(buffer);
        }
    }
    mth::TrMatrix out = snapshotBlock(target.matrix);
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
            rotationSet(out, quatRows(slerp(rotA, rotB, u)));  // 0xBB5810, 0x7BEAD0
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

size_t EventModifier::trackOf(const EventTrackRef& ref) const {
    return size_t(&ref - file_->timeline.tracks.data());
}

void EventModifier::applyCinaCue(NestedCina& nested, obj::GameObject& target,
                                 size_t trackIndex, size_t cueIndex, f32 fraction) {
    const EventTrackRef& track = nested.timeline.tracks[trackIndex];
    // An off cue (2) does nothing (0x83DD10, 0x83FBB0, 0x845900); a held one (0x10) applies
    // its own value
    if (cueIndex >= track.cues.size() || track.flags != 0x100 ||
        (track.cues[cueIndex].flags & 2)) return;
    if (track.type == 2 || track.type == 3 || track.type == 4) {
        const EventCueRef& cue = track.cues[cueIndex];
        const size_t width = track.type == 2 ? 12 : track.type == 3 ? 16 : 36;
        if (cue.payloadSize != width) return;
        if (track.type == 2 && cueIndex + 1 >= track.cues.size()) return;  // 0x83DD10: not the terminal
        const auto bytes = nested.file.data();
        const u8* a = bytes.data() + cue.payload;
        const u8* b = a;
        // 0x83E2F0 / 0x83FF60 / 0x8409D0: toward the next key, or cue zero's from the last
        // active cue, unless this cue holds or the next is off (eventNextKey)
        const auto next = eventNextKey(track, cueIndex);
        if (next) b = bytes.data() + track.cues[*next].payload;
        const f32 t = std::clamp(fraction, 0.0f, 1.0f);
        if (track.type == 2) {
            // 0x83DD10: the cue's three floats interpolate linearly. The
            // owning world's offset is zero for the playable WOG placements
            // that use these orders (docs/formats/world.md, WOG section).
            nested.position = {
                core::readF32(a) * (1-t) + core::readF32(b) * t,
                core::readF32(a+4) * (1-t) + core::readF32(b+4) * t,
                core::readF32(a+8) * (1-t) + core::readF32(b+8) * t};
            nested.hasPosition = true;
        } else if (track.type == 3) {
            // 0x83FBB0: quaternion slerp through 0xBB57D0.
            const Quat qa = readQuat(a), qb = readQuat(b);
            const Quat q = t < 0.0001f ? qa : t > 0.9999f ? qb : slerp(qa, qb, t);
            nested.rotation = quatMatrix(q);
            nested.hasRotation = true;
        } else {
            // 0x840630: interpolate every element of the 3x3 scale matrix.
            f32 v[9];
            for (int i = 0; i < 9; ++i)
                v[i] = core::readF32(a + i*4) * (1-t) + core::readF32(b + i*4) * t;
            nested.scale = core::Mat4::identity();
            for (int col = 0; col < 3; ++col)
                for (int row = 0; row < 3; ++row)
                    nested.scale.at(row,col) = v[col*3 + row];
            nested.hasScale = true;
        }
        return;
    }
    if (track.type != 12) return;
    applyCameraOrder(nested.file, track, cueIndex, fraction, target);
    if (std::getenv("ZD_EVE_TRACE") && cueIndex % 30 == 0)
        LOG_INFO("EVE CINA %08X camera track %zu cue %zu pos %.3f %.3f %.3f",
                 nested.key, trackIndex, cueIndex, target.matrix.at(0, 3),
                 target.matrix.at(1, 3), target.matrix.at(2, 3));
}

obj::GameObject* EventModifier::targetObject(size_t track) const {
    if (!owner() || track >= file_->timeline.tracks.size()) return nullptr;
    const u32 id = file_->timeline.tracks[track].objectIndex;
    if (id == 0xffff || file_->bindings.empty()) return owner();
    const auto it = std::find_if(file_->bindings.begin(), file_->bindings.end(),
        [id](const EventComponent::Binding& b) { return b.id == id; });
    if (it == file_->bindings.end()) return nullptr;
    // 0x6FE970 -> 0x6FFBF0: type 1 is a direct OBJ pointer; type 2 is
    // resolved through OBJRef (0x606D50), which may have gone null.
    if (it->type == 1) return owner()->world().levelObject(it->key, false);
    if (it->type == 2) return owner()->world().loadedObject(it->key);
    return nullptr;
}

void EventModifier::applyCue(size_t track, size_t cue, f32 fraction) {
    if (!owner()) return;
    const auto& ref = file_->timeline.tracks[track];
    if (ref.type == 12) {
        // 0x8458A0 selects 0x845900 for the shipped type-1 orders. The
        // parent event and a nested CINA use the same camera serializer.
        obj::GameObject* target = targetObject(track);
        if (std::getenv("ZD_EVE_TRACE") && fraction < 0.02f)
            LOG_INFO("EVE camera %08X track %zu cue %zu target %08X",
                     file_->trackListKey, track, cue, target ? target->key() : 0);
        // The camera handler is selected by the track's type-one byte.
        // 0x200 is the independent looping flag: CineEVT_CAM01($9CD)
        // carries 0x300 and must still apply its camera keys.
        if (target && (ref.flags & 0x100))
            applyCameraOrder(file_->trackList, ref, cue, fraction, *target);
    } else if (ref.type == 20) {
        // 0x843DF0 -> 0x842CB0: a snapshot follows its referenced source object for the
        // duration of the cue, and 0x62F880 sets the result as the bound object's transform.
        // CineEVT_CamsSnap binds CineCAM.obj to the animated CineCAM_mesh.obj for its looping
        // 76-frame track.
        obj::GameObject* target = targetObject(track);
        if (std::getenv("ZD_EVE_TRACE") && fraction < 0.03f)
            LOG_INFO("EVE snapshot %08X target %08X", fileKey(), target ? target->key() : 0);
        if (!target || cue >= ref.cues.size() || (ref.cues[cue].flags & 2)) return;
        if (const auto out = snapshot(ref, cue, *target, true)) {
            const core::Mat4 m = snapshotMatrix(*out);
            target->zd_MatrixSetM44(&m);
        }
    } else if (ref.type == 2 || ref.type == 3 || ref.type == 14) {
        // 0x83DD10 places the bound OBJ; 0x83FBB0 turns it to a quaternion key (slerped through
        // 0xBB57D0); 0x83F8B0 converts three degree channels through 0xBB5280/0xBB5C90. The
        // rotations' 0x62FA40 sets the rotation, and all three preserve the object's other
        // transform channels.
        obj::GameObject* target = targetObject(track);
        if (!target || cue >= ref.cues.size()) return;
        const EventCueRef& key = ref.cues[cue];
        const auto bytes = file_->trackList.data();
        if (key.flags & 2) return;
        if (ref.type == 2) {
            if (cue + 1 >= ref.cues.size() || !positionKey(bytes, key)) return;  // 0x83DD10: not the terminal
        } else if (key.payloadSize != (ref.type == 3 ? 16u : 48u)) {
            return;
        }
        const u8* a = bytes.data() + key.payload;
        const u8* b = a;
        // The position and quaternion tracks move toward eventNextKey's key (0x83E2F0,
        // 0x83FF60): none when this cue holds (flag 0x10, a camera cut) or the next is off,
        // cue zero's from the last active cue. The Euler track (0x83F8B0) takes the next cue
        // before the last active one, whatever their flags; its channels' types hold.
        std::optional<size_t> next;
        if (ref.type == 14) {
            if (cue + 2 < ref.cues.size()) next = cue + 1;
        } else {
            next = eventNextKey(ref, cue);
        }
        if (next) b = bytes.data() + ref.cues[*next].payload;
        const f32 t = std::clamp(fraction, 0.0f, 1.0f);
        // The keys' base (vt+0x58, 0x78B970, the three tracks'): the bound object's initial
        // transform for track flag 0x400, the event object's for 0x8000 (the shipped shelter
        // RTCs' tracks), else the identity. [I] A cue's flag 0x8000 (a bone's or an object's
        // current transform) has no shipped use and isn't mirrored.
        const core::Mat4* base = (ref.flags & 0x400) ? &target->initTransform()
                               : (ref.flags & 0x8000) ? &owner()->initTransform() : nullptr;
        core::Mat4 m = target->father ? target->hierarchyLocal : target->matrix;
        if (ref.type == 2) {
            // 0x83DD10: the current value below 1e-7 of the cue, the next above 0.9999999,
            // else a·(1 − t) + b·t, or with flag 0x20 the cue's spline from a to b (0x858630)
            const PositionKey from = *positionKey(bytes, key);
            const std::optional<PositionKey> to = next ? positionKey(bytes, ref.cues[*next]) : std::nullopt;
            const bool interpolate = to.has_value() && t >= 1e-7f;
            core::Vec3 p = from.value;
            if (interpolate && t > 0.9999999f) {
                p = to->value;
            } else if (interpolate && (key.flags & 0x20)) {
                p = positionSpline(from, to->value, t);
            } else if (interpolate) {
                const f32 w = 1 - t;
                p = {from.value.x * w + to->value.x * t, from.value.y * w + to->value.y * t,
                     from.value.z * w + to->value.z * t};
            }
            if (base) p = mth::mulPoint(mth::TrMatrix::fromMat4(*base), p);  // 0x479230, 0x498AD0
            m.at(0, 3) = p.x;
            m.at(1, 3) = p.y;
            m.at(2, 3) = p.z;
        } else if (ref.type == 3) {
            // 0x83FBB0: q(a) below 0.0001 of the cue, q(b) above 0.9999, else their slerp
            const Quat qa = readQuat(a);
            const Quat q = !next || t < 0.0001f ? qa : t > 0.9999f ? readQuat(b) : slerp(qa, readQuat(b), t);
            const core::Mat4 rotation = baseRotation(quatMatrix(q), base);
            for (int col = 0; col < 3; ++col)
                for (int row = 0; row < 3; ++row) m.at(row,col) = rotation.at(row,col);
        } else {
            // 0x83F8B0: the current values below 0.0001 of the cue, the next's above 0.9999,
            // else each channel by its kind (0x6FE7E0): 1 linear, 2 held, 3 the cubic 0x6FE890
            // with the channel's two parameters, any other 0. [I] 0x6FE890 sums in x87
            // precision; here in float.
            f32 angle[3];
            for (int axis = 0; axis < 3; ++axis) {
                const u8* ca = a + axis*16;
                const u8* cb = b + axis*16;
                const u32 kind = core::readU32(ca);
                const f32 va = core::readF32(ca + 4);
                if (!next || t < 0.0001f) {
                    angle[axis] = va;
                } else if (t > 0.9999f) {
                    angle[axis] = core::readF32(cb + 4);
                } else if (kind == 1) {
                    angle[axis] = va*(1-t) + core::readF32(cb + 4)*t;
                } else if (kind == 2) {
                    angle[axis] = va;
                } else if (kind == 3) {
                    const f32 vb = core::readF32(cb + 4), p0 = core::readF32(ca + 8),
                              p1 = core::readF32(ca + 12), one = 1.0f - t;
                    angle[axis] = vb*t*t*t + p1*3.0f*t*t*one + p0*3.0f*t*one*one + one*va*one*one;
                } else {
                    angle[axis] = 0;
                }
            }
            const core::Mat4 rotation = baseRotation(quatMatrix(eulerQuaternion({angle[0], angle[1], angle[2]})), base);
            for (int col = 0; col < 3; ++col)
                for (int row = 0; row < 3; ++row) m.at(row,col) = rotation.at(row,col);
        }
        if (target->father) {
            target->hierarchyLocal = m;
            m = mth::mul(m, target->father->matrix);
        }
        target->zd_MatrixSetM44(&m);
    } else if (ref.type == 17) {
        // The type-17 vt+0x38 is 0x841F30. Its zero-blend route takes the
        // serialized TRL, converts startFrame through the TRL frame
        // delay and the cue frequency, and calls 0x6E92F0 to evaluate that
        // leaf onto the bound object's class-6 skeleton. The nine shipped
        // nonzero-blend cues evaluate the previous cue's TRL at its ending
        // time plus this cue's elapsed time, then blend the local bones.
        if (cue >= ref.cues.size()) return;
        const EventCueRef& key = ref.cues[cue];
        if (key.flags & 2 || key.payloadSize != 17) return;
        obj::GameObject* target = targetObject(track);
        if (!target) return;
        auto* skeleton = dynamic_cast<skl::Modifier*>(target->modifier(skl::kComponent, 0));
        if (!skeleton || !skeleton->skeleton().edge()) return;
        const auto data = file_->trackList.data();
        const size_t p = key.payload;
        const u16 blendFrames = core::readU16(data.data() + p + 3);
        const u32 resource = file_->trackList.keyAt(p + 5, core::readU32(data.data() + p + 5));
        if (!resource) return;
        if (animationKeys_[track] != resource) {
            if (snd::System* sound = owner()->world().eventSound())
                for (const auto& [signal, instance] : animationSounds_[track])
                    if (signal->flags & 2) sound->stop(instance);
            animationSounds_[track].clear();
            animationTimes_[track] = 0;
            auto bytes = owner()->world().library().read(resource);
            if (!bytes) throw core::LoadError(core::format("EVE animation %08X is absent", resource));
            animationLists_[track] = std::make_shared<const anim::TrackList>(
                anim::TrackList::load(res::Resource(std::move(*bytes))));
            animationKeys_[track] = resource;
        }
        const anim::TrackList& list = *animationLists_[track];
        if (!list.hasAnimation()) return;
        const f32 frequency = core::readF32(data.data() + p + 13);
        if (!(frequency > 0)) return;
        const f32 start = f32(core::readU16(data.data() + p + 11)) * list.frameDelay();
        const f32 cueTime = transport_.state(track).cueTime;
        const f32 time = (start / frequency + cueTime) * frequency;
        if (time < animationTimes_[track]) {
            // 0x841F30 sends the player back to zero before advancing a
            // negative elapsed time. Its in-flight signal records end here.
            if (snd::System* sound = owner()->world().eventSound())
                for (const auto& [signal, instance] : animationSounds_[track])
                    if (signal->flags & 2) sound->stop(instance);
            animationSounds_[track].clear();
            animationTimes_[track] = 0;
        }
        const auto& skel = skeleton->skeleton();
        std::vector<core::Mat4> l, o;
        animationPose(list, skel, time, l, o);
        if (l.empty()) return;
        const f32 blendDuration = f32(blendFrames) * file_->timeline.frameDelay;
        if (blendDuration > 0 && cueTime < blendDuration && cue > 0) {
            // 0x841F30 reads the prior cue's resource, start frame, duration
            // and frequency. Its advancing old pose continues across the
            // transition until 0x841C70's per-bone blend reaches one.
            const EventCueRef& previous = ref.cues[cue-1];
            if (!(previous.flags & 2) && previous.payloadSize == 17) {
                const size_t q = previous.payload;
                const u32 oldKey = file_->trackList.keyAt(q + 5, core::readU32(data.data() + q + 5));
                if (oldKey) {
                    if (previousAnimationKeys_[track] != oldKey) {
                        auto bytes = owner()->world().library().read(oldKey);
                        if (!bytes) throw core::LoadError(core::format("EVE previous animation %08X is absent", oldKey));
                        previousAnimationLists_[track] = std::make_shared<const anim::TrackList>(
                            anim::TrackList::load(res::Resource(std::move(*bytes))));
                        previousAnimationKeys_[track] = oldKey;
                    }
                    const anim::TrackList& old = *previousAnimationLists_[track];
                    const f32 oldFreq = core::readF32(data.data() + q + 13);
                    if (oldFreq > 0) {
                        const f32 oldStart = f32(core::readU16(data.data() + q + 11)) * old.frameDelay();
                        const f32 oldElapsed = f32(core::readU16(data.data() + q + 9)) * file_->timeline.frameDelay;
                        std::vector<core::Mat4> oldLocals, oldOwners;
                        animationPose(old, skel, (oldStart / oldFreq + oldElapsed + cueTime) * oldFreq,
                                      oldLocals, oldOwners);
                        animationBlend(l, o, oldLocals, skel, cueTime / blendDuration);
                    }
                }
            }
        }
        skeleton->poseSet(l, o);
        skeleton->zd_PosedSet();
        // 0x841F30 calls 0x6E92F0, which visits the TRL signal lists through
        // 0x6E3840/0x776E50. For each crossed type-1 sound, 0x835A10 invokes
        // 0x84BDA0: kIn plays the target's class-22 kit bank/item with
        // 0x84BE60 -> 0x812720; kOut stops it through 0x84BF30 -> 0x812880
        // only when m_flags has bit 1. Type-0 id signals have empty vt+4
        // (0xBC68D0). The shipped video TRLs' sound signals all use rank 0,
        // bank 0 and channel 255.
        if (snd::System* sound = owner()->world().eventSound(); sound && list.duration() > 0) {
            const f32 oldTime = animationTimes_[track];
            const f32 period = list.duration();
            auto* kit = dynamic_cast<snd::KitModifier*>(target->modifier(snd::kComponentSoundKit, 0));
            for (const anim::SignalList& group : list.signalLists())
                for (const anim::Signal& signal : group.signals) {
                    if (signal.type != 1) continue;
                    const i64 first = i64(std::floor(oldTime / period));
                    const i64 last = i64(std::floor(time / period));
                    for (i64 cycle = first; cycle <= last; ++cycle) {
                        const f32 begin = f32(cycle) * period + signal.time;
                        const f32 end = begin + signal.length;
                        if (begin > time || oldTime >= end) continue; // 0x776E50
                        auto it = animationSounds_[track].find(&signal);
                        if (it == animationSounds_[track].end()) {
                            u32 instance = 0;
                            if (kit && signal.id == 0) {
                                snd::PlayParams params;
                                params.positioned = true;
                                params.position = target->zd_PosGet();
                                params.owner = reinterpret_cast<uintptr_t>(kit);
                                for (int col = 0; col < 3; ++col)
                                    params.axes[col] = {target->matrix.at(0,col), target->matrix.at(1,col),
                                                        target->matrix.at(2,col)};
                                instance = sound->playKitItem(kit->kit(), signal.soundId, params,
                                                              signal.soundBank);
                                if (std::getenv("ZD_EVE_TRACE"))
                                    LOG_INFO("EVE %08X animation sound track %zu item %u bank %u -> %u",
                                             fileKey(), track, signal.soundId, signal.soundBank, instance);
                            }
                            it = animationSounds_[track].emplace(&signal, instance).first;
                        }
                        if (end <= time) {
                            if (signal.flags & 2) sound->stop(it->second);
                            animationSounds_[track].erase(it);
                        } else if (it->second) sound->setPosition(it->second, target->zd_PosGet());
                    }
                }
            for (const auto& [signal, instance] : animationSounds_[track])
                if (instance) sound->setPosition(instance, target->zd_PosGet());
        }
        animationTimes_[track] = time;
    } else if (ref.type == 1) {
        // 0x839450 dispatches the cue's compiled SCR words with the linked
        // target from 0x6FE970 as its current object. Keep the shared engine
        // evaluator and native host: these are the same opcodes as an .efc.
        const auto it = std::find_if(file_->scripts.begin(), file_->scripts.end(),
            [track](const EventScriptTrack& t) { return t.trackIndex == track; });
        obj::GameObject* target = targetObject(track);
        if (it == file_->scripts.end() || cue >= it->cues.size() || !target || it->cues[cue].words.empty()) return;
        scr::WorldNativeHost host(owner()->world());
        const scr::Variables empty{};
        scr::Evaluator eval(empty, nullptr, nullptr, &host, owner()->world().scrObjectWord(target));
        const auto& words = it->cues[cue].words;
        // EVE's script runner (0x839450) seeds the current OBJ from the
        // track binding. When the compiled expression starts with a literal
        // zero followed by select-OBJ, it skips that three-word header before
        // dispatching the remaining operations; evaluating the header would
        // select a null OBJ instead of the bound one.
        const bool boundObjectHeader = words.size() >= 3 && words[0] == 0x00190000 &&
                                       words[1] == 0 && words[2] == 0x080C0000;
        const std::span<const u32> body(words.data() + (boundObjectHeader ? 3 : 0),
                                        words.size() - (boundObjectHeader ? 3 : 0));
        // 0x839450 runs the words until any status; status 3 (the bound object destroyed
        // itself, 0x6CDDC0) ends the cue's script as a return does.
        const scr::EvalResult result = eval.run(body);
        if (result.status != scr::EvalResult::Returned && result.status != scr::EvalResult::Aborted)
            LOG_WARN("EVE %08X track %zu cue %zu: SCR %08X %s", fileKey(), track, cue,
                     result.opcode, result.reason.c_str());
    } else if (ref.type == 10) {
        // 0x839CD0: the cue's type and resource are passed to SLib. The old
        // instance is stopped when the resource changes, and vt+0x54 (0x83A030)
        // stops it when the track ends.
        const auto it = std::find_if(file_->sounds.begin(), file_->sounds.end(),
            [track](const EventSoundTrack& t) { return t.trackIndex == track; });
        if (it == file_->sounds.end() || cue >= it->cues.size()) return;
        snd::System* sound = owner()->world().eventSound();
        if (!sound) return;
        const EventSoundCue& c = it->cues[cue];
        if ((transport_.state(track).flags & 4) == 0 && c.resourceKey) {
            if (soundInstances_[track]) sound->stop(soundInstances_[track]);
            snd::PlayParams params;
            if (obj::GameObject* target = targetObject(track); target && target != owner()) {
                params.positioned = true;
                params.position = target->zd_PosGet();
            }
            soundInstances_[track] = sound->play(c.resourceKey, c.slibType, params);
        }
        if (soundInstances_[track])
            if (obj::GameObject* target = targetObject(track); target && target != owner())
                sound->setPosition(soundInstances_[track], target->zd_PosGet());
    } else if (ref.type == 11) {
        // Type-11 cue's vt+0x38 is 0x61DAC0, an empty function. Its data
        // (0x83A100) is editor/comment metadata, including the rebirth list.
        return;
    } else if (ref.type == 23) {
        // 0x83AF50 binds the cue's CINA list to a child event runner, seeks
        // its start frame, and advances it at the cue's stored rate.
        if (cue >= ref.cues.size() || ref.cues[cue].payloadSize != 12) return;
        obj::GameObject* target = targetObject(track);
        if (!target) {
            if (std::getenv("ZD_EVE_TRACE") && !(transport_.state(track).flags & 4))
                LOG_WARN("EVE %08X CINA track %zu cue %zu: target binding %u absent",
                         fileKey(), track, cue, ref.objectIndex);
            return;
        }
        const auto data = file_->trackList.data();
        const size_t p = ref.cues[cue].payload;
        const u32 key = file_->trackList.keyAt(p, core::readU32(data.data() + p));
        if (std::getenv("ZD_EVE_TRACE") && !(transport_.state(track).flags & 4))
            LOG_INFO("EVE %08X CINA track %zu cue %zu: %08X (%s)", fileKey(), track, cue,
                     key, owner()->world().library().nameOf(key).c_str());
        if (!key) { nestedCina_[track].reset(); return; }
        if (!nestedCina_[track] || nestedCina_[track]->key != key) {
            auto bytes = owner()->world().library().read(key);
            if (!bytes) throw core::LoadError(core::format("EVE: CINA %08X is absent", key));
            res::Resource resource(std::move(*bytes));
            resource.expectTag("CINA");
            auto timeline = parseEventTimeline(resource);
            if (!timeline) throw core::LoadError(core::format("EVE: CINA %08X serializer failed", key));
            nestedCina_[track] = std::make_unique<NestedCina>(key, std::move(resource), std::move(*timeline));
        }
        NestedCina& nested = *nestedCina_[track];
        f32 duration = 0;
        for (const EventTrackRef& child : nested.timeline.tracks)
            duration = std::max(duration, f32(child.durationFrames) * nested.timeline.frameDelay);
        if (!(duration > 0)) return;
        const u32 startFrame = core::readU32(data.data() + p + 4);
        const f32 speed = core::readF32(data.data() + p + 8);
        if (!(speed > 0)) return;
        f32 seconds = std::fmod(f32(startFrame) * nested.timeline.frameDelay +
                                transport_.state(track).cueTime * speed, duration);
        if (seconds < 0) seconds += duration;
        for (size_t child = 0; child < nested.timeline.tracks.size(); ++child)
            nested.transport.seekTrack(child, seconds);
        nested.transport.update(0, [this, &nested, target](size_t child, size_t childCue, f32 fraction) {
            applyCinaCue(nested, *target, child, childCue, fraction);
        }, {});
        // 0x62FA40 and 0x62FB10 preserve the transform block's separate
        // rotation and scale channels. A single composed matrix must be sent
        // to the host object's live visuals, lights, and hierarchy children.
        if (nested.hasPosition && nested.hasRotation && nested.hasScale) {
            core::Mat4 m = mth::mul(nested.rotation, nested.scale);  // 0x4B5C50 -> 0xB637A0
            m.at(0,3) = nested.position.x;
            m.at(1,3) = nested.position.y;
            m.at(2,3) = nested.position.z;
            if (target->father) {
                target->hierarchyLocal = m;
                m = mth::mul(m, target->father->matrix);  // 0x62F7F0/0x62F650/0x62F6D0
            }
            target->zd_MatrixSetM44(&m);
        }
    } else if (ref.type == 24) {
        // 0x796900 advances the active clip until the cue changes; 0x796ED0
        // closes it on track stop. Full-screen and texture tracks share this.
        const auto it = std::find_if(file_->videos.begin(), file_->videos.end(),
            [track](const EventVideoTrack& t) { return t.trackIndex == track; });
        if (it == file_->videos.end() || cue >= it->cues.size()) return;
        const EventVideoCue& c = it->cues[cue];
        if (!c.clipKey) return;
        const f32 cueTime = transport_.state(track).cueTime;
        if (!videoPlayers_[track] || (transport_.state(track).flags & 4) == 0) {
            snd::System* sound = owner()->world().eventSound();
            videoPlayers_[track] = std::make_unique<bink::Player>(owner()->world().library(), c.clipKey,
                                                                  sound ? &sound->mixer() : nullptr);
            videoCueTimes_[track] = 0;
        }
        videoPlayers_[track]->update(std::max(0.0f, cueTime - videoCueTimes_[track]));
        videoCueTimes_[track] = cueTime;
    } else if (ref.type == 22 || ref.type == 21) {
        // Type 22's 0x83B340 calls 0x700CD0 with the cue's reflected
        // ai::Trigger stock. Type 21's 0x841960 uses the optional trigger
        // in its metadata, after 0x463890 delivers the OLI dialogue cue.
        // Both stocks use 0x7AC550's KUHC framing. The DLL registered the
        // same ai::Trigger executor with the class registry at library start.
        // [I, T113] The engine/gamecode crossing is a registered callback with a fresh trigger per
        // cue, and the dialogue stock is rebuilt with only its line key and duration.
        const auto data = file_->trackList.data();
        size_t pos = 0, size = 0;
        if (ref.type == 22 && cue < ref.cues.size()) {
            pos = ref.cues[cue].payload + 4;  // 0x83B2C0: version, then CHUK
            size = ref.cues[cue].payloadSize - 4;
        } else if (ref.type == 21 && ref.metadataSize > 8) {
            pos = ref.metadata + 8;  // 0x8415D0: version, flags, CHUK
            size = ref.metadataSize - 8;
        }
        if (size >= 16 && pos <= data.size() && size <= data.size() - pos &&
            std::memcmp(data.data() + pos, "KUHC", 4) == 0) {
            i32 result = -2;
            if (ref.type == 22) {
                result = owner()->world().classes().eventTriggerRun(data.data() + pos, size, owner());
            } else if (cue < ref.cues.size() && ref.cues[cue].payloadSize >= 8) {
                const size_t cuePos = ref.cues[cue].payload;
                const u32 stored = core::readU32(data.data() + cuePos);
                const u32 lineKey = file_->trackList.keyAt(cuePos, stored);
                result = owner()->world().classes().eventDialogueRun(
                    data.data() + pos, size, owner(), lineKey, transport_.state(track).cueDuration);
            }
            if (std::getenv("ZD_EVE_TRACE"))
                LOG_INFO("EVE %08X track %zu cue %zu: %s -> %d", fileKey(), track, cue,
                         ref.type == 22 ? "trigger" : "dialogue", result);
        }
    }
}

std::vector<EventVideoFrame> EventModifier::videoFrames() const {
    std::vector<EventVideoFrame> out;
    for (const auto& track : file_->videos) {
        const size_t i = track.trackIndex;
        if (i < videoPlayers_.size() && videoPlayers_[i] && videoPlayers_[i]->frame())
            out.push_back({track.targetKey, track.videoTarget, track.fullScreen, videoPlayers_[i]->frame()});
    }
    return out;
}

void EventModifier::advance(f32 dt) {
    zd_eventCueScale().applying = true;   // 0x770770: DAT_00DAD3B8 = 1
    transport_.update(dt, applyCue_, stopTrack_);
    zd_eventCueScale().applying = false;  // and 0 at its end
}

void EventModifier::apply(f32 dt) {
    // 0x770770 is the class-13 per-object apply. The world attaches the
    // family consumers before it advances a track, so no cue is lost.
    if (applyCue_) advance(dt);
}

u32 EventModifier::currentFrameNumber() const {
    // EVE_GetCurrentFrameNumber (0x772320) takes the greatest current
    // frame among tracks whose running bit is set.
    u32 frame = 0;
    const f32 delay = file_->timeline.frameDelay;
    if (!(delay > 0)) return 0;
    for (size_t i = 0; i < transport_.size(); ++i) {
        if (!transport_.running(i)) continue;
        const auto& state = transport_.state(i);
        const auto& track = file_->timeline.tracks[i];
        if (track.cues.empty()) continue;
        const f32 time = f32(track.cues[state.cueIndex].frame) * delay + state.cueTime;
        frame = std::max(frame, u32(u16((time / delay + 0.5f) - 0.0001f))); // 0x6FF0D0
    }
    return frame;
}

std::unique_ptr<EventModifier> EventModifier::load(const big::Library& library, u32 key, u32 objectKey) {
    auto bytes = library.read(key);
    if (!bytes) throw core::LoadError(core::format("%08X: event component not in archives", key));
    const res::Resource event(std::move(*bytes));
    event.expectTag("EVE");
    if (event.version() != 4 || event.data().size() < 0x16)
        throw core::LoadError("EVE: unsupported version or short component");
    // 0x6C9C50 registers EVE as the class-13 modifier. The common MDF header
    // occupies 0x12 bytes (0x6ECC80); the next reference resolves to TRE_.
    const u32 stored = core::readU32(event.data().data() + 0x12);
    const u32 trackListKey = event.keyAt(0x12, stored);
    auto trackBytes = library.read(trackListKey);
    if (!trackBytes) throw core::LoadError(core::format("EVE: TRE_ %08X is absent", trackListKey));
    res::Resource trackList(std::move(*trackBytes));
    trackList.expectTag("TRE_");
    auto timeline = parseEventTimeline(trackList);
    if (!timeline) throw core::LoadError(core::format("EVE: TRE_ %08X has an unsupported serializer", trackListKey));
    auto sounds = parseEventSoundTracks(trackList, library);
    auto videos = parseEventVideoTracks(trackList, library);
    auto scripts = parseEventScriptTracks(trackList);
    std::vector<EventComponent::Binding> bindings;
    const auto data = event.data();
    if (data.size() < 0x1e) throw core::LoadError("EVE: short binding header");
    const u32 flags = core::readU32(data.data() + 0x16);
    if (flags & ~7u) throw core::LoadError("EVE: unknown binding header flags");
    // [I, T112] The optional prefixes' sizes are fitted to the 250 shipped files; their own
    // serializer isn't traced.
    const size_t countOffset = 0x1a + ((flags & 1) ? 44 : 0) + ((flags & 2) ? 88 : 0) + ((flags & 4) ? 176 : 0);
    if (countOffset + 4 > data.size()) throw core::LoadError("EVE: short binding count");
    const u32 count = core::readU32(data.data() + countOffset);
    if (count > 1024 || data.size() != countOffset + 4 + size_t(count) * 12 + 4)
        throw core::LoadError("EVE: binding list does not reach its footer");
    for (u32 i = 0; i < count; ++i) {
        const size_t at = countOffset + 4 + size_t(i) * 12;
        const u32 type = core::readU32(data.data() + at + 4);
        if (type != 1 && type != 2) throw core::LoadError("EVE: unknown binding type");
        const u32 stored = core::readU32(data.data() + at + 8);
        bindings.push_back({core::readU32(data.data() + at), type, event.keyAt(at + 8, stored)});
    }
    auto file = std::make_shared<EventComponent>(EventComponent{trackListKey, std::move(*timeline), std::move(trackList),
                                                              std::move(sounds), std::move(videos), std::move(scripts),
                                                              std::move(bindings), obj::readModifierHeader(event).flags});
    return std::make_unique<EventModifier>(key, objectKey, std::move(file));
}

std::unique_ptr<obj::Modifier> EventModifier::copy() const {
    auto result = std::make_unique<EventModifier>(fileKey(), objectKey(), file_);
    result->setId(id());
    return result;
}

}  // namespace k3d
