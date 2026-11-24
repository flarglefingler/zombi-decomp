#include "K3D/Visibility.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::K3D {

namespace {

constexpr u32 kMaxPairs = 1000;       // 0x47C540: the view's (sector, volume) list
constexpr u32 kMaxStartSectors = 30;  // 0x47D990: the start list (+0x2B8)

// A polygon needs three vertices to have a plane and an inside.
constexpr size_t kPolygonMinVertices = 3;

// The distance a polygon search starts from, before any edge is nearer (0xB7BEA0).
constexpr f32 kUnreachedDistance = 3.402822e38f;

// 0x47D990: the far distance is 1.05 x the depth from the near to the far plane.
constexpr f32 kFarDistanceScale = 1.05f;

// The rows of a view-projection matrix a frustum plane is made of (x, y, z, w of clip space), and "no second row".
constexpr int kRowX = 0;
constexpr int kRowY = 1;
constexpr int kRowZ = 2;
constexpr int kRowW = 3;
constexpr int kNoRow = -1;

// u8_VolumeType of a world sector (World/World.h): the only one the visibility manager supports is the box
// (0x50DE20); a hierarchy other than 0 and another volume type aren't supported (OT-1235).
constexpr u8 kVolumeTypeBox = 0;

// A sector's level mask is 1 << u8_Level (+0xA); the shift is taken as a 5-bit count.
constexpr u32 kLevelShiftMask = 0x1F;

// Portals: the vertices within this of an earlier one are dropped (0x50BA70 -> 0xB72F10).
constexpr f32 kPortalWeldDistance = 1e-4f;

// The portal log: fewer than three distinct vertices (the code printed with the line).
constexpr int kPortalTooFewVerticesCode = 9009;

// 0x50B800: the camera within this of the portal's plane has it whole (not narrowed to the volume); from behind,
// within kPortalPolygonReach of the quad does the same.
constexpr f32 kPortalWholeDistance = 0.001f;
constexpr f32 kPortalPolygonReach = 0.1f;

// 0x602340: ViD_SectoUpdateApply's sphere radii (.1, 1, 10), tried in turn until one finds a sector.
constexpr f32 kApplyQueryRadii[] = {0.1f, 1.0f, 10.0f};

// 0x47D990: the sectors around the camera: those holding it, else those within a sphere of this radius (a box
// query); then the sectors within kHigherLevelRadius of it take over when their level is higher.
constexpr f32 kStartSphereRadius = 0.1f;
constexpr f32 kHigherLevelRadius = 0.05f;

// 0x50CD70: a split plane makes a node when its score is this or more, else a leaf.
constexpr f32 kMinSplitScore = 4.0f;

f32 planeDistance(const std::array<f32, 4>& plane, Gear::Vec3 point) {
    return plane[0] * point.x + plane[1] * point.y + plane[2] * point.z + plane[3];
}

// How far a box of this half-size reaches along a plane's normal: |n.x| h.x + |n.y| h.y + |n.z| h.z (0xB70060).
f32 planeReach(const std::array<f32, 4>& plane, Gear::Vec3 half) {
    return std::fabs(plane[0]) * half.x + std::fabs(plane[1]) * half.y + std::fabs(plane[2]) * half.z;
}

// 0xB72850: the plane through three points, normal cross(b - a, c - a).
std::array<f32, 4> planeThrough(Gear::Vec3 first, Gear::Vec3 second, Gear::Vec3 third) {
    const Gear::Vec3 normal = Gear::normalize(Gear::cross(second - first, third - first));
    return {normal.x, normal.y, normal.z, -Gear::dot(normal, first)};
}

// 0xB72AD0: keeps the part of a polygon on the inner side of a plane (distance <= 0), with a new
// vertex where an edge crosses it (0xB72710).
// (into `out`, which is emptied first and keeps its storage)
void clipPolygonInto(const std::vector<Gear::Vec3>& polygon, const std::array<f32, 4>& plane,
                     std::vector<Gear::Vec3>& out) {
    out.clear();
    if (polygon.empty()) return;

    Gear::Vec3 previous = polygon.back();
    f32 previousDistance = planeDistance(plane, previous);

    for (const Gear::Vec3& current : polygon) {
        const f32 distance = planeDistance(plane, current);

        if (distance * previousDistance < 0) {
            out.push_back(previous + (current - previous) * (previousDistance / (previousDistance - distance)));
        }

        if (distance <= 0) out.push_back(current);

        previous = current;
        previousDistance = distance;
    }
}

// 0xB7BEA0: how far a point is from a convex polygon: from its projection on the polygon's plane
// when that falls inside (0xB7B3C0), else from the nearest edge.
f32 distanceToPolygon(Gear::Vec3 point, const std::vector<Gear::Vec3>& vertices) {
    const Gear::Vec3 normal = Gear::normalize(Gear::cross(vertices[1] - vertices[0], vertices[2] - vertices[0]));
    const Gear::Vec3 projection = point - normal * Gear::dot(point - vertices[0], normal);
    bool inside = true;
    f32 side = 0;

    for (size_t i = 0; i < vertices.size() && inside; i++) {
        const Gear::Vec3& edgeStart = vertices[i];
        const Gear::Vec3& edgeEnd = vertices[(i + 1) % vertices.size()];
        const f32 turn = Gear::dot(Gear::cross(edgeEnd - edgeStart, projection - edgeStart), normal);

        if (turn != 0) {
            if (side != 0 && (turn > 0) != (side > 0)) inside = false;
            side = turn;
        }
    }

    if (inside) return Gear::length(point - projection);

    f32 best = kUnreachedDistance;
    for (size_t i = 0; i < vertices.size(); i++) {
        const Gear::Vec3& edgeStart = vertices[i];
        const Gear::Vec3& edgeEnd = vertices[(i + 1) % vertices.size()];
        const Gear::Vec3 edge = edgeEnd - edgeStart;
        const f32 length = Gear::length(edge);
        const f32 along = length > 0 ? Gear::dot(point - edgeStart, edge * (1.0f / length)) : 0.0f;
        const Gear::Vec3 closest =
            along <= 0 ? edgeStart : (along < length ? edgeStart + edge * (along / length) : edgeEnd);

        best = std::min(best, Gear::length(closest - point));
    }

    return best;
}

// 0xB65A20: a sphere against a volume: outside when it's past a plane by more than its radius,
// or beyond the far distance along the camera's near plane.
bool sphereInside(const ViewVolume& volume, Gear::Vec3 center, f32 radius, const std::array<f32, 4>& nearPlane,
                  f32 farDistance) {
    for (const auto& plane : volume.planes) {
        const f32 distance = planeDistance(plane, center);
        if (distance > 0 && distance - radius > 0) return false;
    }

    const f32 farSide = planeDistance(nearPlane, center) + farDistance;
    return farSide >= 0 || farSide + radius >= 0;
}

bool boxInside(const ViewVolume& volume, Gear::Vec3 center, Gear::Vec3 half, const std::array<f32, 4>& nearPlane,
               f32 farDistance) {
    auto reach = [&half](const std::array<f32, 4>& plane) { return planeReach(plane, half); };

    for (const auto& plane : volume.planes) {
        if (planeDistance(plane, center) - reach(plane) > 0) return false;
    }

    return planeDistance(nearPlane, center) + farDistance + reach(nearPlane) >= 0;
}

// 0xB70D30: the planes carried into the box's space, (n . axis0, n . axis1, n . axis2, w + n . origin),
// where the box is a centre and half-extents; outside when its centre is past the plane by more than
// the extents' reach. The far distance is tested the same way along the near plane.
bool orientedBoxInside(const ViewVolume& volume, const Gear::Mat4& world, Gear::Vec3 center, Gear::Vec3 half,
                       const std::array<f32, 4>& nearPlane, f32 farDistance) {
    const Gear::Vec3 axis[3] = {{world.m[0], world.m[1], world.m[2]},
                                {world.m[4], world.m[5], world.m[6]},
                                {world.m[8], world.m[9], world.m[10]}};
    const Gear::Vec3 origin{world.m[12], world.m[13], world.m[14]};

    auto test = [&](const std::array<f32, 4>& plane, f32 pad, bool& outside) {
        const Gear::Vec3 normal{plane[0], plane[1], plane[2]};
        const f32 local[3] = {Gear::dot(normal, axis[0]), Gear::dot(normal, axis[1]), Gear::dot(normal, axis[2])};
        const f32 distance =
            plane[3] + Gear::dot(normal, origin) + local[0] * center.x + local[1] * center.y + local[2] * center.z;
        const f32 reach = std::fabs(local[0]) * half.x + std::fabs(local[1]) * half.y + std::fabs(local[2]) * half.z;

        outside = distance + pad - reach > 0;
        return distance + pad + reach;
    };

    bool outside = false;
    for (const auto& plane : volume.planes) {
        test(plane, 0.0f, outside);
        if (outside) return false;
    }

    // along the near plane's normal the far distance is added; inside when the farthest point
    // of the box is not short of it
    return test(nearPlane, farDistance, outside) >= 0;
}

}  // namespace

