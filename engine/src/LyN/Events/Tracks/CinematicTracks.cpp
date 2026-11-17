#include "Events/Tracks/CinematicTracks.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include "Camera/CameraModifier.h"
#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Gear/Logging/Trace.h"
#include "Events/Transport.h"
#include "Math/quaternion.h"
#include "World/Objects.h"
#include "Math/Trmatrix.h"

// CinematicTracks (source): CinaTrack.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   CameraOrder.cpp                    (no class of its own)
//   CinematicTrack.cpp                 CinaTrack
//   Transform.cpp                      (no class of its own)

namespace LyN::Events {

namespace {

// 0x845900 converts the interpolated degree channels to radians and calls
// 0xB629A0. The EXE's row axes map directly to Mat4's three local columns.
Gear::Mat4 cameraEuler(Gear::Vec3 degrees, Gear::Vec3 position) {
    constexpr f32 toRadians = 0.017453292f;
    const f32 sx = std::sin(degrees.x * toRadians), cx = std::cos(degrees.x * toRadians);
    const f32 sy = std::sin(degrees.y * toRadians), cy = std::cos(degrees.y * toRadians);
    const f32 sz = std::sin(degrees.z * toRadians), cz = std::cos(degrees.z * toRadians);
    Gear::Mat4 m;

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

}  // namespace

std::optional<size_t> eventCameraNextKey(const EventTrackRef& track, size_t cue) {
    // 0x845900: index + 1 before the last active cue, else 0; held when this cue has 0x10 or
    // that one 2
    if (cue >= track.cues.size()) return std::nullopt;
    const size_t next = cue + 2 < track.cues.size() ? cue + 1 : 0;
    if ((track.cues[cue].flags & 0x10) || (track.cues[next].flags & 2)) return std::nullopt;

    return next;
}

void cameraOrderApply(const LyN::Resource::Resource& file, const EventTrackRef& track, size_t cueIndex, f32 fraction,
                      LyN::Objects::GameObject& target) {
    // 0x845900: neither an off cue (2) nor the terminal one
    if (cueIndex + 1 >= track.cues.size() || track.cues[cueIndex].flags & 2) return;
    auto current = eventCameraValue(file, track.cues[cueIndex]);
    if (!current || current->flags != 0) return;

    // It moves toward the next order (cue zero after the last active one) unless this cue
    // holds (0x10: a cut) or that one is off (eventCameraNextKey). The shipped lists end in a
    // type-zero terminal order at their last key's frame, so the wrap takes no time there.
    if (const auto nextKey = eventCameraNextKey(track, cueIndex)) {
        if (auto next = eventCameraValue(file, track.cues[*nextKey]); next && next->flags == 0) {
            const f32 t = std::clamp(fraction, 0.0f, 1.0f);
            if (current->translationSplineType == 2 && current->translationControls.size() == 2) {
                // 0x845900 -> 0x858630, type 2: two stored Bezier handles
                // between this cue and the next camera order.
                const f32 one = 1.0f - t;
                current->position =
                    current->position * (one * one * one) + current->translationControls[0] * (3.0f * t * one * one) +
                    current->translationControls[1] * (3.0f * t * t * one) + next->position * (t * t * t);
            } else {
                current->position = current->position * (1.0f - t) + next->position * t;
            }

            // 0x6FE7E0/0x6FE890: the stored channel type, not the track
            // type, chooses linear, held or cubic interpolation.
            auto channel = [t](u32 kind, f32 a, f32 b, f32 p0, f32 p1) {
                if (kind == 2) return a;
                if (kind == 3) {
                    const f32 one = 1.0f - t;
                    return b * t * t * t + p1 * 3.0f * t * t * one + p0 * 3.0f * t * one * one + a * one * one * one;
                }

                return a * (1.0f - t) + b * t;
            };

            f32* angles[] = {&current->rotationDegrees.x, &current->rotationDegrees.y, &current->rotationDegrees.z};
            const f32 nextAngles[] = {next->rotationDegrees.x, next->rotationDegrees.y, next->rotationDegrees.z};
            for (size_t axis = 0; axis < 3; ++axis)
                *angles[axis] = channel(current->rotationType[axis], *angles[axis], nextAngles[axis],
                                        current->rotationParam0[axis], current->rotationParam1[axis]);
            current->focal =
                channel(current->focalType, current->focal, next->focal, current->focalParam0, current->focalParam1);
        }
    }

    // 0x844ED0's base is identity for the shipped zero-flag orders.
    Gear::Mat4 m = cameraEuler(current->rotationDegrees, current->position);

    // A camera in a hierarchy (the object's +0xC) takes the order as its local position and
    // rotation (0x62F7F0, 0x62F650), in its father's space: the shelters' sleep cameras
    // (CineCam_BuckFG_Sleep, …) hang from their CineWP_LinkCam at the bed, and their CINA
    // (Shelter_SleepDownFloor_cam, shared by the three shelters) is keyed in that space. Without
    // one, the world's (zd_OBJ_SetPosition, 0x62FA40)
    if (target.father) {
        target.hierarchyLocal = m;
        m = LyN::Math::mul(m, target.father->matrix);
    }

    target.matrixSetM44(&m);
    if (auto* camera = dynamic_cast<LyN::Camera::Modifier*>(target.modifier(0x34, 0))) camera->focalSet(current->focal);
}

void CameraOrderTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // The parent event and a nested CINA use the same camera serializer.
    const EventTrackRef& ref = event.component().timeline.tracks[track];
    LyN::Objects::GameObject* target = event.targetObject(track);
    if (Gear::traceOn(Gear::Channel::Eve) && fraction < 0.02f)
        Gear::trace(Gear::Channel::Eve, "EVE camera %08X track %zu cue %zu target %08X\n",
                    event.component().trackListKey, track, cue, target ? target->key() : 0);

