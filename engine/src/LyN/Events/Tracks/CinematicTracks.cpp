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

// The cinematic tracks that move an object or a camera. A camera order (type 12) places the bound camera and sets
// its focal from the cue's order and the next one's; a nested CINA (type 23) binds a child CINA list to a child event
// runner and composes the bound object's transform from the position, quaternion and scale tracks it plays (or moves
// the bound camera with its camera orders); a transform track (types 2, 3, 14) sets the bound object's position,
// quaternion or Euler rotation from the cue's key and the next one's. The two key pickers (eventNextKey,
// eventCameraNextKey) say which key a cue moves toward; positionKey, positionSpline and baseRotation decode a position
// cue, run its spline and put a rotation into its base's space.
// Was: CameraOrder.cpp (CameraOrderTrack, cameraOrderApply, eventCameraNextKey), CinematicTrack.cpp (CinaTrack) and
// Transform.cpp (TransformTrack, eventNextKey, quatAt), all folded into this file in wave 5
// (docs/after-finishing/target-structure.csv). Specs: docs/formats/video.md, docs/formats/animation.md.
//
// Both the unit and the float math in it are built with fused multiply-adds (no -ffp-contract=off): every float
// expression here stays exactly as it was written, and no function is cut.

namespace LyN::Events {

namespace {

// 0x845900: degrees to radians for the camera order's Euler channels
constexpr f32 kDegreesToRadians = 0.017453292f;

// A cue's flags (EventCueRef::flags)
constexpr u16 kCueFlagOff = 2;        // an off cue: nothing is applied (0x83DD10, 0x83FBB0, 0x845900)
constexpr u16 kCueFlagHold = 0x10;    // the cue holds its value (the cinematics' camera cuts)
constexpr u16 kCueFlagSpline = 0x20;  // a position cue with its spline first (0x83E3B0)

// A track's flags (EventTrackRef::flags)
constexpr u16 kTrackFlagTypeOne = 0x100;  // the camera handler is selected by the track's type-one byte (0x845900)
constexpr u16 kTrackFlagBaseInitial = 0x400;  // the keys' base is the bound object's initial transform (vt+0x58)
constexpr u16 kTrackFlagBaseEvent = 0x8000;  // the keys' base is the event object's initial transform (vt+0x58)

// The transport's per-track state flag: set once a cue has been applied (Transport.cpp)
constexpr u16 kTrackStateCueApplied = 4;

// Track types (0x791590)
constexpr u8 kTrackTypePosition = 2;  // 0x83DD10
constexpr u8 kTrackTypeQuaternion = 3;  // 0x83FBB0
constexpr u8 kTrackTypeScale = 4;  // 0x840630
constexpr u8 kTrackTypeCameraOrder = 12;  // 0x845900
constexpr u8 kTrackTypeEuler = 14;  // 0x83F8B0

// A key's payload sizes in bytes (a position's three floats, a quaternion's four, a 3x3 scale's nine, three Euler
// channels of 16 bytes each) and the size of one float
constexpr size_t kFloatSize = 4;
constexpr size_t kPositionPayloadSize = 12;
constexpr size_t kQuaternionPayloadSize = 16;
constexpr size_t kScalePayloadSize = 36;
constexpr u32 kEulerPayloadSize = 48;
constexpr int kScaleElementCount = 9;

// An Euler key's channel (0x83F8B0, 0x6FE7E0): 16 bytes each, the kind (+0), the value, the cubic's two parameters
constexpr int kEulerChannelSize = 16;
constexpr size_t kEulerValueOffset = 4;
constexpr size_t kEulerParam0Offset = 8;
constexpr size_t kEulerParam1Offset = 12;

// A channel's interpolation kind (0x6FE7E0): 1 linear, 2 held, 3 the cubic 0x6FE890
constexpr u32 kChannelLinear = 1;
constexpr u32 kChannelHeld = 2;
constexpr u32 kChannelCubic = 3;

// A translation spline's type (0x858630): 1 quadratic (one control point), 2 cubic (two stored Bezier handles)
constexpr u32 kSplineQuadratic = 1;
constexpr u32 kSplineCubic = 2;
constexpr size_t kBezierHandleCount = 2;

// A position cue's spline block (0x83E3B0): the spline type and the points' count (8 bytes), then the points of three
// floats each, then the cue's value
constexpr u32 kSplineHeaderSize = 8;
constexpr u32 kSplinePointSize = 12;
constexpr size_t kSplineCueMinimumSize = 20;  // the header and the cue's value
constexpr u32 kSplineMaximumPoints = 64;  // [I] the parser's limit on a spline's points (not traced to the exe)

// A transform block's rows (mth::TrMatrix, Math/Trmatrix.h) are four floats wide
constexpr int kBlockStride = 4;

// How near the end of a cue the interpolation stops and takes the key itself (0x83FBB0, 0x83F8B0: the cue's own key
// below 0.0001, the next's above 0.9999; 0x83DD10's position: below 1e-7 and above 0.9999999)
constexpr f32 kKeyNearStart = 0.0001f;
constexpr f32 kKeyNearEnd = 0.9999f;
constexpr f32 kPositionNearStart = 1e-7f;
constexpr f32 kPositionNearEnd = 0.9999999f;

// [I] The modifier class the camera order's focal goes to (a camera modifier, 0x845900); the value is not named there
constexpr u32 kCameraComponent = 0x34;

// A nested CINA's cue payload (0x83AF50): the list's key, the start frame and the rate
constexpr size_t kCinaCueSize = 12;
constexpr size_t kCinaStartFrameOffset = 4;
constexpr size_t kCinaSpeedOffset = 8;
constexpr f32 kListEndTolerance = 0.0001f;  // the child's time less the list's duration while it passes it by this
constexpr int kCinaWarningCode = 9001;  // the log code of an absent target binding
constexpr size_t kChildTraceInterval = 30;  // the camera trace prints every thirtieth cue

// 0x845900 converts the interpolated degree channels to radians and calls
// 0xB629A0. The EXE's row axes map directly to Mat4's three local columns.
Gear::Mat4 cameraEuler(Gear::Vec3 degrees, Gear::Vec3 position) {
    const f32 sinX = std::sin(degrees.x * kDegreesToRadians);
    const f32 cosX = std::cos(degrees.x * kDegreesToRadians);
    const f32 sinY = std::sin(degrees.y * kDegreesToRadians);
    const f32 cosY = std::cos(degrees.y * kDegreesToRadians);
    const f32 sinZ = std::sin(degrees.z * kDegreesToRadians);
    const f32 cosZ = std::cos(degrees.z * kDegreesToRadians);
    Gear::Mat4 matrix;

    matrix.at(0, 0) = cosY * cosZ;
    matrix.at(1, 0) = cosY * sinZ;
    matrix.at(2, 0) = -sinY;
    matrix.at(0, 1) = sinX * sinY * cosZ - cosX * sinZ;
    matrix.at(1, 1) = sinX * sinY * sinZ + cosX * cosZ;
    matrix.at(2, 1) = sinX * cosY;
    matrix.at(0, 2) = cosX * sinY * cosZ + sinX * sinZ;
    matrix.at(1, 2) = cosX * sinY * sinZ - sinX * cosZ;
    matrix.at(2, 2) = cosX * cosY;
    matrix.at(0, 3) = position.x;
    matrix.at(1, 3) = position.y;
    matrix.at(2, 3) = position.z;

    return matrix;
}

// The `index`-th float of a key's payload
f32 keyFloat(const u8* key, size_t index) { return Gear::readF32(key + index * kFloatSize); }

}  // namespace

std::optional<size_t> eventCameraNextKey(const EventTrackRef& track, size_t cue) {
    // 0x845900: index + 1 before the last active cue, else 0; held when this cue has 0x10 or
    // that one 2
    if (cue >= track.cues.size()) return std::nullopt;

    const size_t next = cue + 2 < track.cues.size() ? cue + 1 : 0;
    if ((track.cues[cue].flags & kCueFlagHold) || (track.cues[next].flags & kCueFlagOff)) return std::nullopt;

    return next;
}

void cameraOrderApply(const LyN::Resource::Resource& file, const EventTrackRef& track, size_t cueIndex, f32 fraction,
                      LyN::Objects::GameObject& target) {
    // 0x845900: neither an off cue (2) nor the terminal one
    if (cueIndex + 1 >= track.cues.size() || (track.cues[cueIndex].flags & kCueFlagOff)) return;

    auto order = eventCameraValue(file, track.cues[cueIndex]);
    if (!order || order->flags != 0) return;

    // It moves toward the next order (cue zero after the last active one) unless this cue
    // holds (0x10: a cut) or that one is off (eventCameraNextKey). The shipped lists end in a
    // type-zero terminal order at their last key's frame, so the wrap takes no time there.
    if (const auto nextKey = eventCameraNextKey(track, cueIndex)) {
        if (auto nextOrder = eventCameraValue(file, track.cues[*nextKey]); nextOrder && nextOrder->flags == 0) {
            const f32 t = std::clamp(fraction, 0.0f, 1.0f);
            if (order->translationSplineType == kSplineCubic &&
                order->translationControls.size() == kBezierHandleCount) {
                // 0x845900 -> 0x858630, type 2: two stored Bezier handles
                // between this cue and the next camera order.
                const f32 one = 1.0f - t;
                order->position =
                    order->position * (one * one * one) + order->translationControls[0] * (3.0f * t * one * one) +
                    order->translationControls[1] * (3.0f * t * t * one) + nextOrder->position * (t * t * t);
            } else {
                order->position = order->position * (1.0f - t) + nextOrder->position * t;
            }

            // 0x6FE7E0/0x6FE890: the stored channel type, not the track
            // type, chooses linear, held or cubic interpolation.
            auto channel = [t](u32 kind, f32 start, f32 end, f32 handle0, f32 handle1) {
                if (kind == kChannelHeld) return start;
                if (kind == kChannelCubic) {
                    const f32 one = 1.0f - t;
                    return end * t * t * t + handle1 * 3.0f * t * t * one + handle0 * 3.0f * t * one * one +
                           start * one * one * one;
                }

                return start * (1.0f - t) + end * t;
            };

            f32* angles[] = {&order->rotationDegrees.x, &order->rotationDegrees.y, &order->rotationDegrees.z};
            const f32 nextAngles[] = {nextOrder->rotationDegrees.x, nextOrder->rotationDegrees.y,
                                      nextOrder->rotationDegrees.z};

            for (size_t axis = 0; axis < 3; ++axis) {
                *angles[axis] = channel(order->rotationType[axis], *angles[axis], nextAngles[axis],
                                        order->rotationParam0[axis], order->rotationParam1[axis]);
            }

            order->focal =
                channel(order->focalType, order->focal, nextOrder->focal, order->focalParam0, order->focalParam1);
        }
    }

    // 0x844ED0's base is identity for the shipped zero-flag orders.
    Gear::Mat4 matrix = cameraEuler(order->rotationDegrees, order->position);

    // A camera in a hierarchy (the object's +0xC) takes the order as its local position and
    // rotation (0x62F7F0, 0x62F650), in its father's space: the shelters' sleep cameras
    // (CineCam_BuckFG_Sleep, …) hang from their CineWP_LinkCam at the bed, and their CINA
    // (Shelter_SleepDownFloor_cam, shared by the three shelters) is keyed in that space. Without
    // one, the world's (zd_OBJ_SetPosition, 0x62FA40)
    if (target.father) {
        target.hierarchyLocal = matrix;
        matrix = LyN::Math::mul(matrix, target.father->matrix);
    }

    target.matrixSetM44(&matrix);
    if (auto* camera = dynamic_cast<LyN::Camera::Modifier*>(target.modifier(kCameraComponent, 0))) {
        camera->focalSet(order->focal);
    }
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
    if (target && (ref.flags & kTrackFlagTypeOne)) {
        cameraOrderApply(event.component().trackList, ref, cue, fraction, *target);
    }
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

    Nested(u32 listKey, LyN::Resource::Resource source, EventTimeline parsed)
        : key(listKey), file(std::move(source)), timeline(std::move(parsed)), transport(timeline) {}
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
    if (cueIndex >= track.cues.size() || track.flags != kTrackFlagTypeOne ||
        (track.cues[cueIndex].flags & kCueFlagOff)) {
        return;
    }

    if (track.type == kTrackTypePosition || track.type == kTrackTypeQuaternion || track.type == kTrackTypeScale) {
        const EventCueRef& cue = track.cues[cueIndex];

        size_t width = kScalePayloadSize;
        if (track.type == kTrackTypePosition) {
            width = kPositionPayloadSize;
        } else if (track.type == kTrackTypeQuaternion) {
            width = kQuaternionPayloadSize;
        }

        if (cue.payloadSize != width) return;

        // 0x83DD10: not the terminal
        if (track.type == kTrackTypePosition && cueIndex + 1 >= track.cues.size()) return;

        const auto bytes = nested.file.data();
        const u8* fromKey = bytes.data() + cue.payload;
        const u8* toKey = fromKey;

        // 0x83E2F0 / 0x83FF60 / 0x8409D0: toward the next key, or cue zero's from the last
        // active cue, unless this cue holds or the next is off (eventNextKey)
        const auto next = eventNextKey(track, cueIndex);
        if (next) toKey = bytes.data() + track.cues[*next].payload;
        const f32 t = std::clamp(fraction, 0.0f, 1.0f);

        if (track.type == kTrackTypePosition) {
            // 0x83DD10: the cue's three floats interpolate linearly. The
            // owning world's offset is zero for the playable WOG placements
            // that use these orders (docs/formats/world.md, WOG section).
            nested.position = {keyFloat(fromKey, 0) * (1 - t) + keyFloat(toKey, 0) * t,
                               keyFloat(fromKey, 1) * (1 - t) + keyFloat(toKey, 1) * t,
                               keyFloat(fromKey, 2) * (1 - t) + keyFloat(toKey, 2) * t};
            nested.hasPosition = true;
        } else if (track.type == kTrackTypeQuaternion) {
            // 0x83FBB0: quaternion slerp through 0xBB57D0.
            const LyN::Math::Quat fromRotation = quatAt(fromKey);
            const LyN::Math::Quat toRotation = quatAt(toKey);

            // A nested ternary on purpose: an if chain here compiles to other instructions (checked).
            const LyN::Math::Quat quaternion = t < kKeyNearStart ? fromRotation
                                               : t > kKeyNearEnd ? toRotation
                                                                 : LyN::Math::slerp(fromRotation, toRotation, t);

            nested.rotation = LyN::Math::quatMatrix(quaternion);
            nested.hasRotation = true;
        } else {
            // 0x840630: interpolate every element of the 3x3 scale matrix.
            f32 elements[kScaleElementCount];
            for (int i = 0; i < kScaleElementCount; ++i)
                elements[i] = keyFloat(fromKey, size_t(i)) * (1 - t) + keyFloat(toKey, size_t(i)) * t;

            nested.scale = Gear::Mat4::identity();
            for (int col = 0; col < 3; ++col) {
                for (int row = 0; row < 3; ++row) nested.scale.at(row, col) = elements[col * 3 + row];
            }

            nested.hasScale = true;
        }

        return;
    }

    if (track.type != kTrackTypeCameraOrder) return;

    cameraOrderApply(nested.file, track, cueIndex, fraction, target);
    if (Gear::traceOn(Gear::Channel::Eve) && cueIndex % kChildTraceInterval == 0)
        Gear::trace(Gear::Channel::Eve, "EVE CINA %08X camera track %zu cue %zu pos %.3f %.3f %.3f\n", nested.key,
                    trackIndex, cueIndex, target.matrix.at(0, 3), target.matrix.at(1, 3), target.matrix.at(2, 3));
}

void CinaTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // 0x83AF50 binds the cue's CINA list to a child event runner, seeks
    // its start frame, and advances it at the cue's stored rate.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    if (cue >= ref.cues.size() || ref.cues[cue].payloadSize != kCinaCueSize) return;