// 0x47C890 / 0x47C670: the camera frustum as five outward planes, near first (skipped when
// clipping portals); the far plane only as a distance (0x47D990: 1.05 x far - near).
SectorCamera SectorCamera::fromViewProj(const Gear::Mat4& viewProj, Gear::Vec3 eye, f32 zNear, f32 zFar) {
    SectorCamera camera;
    camera.eye = eye;
    camera.nearDistance = zNear;
    camera.farDistance = (zFar - zNear) * kFarDistanceScale;

    auto plane = [&viewProj](int rowA, f32 sign, int rowB) {  // outward: -(row A + sign x row B)
        std::array<f32, 4> coefficients;
        for (int k = 0; k < 4; k++) {
            coefficients[size_t(k)] = -(viewProj.at(rowA, k) + (rowB >= 0 ? sign * viewProj.at(rowB, k) : 0.0f));
        }

        const f32 length = std::sqrt(coefficients[0] * coefficients[0] + coefficients[1] * coefficients[1] +
                                     coefficients[2] * coefficients[2]);
        for (f32& coefficient : coefficients) coefficient /= length;

        return coefficients;
    };

    // near: row z; the four sides: row w + x, w - x, w - y, w + y
    camera.frustum.planes = {plane(kRowZ, 0, kNoRow), plane(kRowW, 1, kRowX), plane(kRowW, -1, kRowX),
                             plane(kRowW, -1, kRowY), plane(kRowW, 1, kRowY)};
    camera.frustum.skip = 1;

    return camera;
}

bool SectorView::sees(const SectorList& list) const {
    if (everything) return true;

    for (u8 i = 0; i < list.count; i++) {
        if (first[list.sector[i] & kSectorIndexMask] >= 0) return true;
    }

    return false;
}

bool SectorView::accepts(const SectorList& list, Gear::Vec3 center, f32 radius) const {
    if (everything) return true;

    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (sphereInside(volumes[pairs[size_t(pairIndex)].volume], center, radius, nearPlane, farDistance) &&
                !groupsHideSphere(pairs[size_t(pairIndex)].groups, center, radius))
                return true;
        }
    }

    return false;
}

