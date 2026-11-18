// OccluderSelect: the visibility manager's occluder step for a sector entry: gatherOccluders (0x4A1E60) collects and
// orders the sector's occluders, selectOccluders (0x4A52E0) merges, prunes, sorts and trims them, enterSector
// (0x4A1FE0's occluder half) runs both and turns the first three into plane groups, and the groupsHide* tests
// (0xB65A20 sphere, 0xB70D30 box) ask those groups whether an item is hidden.
// Was: occluder_select.h / occluder_select.cpp (only renamed; the header says why it is not merged with Occluder).
// docs/formats/world.md (Occluders).
#include "K3D/Occluder/OccluderSelect.h"

#include <algorithm>
#include <cmath>

#include "Gear/InlineVec.h"
#include "CRuntime/Msvcr110.h"

namespace LyN::K3D {

namespace {

constexpr f32 kEps = 9.99999974737875e-06f;  // DAT_00D30400

// 0x4A1E60: nothing is gathered when the forward axis's z is beyond this (the view looks steeply up or down)
constexpr f32 kSteepViewLimit = 0.9f;

// 0x4A1E60: the gathered list is full when it already holds more than this many (25 is the most it keeps)
constexpr size_t kLastGatherSlot = 24;

// A volume has a few planes (four floats each); the flat array for 0x4A5B70 lives on the stack
constexpr size_t kFlatPlaneCapacity = 64;

// 0x4A52E0: the merge runs up to 0x32 passes
constexpr int kMaxMergePasses = 0x32;

// 0x4A52E0: an occluder whose screen area is above this covers the whole screen and keeps only its first plane
constexpr f32 kFullScreenArea = 3.999f;

// 0x4A52B0: by screen area, largest first (equal answers 0)
int compareArea(const void* left, const void* right) {
    const Occluder* leftOccluder = *static_cast<Occluder* const*>(left);
    const Occluder* rightOccluder = *static_cast<Occluder* const*>(right);
    if (leftOccluder->area < rightOccluder->area) return 1;

    return (leftOccluder->area <= rightOccluder->area) - 1;
}

}  // namespace

void gatherOccluders(const OcclusionView& view, const std::vector<Occluder*>& inSector, const VolumePlanes& volume,
                     u32 stamp, std::vector<Occluder*>& list) {
    if (!(-kSteepViewLimit <= view.direction[2] && view.direction[2] <= kSteepViewLimit)) return;

    // the volume's planes as a flat array for 0x4A5B70
    Gear::InlineVec<f32, kFlatPlaneCapacity> flatPlanes;  // (on the stack: a volume has a few planes)
    for (const auto& plane : *volume.planes) {
        for (f32 value : plane) flatPlanes.push_back(value);
    }

    const u8 planeCount = u8(volume.planes->size());
    for (Occluder* occluder : inSector) {
        if (occluder->stamp == stamp) continue;
        if (!occluder->touches(view, flatPlanes.data(), planeCount, volume.skip)) continue;

        occluder->stamp = stamp;
        if (!occluder->project(view)) continue;

        const f32 key = occluder->key;
        size_t listSize = list.size();
        if (listSize == 0) {
            list.push_back(occluder);
            continue;
        }

        if (key < list[0]->key) {
            if (list[listSize - 1]->key <= key) {
                // between: the first place whose key is not above it, found by halving
                size_t high = listSize - 1;
                size_t low = 0;
                if (high > 1) {
                    size_t middle;
                    do {
                        middle = (high + low) >> 1;
                        if (list[middle]->key <= key) {
                            high = middle;
                            middle = low;
                        }

                        low = middle;
                    } while (middle + 1 < high);
                }

                if (listSize > kLastGatherSlot) {  // full: the last one falls off
                    list.pop_back();
                    listSize--;
                }

                list.insert(list.begin() + high, occluder);
            } else {
                if (listSize > kLastGatherSlot) continue;  // after all the others, and no room
                list.push_back(occluder);
            }
        } else {
            if (listSize > kLastGatherSlot) list.pop_back();
            list.insert(list.begin(), occluder);
        }
    }
}

void selectOccluders(const OcclusionView& view, std::vector<Occluder*>& list) {
    size_t count = list.size();

    // the merge: the occluders that narrow others
    if (view.merge) {
        // up to 50 passes, each stopping at its first change
        for (int pass = kMaxMergePasses; pass > 0; pass--) {
            bool changed = false;
            for (size_t i = 0; i < count && !changed; i++) {
                for (size_t j = 0; j < count; j++) {
                    if (i != j && list[j]->narrowBy(*list[i])) {
                        changed = true;
                        break;
                    }
                }
            }

            if (!changed) break;
        }
    }

    // an occluder wholly inside the strip of an earlier one is dropped
    for (size_t i = 0; i < count;) {
        Occluder* earlier = list[i];
        for (size_t j = i + 1; j < count;) {
            Occluder* later = list[j];
            const f32 earlierLeftX = earlier->leftProj[0];
            const f32 laterLeftX = later->leftProj[0];

            if (laterLeftX < earlierLeftX - kEps) {
                j++;
                continue;
            }

            const f32 earlierRightXPlusEps = earlier->rightProj[0] + kEps;
            if (earlierRightXPlusEps < laterLeftX) {
                j++;
                continue;
            }

            // the earlier strip's depth and height along the later one's left edge
            const f32 dz = earlier->rightProj[2] - earlier->leftProj[2];
            const f32 inverseWidth = 1.0f / (earlier->rightProj[0] - earlierLeftX);
            f32 t = (laterLeftX - earlierLeftX) * inverseWidth;
            f32 stripDepth = (dz * t + earlier->leftProj[2]) - kEps;
            bool notInside = (later->leftProj[2] <= stripDepth && stripDepth != later->leftProj[2]);
            f32 dy = 0;

            if (!notInside) {
                dy = earlier->rightProj[1] - earlier->leftProj[1];
                notInside = dy * t + earlier->leftProj[1] + kEps < later->leftProj[1];
            }

            // and along the later one's right edge
            f32 laterRightX = 0;
            if (!notInside) {
                laterRightX = later->rightProj[0];
                notInside = laterRightX < earlierLeftX - kEps;
            }

            if (!notInside) {
                notInside = earlierRightXPlusEps < laterRightX;
                if (!notInside) {
                    t = (laterRightX - earlier->leftProj[0]) * inverseWidth;
                    stripDepth = (dz * t + earlier->leftProj[2]) - kEps;
                    notInside = later->rightProj[2] <= stripDepth && stripDepth != later->rightProj[2];
                }
            }

            if (!notInside) notInside = dy * t + earlier->leftProj[1] + kEps < later->rightProj[1];

            if (notInside) {
                j++;
            } else {
                list.erase(list.begin() + j);
                count--;
            }
        }

        i++;
    }

    // the planes, then the screen areas (0x4A4C80 always answers 1)
    for (size_t i = 0; i < count;) {
        if (!list[i]->buildPlanes(view)) {
            list.erase(list.begin() + i);
            count--;
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < count;) {
        if (!list[i]->computeArea(view)) {
            list.erase(list.begin() + i);
            count--;
        } else {
            i++;
        }
    }

    // sorted by area, largest first, cut to 15; the first three that cover the whole screen keep one plane
    LyN::CRuntime::qsort(list.data(), count, sizeof(Occluder*), compareArea);
    const size_t keep = std::min<size_t>(count, kMaxKept);
    const size_t first = std::min<size_t>(keep, kMaxGroups);
    for (size_t i = 0; i < first; i++) {
        if (kFullScreenArea < list[i]->area) list[i]->planeCount = 1;
    }

    list.resize(keep);
}

bool groupsHideSphere(const std::vector<PlaneGroup>& groups, Gear::Vec3 center, f32 radius) {
    for (const PlaneGroup& group : groups) {
        bool passed = false;
        for (const auto& plane : group.planes) {
            const f32 centerDistance = (plane[0] * center.x + plane[2] * center.z) + (plane[1] * center.y + plane[3]);
            if (0.0f < centerDistance || 0.0f < centerDistance + radius) {
                passed = true;
                break;
            }
        }

        if (!passed) return true;
    }

    return false;
}

bool groupsHideOrientedBox(const std::vector<PlaneGroup>& groups, const Gear::Mat4& world, Gear::Vec3 center,
                           Gear::Vec3 halfExtents) {
    if (groups.empty()) return false;

    // the box's centre in the world, and its three axes (the matrix's rows times the half-sizes)
    const f32* m = world.m;
    const Gear::Vec3 worldCenter{((m[0] * center.x + m[12]) + m[4] * center.y) + m[8] * center.z,
                                 ((m[1] * center.x + m[13]) + m[5] * center.y) + m[9] * center.z,
                                 ((m[2] * center.x + m[14]) + m[6] * center.y) + m[10] * center.z};
    const Gear::Vec3 axisX{m[0] * halfExtents.x, m[1] * halfExtents.x, m[2] * halfExtents.x};
    const Gear::Vec3 axisY{m[4] * halfExtents.y, m[5] * halfExtents.y, m[6] * halfExtents.y};
    const Gear::Vec3 axisZ{m[8] * halfExtents.z, m[9] * halfExtents.z, m[10] * halfExtents.z};

    return groupsHideBox(groups, worldCenter, [&](const std::array<f32, 4>& plane) {
        return std::fabs(plane[0] * axisX.x + plane[1] * axisX.y + plane[2] * axisX.z) +
               std::fabs(plane[0] * axisY.x + plane[1] * axisY.y + plane[2] * axisY.z) +
               std::fabs(plane[0] * axisZ.x + plane[1] * axisZ.y + plane[2] * axisZ.z);
    });
}

std::vector<PlaneGroup> enterSector(const OcclusionView& view, const std::vector<Occluder*>& inSector,
                                    bool sectorGathers, const VolumePlanes& volume, u32 stamp,
                                    std::vector<Occluder*>& list) {
    if (list.size() < kMaxGathered) {  // 0x4A1FE0: if (count < 0x19)
        gatherOccluders(view, inSector, volume, stamp, list);
        selectOccluders(view, list);
    }

    std::vector<PlaneGroup> groups;
    if (sectorGathers) {
        const size_t groupCount = std::min<size_t>(list.size(), kMaxGroups);
        for (size_t i = 0; i < groupCount; i++) {
            PlaneGroup group;
            for (u8 k = 0; k < list[i]->planeCount; k++) {
                group.planes.push_back(
                    {list[i]->plane[k][0], list[i]->plane[k][1], list[i]->plane[k][2], list[i]->plane[k][3]});
            }

            groups.push_back(std::move(group));
        }
    }

    return groups;
}

}  // namespace LyN::K3D