    LyN::Objects::GameObject* target = event.targetObject(track);
    const EventTransport::TrackState& state = event.transport().state(track);
    if (!target) {
        if (Gear::traceOn(Gear::Channel::Eve) && !(state.flags & kTrackStateCueApplied))
            Gear::logCoded("EVE", Gear::Severity::Warning, kCinaWarningCode,
                           "$k%08X CINA track %zu cue %zu: target binding %u absent", event.fileKey(), track, cue,
                           ref.objectIndex);

        return;
    }

    LyN::World::Objects& world = event.owner()->world();
    const auto data = file.trackList.data();
    const size_t payload = ref.cues[cue].payload;
    const u32 key = file.trackList.keyAt(payload, Gear::readU32(data.data() + payload));

    if (Gear::traceOn(Gear::Channel::Eve) && !(state.flags & kTrackStateCueApplied))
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

    const u32 startFrame = Gear::readU32(data.data() + payload + kCinaStartFrameOffset);
    const f32 speed = Gear::readF32(data.data() + payload + kCinaSpeedOffset);
    if (!(speed > 0)) return;

    // 0x83AF50: the child's time is (start / rate + the cue's time) x rate, less the list's
    // duration while it passes it by more than 0.0001, then kept within [0, duration]. A cue as
    // long as its list so ends on the list's last frame, not back on its first: the Circus cages'
    // lists (CineEVT_RTC_Open_CG_*) leave their cage up.
    const f32 start = f32(startFrame) * nested.timeline.frameDelay;
    f32 seconds = (start / speed + state.cueTime) * speed;
    while (duration + kListEndTolerance < seconds) seconds -= duration;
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
        Gear::Mat4 matrix = LyN::Math::mul(nested.rotation, nested.scale);  // 0x4B5C50 -> 0xB637A0
        matrix.at(0, 3) = nested.position.x;
        matrix.at(1, 3) = nested.position.y;
        matrix.at(2, 3) = nested.position.z;
        if (target->father) {
            target->hierarchyLocal = matrix;
            matrix = LyN::Math::mul(matrix, target->father->matrix);  // 0x62F7F0/0x62F650/0x62F6D0
        }

