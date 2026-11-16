// Built with -ffp-contract=off (CMakeLists.txt): the sums run in the exe's operation order.
#include "Sound/Snk/kit_localizer.h"

#include <algorithm>
#include <cmath>

namespace LyN::Sound {
namespace {

constexpr f32 kMinDistance = 1e-05f;       // a distance under it counts as this (0x6E1CF0)
constexpr f32 kCoincident = 100000.0f;     // the inverse distance of a source on the micro
constexpr f32 kFarthest = 1e+06f;          // where the search for the nearest object starts

// 0x479410
f32 distance(Gear::Vec3 a, Gear::Vec3 b) {
    const f32 z = (a.z - b.z) * (a.z - b.z);
    return std::sqrt((a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + z);
}

}  // namespace

std::optional<Gear::Vec3> localizerPlace(const std::vector<LocalizerObject>& found, u32 count, Gear::Vec3 micro,
                                         bool toNearest) {
    Gear::Vec3 sum;
    f32 totalWeight = 0;
    f32 nearest = kFarthest;

    for (const LocalizerObject& object : found) {
        const f32 d = distance(object.position, micro);
        nearest = std::min(nearest, d);

        f32 inverse = d >= kMinDistance ? 1.0f / d : kCoincident;
        inverse = inverse * inverse;
        const f32 weight = object.weight * inverse;

        // 0x4BC970
        sum.x = sum.x + object.position.x * weight;
        sum.y = sum.y + object.position.y * weight;
        sum.z = sum.z + object.position.z * weight;
        totalWeight = totalWeight + weight;
    }

    if (found.empty()) return std::nullopt;

    const f32 scale = 1.0f / totalWeight;
    Gear::Vec3 place{sum.x * scale, sum.y * scale, sum.z * scale};
    if (!toNearest || count <= 1) return place;

    // 0x498C00: the unit vector from the micro to the mean (zero when they coincide)
    Gear::Vec3 direction{place.x - micro.x, place.y - micro.y, place.z - micro.z};
    const f32 length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (length != 0.0f) {
        const f32 inverse = 1.0f / length;
        direction = {inverse * direction.x, inverse * direction.y, inverse * direction.z};
    } else {
        direction = {};
    }

    const f32 reach = kMinDistance - nearest < 0.0f ? nearest : kMinDistance;
    return Gear::Vec3{micro.x + direction.x * reach, micro.y + direction.y * reach, micro.z + direction.z * reach};
}

}  // namespace LyN::Sound
