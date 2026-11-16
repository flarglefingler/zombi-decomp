#pragma once

#include <optional>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

// Where a sound kit's localizer (mu_LocalizerMode 3, 4 and 7) puts its sound: a place made of the localizer objects
// the kit names, against the listener's micro. The kit player computes it when the sound starts (0x6E0D70) and after
// every update of its state machine (0x6E0240) through 0x6E10C0, which asks 0x6E1CF0. Format notes: docs/formats/sound.md.
namespace LyN::Sound {

// One of the kit's localizer objects that exists (and, with the localizer flag's bit 0, is applied), with its weight
// as a linear gain (0x5C2B20 of the entry's millibels)
struct LocalizerObject {
    Gear::Vec3 position;
    f32 weight = 1;
};

// 0x6E1CF0. `count` is the number of entries the kit has (those that were found are in `found`): each found object
// weighs its gain over the square of its distance to the micro, and the place is the weighted mean of their
// positions. With `toNearest` (modes 4 and 7) and more than one entry, the place is put on the line from the micro
// to that mean at the distance of the nearest object. None when no object was found.
std::optional<Gear::Vec3> localizerPlace(const std::vector<LocalizerObject>& found, u32 count, Gear::Vec3 micro,
                                         bool toNearest);

}  // namespace LyN::Sound
