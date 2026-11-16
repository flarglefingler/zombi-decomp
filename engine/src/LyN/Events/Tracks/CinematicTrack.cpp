#include "Events/Tracks/CinematicTrack.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Events/Tracks/CameraOrder.h"
#include "Events/Tracks/Transform.h"
#include "Events/Transport.h"
#include "Math/matrix.h"
#include "Math/quaternion.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Events {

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

}  // namespace LyN::Events