bool SectorView::acceptsBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const {
    if (everything) return true;

    const Gear::Vec3 center = (lo + hi) * 0.5f;
    const Gear::Vec3 half = hi - center;

    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (boxInside(volumes[pairs[size_t(pairIndex)].volume], center, half, nearPlane, farDistance) &&
                !groupsHideBox(pairs[size_t(pairIndex)].groups, center,
                               [&half](const std::array<f32, 4>& plane) { return planeReach(plane, half); }))
                return true;
        }
    }

    return false;
}

i32 SectorView::firstPair(const SectorList& list, Gear::Vec3 center, f32 radius) const {
    if (everything) return 0;

    i32 best = -1;
    for (u8 i = 0; i < list.count; i++) {
        // a sector's chain runs from its latest pair back: the lowest accepting index is the first collected
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (sphereInside(volumes[pairs[size_t(pairIndex)].volume], center, radius, nearPlane, farDistance) &&
                !groupsHideSphere(pairs[size_t(pairIndex)].groups, center, radius) && (best < 0 || pairIndex < best))
                best = pairIndex;
        }
    }

    return best;
}

i32 SectorView::firstPairBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const {
    if (everything) return 0;

    const Gear::Vec3 center = (lo + hi) * 0.5f;
    const Gear::Vec3 half = hi - center;
    i32 best = -1;

    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (boxInside(volumes[pairs[size_t(pairIndex)].volume], center, half, nearPlane, farDistance) &&
                !groupsHideBox(pairs[size_t(pairIndex)].groups, center,
                               [&half](const std::array<f32, 4>& plane) { return planeReach(plane, half); }) &&
                (best < 0 || pairIndex < best))
                best = pairIndex;
        }
    }

    return best;
}

i32 SectorView::firstPairOrientedVolume(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 center,
                                        Gear::Vec3 half) const {
    if (everything) return 0;

    i32 best = -1;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (orientedBoxInside(volumes[pairs[size_t(pairIndex)].volume], world, center, half, nearPlane,
                                  farDistance) &&
                !groupsHideOrientedBox(pairs[size_t(pairIndex)].groups, world, center, half) &&
                (best < 0 || pairIndex < best))
                best = pairIndex;
        }
    }

    return best;
}

i32 SectorView::firstPairAny(const SectorList& list) const {
    if (everything) return 0;

    i32 best = -1;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (best < 0 || pairIndex < best) best = pairIndex;
        }
    }

    return best;
}

bool SectorView::acceptsOrientedBox(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 lo,
                                    Gear::Vec3 hi) const {
    const Gear::Vec3 center = (lo + hi) * 0.5f;
    return acceptsOrientedVolume(list, world, center, hi - center);
}

bool SectorView::acceptsOrientedVolume(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 center,
                                       Gear::Vec3 half) const {
    if (everything) return true;

    for (u8 i = 0; i < list.count; i++) {
        for (i32 pairIndex = first[list.sector[i] & kSectorIndexMask]; pairIndex >= 0;
             pairIndex = pairs[size_t(pairIndex)].next) {
            if (orientedBoxInside(volumes[pairs[size_t(pairIndex)].volume], world, center, half, nearPlane,
                                  farDistance) &&
                !groupsHideOrientedBox(pairs[size_t(pairIndex)].groups, world, center, half))
                return true;
        }
    }

    return false;
}

size_t SectorView::visibleSectors() const {
    return size_t(std::count_if(first.begin(), first.end(), [](i32 pairIndex) { return pairIndex >= 0; }));
}

