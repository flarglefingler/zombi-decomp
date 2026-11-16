#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// A track list's signals (the .trl's signal block, 0x797730; docs/formats/animation.md 1.4 and
// 3.6): moments of the animation, in lists by id (2000 sounds, 1002 footsteps, 6000...), that
// the anim player gathers as it crosses them (Actions/CurSignals.h) and the gamecode reads through
// the ACT_CurSignal* natives.
namespace LyN::EdgeAnimation {

// A signal (0x835A80): its time and length (s), its flags (m_flags: 2 stop-on-out, 0xCB0534),
// and its data: type 0 an id (0x84BD70), type 1 a sound (0x84BDE0).
struct Signal {
    f32 time = 0;       // m_time
    f32 length = 0;     // m_length
    u32 flags = 0;      // m_flags
    u32 type = 0;       // 0 an id, 1 a sound
    u32 id = 0;         // type 0: m_id; type 1: m_mdfRank (the natives read both at the same place)
    u32 soundBank = 0;  // type 1: m_soundBank, the kit's bank index
    u32 soundId = 0;    // type 1: m_soundId, the bank's item
    u32 channel = 0;    // type 1: m_channel
};

// A list of signals (0x7977E0): m_id, the list the natives take, and its signals in file order.
struct SignalList {
    u32 id = 0;
    std::vector<Signal> signals;
};

}  // namespace LyN::EdgeAnimation
