#include "Events/Tracks/trigger.h"

#include <cstring>

#include "AiNative/ClassRegistrator.h"
#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Events {

void TriggerTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // Type 22's 0x83B340 calls 0x700CD0 with the cue's reflected
    // ai::Trigger stock. Type 21's 0x841960 uses the optional trigger
    // in its metadata, after 0x463890 delivers the OLI dialogue cue.
    // Both stocks use 0x7AC550's KUHC framing. The DLL registered the
    // same ai::Trigger executor with the class registry at library start.
    // [I, T113] The engine/gamecode crossing is a registered callback with a fresh trigger per
    // cue, and the dialogue stock is rebuilt with only its line key and duration.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    const auto data = file.trackList.data();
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
        const LyN::AiNative::ClassRegistrator& classes = event.owner()->world().classes();
        i32 result = -2;
        if (ref.type == 22) {
            result = classes.eventTriggerRun(data.data() + pos, size, event.owner());
        } else if (cue < ref.cues.size() && ref.cues[cue].payloadSize >= 8) {
            const size_t cuePos = ref.cues[cue].payload;
            const u32 stored = Gear::readU32(data.data() + cuePos);
            const u32 lineKey = file.trackList.keyAt(cuePos, stored);

            // 0x841960: metadata flags +0x3C bit 2 replaces the cue's
            // duration with 10000 seconds (0x461C4000). The doctor's
            // dialogue uses this to let a voice finish beyond its cue.
            const u32 flags = Gear::readU32(data.data() + ref.metadata + 4);
            const f32 duration = flags & 2 ? 10000.0f : event.transport().state(track).cueDuration;
            result = classes.eventDialogueRun(data.data() + pos, size, event.owner(), lineKey, duration);
            if (Gear::traceOn(Gear::Channel::Eve))
                Gear::trace(Gear::Channel::Eve, "EVE %08X dialogue track %zu line %08X duration %.3f\n",
                            event.fileKey(), track, lineKey, duration);
        }

        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE %08X track %zu cue %zu: %s -> %d\n", event.fileKey(), track, cue,
                        ref.type == 22 ? "trigger" : "dialogue", result);
    }
}

}  // namespace LyN::Events