// Mirrors the exe's routines in one piece (0x6EB110, 0x6028F0, 0x601F70): cutting it into steps (claimSectors,
// registerSectors, linkSectors, addPortals, addPortal) made the compiler outline functions, which changed the compiled
// code, so it stays whole. The steps are marked by comments.
void SectorSystem::build(const std::vector<LyN::World::World>& worlds) {
    sectors_ = {};
    items_.clear();
    located_.clear();
    portals_.clear();

    // Step: claimSectors (0x6EB110)
    // 0x6EB110: the loaded worlds claim the indices of their sectors with flag 1, a later world
    // taking an index over; index 0 is never a world's.
    SectorTable table{};
    for (const LyN::World::World& world : worlds) {
        if (!world.sectors) continue;

        for (const LyN::World::Sector& sector : world.sectors->sectors) {
            if (sector.flags & LyN::World::SectorFlags::kUsed) table[sector.index] = &sector;
        }
    }

    table[0] = nullptr;

    size_t registeredCount = 0;
    for (size_t i = 1; i < table.size(); i++) registeredCount += table[i] != nullptr;
    if (!registeredCount) return;

    // Step: registerSectors (0x6028F0, first loop)
    // 0x4A35A0: sector 0, the objects in no sector, always there
    sectors_[0].used = true;
    sectors_[0].name = "sector 0";

    // 0x6028F0, first loop: the sectors (0x4A37C0; the grid and KD-tree classes aren't shipped)
    for (size_t i = 1; i < table.size(); i++) {
        if (!table[i]) continue;

        const LyN::World::Sector& source = *table[i];
        Sector& sector = sectors_[i];
        sector.used = true;
        sector.index = u16(i);
        sector.name = source.name;
        sector.flags = source.flags;
    }

    // Step: linkSectors (0x6028F0, second loop)
    // Second loop: visible lists (0x4A3810: not itself, not missing sectors), volumes, level
    // masks (vt+0x20, a byte), flags (vt+0x24 / +0x28)
    for (size_t i = 1; i < table.size(); i++) {
        if (!table[i]) continue;

        const LyN::World::Sector& source = *table[i];
        Sector& sector = sectors_[i];

        for (u16 visibleIndex : source.visible) {
            if (visibleIndex != i && visibleIndex < table.size() && sectors_[visibleIndex].used && visibleIndex != 0) {
                sector.visible.push_back(visibleIndex);
            }
        }

        for (u16 activeIndex : source.active) {
            if (activeIndex < table.size() && sectors_[activeIndex].used) sector.active.push_back(activeIndex);
        }

        if (source.volumeType == kVolumeTypeBox) {  // 0x50DE20: the box as centre and half-size
            sector.hasBox = true;
            sector.center = (source.boxMin + source.boxMax) * 0.5f;
            sector.half = source.boxMax - sector.center;
        }
        // A hierarchy other than 0 and a volume type other than the box aren't supported (OT-1235)

        sector.levelMask = u8(1u << (source.level & kLevelShiftMask));
        sector.alwaysListed = (source.flags & LyN::World::SectorFlags::kAlwaysListed) != 0;

        // 0x4A30D0: the spatial tree takes the sectors from index 1 with a volume and without 0x40
        sector.located = sector.hasBox && !(source.flags & LyN::World::SectorFlags::kNotLocated);
        if (sector.located) located_.push_back(u16(i));
    }

    // Step: the spatial tree (0x50CD70)
    tree_.clear();
    if (!located_.empty()) buildTree(located_);

    // Step: addPortals (0x601F70), then addPortal per portal (0x4A2E00)
    // Every loaded world's portals (0x601F70 -> vt+0x8C = 0x4A2E00)
    for (const LyN::World::World& world : worlds) {
        if (!world.sectors) continue;

        for (const LyN::World::Portal& source : world.sectors->portals) {
            Portal portal;
            portal.name = source.name;

            // 0x50BA70 -> 0xB72F10: vertices closer than 1e-4 to an earlier one are dropped
            for (const Gear::Vec3& vertex : source.vertices) {
                bool duplicate = false;
                for (const Gear::Vec3& kept : portal.vertices) {
                    duplicate |= Gear::length(vertex - kept) < kPortalWeldDistance;
                }

                if (!duplicate) portal.vertices.push_back(vertex);
            }

            if (portal.vertices.size() < kPolygonMinVertices) {
                Gear::logCoded("K3D", Gear::Severity::Warning, kPortalTooFewVerticesCode,
                               "portal %s: fewer than 3 distinct vertices", source.name.c_str());
                portals_.push_back(std::move(portal));
                continue;
            }

            // The plane through the first three (0xB72850; the hull 0xB72F10 keeps the data's
            // winding for these convex quads), the vertices' average and farthest distance
            const std::array<f32, 4> plane = planeThrough(portal.vertices[0], portal.vertices[1], portal.vertices[2]);
            portal.normal = {plane[0], plane[1], plane[2]};
            portal.d = plane[3];

            for (const Gear::Vec3& vertex : portal.vertices) portal.center += vertex;
            portal.center = portal.center * (1.0f / f32(portal.vertices.size()));

            for (const Gear::Vec3& vertex : portal.vertices) {
                portal.radius = std::max(portal.radius, Gear::length(vertex - portal.center));
            }

            // 0x4A2C80: a is the sector on the positive side, found from the higher-level
            // sector's box centre (a's when the levels are equal)
            u16 positive = u16(source.sector1);
            u16 negative = u16(source.sector2);

            if (positive < int(kSectorTableSize) && negative < int(kSectorTableSize) && positive != 0 &&
                negative != 0 && sectors_[positive].used && sectors_[negative].used) {
                const Sector& positiveSector = sectors_[positive];
                const Sector& negativeSector = sectors_[negative];

                if (positiveSector.levelMask < negativeSector.levelMask ? negativeSector.hasBox
                                                                        : positiveSector.hasBox) {
                    const f32 distance = Gear::dot(portal.normal, positiveSector.levelMask < negativeSector.levelMask
                                                                      ? negativeSector.center
                                                                      : positiveSector.center) +
                                         portal.d;
                    const bool expected =
                        positiveSector.levelMask < negativeSector.levelMask ? distance < 0 : distance > 0;

                    if (!expected && distance != 0) std::swap(positive, negative);
                }

                portal.a = positive;
                portal.b = negative;
                portal.linked = true;

                const u32 index = u32(portals_.size());
                sectors_[positive].portals.push_back({negative, index});
                sectors_[negative].portals.push_back({positive, index});
            }

            portals_.push_back(std::move(portal));
        }
    }

    size_t linked = 0;
    for (const Portal& portal : portals_) linked += portal.linked;

    LOG_INFO(Gear::Module::K3D, "sectors: %zu (%zu located), %zu portals (%zu linked)", registeredCount,
             located_.size(), portals_.size(), linked);
}

size_t SectorSystem::sectorCount() const {
    size_t count = 0;
    for (size_t i = 1; i < sectors_.size(); i++) count += sectors_[i].used;
    return count;
}

SectorSystem::Found SectorSystem::applyQuery(Gear::Vec3 point, u32 max) const {
    for (f32 radius : kApplyQueryRadii) {
        WorldBox sphere;
        sphere.center = point;
        sphere.half = {radius, radius, radius};
        sphere.sphere = radius;

        Found found = boxQuery(sphere, kAllLevels, kMaxQuerySectors);
        if (!found.empty()) {
            if (found.size() > max) found.resize(max);
            return found;
        }
    }

    return {};
}