    // The camera handler is selected by the track's type-one byte.
    // 0x200 is the independent looping flag: CineEVT_CAM01($9CD)
    // carries 0x300 and must still apply its camera keys.
    if (target && (ref.flags & 0x100)) cameraOrderApply(event.component().trackList, ref, cue, fraction, *target);
}

struct CinaTrack::Nested {
    u32 key;
    LyN::Resource::Resource file;
    EventTimeline timeline;
    EventTransport transport;
    Gear::Vec3 position;
    Gear::Mat4 rotation;
    Gear::Mat4 scale;
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;

    Nested(u32 k, LyN::Resource::Resource source, EventTimeline parsed)
        : key(k), file(std::move(source)), timeline(std::move(parsed)), transport(timeline) {}
};

CinaTrack::CinaTrack() = default;
CinaTrack::~CinaTrack() = default;

void CinaTrack::stop(EventModifier& event) {
    (void)event;
    nested_.reset();
}

void CinaTrack::applyChild(Nested& nested, LyN::Objects::GameObject& target, size_t trackIndex, size_t cueIndex,
                           f32 fraction) {
    const EventTrackRef& track = nested.timeline.tracks[trackIndex];

    // An off cue (2) does nothing (0x83DD10, 0x83FBB0, 0x845900); a held one (0x10) applies
    // its own value
    if (cueIndex >= track.cues.size() || track.flags != 0x100 || (track.cues[cueIndex].flags & 2)) return;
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
            nested.position = {Gear::readF32(a) * (1 - t) + Gear::readF32(b) * t,
                               Gear::readF32(a + 4) * (1 - t) + Gear::readF32(b + 4) * t,
                               Gear::readF32(a + 8) * (1 - t) + Gear::readF32(b + 8) * t};
            nested.hasPosition = true;
        } else if (track.type == 3) {
            // 0x83FBB0: quaternion slerp through 0xBB57D0.
            const LyN::Math::Quat qa = quatAt(a), qb = quatAt(b);
            const LyN::Math::Quat q = t < 0.0001f ? qa : t > 0.9999f ? qb : LyN::Math::slerp(qa, qb, t);
            nested.rotation = LyN::Math::quatMatrix(q);
            nested.hasRotation = true;
        } else {
            // 0x840630: interpolate every element of the 3x3 scale matrix.
            f32 v[9];
            for (int i = 0; i < 9; ++i) v[i] = Gear::readF32(a + i * 4) * (1 - t) + Gear::readF32(b + i * 4) * t;
            nested.scale = Gear::Mat4::identity();
            for (int col = 0; col < 3; ++col)
                for (int row = 0; row < 3; ++row) nested.scale.at(row, col) = v[col * 3 + row];
            nested.hasScale = true;
        }

