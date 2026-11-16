#pragma once

#include <array>
#include <map>
#include <set>
#include <utility>

#include "Gear/Core/Types.h"

// SLib's signal tracks (the manager `DAT_00D9C8F0`, 0x220 bytes made by 0x5D3570: 16 tracks of 0x20
// bytes, each a map from a signal id to a use count, and a registry of the owners already counted).
// A set whose resource carries a signal insert (type 29, class 0xC8DA10) raises its signal on the
// insert's tracks while it plays: the insert's start event (4) adds (0x5F6DA0 -> 0x5D3130), its end
// event (5) removes (0x5D32D0). The gamecode asks whether a signal is raised through
// slib::ai vt+0x154 (0xC32380 -> 0x5D35F0), which `Test_SoundSignal` (0x1002EAC0) calls.
namespace LyN::Sound {

class SignalTracks {
public:
    static constexpr u32 kTrackCount = 16;

    // An owner is one signal insert of one playing set: (the set instance's address, the insert's index).
    using Owner = std::pair<const void*, size_t>;

    // 0x5D3130: an owner already registered adds nothing; else its id is raised (counted) on every track
    // of the mask
    void add(Owner owner, u32 trackMask, u32 id);

    // 0x5D32D0: a registered owner leaves, and each of the mask's tracks counts one less for the id
    // (the id leaves a track at 0)
    void remove(Owner owner, u32 trackMask, u32 id);

    // 0x5D35F0: with an id, whether any track of the mask has it raised; with id 0, whether any track
    // of the mask holds a signal at all
    bool test(u32 trackMask, u32 id) const;

    // 0x5D35A0 and 0x5D3570: the manager destroyed and made again (SLib's reset)
    void clear();

private:
    std::array<std::map<u32, i32>, kTrackCount> tracks_;
    std::set<Owner> owners_;
};

}  // namespace LyN::Sound
