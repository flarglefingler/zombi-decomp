#include "Events/Tracks/Transform.h"

#include <algorithm>
#include <span>
#include <vector>

#include "Events/EventModifier.h"
#include "Math/matrix.h"
#include "Math/Trmatrix.h"
#include "Objects/GameObject.h"

namespace LyN::Events {
namespace {

// A position cue's value (0x83E3B0); with cue flag 0x20 its spline (the cue's vt+0x10 for
// 0x858630) comes first: its type, its control points' count and the points. [V data] The 202
// shipped spline cues (the rats', the Safe House sleep's, the zombie closet's) are of types 1 and 2
// and end with the value the cue before them holds.
struct PositionKey {
    Gear::Vec3 value;
    u32 spline = 0;
    std::vector<Gear::Vec3> controls;
};

std::optional<PositionKey> positionKey(std::span<const u8> data, const EventCueRef& cue) {
    if (cue.payload > data.size() || cue.payloadSize > data.size() - cue.payload) return std::nullopt;
    const u8* p = data.data() + cue.payload;
    PositionKey key;
    size_t at = 0;

    if (cue.flags & 0x20) {
        if (cue.payloadSize < 20) return std::nullopt;
        key.spline = Gear::readU32(p);
        const u32 count = Gear::readU32(p + 4);
        if (count > 64 || cue.payloadSize != 8 + size_t(count) * 12 + 12) return std::nullopt;
        for (u32 i = 0; i < count; ++i)
            key.controls.push_back(
                {Gear::readF32(p + 8 + i * 12), Gear::readF32(p + 12 + i * 12), Gear::readF32(p + 16 + i * 12)});
        at = 8 + size_t(count) * 12;
    } else if (cue.payloadSize != 12) {
        return std::nullopt;
    }

    key.value = {Gear::readF32(p + at), Gear::readF32(p + at + 4), Gear::readF32(p + at + 8)};
    return key;
}

// 0x858630: type 2, a·(1−t)³ + c0·3t(1−t)² + c1·3t²(1−t) + b·t³; type 1, a·(1−t)² + c0·2t(1−t)
// + b·t² (each term added by 0x47EBF0). [I] Type 3 (0x8584A0) has no shipped position cue; it,
// and a spline short of its points, keep the cue's value.
Gear::Vec3 positionSpline(const PositionKey& from, Gear::Vec3 to, f32 t) {
    const f32 one = 1.0f - t;
    auto add = [](Gear::Vec3 out, Gear::Vec3 v, f32 s) {
        return Gear::Vec3{out.x + v.x * s, out.y + v.y * s, out.z + v.z * s};
    };

    if (from.spline == 2 && from.controls.size() >= 2) {
        const f32 w = one * one * one;
        Gear::Vec3 out{from.value.x * w, from.value.y * w, from.value.z * w};
        out = add(out, from.controls[0], t * 3.0f * one * one);
        out = add(out, from.controls[1], t * 3.0f * t * one);

        return add(out, to, t * t * t);
    }

    if (from.spline == 1 && !from.controls.empty()) {
        const f32 w = one * one;
        Gear::Vec3 out{from.value.x * w, from.value.y * w, from.value.z * w};
        out = add(out, from.controls[0], t * 2.0f * one);
        return add(out, to, t * t);
    }

    return from.value;
}

// 0x4B0EE0(rotation, base's unscaled rotation block): a key's rotation in its base's space
// (0x83FBB0, 0x83F8B0); no base is the identity
Gear::Mat4 baseRotation(const Gear::Mat4& rotation, const Gear::Mat4* base) {
    if (!base) return rotation;
    const LyN::Math::TrMatrix block = LyN::Math::TrMatrix::fromMat4(*base);
    Gear::Mat4 r;
    for (int axis = 0; axis < 3; ++axis)
        for (int c = 0; c < 3; ++c) r.at(c, axis) = block.r[4 * axis + c];

    return LyN::Math::mul(rotation, r);
}

}  // namespace

std::optional<size_t> eventNextKey(const EventTrackRef& track, size_t cue) {
    // 0x83E2F0 (positions) and 0x83FF60 (quaternions)
    if (cue >= track.cues.size() || (track.cues[cue].flags & 0x12)) return std::nullopt;
    if (cue + 2 >= track.cues.size()) return 0;
    if (track.cues[cue + 1].flags & 2) return std::nullopt;

    return cue + 1;
}

LyN::Math::Quat quatAt(const u8* p) {
    return {Gear::readF32(p), Gear::readF32(p + 4), Gear::readF32(p + 8), Gear::readF32(p + 12)};
}

void TransformTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x83DD10 places the bound OBJ; 0x83FBB0 turns it to a quaternion key (slerped through
    // 0xBB57D0); 0x83F8B0 converts three degree channels through 0xBB5280/0xBB5C90. The
    // rotations' 0x62FA40 sets the rotation, and all three preserve the object's other
    // transform channels. (Their classes, vtables 0xCB09B8, 0xCA7910 and 0xCB0AA0, share the
    // keys' base, vt+0x58.)
    const EventTrackRef& ref = event.component().timeline.tracks[track];
    LyN::Objects::GameObject* target = event.targetObject(track);
    if (!target || cue >= ref.cues.size()) return;
    const EventCueRef& key = ref.cues[cue];
    const auto bytes = event.component().trackList.data();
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
    const Gear::Mat4* base = (ref.flags & 0x400)    ? &target->initTransform()
                             : (ref.flags & 0x8000) ? &event.owner()->initTransform()
                                                    : nullptr;
    Gear::Mat4 m = target->father ? target->hierarchyLocal : target->matrix;

    if (ref.type == 2) {
        // 0x83DD10: the current value below 1e-7 of the cue, the next above 0.9999999,
        // else a·(1 − t) + b·t, or with flag 0x20 the cue's spline from a to b (0x858630)
        const PositionKey from = *positionKey(bytes, key);
        const std::optional<PositionKey> to = next ? positionKey(bytes, ref.cues[*next]) : std::nullopt;
        const bool interpolate = to.has_value() && t >= 1e-7f;
        Gear::Vec3 p = from.value;

        if (interpolate && t > 0.9999999f) {
            p = to->value;
        } else if (interpolate && (key.flags & 0x20)) {
            p = positionSpline(from, to->value, t);
        } else if (interpolate) {
            const f32 w = 1 - t;
            p = {from.value.x * w + to->value.x * t, from.value.y * w + to->value.y * t,
                 from.value.z * w + to->value.z * t};
        }

        if (base) p = LyN::Math::mulPoint(LyN::Math::TrMatrix::fromMat4(*base), p);  // 0x479230, 0x498AD0
        m.at(0, 3) = p.x;
        m.at(1, 3) = p.y;
        m.at(2, 3) = p.z;
    } else if (ref.type == 3) {
        // 0x83FBB0: q(a) below 0.0001 of the cue, q(b) above 0.9999, else their slerp
        const LyN::Math::Quat qa = quatAt(a);
        const LyN::Math::Quat q = !next || t < 0.0001f ? qa
                                  : t > 0.9999f        ? quatAt(b)
                                                       : LyN::Math::slerp(qa, quatAt(b), t);
        const Gear::Mat4 rotation = baseRotation(LyN::Math::quatMatrix(q), base);

        for (int col = 0; col < 3; ++col)
            for (int row = 0; row < 3; ++row) m.at(row, col) = rotation.at(row, col);
    } else {
        // 0x83F8B0: the current values below 0.0001 of the cue, the next's above 0.9999,
        // else each channel by its kind (0x6FE7E0): 1 linear, 2 held, 3 the cubic 0x6FE890
        // with the channel's two parameters, any other 0. [I] 0x6FE890 sums in x87
        // precision; here in float.
        f32 angle[3];
        for (int axis = 0; axis < 3; ++axis) {
            const u8* ca = a + axis * 16;
            const u8* cb = b + axis * 16;
            const u32 kind = Gear::readU32(ca);
            const f32 va = Gear::readF32(ca + 4);

            if (!next || t < 0.0001f) {
                angle[axis] = va;
            } else if (t > 0.9999f) {
                angle[axis] = Gear::readF32(cb + 4);
            } else if (kind == 1) {
                angle[axis] = va * (1 - t) + Gear::readF32(cb + 4) * t;
            } else if (kind == 2) {
                angle[axis] = va;
            } else if (kind == 3) {
                const f32 vb = Gear::readF32(cb + 4), p0 = Gear::readF32(ca + 8), p1 = Gear::readF32(ca + 12),
                          one = 1.0f - t;
                angle[axis] =
                    vb * t * t * t + p1 * 3.0f * t * t * one + p0 * 3.0f * t * one * one + one * va * one * one;
            } else {
                angle[axis] = 0;
            }
        }

        const Gear::Mat4 rotation =
            baseRotation(LyN::Math::quatMatrix(LyN::Math::eulerQuaternion({angle[0], angle[1], angle[2]})), base);
        for (int col = 0; col < 3; ++col)
            for (int row = 0; row < 3; ++row) m.at(row, col) = rotation.at(row, col);
    }

    if (target->father) {
        target->hierarchyLocal = m;
        m = LyN::Math::mul(m, target->father->matrix);
    }

    target->matrixSetM44(&m);
}

}  // namespace LyN::Events