const std::vector<u16>& SectorSystem::activeLinks(u16 sector) const {
    static const std::vector<u16> empty;
    return registered(sector) ? sectors_[sector].active : empty;
}

std::string SectorSystem::name(u16 index) const {
    if (index < sectors_.size() && sectors_[index].used) return sectors_[index].name;
    return Gear::format("sector %u", index);
}

// 0x4A28D0: keeps the hits of the highest level. A higher-level hit that holds the volume whole
// raises the level and drops the lower ones already kept; one that only overlaps is kept beside
// them. At most `max`.
SectorSystem::Found SectorSystem::keepHighest(const Hits& hits, u32 max) const {
    Found out;
    u8 level = 1;

    for (const Hit& hit : hits) {
        const u8 hitLevel = sectors_[hit.sector].levelMask;

        if (hitLevel > level) {
            if (hit.full) {
                level = hitLevel;

                size_t kept = 0;  // std::erase_if: the lower ones go, the order stays
                for (size_t i = 0; i < out.size(); i++) {
                    if (!(sectors_[out[i]].levelMask < level)) out[kept++] = out[i];
                }

                out.resize(kept);
            }
        } else if (hitLevel != level) {
            continue;
        }

        if (out.size() < max) out.push_back(hit.sector);
    }

    return out;
}

