#include "Sound/SLib/System/system.h"

namespace LyN::Sound {

// The set's insert type 27 for one instance (the update event 1, 0x5C8A20 -> vt+4 0x5F6320 -> 0x5F6450): the micros
// are SLib's (0x5E0CC0), here the one FPS micro, at the camera, looking along the listener's forward axis.
// `level` is what the instance's register of that micro gets (0x5E1BA0: its +0x184), `cutoff` the weighted mean of
// the angle low-pass cutoffs, which joins the instance's lowest cutoff (+0x30). False when no micro of the set's mask
// has the angle insert (the instance is then untouched).
bool System::microAngle(const SoundSet& set, Gear::Vec3 source, Millibel& level, u32& cutoff) const {
    if (microConfig_.micros.empty() || !microConfig_.micros[0].hasAngleInsert) return false;
    const MicroDef& def = microConfig_.micros[0];
    MicAngleMicro micro;
    micro.position = listener_.position;
    micro.forward = listener_.forward;
    micro.index = 0;
    micro.level = def.level;
    micro.volumeAngle = micCurves_[0].get();
    micro.filterAngle = micCurves_[1].get();
    micro.volumeDistance = micCurves_[2].get();
    micro.filterDistance = micCurves_[3].get();
    micro.configured = def.hasAngleInsert;
    micro.inMask = (set.microMask >> (def.id & 31) & 1) != 0;  // 0x5C9010
    const MicAngleResult result = micAngle(source, std::span<const MicAngleMicro>(&micro, 1));
    if (!result.applied) return false;
    level = result.levels.empty() ? 0 : result.levels.front().level;
    cutoff = result.cutoff;

    return true;
}

}  // namespace LyN::Sound