        target->matrixSetM44(&matrix);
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

    const u8* payload = data.data() + cue.payload;
    PositionKey result;
    size_t valueOffset = 0;

    if (cue.flags & kCueFlagSpline) {
        if (cue.payloadSize < kSplineCueMinimumSize) return std::nullopt;

        result.spline = Gear::readU32(payload);
        const u32 count = Gear::readU32(payload + kFloatSize);
        if (count > kSplineMaximumPoints ||
            cue.payloadSize != kSplineHeaderSize + size_t(count) * kSplinePointSize + kSplinePointSize) {
            return std::nullopt;
        }

        for (u32 i = 0; i < count; ++i) {
            result.controls.push_back(
                {Gear::readF32(payload + kSplineHeaderSize + i * kSplinePointSize),
                 Gear::readF32(payload + kSplineHeaderSize + kFloatSize + i * kSplinePointSize),
                 Gear::readF32(payload + kSplineHeaderSize + 2 * kFloatSize + i * kSplinePointSize)});
        }

        valueOffset = kSplineHeaderSize + size_t(count) * kSplinePointSize;
    } else if (cue.payloadSize != kPositionPayloadSize) {
        return std::nullopt;
    }

    result.value = {Gear::readF32(payload + valueOffset), Gear::readF32(payload + valueOffset + kFloatSize),
                    Gear::readF32(payload + valueOffset + 2 * kFloatSize)};

