#include "K3D/Occluder/occluder_select.h"

#include <algorithm>
#include <cmath>

#include "Gear/Core/InlineVec.h"
#include "CRuntime/Qsort.h"

namespace LyN::K3D {

namespace {

constexpr f32 kEps = 9.99999974737875e-06f;  // DAT_00D30400

// 0x4A52B0: by screen area, largest first (equal answers 0)
int compareArea(const void* a, const void* b) {
    const Occluder* oa = *static_cast<Occluder* const*>(a);
    const Occluder* ob = *static_cast<Occluder* const*>(b);
    if (oa->area < ob->area) return 1;
    return (oa->area <= ob->area) - 1;
}

}  // namespace

void gatherOccluders(const OcclusionView& view, const std::vector<Occluder*>& inSector, const VolumePlanes& volume,
                     u32 stamp, std::vector<Occluder*>& list) {
    if (!(-0.9f <= view.direction[2] && view.direction[2] <= 0.9f)) return;

    // the volume's planes as a flat array for 0x4A5B70
    Gear::InlineVec<f32, 64> flat;  // (on the stack: a volume has a few planes)
    for (const auto& p : *volume.planes)
        for (f32 v : p) flat.push_back(v);
    const u8 count = u8(volume.planes->size());
    for (Occluder* occ : inSector) {
        if (occ->stamp == stamp) continue;
        if (!occ->touches(view, flat.data(), count, volume.skip)) continue;
        occ->stamp = stamp;
        if (!occ->project(view)) continue;
        const f32 key = occ->key;
        size_t n = list.size();
        if (n == 0) {
            list.push_back(occ);
            continue;
        }

        if (key < list[0]->key) {
            if (list[n - 1]->key <= key) {
                // between: the first place whose key is not above it, found by halving
                size_t hi = n - 1, lo = 0;
                if (hi > 1) {
                    size_t mid;
                    do {
                        mid = (hi + lo) >> 1;
                        if (list[mid]->key <= key) {
                            hi = mid;
                            mid = lo;
                        }

                        lo = mid;
                    } while (mid + 1 < hi);
                }

                if (n > 24) {  // full: the last one falls off
                    list.pop_back();
                    n--;
                }

                list.insert(list.begin() + hi, occ);
            } else {
                if (n > 24) continue;  // after all the others, and no room
                list.push_back(occ);
            }
        } else {
            if (n > 24) list.pop_back();
            list.insert(list.begin(), occ);
        }
    }
}

void selectOccluders(const OcclusionView& view, std::vector<Occluder*>& list) {
    size_t n = list.size();
    if (view.merge) {
        // up to 50 passes, each stopping at its first change
        for (int pass = 0x32; pass > 0; pass--) {
            bool changed = false;
            for (size_t i = 0; i < n && !changed; i++) {
                for (size_t j = 0; j < n; j++) {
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
    for (size_t i = 0; i < n;) {
        Occluder* a = list[i];
        for (size_t j = i + 1; j < n;) {
            Occluder* b = list[j];
            const f32 aLx = a->leftProj[0];
            const f32 bLx = b->leftProj[0];

            if (bLx < aLx - kEps) {
                j++;
                continue;
            }

            const f32 aRxPlus = a->rightProj[0] + kEps;
            if (aRxPlus < bLx) {
                j++;
                continue;
            }

            const f32 dz = a->rightProj[2] - a->leftProj[2];
            const f32 inv = 1.0f / (a->rightProj[0] - aLx);
            f32 t = (bLx - aLx) * inv;
            f32 z = (dz * t + a->leftProj[2]) - kEps;
            bool notInside = (b->leftProj[2] <= z && z != b->leftProj[2]);
            f32 dy = 0;

            if (!notInside) {
                dy = a->rightProj[1] - a->leftProj[1];
                notInside = dy * t + a->leftProj[1] + kEps < b->leftProj[1];
            }

            f32 bRx = 0;
            if (!notInside) {
                bRx = b->rightProj[0];
                notInside = bRx < aLx - kEps;
            }

            if (!notInside) {
                notInside = aRxPlus < bRx;
                if (!notInside) {
                    t = (bRx - a->leftProj[0]) * inv;
                    z = (dz * t + a->leftProj[2]) - kEps;
                    notInside = b->rightProj[2] <= z && z != b->rightProj[2];
                }
            }

            if (!notInside) notInside = dy * t + a->leftProj[1] + kEps < b->rightProj[1];
            if (notInside) {
                j++;
            } else {
                list.erase(list.begin() + j);
                n--;
            }
        }

        i++;
    }

    // the planes, then the screen areas (0x4A4C80 always answers 1)
    for (size_t i = 0; i < n;) {
        if (!list[i]->buildPlanes(view)) {
            list.erase(list.begin() + i);
            n--;
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < n;) {
        if (!list[i]->computeArea(view)) {
            list.erase(list.begin() + i);
            n--;
        } else {
            i++;
        }
    }

    LyN::CRuntime::qsort(list.data(), n, sizeof(Occluder*), compareArea);
    const size_t keep = std::min<size_t>(n, kMaxKept);
    const size_t first = std::min<size_t>(keep, kMaxGroups);
    for (size_t i = 0; i < first; i++)
        if (3.999f < list[i]->area) list[i]->planeCount = 1;
    list.resize(keep);
}

bool groupsHideSphere(const std::vector<PlaneGroup>& groups, Gear::Vec3 c, f32 r) {
    for (const PlaneGroup& g : groups) {
        bool passed = false;
        for (const auto& p : g.planes) {
            const f32 d = (p[0] * c.x + p[2] * c.z) + (p[1] * c.y + p[3]);
            if (0.0f < d || 0.0f < d + r) {
                passed = true;
                break;
            }
        }

        if (!passed) return true;
    }

    return false;
}

bool groupsHideOrientedBox(const std::vector<PlaneGroup>& groups, const Gear::Mat4& world, Gear::Vec3 c, Gear::Vec3 e) {
    if (groups.empty()) return false;
    const f32* m = world.m;
    const Gear::Vec3 ctr{((m[0] * c.x + m[12]) + m[4] * c.y) + m[8] * c.z,
                         ((m[1] * c.x + m[13]) + m[5] * c.y) + m[9] * c.z,
                         ((m[2] * c.x + m[14]) + m[6] * c.y) + m[10] * c.z};
    const Gear::Vec3 a0{m[0] * e.x, m[1] * e.x, m[2] * e.x}, a1{m[4] * e.y, m[5] * e.y, m[6] * e.y},
        a2{m[8] * e.z, m[9] * e.z, m[10] * e.z};

    return groupsHideBox(groups, ctr, [&](const std::array<f32, 4>& p) {
        return std::fabs(p[0] * a0.x + p[1] * a0.y + p[2] * a0.z) + std::fabs(p[0] * a1.x + p[1] * a1.y + p[2] * a1.z) +
               std::fabs(p[0] * a2.x + p[1] * a2.y + p[2] * a2.z);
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
        const size_t n = std::min<size_t>(list.size(), kMaxGroups);
        for (size_t i = 0; i < n; i++) {
            PlaneGroup g;
            for (u8 k = 0; k < list[i]->planeCount; k++)
                g.planes.push_back(
                    {list[i]->plane[k][0], list[i]->plane[k][1], list[i]->plane[k][2], list[i]->plane[k][3]});
            groups.push_back(std::move(g));
        }
    }

    return groups;
}

}  // namespace LyN::K3D