// 0x50CD70: the best of five split planes (normals x, y, x + y, y - x, z; each through the
// middle of the sectors' spans along it, 0x50C730) makes a node when it scores 4 or more, else a
// leaf. A sector goes in front when part of it is above the plane, behind when part is below.
i32 SectorSystem::buildTree(const std::vector<u16>& list) {
    auto span = [this](u16 sectorIndex, const std::array<f32, 4>& plane, f32& low, f32& high) {  // 0x50D0C0
        const Sector& sector = sectors_[sectorIndex];
        const f32 centerDistance = planeDistance(plane, sector.center);

        // (written out, not planeReach: the helper changes the order of the instructions here)
        const f32 reach = std::fabs(plane[0]) * sector.half.x + std::fabs(plane[1]) * sector.half.y +
                          std::fabs(plane[2]) * sector.half.z;

        high = centerDistance + reach;
        low = centerDistance - reach;
    };

    // split normals: x, y, x + y, y - x, z (normalised below)
    static const Gear::Vec3 kSplitNormals[5] = {{1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {-1, 1, 0}, {0, 0, 1}};

    const size_t count = list.size();
    f32 bestScore = 0;
    std::array<f32, 4> best{};

    for (const Gear::Vec3& rawNormal : kSplitNormals) {
        const Gear::Vec3 normal = Gear::normalize(rawNormal);
        std::array<f32, 4> plane{normal.x, normal.y, normal.z, 0};
        std::vector<f32> mins(count), maxs(count);

        for (size_t i = 0; i < count; i++) span(list[i], plane, mins[i], maxs[i]);

        std::sort(mins.begin(), mins.end());
        std::sort(maxs.begin(), maxs.end());

        const size_t middle = count / 2;
        const f32 medianMin = (count & 1) ? mins[middle] : (mins[middle - 1] + mins[middle]) * 0.5f;
        const f32 medianMax = (count & 1) ? maxs[middle] : (maxs[middle - 1] + maxs[middle]) * 0.5f;
        const f32 split = (medianMax + medianMin) * 0.5f;

        plane[3] = -split;

        i32 below = i32(count) - 1;  // the last whose top is under the split
        while (below >= 0 && !(maxs[size_t(below)] < split)) below--;

        i32 above = 0;  // the first whose bottom is over it
        while (above < i32(count) && mins[size_t(above)] <= split) above++;

        const f32 score = f32(i32(count) + 1 + (below - above)) * 0.5f;
        if (bestScore < score) {
            bestScore = score;
            best = plane;
        }
    }

    const i32 index = i32(tree_.size());
    tree_.emplace_back();

    if (bestScore >= kMinSplitScore) {
        tree_[size_t(index)].leaf = false;
        tree_[size_t(index)].plane = best;

        std::vector<u16> front, back;
        for (u16 sectorIndex : list) {
            f32 low, high;
            span(sectorIndex, best, low, high);
            if (high > 0) front.push_back(sectorIndex);
        }

        for (u16 sectorIndex : list) {
            f32 low, high;
            span(sectorIndex, best, low, high);
            if (low < 0) back.push_back(sectorIndex);
        }

        if (!front.empty()) {
            const i32 child = buildTree(front);
            tree_[size_t(index)].front = child;
        }

        if (!back.empty()) {
            const i32 child = buildTree(back);
            tree_[size_t(index)].back = child;
        }
    } else {
        tree_[size_t(index)].sectors = list;
    }

    return index;
}

// 0x4A3000 -> 0x4A2B90: down the tree to the point's leaf (on a plane counts as in front), then
// the leaf's sectors whose box holds the point (0x50D8D0: strictly inside).
SectorSystem::Found SectorSystem::pointQuery(Gear::Vec3 point, u8 mask, u32 max) const {
    Hits hits;
    i32 nodeIndex = tree_.empty() ? -1 : 0;

    while (nodeIndex >= 0 && !tree_[size_t(nodeIndex)].leaf) {
        const Node& node = tree_[size_t(nodeIndex)];
        nodeIndex = planeDistance(node.plane, point) < 0 ? node.back : node.front;
    }

    if (nodeIndex < 0) return {};

    for (u16 sectorIndex : tree_[size_t(nodeIndex)].sectors) {
        const Sector& sector = sectors_[sectorIndex];
        if (!(mask & sector.levelMask)) continue;

        const f32 outsideDistance = std::max({std::fabs(sector.center.x - point.x) - sector.half.x,
                                              std::fabs(sector.center.y - point.y) - sector.half.y,
                                              std::fabs(sector.center.z - point.z) - sector.half.z});

        if (outsideDistance < 0) {
            if (hits.size() >= 2 * max) break;
            hits.push_back({sectorIndex, true});
        }
    }

    return keepHighest(hits, max);
}

// 0x4A2AB0: the volume against a node's plane (a sphere by its radius, 0xB66750; a box by its
// axes' reach, 0xB70060), front first; in a leaf, the sectors not seen yet in this query that it
// overlaps.
void SectorSystem::boxQueryNode(i32 nodeIndex, const WorldBox& box, u8 mask, u32 cap, Hits& hits,
                                Visited& visited) const {
    if (nodeIndex < 0) return;

    const Node& node = tree_[size_t(nodeIndex)];
    if (!node.leaf) {
        const f32 centerDistance = planeDistance(node.plane, box.center);
        const Gear::Vec3 normal{node.plane[0], node.plane[1], node.plane[2]};

        // (the plane reach is written out below, not planeReach: the helper changes the instructions here)
        f32 reach;
        if (box.sphere >= 0) {
            reach = box.sphere;  // a sphere: its radius (0xB66750)
        } else if (box.oriented) {
            // an oriented box: its axes' reach along the normal (0xB70060)
            reach = std::fabs(Gear::dot(normal, box.axes[0])) + std::fabs(Gear::dot(normal, box.axes[1])) +
                    std::fabs(Gear::dot(normal, box.axes[2]));
        } else {
            reach = std::fabs(node.plane[0]) * box.half.x + std::fabs(node.plane[1]) * box.half.y +
                    std::fabs(node.plane[2]) * box.half.z;
        }

        if (centerDistance + reach > 0) boxQueryNode(node.front, box, mask, cap, hits, visited);
        if (centerDistance - reach < 0) boxQueryNode(node.back, box, mask, cap, hits, visited);
        return;
    }

    for (u16 sectorIndex : node.sectors) {
        if (visited[sectorIndex]) continue;

        const Sector& sector = sectors_[sectorIndex];
        if (!(mask & sector.levelMask)) continue;

        visited[sectorIndex] = 1;

        // 0x50D060 -> the volume's test against a box (sphere 0xB655D0, box 0xB6F050)
        const f32 gapX = std::fabs(box.center.x - sector.center.x) - sector.half.x;
        const f32 gapY = std::fabs(box.center.y - sector.center.y) - sector.half.y;
        const f32 gapZ = std::fabs(box.center.z - sector.center.z) - sector.half.z;
        const f32 nearestGap = std::max({gapX - box.half.x, gapY - box.half.y, gapZ - box.half.z});
        const f32 farthestGap = std::max({gapX + box.half.x, gapY + box.half.y, gapZ + box.half.z});

        if (nearestGap < 0) {
            if (hits.size() >= cap) return;
            hits.push_back({sectorIndex, farthestGap <= 0});
        }
    }
}

// 0x4A2EC0: the sectors a volume overlaps (strictly), and whether it lies wholly inside each;
// found in the tree's order, at most twice `max` before keeping the highest level.
SectorSystem::Found SectorSystem::boxQuery(const WorldBox& box, u8 mask, u32 max) const {
    Hits hits;
    Visited visited{};

    if (!tree_.empty()) boxQueryNode(0, box, mask, 2 * max, hits, visited);

    return keepHighest(hits, max);
}

SectorList SectorSystem::objectSectors(u8 mask, const std::vector<u16>& exceptions, const WorldBox* bv, bool infinite,
                                       Gear::Vec3 point, bool* outside) const {
    Found found;
    const bool query = !empty() && mask != 0 && !infinite;

    if (query) found = bv ? boxQuery(*bv, mask, kMaxObjectSectors) : pointQuery(point, mask, kMaxObjectSectors);
    if (outside) *outside = query && found.empty();

    // mpi16_SectoExceptionTab: a negative entry removes that sector, a positive one adds it when
    // a world registered it (+0x8750) and there's room
    for (u16 raw : exceptions) {
        const i32 exception = i16(raw);

        if (exception < 0) {
            auto it = std::find(found.begin(), found.end(), u16(-exception));
            if (it != found.end()) found.erase(it);
        } else if (exception > 0 && found.size() < kMaxObjectSectors && exception < i32(kSectorTableSize) &&
                   sectors_[size_t(exception)].used &&
                   std::find(found.begin(), found.end(), u16(exception)) == found.end()) {
            found.push_back(u16(exception));
        }
    }

    SectorList list;
    if (found.empty()) return list;  // sector 0

    list.count = u8(found.size());
    std::copy(found.begin(), found.end(), list.sector);

    return list;
}

// 0x47D990
void SectorSystem::traverse(const SectorCamera& camera, SectorView& out) const {
    out.everything = true;
    out.cameraSectors.clear();
    out.volumes.clear();
    out.pairs.clear();
    out.first.fill(-1);
    out.nearPlane = camera.frustum.planes.empty() ? std::array<f32, 4>{} : camera.frustum.planes[0];
    out.farDistance = camera.farDistance;
    if (empty()) return;

    // The sectors around the camera: those holding it, else those within 0.1 (a sphere, as a
    // box query). None: 0x47E0A0 hands every sector the whole frustum.
    Found start = pointQuery(camera.eye, kAllLevels, kMaxQuerySectors);
    if (start.empty()) {
        start = boxQuery({camera.eye, {kStartSphereRadius, kStartSphereRadius, kStartSphereRadius}, kStartSphereRadius},
                         kAllLevels, kMaxQuerySectors);

        if (start.empty()) {
            // 0x47E0A0 visits every registered sector when the view has no starting sector;
            // 0x47D820 still tests each item's bounds against the full view volume. Treating
            // this as "everything visible" also kept off-frustum shadow casters.
            out.everything = false;
            out.volumes.push_back(camera.frustum);

            for (size_t i = 0; i < sectors_.size(); i++) {
                if (!sectors_[i].used) continue;

                out.first[i] = i32(out.pairs.size());
                out.pairs.push_back({u16(i), 0, -1});
            }

            return;
        }
    } else {
        // Sectors of a higher level than the first found, within 0.05, take over
        const u8 level = sectors_[start[0]].levelMask;
        Found nearby =
            boxQuery({camera.eye, {kHigherLevelRadius, kHigherLevelRadius, kHigherLevelRadius}, kHigherLevelRadius},
                     kAllLevels, kMaxQuerySectors);

        size_t kept = 0;  // std::erase_if: those not above the level go, the order stays
        for (size_t i = 0; i < nearby.size(); i++) {
            if (!(sectors_[nearby[i]].levelMask <= level)) nearby[kept++] = nearby[i];
        }

        nearby.resize(kept);
        if (!nearby.empty()) start = nearby;
    }

    if (start.size() > kMaxStartSectors) start.resize(kMaxStartSectors);

    out.everything = false;
    out.cameraSectors.assign(start.begin(), start.end());
    out.volumes.push_back(camera.frustum);

    std::vector<u8> busy(portals_.size(), 0);

    // The occluders: copies for this view, listed per sector in registration order (the sector's +0xC array)
    OccluderPass pass;
    OccluderPass* occluders = nullptr;
    if (camera.occlusion && !occluders_.empty()) {
        pass.work = occluders_;

        for (size_t sector = 0; sector < occluderSectors_.size(); sector++) {
            for (u32 index : occluderSectors_[sector]) pass.bySector[sector].push_back(&pass.work[index]);
        }

        occluders = &pass;
    }

    for (u16 startSector : start) traverseSector(startSector, 0, true, camera, out, busy, occluders, {});

    traverseSector(0, 0, false, camera, out, busy, occluders,
                   {});  // sector 0 with the frustum, without its (empty) lists
}

void SectorSystem::addOccluder(const Occluder& entry, const SectorList& sectors) {
    // 0x4A2D70: the entry goes to each of the object's sectors (a missing sector does nothing; sector 0's
    // is the base class's, which keeps no occluders)
    const u32 index = u32(occluders_.size());
    occluders_.push_back(entry);

    for (u8 i = 0; i < sectors.count; i++) {
        const u16 sector = sectors.sector[i];
        if (sector != 0 && sector < sectors_.size() && sectors_[sector].used) occluderSectors_[sector].push_back(index);
    }
}

// 0x4A1FE0: records the sector with the volume it's seen through, then looks through its
// portals and, when asked, its visible list (0x50D2F0).
void SectorSystem::traverseSector(u16 sector, u32 volume, bool followVisible, const SectorCamera& camera,
                                  SectorView& out, std::vector<u8>& busy, OccluderPass* occluders,
                                  std::vector<Occluder*> carried) const {
    // The occluders first (0x4A1E60, 0x4A52E0): the list the parents carried, with this sector's
    // gathered in and pruned, handed on to the portals and the visible list
    std::vector<PlaneGroup> groups;
    if (occluders && sector != 0) {
        occluders->stamp++;
        if (occluders->stamp == 0) occluders->stamp = 1;

        const VolumePlanes volumePlanes{&out.volumes[volume].planes, out.volumes[volume].skip};
        groups = enterSector(*camera.occlusion, occluders->bySector[sector],
                             !(sectors_[sector].flags & LyN::World::SectorFlags::kNoOccluders), volumePlanes,
                             occluders->stamp, carried);
    }

    if (out.pairs.size() < kMaxPairs) {
        out.pairs.push_back({sector, volume, out.first[sector], std::move(groups)});
        out.first[sector] = i32(out.pairs.size() - 1);
    }

    const Sector& current = sectors_[sector];
    for (const Sector::Link& link : current.portals) {
        traversePortal(link.portal, volume, link.sector, camera, out, busy, occluders, carried);
    }

    if (!followVisible) return;

    for (u16 visibleIndex : current.visible) {
        const Sector& visibleSector = sectors_[visibleIndex];
        u32 nextVolume = volume;

        if (!visibleSector.alwaysListed && visibleSector.hasBox) {
            // The box against each plane (0x50D0C0): wholly outside one, skipped; wholly inside
            // one, that plane is dropped from the volume handed on
            const ViewVolume& viewVolume = out.volumes[volume];
            u32 dropped = 0;
            bool outside = false;

            for (size_t i = 0; i < viewVolume.planes.size() && !outside; i++) {
                const auto& plane = viewVolume.planes[i];
                const f32 centerDistance = planeDistance(plane, visibleSector.center);
                const f32 reach = planeReach(plane, visibleSector.half);

                if (centerDistance - reach > 0)
                    outside = true;
                else if (centerDistance + reach < 0)
                    dropped |= 1u << i;
            }

            if (outside) continue;

            if (dropped) {
                ViewVolume reduced;
                for (size_t i = 0; i < viewVolume.planes.size(); i++) {
                    if (dropped & (1u << i)) continue;

                    reduced.planes.push_back(viewVolume.planes[i]);
                    if (i < viewVolume.skip) reduced.skip++;
                }

                out.volumes.push_back(std::move(reduced));
                nextVolume = u32(out.volumes.size() - 1);
            }
        }

        traverseSector(visibleIndex, nextVolume, false, camera, out, busy, occluders, carried);
    }
}

// 0x50BE40: a portal against a volume, by its bounding sphere and vertices, and against the far
// distance along the camera's near plane.
bool SectorSystem::portalInVolume(const Portal& portal, const ViewVolume& volume, const SectorView& out) const {
    for (const auto& plane : volume.planes) {
        const f32 centerDistance = planeDistance(plane, portal.center);
        if (centerDistance > portal.radius) return false;

        if (centerDistance >= 0) {
            bool allOutside = true;
            for (const Gear::Vec3& vertex : portal.vertices) allOutside &= planeDistance(plane, vertex) >= 0;
            if (allOutside) return false;
        }
    }

    const f32 farSide = -planeDistance(out.nearPlane, portal.center) - out.farDistance;
    if (farSide <= portal.radius) {
        if (farSide < 0) return true;

        for (const Gear::Vec3& vertex : portal.vertices) {
            if (planeDistance(out.nearPlane, vertex) < 0) return true;
        }
    }

    return false;
}

// 0x50B800: from the side the camera is on, a portal into `dest` narrows the volume to the part
// of the portal inside it and traverses dest through that (0x50C0C0). Within the near distance
// of the portal it isn't tested against the volume, and within 0.001 (or from behind, within
// 0.1 of the quad) the whole portal is used.
void SectorSystem::traversePortal(u32 index, u32 volume, u16 dest, const SectorCamera& camera, SectorView& out,
                                  std::vector<u8>& busy, OccluderPass* occluders,
                                  const std::vector<Occluder*>& carried) const {
    const Portal& portal = portals_[index];
    if (!portal.linked || busy[index]) return;

    const f32 distance = Gear::dot(portal.normal, camera.eye) + portal.d;
    bool nearPortal = false, whole = false;
    const bool reverse = portal.a != dest;  // into the negative side

    if (!reverse) {  // into the positive side: the camera must be behind the plane
        if (distance < 0) {
            nearPortal = -camera.nearDistance < distance;
            whole = nearPortal && -kPortalWholeDistance < distance;
        } else {
            if (distanceToPolygon(camera.eye, portal.vertices) > kPortalPolygonReach) return;

            nearPortal = whole = true;
        }
    } else {
        if (distance > 0) {
            nearPortal = distance < camera.nearDistance;
            whole = nearPortal && distance < kPortalWholeDistance;
        } else {
            if (distanceToPolygon(camera.eye, portal.vertices) > kPortalPolygonReach) return;

            nearPortal = whole = true;
        }
    }

    if (!nearPortal && !portalInVolume(portal, out.volumes[volume], out)) return;

    // The portal's polygon, clipped in two lists that keep their storage from portal to portal (the polygon is
    // used up before the sector behind the portal is traversed, so that traversal can take them again)
    thread_local std::vector<Gear::Vec3> clipA, clipB;
    std::vector<Gear::Vec3>* current = &clipA;
    std::vector<Gear::Vec3>* other = &clipB;

    current->assign(portal.vertices.begin(), portal.vertices.end());

    if (!whole) {
        const ViewVolume& viewVolume = out.volumes[volume];  // 0xB72650, from the first clipping plane

        for (size_t i = viewVolume.skip; i < viewVolume.planes.size() && current->size() >= kPolygonMinVertices; i++) {
            clipPolygonInto(*current, viewVolume.planes[i], *other);
            std::swap(current, other);
        }
    }

    std::vector<Gear::Vec3>& polygon = *current;
    if (polygon.size() < kPolygonMinVertices) return;

    // 0x50C0C0: a plane through the camera and each edge. The game winds the quad so that they
    // face out; the planes are turned to face away from the polygon's centre, which is the same.
    if (reverse) std::reverse(polygon.begin(), polygon.end());

    Gear::Vec3 centroid;
    for (const Gear::Vec3& vertex : polygon) centroid += vertex;
    centroid = centroid * (1.0f / f32(polygon.size()));

    ViewVolume narrowed;
    narrowed.planes.reserve(polygon.size());

    for (size_t i = 0; i < polygon.size(); i++) {
        const Gear::Vec3& previous = polygon[(i + polygon.size() - 1) % polygon.size()];
        std::array<f32, 4> edgePlane = planeThrough(previous, camera.eye, polygon[i]);

        if (planeDistance(edgePlane, centroid) > 0) {
            for (f32& coefficient : edgePlane) coefficient = -coefficient;
        }

        narrowed.planes.push_back(edgePlane);
    }

    out.volumes.push_back(std::move(narrowed));

    busy[index] = 1;
    traverseSector(dest, u32(out.volumes.size() - 1), true, camera, out, busy, occluders, carried);
    busy[index] = 0;
}

std::string SectorSystem::describe(const SectorView& view) const {
    if (empty()) return "";

    if (view.cameraSectors.empty()) {
        if (view.everything) return "no sector (all drawn)";
        return Gear::format("no sector · checks %zu sectors against frustum", sectorCount());
    }

    std::string text = "sector ";
    for (size_t i = 0; i < view.cameraSectors.size(); i++) {
        if (i) text += ", ";
        text += Gear::format("%s (%u)", name(view.cameraSectors[i]).c_str(), view.cameraSectors[i]);
    }

    return text +
           Gear::format(" · sees %zu of %zu", view.visibleSectors() - (view.first[0] >= 0 ? 1 : 0), sectorCount());
}

}  // namespace LyN::K3D