    return result;
}

// 0x858630: type 2, a·(1−t)³ + c0·3t(1−t)² + c1·3t²(1−t) + b·t³; type 1, a·(1−t)² + c0·2t(1−t)
// + b·t² (each term added by 0x47EBF0). [I] Type 3 (0x8584A0) has no shipped position cue; it,
// and a spline short of its points, keep the cue's value.
Gear::Vec3 positionSpline(const PositionKey& from, Gear::Vec3 to, f32 t) {
    const f32 one = 1.0f - t;
    auto add = [](Gear::Vec3 sum, Gear::Vec3 point, f32 weight) {
        return Gear::Vec3{sum.x + point.x * weight, sum.y + point.y * weight, sum.z + point.z * weight};
    };

    if (from.spline == kSplineCubic && from.controls.size() >= kBezierHandleCount) {
        const f32 startWeight = one * one * one;
        Gear::Vec3 sum{from.value.x * startWeight, from.value.y * startWeight, from.value.z * startWeight};
        sum = add(sum, from.controls[0], t * 3.0f * one * one);
        sum = add(sum, from.controls[1], t * 3.0f * t * one);

        return add(sum, to, t * t * t);
    }

    if (from.spline == kSplineQuadratic && !from.controls.empty()) {
        const f32 startWeight = one * one;
        Gear::Vec3 sum{from.value.x * startWeight, from.value.y * startWeight, from.value.z * startWeight};
        sum = add(sum, from.controls[0], t * 2.0f * one);

        return add(sum, to, t * t);
    }

    return from.value;
}

