#pragma once

#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "Gear/Math/Math.h"
#include "Events/Tracks/Track.h"
#include "Math/Trmatrix.h"

// The snapshot track (type 20) and the transform it computes for a cue (snapshotTransform), which the Bink tool also
// calls with its own source.
// Was: Snapshot.h / Snapshot.cpp (this file only keeps its name; nothing was folded into it).
//
// Type 20, a snapshot (0x843DF0 -> 0x842CB0): the bound object follows a source object (or one of
// its bones) over the cue, taking its position (m_snapFlags 4), rotation (8) and scale (0x10),
// between keys with 0x20; 0x62F880 sets the result as the bound object's transform.
namespace LyN::Events {

class SnapshotTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// A snapshot cue as 0x842CB0 reads it: its frame, and with its 12-byte key (`keyed`) its
// m_snapFlags and, with flag 1, the 0x90-byte offset transform (none when the cue is short of it)
struct SnapshotCue {
    bool keyed = false;
    u32 frame = 0;
    u32 flags = 0;
    std::optional<LyN::Math::TrMatrix> offset;
};

// A cue's source transform: its object's, or its bone's world transform (0x6379F0 -> 0xB64820);
// none when the object or the bone doesn't resolve
using SnapshotSource = std::function<std::optional<Gear::Mat4>(size_t cue)>;

// 0x842CB0 for cue `cue` of a track's cues (the last one its terminal cue) and the bound object's
// transform `target`, `cueTime` into the cue, the list's frame delay; `interpolate` is 0x843DF0's
// flag-0x20 test (param_7). None when the cue's source doesn't resolve (known-bugs.md #141).
std::optional<LyN::Math::TrMatrix> snapshotTransform(std::span<const SnapshotCue> cues, const SnapshotSource& source,
                                                     size_t cue, const Gear::Mat4& target, f32 frameDelay, f32 cueTime,
                                                     bool interpolate);

// The matrix of a transform block (mth::TrMatrix::toMat4), the form the bound object's transform takes
Gear::Mat4 snapshotMatrix(const LyN::Math::TrMatrix& block);

}  // namespace LyN::Events
