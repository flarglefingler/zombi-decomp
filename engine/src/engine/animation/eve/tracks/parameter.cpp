#include "eve/tracks/parameter.h"

#include "core/bytes.h"
#include "eve/event_modifier.h"
#include "obj/game_object.h"

namespace eve {

namespace {
// 0x6FE890: the cubic Bézier from p0 to p3 through p1 and p2
f32 bezier(f32 p0, f32 p1, f32 p2, f32 p3, f32 t) {
    const f32 u = 1.0f - t;
    return p3 * t * t * t + p2 * 3.0f * t * t * u + p1 * 3.0f * t * u * u + u * p0 * u * u;
}
}  // namespace

void ParameterTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x83C3F0
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    if (ref.type != 7 || cue + 1 >= ref.cues.size()) return;
    // 0x6FE970: the bound object's modifier of the class and rank the track names (+0xC); none: nothing
    if (!(ref.modifier & 1) || (ref.flags & 0x60)) return;
    obj::GameObject* target = event.targetObject(track);
    obj::Modifier* modifier = target ? target->modifier(ref.modifier >> 17, (ref.modifier & 0xFFFF) >> 1) : nullptr;
    if (!modifier) return;
    // The cue and the one after it: cue 0 after the last before the terminal marker
    const EventCueRef& now = ref.cues[cue];
    const EventCueRef& next = ref.cues[cue + 2 == ref.cues.size() ? 0 : cue + 1];
    const auto data = file.trackList.data();
    // A cue's value (+0x24) and its control points (+0xC, +0x18): the payload's three vectors' x
    auto value = [&](const EventCueRef& c, size_t at) {
        return c.payloadSize >= at + 4 ? core::readF32(data.data() + c.payload + at) : 0.0f;
    };
    f32 v = 0;
    if (now.flags & 0x10)
        v = value(now, 0);  // held
    else if (now.flags & 0x20)
        v = bezier(value(now, 0), value(now, 12), value(now, 24), value(next, 0), fraction);
    else
        v = (value(next, 0) - value(now, 0)) * fraction + value(now, 0);
    modifier->zd_Setf(ref.param1, v);  // vt+0x80(param, index 0, value)
}

}  // namespace eve