        return;
    }

    if (track.type != 12) return;
    cameraOrderApply(nested.file, track, cueIndex, fraction, target);
    if (Gear::traceOn(Gear::Channel::Eve) && cueIndex % 30 == 0)
        Gear::trace(Gear::Channel::Eve, "EVE CINA %08X camera track %zu cue %zu pos %.3f %.3f %.3f\n", nested.key,
                    trackIndex, cueIndex, target.matrix.at(0, 3), target.matrix.at(1, 3), target.matrix.at(2, 3));
}

void CinaTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // 0x83AF50 binds the cue's CINA list to a child event runner, seeks
    // its start frame, and advances it at the cue's stored rate.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    if (cue >= ref.cues.size() || ref.cues[cue].payloadSize != 12) return;
    LyN::Objects::GameObject* target = event.targetObject(track);
    const EventTransport::TrackState& state = event.transport().state(track);
    if (!target) {
        if (Gear::traceOn(Gear::Channel::Eve) && !(state.flags & 4))
            Gear::logCoded("EVE", Gear::Severity::Warning, 9001,
                           "$k%08X CINA track %zu cue %zu: target binding %u absent", event.fileKey(), track, cue,
                           ref.objectIndex);
        return;
    }

    LyN::World::Objects& world = event.owner()->world();
    const auto data = file.trackList.data();
    const size_t p = ref.cues[cue].payload;
    const u32 key = file.trackList.keyAt(p, Gear::readU32(data.data() + p));

    if (Gear::traceOn(Gear::Channel::Eve) && !(state.flags & 4))
        Gear::trace(Gear::Channel::Eve, "EVE %08X CINA track %zu cue %zu: %08X (%s)\n", event.fileKey(), track, cue,
                    key, world.library().nameOf(key).c_str());
    if (!key) {
        nested_.reset();
        return;
    }

    if (!nested_ || nested_->key != key) {
        auto bytes = world.library().read(key);
        if (!bytes) throw Gear::LoadError(Gear::format("EVE: CINA %08X is absent", key));
        LyN::Resource::Resource resource(std::move(*bytes));
        resource.expectTag("CINA");
        auto timeline = parseEventTimeline(resource);
        if (!timeline) throw Gear::LoadError(Gear::format("EVE: CINA %08X serializer failed", key));
        nested_ = std::make_unique<Nested>(key, std::move(resource), std::move(*timeline));
    }

    Nested& nested = *nested_;
    f32 duration = 0;
    for (const EventTrackRef& child : nested.timeline.tracks)
        duration = std::max(duration, f32(child.durationFrames) * nested.timeline.frameDelay);
    if (!(duration > 0)) return;
    const u32 startFrame = Gear::readU32(data.data() + p + 4);
    const f32 speed = Gear::readF32(data.data() + p + 8);
    if (!(speed > 0)) return;

    // 0x83AF50: the child's time is (start / rate + the cue's time) x rate, less the list's
    // duration while it passes it by more than 0.0001, then kept within [0, duration]. A cue as
    // long as its list so ends on the list's last frame, not back on its first: the Circus cages'
    // lists (CineEVT_RTC_Open_CG_*) leave their cage up.
    const f32 start = f32(startFrame) * nested.timeline.frameDelay;
    f32 seconds = (start / speed + state.cueTime) * speed;
    while (duration + 0.0001f < seconds) seconds -= duration;
    seconds = std::clamp(seconds, 0.0f, duration);
    for (size_t child = 0; child < nested.timeline.tracks.size(); ++child) nested.transport.seekTrack(child, seconds);
    nested.transport.update(0,
                            [this, &nested, target](size_t child, size_t childCue, f32 childFraction) {
                                applyChild(nested, *target, child, childCue, childFraction);
                            },
                            {});

    // 0x62FA40 and 0x62FB10 preserve the transform block's separate
    // rotation and scale channels. A single composed matrix must be sent
    // to the host object's live visuals, lights, and hierarchy children.
    if (nested.hasPosition && nested.hasRotation && nested.hasScale) {
        Gear::Mat4 m = LyN::Math::mul(nested.rotation, nested.scale);  // 0x4B5C50 -> 0xB637A0
        m.at(0, 3) = nested.position.x;
        m.at(1, 3) = nested.position.y;
        m.at(2, 3) = nested.position.z;
        if (target->father) {
            target->hierarchyLocal = m;
            m = LyN::Math::mul(m, target->father->matrix);  // 0x62F7F0/0x62F650/0x62F6D0
        }

        target->matrixSetM44(&m);
    }
}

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