// 0x4B0EE0(rotation, base's unscaled rotation block): a key's rotation in its base's space
// (0x83FBB0, 0x83F8B0); no base is the identity
Gear::Mat4 baseRotation(const Gear::Mat4& rotation, const Gear::Mat4* base) {
    if (!base) return rotation;

    const LyN::Math::TrMatrix block = LyN::Math::TrMatrix::fromMat4(*base);
    Gear::Mat4 axes;
    for (int axis = 0; axis < 3; ++axis) {
        for (int c = 0; c < 3; ++c) axes.at(c, axis) = block.r[kBlockStride * axis + c];
    }

    return LyN::Math::mul(rotation, axes);
}

}  // namespace

std::optional<size_t> eventNextKey(const EventTrackRef& track, size_t cue) {
    // 0x83E2F0 (positions) and 0x83FF60 (quaternions)
    if (cue >= track.cues.size() || (track.cues[cue].flags & (kCueFlagHold | kCueFlagOff))) return std::nullopt;
    if (cue + 2 >= track.cues.size()) return 0;
    if (track.cues[cue + 1].flags & kCueFlagOff) return std::nullopt;

    return cue + 1;
}

LyN::Math::Quat quatAt(const u8* key) {
    return {keyFloat(key, 0), keyFloat(key, 1), keyFloat(key, 2), keyFloat(key, 3)};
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
    if (key.flags & kCueFlagOff) return;

    if (ref.type == kTrackTypePosition) {
        if (cue + 1 >= ref.cues.size() || !positionKey(bytes, key)) return;  // 0x83DD10: not the terminal
    } else if (key.payloadSize != (ref.type == kTrackTypeQuaternion ? kQuaternionPayloadSize : kEulerPayloadSize)) {
        return;
    }

    const u8* fromBytes = bytes.data() + key.payload;
    const u8* toBytes = fromBytes;

    // The position and quaternion tracks move toward eventNextKey's key (0x83E2F0,
    // 0x83FF60): none when this cue holds (flag 0x10, a camera cut) or the next is off,
    // cue zero's from the last active cue. The Euler track (0x83F8B0) takes the next cue
    // before the last active one, whatever their flags; its channels' types hold.
    std::optional<size_t> next;
    if (ref.type == kTrackTypeEuler) {
        if (cue + 2 < ref.cues.size()) next = cue + 1;
    } else {
        next = eventNextKey(ref, cue);
    }

    if (next) toBytes = bytes.data() + ref.cues[*next].payload;
    const f32 t = std::clamp(fraction, 0.0f, 1.0f);

    // The keys' base (vt+0x58, 0x78B970, the three tracks'): the bound object's initial
    // transform for track flag 0x400, the event object's for 0x8000 (the shipped shelter
    // RTCs' tracks), else the identity. [I] A cue's flag 0x8000 (a bone's or an object's
    // current transform) has no shipped use and isn't mirrored.
    const Gear::Mat4* base = nullptr;
    if (ref.flags & kTrackFlagBaseInitial) {
        base = &target->initTransform();
    } else if (ref.flags & kTrackFlagBaseEvent) {
        base = &event.owner()->initTransform();
    }

    Gear::Mat4 matrix = target->father ? target->hierarchyLocal : target->matrix;

    if (ref.type == kTrackTypePosition) {
        // 0x83DD10: the current value below 1e-7 of the cue, the next above 0.9999999,
        // else a·(1 − t) + b·t, or with flag 0x20 the cue's spline from a to b (0x858630)
        const PositionKey from = *positionKey(bytes, key);
        const std::optional<PositionKey> to = next ? positionKey(bytes, ref.cues[*next]) : std::nullopt;
        const bool interpolate = to.has_value() && t >= kPositionNearStart;
        Gear::Vec3 position = from.value;

        if (interpolate && t > kPositionNearEnd) {
            position = to->value;
        } else if (interpolate && (key.flags & kCueFlagSpline)) {
            position = positionSpline(from, to->value, t);
        } else if (interpolate) {
            const f32 weight = 1 - t;
            position = {from.value.x * weight + to->value.x * t, from.value.y * weight + to->value.y * t,
                        from.value.z * weight + to->value.z * t};
        }

        if (base) position = LyN::Math::mulPoint(LyN::Math::TrMatrix::fromMat4(*base), position);  // 0x479230, 0x498AD0
        matrix.at(0, 3) = position.x;
        matrix.at(1, 3) = position.y;
        matrix.at(2, 3) = position.z;
    } else if (ref.type == kTrackTypeQuaternion) {
        // 0x83FBB0: q(a) below 0.0001 of the cue, q(b) above 0.9999, else their slerp
        const LyN::Math::Quat fromRotation = quatAt(fromBytes);

        // A nested ternary on purpose: an if chain here compiles to other instructions (checked).
        const LyN::Math::Quat quaternion = !next || t < kKeyNearStart ? fromRotation
                                           : t > kKeyNearEnd ? quatAt(toBytes)
                                                             : LyN::Math::slerp(fromRotation, quatAt(toBytes), t);
        const Gear::Mat4 rotation = baseRotation(LyN::Math::quatMatrix(quaternion), base);

        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) matrix.at(row, col) = rotation.at(row, col);
        }
    } else {
        // 0x83F8B0: the current values below 0.0001 of the cue, the next's above 0.9999,
        // else each channel by its kind (0x6FE7E0): 1 linear, 2 held, 3 the cubic 0x6FE890
        // with the channel's two parameters, any other 0. [I] 0x6FE890 sums in x87
        // precision; here in float.
        f32 angles[3];
        for (int axis = 0; axis < 3; ++axis) {
            const u8* fromChannel = fromBytes + axis * kEulerChannelSize;
            const u8* toChannel = toBytes + axis * kEulerChannelSize;
            const u32 kind = Gear::readU32(fromChannel);
            const f32 fromAngle = Gear::readF32(fromChannel + kEulerValueOffset);

            if (!next || t < kKeyNearStart) {
                angles[axis] = fromAngle;
            } else if (t > kKeyNearEnd) {
                angles[axis] = Gear::readF32(toChannel + kEulerValueOffset);
            } else if (kind == kChannelLinear) {
                angles[axis] = fromAngle * (1 - t) + Gear::readF32(toChannel + kEulerValueOffset) * t;
            } else if (kind == kChannelHeld) {
                angles[axis] = fromAngle;
            } else if (kind == kChannelCubic) {
                const f32 toAngle = Gear::readF32(toChannel + kEulerValueOffset);
                const f32 handle0 = Gear::readF32(fromChannel + kEulerParam0Offset);
                const f32 handle1 = Gear::readF32(fromChannel + kEulerParam1Offset);
                const f32 one = 1.0f - t;

                angles[axis] = toAngle * t * t * t + handle1 * 3.0f * t * t * one + handle0 * 3.0f * t * one * one +
                               one * fromAngle * one * one;
            } else {
                angles[axis] = 0;
            }
        }

        const Gear::Mat4 rotation =
            baseRotation(LyN::Math::quatMatrix(LyN::Math::eulerQuaternion({angles[0], angles[1], angles[2]})), base);
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) matrix.at(row, col) = rotation.at(row, col);
        }
    }

    if (target->father) {
        target->hierarchyLocal = matrix;
        matrix = LyN::Math::mul(matrix, target->father->matrix);
    }

    target->matrixSetM44(&matrix);
}

}  // namespace LyN::Events
