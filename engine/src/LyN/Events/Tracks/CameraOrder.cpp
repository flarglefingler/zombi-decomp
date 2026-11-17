#include "Events/Tracks/CameraOrder.h"

#include <algorithm>
#include <cmath>

#include "Camera/CameraModifier.h"
#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Math/matrix.h"
#include "Objects/GameObject.h"
#include "Gear/Logging/Trace.h"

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

}  // namespace LyN::Events
