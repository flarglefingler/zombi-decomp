#include "Events/Tracks/action.h"

#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Events {

void ActionTrack::apply(EventModifier& event, size_t track, size_t cue, f32) {
    // 0x83CB70: use the resolved track modifier, not another ACT on the
    // object. Repeated frames of the same cue must not restart the action.
    auto* kit = dynamic_cast<LyN::Actions::Modifier*>(event.linkedModifier(track));
    if (!kit || !kit->kit() || !kit->skeletonModifier()) return;
    auto* node = dynamic_cast<LyN::Actions::NodeAction*>(kit->currentNode);
    if (!node) return;
    const EventComponent& file = event.component();
    const EventCueRef& key = file.timeline.tracks[track].cues[cue];

    // 0x83C970, version 4: marker, version, action, old flags,
    // play speed, start frame. The consumer does not read play speed.
    if (key.payloadSize != 17) return;
    const auto data = file.trackList.data().subspan(key.payload, key.payloadSize);
    const u16 action = Gear::readU16(data.data() + 5);
    if (node->number == action) return;
    node->actionSet(action, 0);  // 0x77BE50, including authored transitions
    const u16 startFrame = Gear::readU16(data.data() + 15);
    if (startFrame != 0) {
        const f32 duration = node->totalPlayTime(); // vt+0x20
        if (duration != -1.0f) node->setRatio((f32(startFrame) / 60.0f) / duration);
    }

    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE %08X action track %zu cue %zu: action %u start %u\n", event.fileKey(),
                    track, cue, action, startFrame);
}

}  // namespace LyN::Events
