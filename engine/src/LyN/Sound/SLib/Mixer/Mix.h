#pragma once

#include <array>
#include <bit>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Sound/SLib/Resources/Smx.h"
#include "K3D/Curve.h"
#include "Resource/ResourceContainer.h"

// What the scene-mix snapshots (SceneMix, Smx.h) add to the mixer each frame, and the playing-limit categories.
// The first four are SLib tables that the frame's reset (0x5DF870) clears and the snapshots' updates fill
// (0x5DBF40, 0x5DFB20):
//   MixFiles           the per-file levels and the excluded files of the snapshots (tags 14, 17, 18)
//   MixDucking         the cap on the summed weights of a mix's instances (tag 20, exclusive ducking)
//   GroupInserts       the pan-bounds, low-pass and 3D-volume inserts that a snapshot puts on a bus group
//   ParamVolumeState   the volume taken from a curve of a game value (tag 19), started and stepped by
//                      startParamVolume and stepParamVolume
//   Category           the tree of playing limits of Categories.sca, read by parseCategories
// Was: mix_files.h / mix_files.cpp, mix_ducking.h, mix_group_inserts.h, mix_param_volume.h / mix_param_volume.cpp,
// Category.h / Category.cpp.
// Specified in docs/formats/sound.md (the scene-mix snapshots).

namespace LyN::Sound {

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
    static constexpr size_t kRecords = 0x40;  // files a frame (0x5E04B0): the table is full after 64 records

    struct Record {
        i32 sum = 0;               // +0x00: the additive levels
        u32 priority[2] = {0, 0};  // +0x04, +0x10: the two highest priorities (overriding)
        i32 level[2] = {0, 0};     // +0x08, +0x14
        f32 weight[2] = {0, 0};    // +0x0C, +0x18
    };

    const SceneMix* registered_ = nullptr;
    std::unordered_set<u32> excluded_;
    std::unordered_map<u32, Record> records_;
};

// The exclusive-ducking cap of a scene-mix snapshot (tag 20, m_autoExclusiveDucking). A mix with the flag
// is registered with SLib when it loads (0x5D6750 -> 0x5E0700, unregistered by 0x5D6780 -> 0x5E0740) and
// carries a running sum of its instances' weights (+0x70) which the frame's reset zeroes (0x5DF870 ->
// 0x5D6930). Each instance's update (0x5DBF40) passes its weight through 0x5D68F0, so that all the
// instances of one such mix together never weigh more than 1: a second shot 0.1 s after the first
// ducks the buses by the one shot's levels, not by two.
class MixDucking {
public:
    void begin() { sums_.clear(); }  // 0x5DF870: each registered mix's sum back to 0

    // 0x5D68F0: `weight` is the instance's linear weight; the capped weight is what its levels, group
    // inserts, aux sends and per-file levels use. Mixes without the flag are not capped.
    f32 cap(const SceneMix& mix, f32 weight) {
        if (!mix.autoDucking) return weight;

        f32& sum = sums_[&mix];
        if (1.0f <= weight + sum) weight = 1.0f - sum;

        sum += weight;

        return weight;
    }

private:
    std::unordered_map<const SceneMix*, f32> sums_;  // +0x70
};

// The group inserts of the scene-mix snapshots that change what a bus's sets do (SLib +0x1514, one pointer per
// group and insert type). 0x5DBF40 writes the snapshot's weight into each of its group inserts (+8) and 0x5DFB20
// registers it on its group: the highest priority of the frame holds a type (an equal one leaves the first), the
// frame's reset (0x5DF870) and the commit (0x5DF210) empty and rebuild the table, and a lookup (0x5E0430) takes the
// insert of the outermost bus above the set's that has one. The consumers:
//  - type 0, six floats (defaults 1, 1, -1, -1, 1, 1), the pan insert's bounds (0x5F26E0): each axis's scale,
//    minimum and maximum move from the pan insert's own toward the group's by the weight. A helicopter interior
//    that has a scale of 0 centres its sounds.
//  - type 1, one u32: the set's final low-pass cutoff moves toward it (0x5F52A0; System::updateSnapshot).
//  - type 2, four floats (defaults 1): the 3D volume insert's near, mid and far distances and rolloff scale
//    (0x5F3830 via 0x5FB4D0), by the weight.
// Type 3 (a nested object) is in no shipped mix.
struct ActiveGroupInsert {
    u32 priority = 0;
    std::array<f32, 6> values{};  // the insert's words as floats (types 0 and 2)
    f32 weight = 0;               // the snapshot's weight (+8)
};

