#pragma once

#include <unordered_map>

#include "Sound/SLib/Resources/Smx.h"

// The exclusive-ducking cap of a scene-mix snapshot (tag 20, m_autoExclusiveDucking). A mix with the flag
// is registered with SLib when it loads (0x5D6750 -> 0x5E0700, unregistered by 0x5D6780 -> 0x5E0740) and
// carries a running sum of its instances' weights (+0x70) which the frame's reset zeroes (0x5DF870 ->
// 0x5D6930). Each instance's update (0x5DBF40) passes its weight through 0x5D68F0, so that all the
// instances of one such mix together never weigh more than 1: a second shot 0.1 s after the first
// ducks the buses by the one shot's levels, not by two.
namespace LyN::Sound {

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

}  // namespace LyN::Sound
