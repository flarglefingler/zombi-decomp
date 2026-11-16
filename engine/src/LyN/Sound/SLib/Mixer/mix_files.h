#pragma once

#include <array>
#include <unordered_map>
#include <unordered_set>

#include "Sound/SLib/Resources/Smx.h"

// The per-file levels and the excluded files of the scene-mix snapshots. SLib keeps, for the frame (the
// tables are cleared by 0x5DF870):
//  - the excluded files: the first snapshot with an excluded-file list (tag 14) to register a group
//    (0x5DFB20 -> 0x5E0130) holds the registry (+0x2714); other such snapshots then add their levels like
//    the rest. The registered snapshot's group levels do not go to the buses the others share: they are
//    kept apart (+0x2014), and 0x5DF210 commits the buses twice, with them for every set and without them
//    (+0x2014 after the commit) for the sets named in the list. A snapshot lowers the ambience except for the
//    sounds it names.
//  - the per-file levels (tag 17): each snapshot with them (0x5E04B0, from its update, with its weight) adds
//    round(level x weight) to the file's record, up to 64 files a frame (a record per file, +0x2734).
//    With the snapshot's overriding flag (tag 18) a record instead keeps the two highest priorities'
//    (level, weight) pairs. A set instance reads its file's record when it updates (0x5C8A20 -> 0x5E0190) and
//    takes the sum of the record and its bus's level, or, with overrides, moves the bus's level toward the
//    pairs' levels by their weights.
// The files are the resource keys of the sets (0x5C8A20 passes the set's key, +4).
namespace LyN::Sound {

class MixFiles {
public:
    // 0x5DF870: the frame starts
    void begin();

    // 0x5E0130, called by 0x5DFB20 for a snapshot with excluded files: whether `mix` is (now) the one that
    // holds the registry. True for the first such snapshot of the frame and for it again.
    bool registerExcluded(const SceneMix& mix);

    // The registry's test of 0x5E0190 (0x00B7E870): is the set one of the registered snapshot's files?
    bool excludes(u32 setKey) const;

    // 0x5E04B0: one snapshot's per-file levels, by its weight (the capped one) and priority.
    void add(const SceneMix& mix, f32 weight);

    // 0x5E0190: the level of a set instance's bus (`base` mB, the bus level without or with the excluded
    // snapshot as the caller chose by excludes()), after its file's record.
    Millibel level(u32 setKey, Millibel base) const;

    // Tools: the records held this frame
    size_t recordCount() const { return records_.size(); }

private:
    static constexpr size_t kRecords = 0x40;
    struct Record {
        i32 sum = 0;                // +0x00: the additive levels
        u32 priority[2] = {0, 0};   // +0x04, +0x10: the two highest priorities (overriding)
        i32 level[2] = {0, 0};      // +0x08, +0x14
        f32 weight[2] = {0, 0};     // +0x0C, +0x18
    };

    const SceneMix* registered_ = nullptr;
    std::unordered_set<u32> excluded_;
    std::unordered_map<u32, Record> records_;
};

}  // namespace LyN::Sound