class GroupInserts {
public:
    // The insert types of a group (the type word of 0x5DFB20's call), as the list above numbers them
    static constexpr u32 kTypePanBounds = 0;      // six floats: the pan insert's bounds (0x5F26E0)
    static constexpr u32 kTypeLowPassCutoff = 1;  // one u32: the set's final low-pass cutoff (0x5F52A0)
    static constexpr u32 kTypeVolume3dScale = 2;  // four floats: the 3D volume insert's scales (0x5F3830)

    void begin() { active_.clear(); }

    // 0x5DFB20: the snapshot's insert of `type` on `group`
    void add(u32 type, u32 group, u32 priority, const std::vector<u32>& words, f32 weight) {
        ActiveGroupInsert insert;

        // The constructors' defaults (0x5FB5D0, 0x5FB440), which a version-0 insert keeps
        if (type == kTypePanBounds) insert.values = {1, 1, -1, -1, 1, 1};
        if (type == kTypeVolume3dScale) insert.values = {1, 1, 1, 1, 0, 0};

        insert.priority = priority;

        for (size_t i = 0; i < words.size() && i < insert.values.size(); i++)
            insert.values[i] = std::bit_cast<f32>(words[i]);

        insert.weight = weight;

        auto [slot, added] = active_.try_emplace(key(type, group), insert);
        if (!added && slot->second.priority < priority) slot->second = insert;
    }

    // 0x5E0430: the insert of `type` at the outermost bus above `group` (itself included) that has one.
    const ActiveGroupInsert* resolve(u32 type, u32 group, const SceneMix& tree) const {
        const ActiveGroupInsert* found = nullptr;

        for (int depth = 0; depth < kMaxGroupDepth; depth++) {  // the tree is shallow; guards against cycles
            if (const auto entry = active_.find(key(type, group)); entry != active_.end()) found = &entry->second;

            const SceneMix::Group* node = tree.find(group);
            if (!node || node->output >= kOutputDevice || node->output == node->id) break;

            group = node->output;
        }

        return found;
    }

    bool empty() const { return active_.empty(); }

private:
    static constexpr int kMaxGroupDepth = 16;          // levels of the bus tree that resolve() climbs
    static constexpr u32 kOutputDevice = 0x80000000u;  // an output id from here up is the device (SceneMix::Group)

    static u64 key(u32 type, u32 group) { return (u64(type) << 32) | group; }

    std::unordered_map<u64, ActiveGroupInsert> active_;
};

// The volume a scene-mix snapshot takes from a curve of a game value (tag 19, SceneMix::ParamVolume).
// A snapshot instance that has the object (0x5DB9C0's +0x168, made at its start by 0x5DC280 -> 0x5EF9F0)
// steps it every update before it takes its weight (0x5DBF40 -> 0x5EF6D0): the source (the time, an
// instance parameter or a global parameter, 0x5EF840) is smoothed, the curve is read at it (0x5EF8B0) and
// the curve's y, in dB, is added to the instance's volume (0x5EF7F0), round(y x 100) mB. Three shipped
// mixes carry it: the heavy rain's, the rain objects' and the radio music's dip.
struct ParamVolumeState {
    int state = 0;     // +0x00: 0 following the source, 1 held, 2 moving to the object's target
    f32 source = 0;    // +0x04: the source's value (the time, summed, for source 0)
    f32 smoothed = 0;  // +0x08: the smoothed x (in state 2 the speed of the move)
    f32 y = 0;         // +0x0C: the curve's value
};

// The values a snapshot's source can name. `instance` are the instance parameters 0..15 (+0xDC), `global`
// the global parameters 0..31 (0xD9C7E0).
struct ParamVolumeSources {
    const f32* instance = nullptr;
    const f32* global = nullptr;
};

ParamVolumeState startParamVolume(const LyN::K3D::Curve* curve);  // 0x5EF9F0

// 0x5EF6D0: one update by `dt` (SLib's frame time); returns the millibels to add to the instance's volume.
Millibel stepParamVolume(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve* curve,
                         const ParamVolumeSources& sources, f32 dt);

// SLib category tree (Categories.sca, loaded by SND_Category from default.cfg). The playing
// limit and steal path are 0x5CB200 / 0x5C90D0; each leaf also counts against its parents.
struct Category {
    u32 id = 0;
    u32 parent = 0;
    u32 maximum = 0;
    bool perOwner = false;    // category +8 bit 0 at 0x5CB200
    bool stealEqual = false;  // category +0x14 at 0x5C90D0
};

std::vector<Category> parseCategories(const LyN::Resource::Resource& resource);

}  // namespace LyN::Sound
