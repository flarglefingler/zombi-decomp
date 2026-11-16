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

f32 planeDistance(const std::array<f32, 4>& p, Gear::Vec3 v) { return p[0] * v.x + p[1] * v.y + p[2] * v.z + p[3]; }

// 0xB72850: the plane through three points, normal cross(b - a, c - a).
std::array<f32, 4> planeThrough(Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 c) {
    const Gear::Vec3 n = Gear::normalize(Gear::cross(b - a, c - a));
    return {n.x, n.y, n.z, -Gear::dot(n, a)};
}

// 0xB72AD0: keeps the part of a polygon on the inner side of a plane (distance <= 0), with a new
// vertex where an edge crosses it (0xB72710).
// (into `out`, which is emptied first and keeps its storage)
void clipPolygonInto(const std::vector<Gear::Vec3>& in, const std::array<f32, 4>& plane, std::vector<Gear::Vec3>& out) {
    out.clear();
    if (in.empty()) return;
    Gear::Vec3 prev = in.back();
    f32 dPrev = planeDistance(plane, prev);
    for (const Gear::Vec3& cur : in) {
        const f32 d = planeDistance(plane, cur);
        if (d * dPrev < 0) out.push_back(prev + (cur - prev) * (dPrev / (dPrev - d)));
        if (d <= 0) out.push_back(cur);
        prev = cur;
        dPrev = d;
    }
}

// 0xB7BEA0: how far a point is from a convex polygon: from its projection on the polygon's plane
// when that falls inside (0xB7B3C0), else from the nearest edge.
f32 distanceToPolygon(Gear::Vec3 p, const std::vector<Gear::Vec3>& v) {
    const Gear::Vec3 n = Gear::normalize(Gear::cross(v[1] - v[0], v[2] - v[0]));
    const Gear::Vec3 q = p - n * Gear::dot(p - v[0], n);
    bool inside = true;
    f32 side = 0;

    for (size_t i = 0; i < v.size() && inside; i++) {
        const Gear::Vec3& a = v[i];
        const Gear::Vec3& b = v[(i + 1) % v.size()];
        const f32 s = Gear::dot(Gear::cross(b - a, q - a), n);

        if (s != 0) {
            if (side != 0 && (s > 0) != (side > 0)) inside = false;
            side = s;
        }
    }

    if (inside) return Gear::length(p - q);
    f32 best = 3.402822e38f;
    for (size_t i = 0; i < v.size(); i++) {
        const Gear::Vec3& a = v[i];
        const Gear::Vec3& b = v[(i + 1) % v.size()];
        const Gear::Vec3 e = b - a;
        const f32 len = Gear::length(e);
        const f32 t = len > 0 ? Gear::dot(p - a, e * (1.0f / len)) : 0.0f;
        const Gear::Vec3 closest = t <= 0 ? a : (t < len ? a + e * (t / len) : b);

        best = std::min(best, Gear::length(closest - p));
    }

    return best;
}

// 0xB65A20: a sphere against a volume: outside when it's past a plane by more than its radius,
// or beyond the far distance along the camera's near plane.
bool sphereInside(const ViewVolume& v, Gear::Vec3 c, f32 r, const std::array<f32, 4>& nearPlane, f32 far) {
    for (const auto& p : v.planes) {
        const f32 d = planeDistance(p, c);
        if (d > 0 && d - r > 0) return false;
    }

    const f32 e = planeDistance(nearPlane, c) + far;
    return e >= 0 || e + r >= 0;
}

bool boxInside(const ViewVolume& v, Gear::Vec3 c, Gear::Vec3 h, const std::array<f32, 4>& nearPlane, f32 far) {
    auto reach = [&h](const std::array<f32, 4>& p) {
        return std::fabs(p[0]) * h.x + std::fabs(p[1]) * h.y + std::fabs(p[2]) * h.z;
    };

    for (const auto& p : v.planes) {
        if (planeDistance(p, c) - reach(p) > 0) return false;
    }

    return planeDistance(nearPlane, c) + far + reach(nearPlane) >= 0;
}

// 0xB70D30: the planes carried into the box's space, (n . axis0, n . axis1, n . axis2, w + n . origin),
// where the box is a centre and half-extents; outside when its centre is past the plane by more than
// the extents' reach. The far distance is tested the same way along the near plane.
bool orientedBoxInside(const ViewVolume& v, const Gear::Mat4& world, Gear::Vec3 c, Gear::Vec3 e,
                       const std::array<f32, 4>& nearPlane, f32 far) {
    const Gear::Vec3 axis[3] = {{world.m[0], world.m[1], world.m[2]},
                                {world.m[4], world.m[5], world.m[6]},
                                {world.m[8], world.m[9], world.m[10]}};
    const Gear::Vec3 origin{world.m[12], world.m[13], world.m[14]};

    auto test = [&](const std::array<f32, 4>& p, f32 pad, bool& outside) {
        const Gear::Vec3 n{p[0], p[1], p[2]};
        const f32 local[3] = {Gear::dot(n, axis[0]), Gear::dot(n, axis[1]), Gear::dot(n, axis[2])};
        const f32 d = p[3] + Gear::dot(n, origin) + local[0] * c.x + local[1] * c.y + local[2] * c.z;
        const f32 reach = std::fabs(local[0]) * e.x + std::fabs(local[1]) * e.y + std::fabs(local[2]) * e.z;

        outside = d + pad - reach > 0;
        return d + pad + reach;
    };

    bool outside = false;
    for (const auto& p : v.planes) {
        test(p, 0.0f, outside);
        if (outside) return false;
    }

    // along the near plane's normal the far distance is added; inside when the farthest point
    // of the box is not short of it
    return test(nearPlane, far, outside) >= 0;
}

}  // namespace

// 0x47C890 / 0x47C670: the camera frustum as five outward planes, near first (skipped when
// clipping portals); the far plane only as a distance (0x47D990: 1.05 x far - near).
SectorCamera SectorCamera::fromViewProj(const Gear::Mat4& vp, Gear::Vec3 eye, f32 zNear, f32 zFar) {
    SectorCamera c;
    c.eye = eye;
    c.nearDistance = zNear;
    c.farDistance = (zFar - zNear) * 1.05f;
    auto plane = [&vp](int rowA, f32 sign, int rowB) {  // outward: -(row A + sign x row B)
        std::array<f32, 4> p;
        for (int k = 0; k < 4; k++) p[size_t(k)] = -(vp.at(rowA, k) + (rowB >= 0 ? sign * vp.at(rowB, k) : 0.0f));
        const f32 len = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        for (f32& v : p) v /= len;

        return p;
    };

    c.frustum.planes = {plane(2, 0, -1), plane(3, 1, 0), plane(3, -1, 0), plane(3, -1, 1), plane(3, 1, 1)};
    c.frustum.skip = 1;
    return c;
}

bool SectorView::sees(const SectorList& list) const {
    if (everything) return true;
    for (u8 i = 0; i < list.count; i++)
        if (first[list.sector[i] & 0xFF] >= 0) return true;
    return false;
}

bool SectorView::accepts(const SectorList& list, Gear::Vec3 center, f32 radius) const {
    if (everything) return true;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next) {
            if (sphereInside(volumes[pairs[size_t(p)].volume], center, radius, nearPlane, farDistance) &&
                !groupsHideSphere(pairs[size_t(p)].groups, center, radius))
                return true;
        }
    }

    return false;
}

bool SectorView::acceptsBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const {
    if (everything) return true;
    const Gear::Vec3 c = (lo + hi) * 0.5f, h = hi - c;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next) {
            if (boxInside(volumes[pairs[size_t(p)].volume], c, h, nearPlane, farDistance) &&
                !groupsHideBox(pairs[size_t(p)].groups, c, [&h](const std::array<f32, 4>& pl) {
                    return std::fabs(pl[0]) * h.x + std::fabs(pl[1]) * h.y + std::fabs(pl[2]) * h.z;
                }))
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
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next) {
            if (sphereInside(volumes[pairs[size_t(p)].volume], center, radius, nearPlane, farDistance) &&
                !groupsHideSphere(pairs[size_t(p)].groups, center, radius) && (best < 0 || p < best))
                best = p;
        }
    }

    return best;
}

i32 SectorView::firstPairBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const {
    if (everything) return 0;
    const Gear::Vec3 c = (lo + hi) * 0.5f, h = hi - c;
    i32 best = -1;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next) {
            if (boxInside(volumes[pairs[size_t(p)].volume], c, h, nearPlane, farDistance) &&
                !groupsHideBox(pairs[size_t(p)].groups, c,
                               [&h](const std::array<f32, 4>& pl) {
                                   return std::fabs(pl[0]) * h.x + std::fabs(pl[1]) * h.y + std::fabs(pl[2]) * h.z;
                               }) &&
                (best < 0 || p < best))
                best = p;
        }
    }

    return best;
}

i32 SectorView::firstPairAny(const SectorList& list) const {
    if (everything) return 0;
    i32 best = -1;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next)
            if (best < 0 || p < best) best = p;
    }

    return best;
}

bool SectorView::acceptsOrientedBox(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 lo,
                                    Gear::Vec3 hi) const {
    const Gear::Vec3 c = (lo + hi) * 0.5f;
    return acceptsOrientedVolume(list, world, c, hi - c);
}

bool SectorView::acceptsOrientedVolume(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 c,
                                       Gear::Vec3 e) const {
    if (everything) return true;
    for (u8 i = 0; i < list.count; i++) {
        for (i32 p = first[list.sector[i] & 0xFF]; p >= 0; p = pairs[size_t(p)].next) {
            if (orientedBoxInside(volumes[pairs[size_t(p)].volume], world, c, e, nearPlane, farDistance) &&
                !groupsHideOrientedBox(pairs[size_t(p)].groups, world, c, e))
                return true;
        }
    }

    return false;
}

size_t SectorView::visibleSectors() const {
    return size_t(std::count_if(first.begin(), first.end(), [](i32 p) { return p >= 0; }));
}

void SectorSystem::build(const std::vector<LyN::World::World>& worlds) {
    sectors_ = {};
    located_.clear();
    portals_.clear();

    // 0x6EB110: the loaded worlds claim the indices of their sectors with flag 1, a later world
    // taking an index over; index 0 is never a world's.
    std::array<const LyN::World::Sector*, 256> table{};
    for (const LyN::World::World& w : worlds) {
        if (!w.sectors) continue;
        for (const LyN::World::Sector& s : w.sectors->sectors)
            if (s.flags & LyN::World::SectorFlags::kUsed) table[s.index] = &s;
    }

    table[0] = nullptr;
    size_t registered = 0;
    for (size_t i = 1; i < table.size(); i++) registered += table[i] != nullptr;
    if (!registered) return;

    // 0x4A35A0: sector 0, the objects in no sector, always there
    sectors_[0].used = true;
    sectors_[0].name = "sector 0";

    // 0x6028F0, first loop: the sectors (0x4A37C0; the grid and KD-tree classes aren't shipped)
    for (size_t i = 1; i < table.size(); i++) {
        if (!table[i]) continue;
        const LyN::World::Sector& s = *table[i];
        Sector& t = sectors_[i];
        t.used = true;
        t.index = u16(i);
        t.name = s.name;
        t.flags = s.flags;
        if (s.hierarchy != 0) LOG_WARN("sector %zu (%s): hierarchy %u not supported", i, s.name.c_str(), s.hierarchy);
    }

    // Second loop: visible lists (0x4A3810: not itself, not missing sectors), volumes, level
    // masks (vt+0x20, a byte), flags (vt+0x24 / +0x28)
    for (size_t i = 1; i < table.size(); i++) {
        if (!table[i]) continue;
        const LyN::World::Sector& s = *table[i];
        Sector& t = sectors_[i];
        for (u16 v : s.visible)
            if (v != i && v < table.size() && sectors_[v].used && v != 0) t.visible.push_back(v);
        for (u16 v : s.active)
            if (v < table.size() && sectors_[v].used) t.active.push_back(v);
        if (s.volumeType == 0) {  // 0x50DE20: the box as centre and half-size
            t.hasBox = true;
            t.center = (s.boxMin + s.boxMax) * 0.5f;
            t.half = s.boxMax - t.center;
        } else {
            LOG_WARN("sector %zu (%s): volume type %u not supported", i, s.name.c_str(), s.volumeType);
        }

        t.levelMask = u8(1u << (s.level & 0x1F));
        t.alwaysListed = (s.flags & LyN::World::SectorFlags::kAlwaysListed) != 0;

        // 0x4A30D0: the spatial tree takes the sectors from index 1 with a volume and without 0x40
        t.located = t.hasBox && !(s.flags & LyN::World::SectorFlags::kNotLocated);
        if (t.located) located_.push_back(u16(i));
    }

    tree_.clear();
    if (!located_.empty()) buildTree(located_);

    // Every loaded world's portals (0x601F70 -> vt+0x8C = 0x4A2E00)
    for (const LyN::World::World& w : worlds) {
        if (!w.sectors) continue;
        for (const LyN::World::Portal& src : w.sectors->portals) {
            Portal p;
            p.name = src.name;

            // 0x50BA70 -> 0xB72F10: vertices closer than 1e-4 to an earlier one are dropped
            for (const Gear::Vec3& v : src.vertices) {
                bool dup = false;
                for (const Gear::Vec3& u : p.vertices) dup |= Gear::length(v - u) < 1e-4f;
                if (!dup) p.vertices.push_back(v);
            }

            if (p.vertices.size() < 3) {
                LOG_WARN("portal %s: fewer than 3 distinct vertices", src.name.c_str());
                portals_.push_back(std::move(p));
                continue;
            }

            // The plane through the first three (0xB72850; the hull 0xB72F10 keeps the data's
            // winding for these convex quads), the vertices' average and farthest distance
            const std::array<f32, 4> plane = planeThrough(p.vertices[0], p.vertices[1], p.vertices[2]);
            p.normal = {plane[0], plane[1], plane[2]};
            p.d = plane[3];
            for (const Gear::Vec3& v : p.vertices) p.center += v;
            p.center = p.center * (1.0f / f32(p.vertices.size()));
            for (const Gear::Vec3& v : p.vertices) p.radius = std::max(p.radius, Gear::length(v - p.center));

            // 0x4A2C80: a is the sector on the positive side, found from the higher-level
            // sector's box centre (a's when the levels are equal)
            u16 a = u16(src.sector1), b = u16(src.sector2);
            if (a < 256 && b < 256 && a != 0 && b != 0 && sectors_[a].used && sectors_[b].used) {
                const Sector& sa = sectors_[a];
                const Sector& sb = sectors_[b];
                if (sa.levelMask < sb.levelMask ? sb.hasBox : sa.hasBox) {
                    const f32 dist = Gear::dot(p.normal, sa.levelMask < sb.levelMask ? sb.center : sa.center) + p.d;
                    const bool expected = sa.levelMask < sb.levelMask ? dist < 0 : dist > 0;
                    if (!expected && dist != 0) std::swap(a, b);
                }

                p.a = a;
                p.b = b;
                p.linked = true;
                const u32 index = u32(portals_.size());
                sectors_[a].portals.push_back({b, index});
                sectors_[b].portals.push_back({a, index});
            }

            portals_.push_back(std::move(p));
        }
    }

    size_t linked = 0;
    for (const Portal& p : portals_) linked += p.linked;
    LOG_INFO("sectors: %zu (%zu located), %zu portals (%zu linked)", registered, located_.size(), portals_.size(),
             linked);
}

size_t SectorSystem::sectorCount() const {
    size_t n = 0;
    for (size_t i = 1; i < sectors_.size(); i++) n += sectors_[i].used;
    return n;
}

SectorSystem::Found SectorSystem::applyQuery(Gear::Vec3 point, u32 max) const {
    for (f32 radius : {0.1f, 1.0f, 10.0f}) {
        WorldBox sphere;
        sphere.center = point;
        sphere.half = {radius, radius, radius};
        sphere.sphere = radius;
        Found found = boxQuery(sphere, 0xFF, 10);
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
    for (const Hit& h : hits) {
        const u8 l = sectors_[h.sector].levelMask;
        if (l > level) {
            if (h.full) {
                level = l;
                size_t kept = 0;  // std::erase_if: the lower ones go, the order stays
                for (size_t i = 0; i < out.size(); i++)
                    if (!(sectors_[out[i]].levelMask < level)) out[kept++] = out[i];
                out.resize(kept);
            }
        } else if (l != level) {
            continue;
        }

        if (out.size() < max) out.push_back(h.sector);
    }

    return out;
}

// 0x50CD70: the best of five split planes (normals x, y, x + y, y - x, z; each through the
// middle of the sectors' spans along it, 0x50C730) makes a node when it scores 4 or more, else a
// leaf. A sector goes in front when part of it is above the plane, behind when part is below.
i32 SectorSystem::buildTree(const std::vector<u16>& list) {
    auto span = [this](u16 s, const std::array<f32, 4>& p, f32& lo, f32& hi) {  // 0x50D0C0
        const Sector& t = sectors_[s];
        const f32 c = planeDistance(p, t.center);
        const f32 e = std::fabs(p[0]) * t.half.x + std::fabs(p[1]) * t.half.y + std::fabs(p[2]) * t.half.z;

        hi = c + e;
        lo = c - e;
    };

    static const Gear::Vec3 kNormals[5] = {{1, 0, 0}, {0, 1, 0}, {1, 1, 0}, {-1, 1, 0}, {0, 0, 1}};
    const size_t n = list.size();
    f32 bestScore = 0;
    std::array<f32, 4> best{};

    for (const Gear::Vec3& raw : kNormals) {
        const Gear::Vec3 nrm = Gear::normalize(raw);
        std::array<f32, 4> plane{nrm.x, nrm.y, nrm.z, 0};
        std::vector<f32> mins(n), maxs(n);

        for (size_t i = 0; i < n; i++) span(list[i], plane, mins[i], maxs[i]);
        std::sort(mins.begin(), mins.end());
        std::sort(maxs.begin(), maxs.end());
        const size_t half = n / 2;
        const f32 medMin = (n & 1) ? mins[half] : (mins[half - 1] + mins[half]) * 0.5f;
        const f32 medMax = (n & 1) ? maxs[half] : (maxs[half - 1] + maxs[half]) * 0.5f;
        const f32 split = (medMax + medMin) * 0.5f;

        plane[3] = -split;
        i32 below = i32(n) - 1;  // the last whose top is under the split
        while (below >= 0 && !(maxs[size_t(below)] < split)) below--;
        i32 above = 0;           // the first whose bottom is over it
        while (above < i32(n) && mins[size_t(above)] <= split) above++;
        const f32 score = f32(i32(n) + 1 + (below - above)) * 0.5f;
        if (bestScore < score) {
            bestScore = score;
            best = plane;
        }
    }

    const i32 index = i32(tree_.size());
    tree_.emplace_back();
    if (bestScore >= 4.0f) {
        tree_[size_t(index)].leaf = false;
        tree_[size_t(index)].plane = best;
        std::vector<u16> front, back;
        for (u16 s : list) {
            f32 lo, hi;
            span(s, best, lo, hi);
            if (hi > 0) front.push_back(s);
        }

        for (u16 s : list) {
            f32 lo, hi;
            span(s, best, lo, hi);
            if (lo < 0) back.push_back(s);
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
SectorSystem::Found SectorSystem::pointQuery(Gear::Vec3 p, u8 mask, u32 max) const {
    Hits hits;
    i32 node = tree_.empty() ? -1 : 0;
    while (node >= 0 && !tree_[size_t(node)].leaf) {
        const Node& n = tree_[size_t(node)];
        node = planeDistance(n.plane, p) < 0 ? n.back : n.front;
    }

    if (node < 0) return {};
    for (u16 s : tree_[size_t(node)].sectors) {
        const Sector& t = sectors_[s];
        if (!(mask & t.levelMask)) continue;
        const f32 d = std::max({std::fabs(t.center.x - p.x) - t.half.x, std::fabs(t.center.y - p.y) - t.half.y,
                                std::fabs(t.center.z - p.z) - t.half.z});
        if (d < 0) {
            if (hits.size() >= 2 * max) break;
            hits.push_back({s, true});
        }
    }

    return keepHighest(hits, max);
}

// 0x4A2AB0: the volume against a node's plane (a sphere by its radius, 0xB66750; a box by its
// axes' reach, 0xB70060), front first; in a leaf, the sectors not seen yet in this query that it
// overlaps.
void SectorSystem::boxQueryNode(i32 node, const WorldBox& box, u8 mask, u32 cap, Hits& hits, Visited& visited) const {
    if (node < 0) return;
    const Node& n = tree_[size_t(node)];
    if (!n.leaf) {
        const f32 c = planeDistance(n.plane, box.center);
        const Gear::Vec3 nrm{n.plane[0], n.plane[1], n.plane[2]};
        const f32 e = box.sphere >= 0 ? box.sphere
                      : box.oriented ? std::fabs(Gear::dot(nrm, box.axes[0])) + std::fabs(Gear::dot(nrm, box.axes[1])) +
                                           std::fabs(Gear::dot(nrm, box.axes[2]))
                                     : std::fabs(n.plane[0]) * box.half.x + std::fabs(n.plane[1]) * box.half.y +
                                           std::fabs(n.plane[2]) * box.half.z;

        if (c + e > 0) boxQueryNode(n.front, box, mask, cap, hits, visited);
        if (c - e < 0) boxQueryNode(n.back, box, mask, cap, hits, visited);
        return;
    }

    for (u16 s : n.sectors) {
        if (visited[s]) continue;
        const Sector& t = sectors_[s];
        if (!(mask & t.levelMask)) continue;
        visited[s] = 1;

        // 0x50D060 -> the volume's test against a box (sphere 0xB655D0, box 0xB6F050)
        const f32 tx = std::fabs(box.center.x - t.center.x) - t.half.x;
        const f32 ty = std::fabs(box.center.y - t.center.y) - t.half.y;
        const f32 tz = std::fabs(box.center.z - t.center.z) - t.half.z;
        const f32 lo = std::max({tx - box.half.x, ty - box.half.y, tz - box.half.z});
        const f32 hi = std::max({tx + box.half.x, ty + box.half.y, tz + box.half.z});

        if (lo < 0) {
            if (hits.size() >= cap) return;
            hits.push_back({s, hi <= 0});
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
    if (query) found = bv ? boxQuery(*bv, mask, 8) : pointQuery(point, mask, 8);
    if (outside) *outside = query && found.empty();

    // mpi16_SectoExceptionTab: a negative entry removes that sector, a positive one adds it when
    // a world registered it (+0x8750) and there's room
    for (u16 raw : exceptions) {
        const i32 e = i16(raw);
        if (e < 0) {
            auto it = std::find(found.begin(), found.end(), u16(-e));
            if (it != found.end()) found.erase(it);
        } else if (e > 0 && found.size() < 8 && e < 256 && sectors_[size_t(e)].used &&
                   std::find(found.begin(), found.end(), u16(e)) == found.end()) {
            found.push_back(u16(e));
        }
    }

    SectorList list;
    if (found.empty()) return list;  // sector 0
    list.count = u8(found.size());
    std::copy(found.begin(), found.end(), list.sector);

    return list;
}

// 0x47D990
void SectorSystem::traverse(const SectorCamera& cam, SectorView& out) const {
    out.everything = true;
    out.cameraSectors.clear();
    out.volumes.clear();
    out.pairs.clear();
    out.first.fill(-1);
    out.nearPlane = cam.frustum.planes.empty() ? std::array<f32, 4>{} : cam.frustum.planes[0];
    out.farDistance = cam.farDistance;
    if (empty()) return;

    // The sectors around the camera: those holding it, else those within 0.1 (a sphere, as a
    // box query). None: 0x47E0A0 hands every sector the whole frustum.
    Found start = pointQuery(cam.eye, 0xFF, 10);
    if (start.empty()) {
        start = boxQuery({cam.eye, {0.1f, 0.1f, 0.1f}, 0.1f}, 0xFF, 10);
        if (start.empty()) {
            // 0x47E0A0 visits every registered sector when the view has no starting sector;
            // 0x47D820 still tests each item's bounds against the full view volume. Treating
            // this as "everything visible" also kept off-frustum shadow casters.
            out.everything = false;
            out.volumes.push_back(cam.frustum);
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
        Found near = boxQuery({cam.eye, {0.05f, 0.05f, 0.05f}, 0.05f}, 0xFF, 10);
        size_t kept = 0;  // std::erase_if: those not above the level go, the order stays

        for (size_t i = 0; i < near.size(); i++)
            if (!(sectors_[near[i]].levelMask <= level)) near[kept++] = near[i];
        near.resize(kept);
        if (!near.empty()) start = near;
    }

    if (start.size() > kMaxStartSectors) start.resize(kMaxStartSectors);
    out.everything = false;
    out.cameraSectors.assign(start.begin(), start.end());
    out.volumes.push_back(cam.frustum);
    std::vector<u8> busy(portals_.size(), 0);

    // The occluders: copies for this view, listed per sector in registration order (the sector's +0xC array)
    OccluderPass pass;
    OccluderPass* occ = nullptr;
    if (cam.occlusion && !occluders_.empty()) {
        pass.work = occluders_;
        for (size_t s = 0; s < occluderSectors_.size(); s++)
            for (u32 index : occluderSectors_[s]) pass.bySector[s].push_back(&pass.work[index]);
        occ = &pass;
    }

    for (u16 s : start) traverseSector(s, 0, true, cam, out, busy, occ, {});
    traverseSector(0, 0, false, cam, out, busy, occ, {});  // sector 0 with the frustum, without its (empty) lists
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
void SectorSystem::traverseSector(u16 sector, u32 volume, bool followVisible, const SectorCamera& cam, SectorView& out,
                                  std::vector<u8>& busy, OccluderPass* occ, std::vector<Occluder*> carried) const {
    // The occluders first (0x4A1E60, 0x4A52E0): the list the parents carried, with this sector's
    // gathered in and pruned, handed on to the portals and the visible list
    std::vector<PlaneGroup> groups;
    if (occ && sector != 0) {
        occ->stamp++;
        if (occ->stamp == 0) occ->stamp = 1;
        const VolumePlanes vp{&out.volumes[volume].planes, out.volumes[volume].skip};
        groups =
            enterSector(*cam.occlusion, occ->bySector[sector],
                        !(sectors_[sector].flags & LyN::World::SectorFlags::kNoOccluders), vp, occ->stamp, carried);
    }

    if (out.pairs.size() < kMaxPairs) {
        out.pairs.push_back({sector, volume, out.first[sector], std::move(groups)});
        out.first[sector] = i32(out.pairs.size() - 1);
    }

    const Sector& s = sectors_[sector];
    for (const Sector::Link& l : s.portals) traversePortal(l.portal, volume, l.sector, cam, out, busy, occ, carried);
    if (!followVisible) return;
    for (u16 v : s.visible) {
        const Sector& t = sectors_[v];
        u32 next = volume;
        if (!t.alwaysListed && t.hasBox) {
            // The box against each plane (0x50D0C0): wholly outside one, skipped; wholly inside
            // one, that plane is dropped from the volume handed on
            const ViewVolume& vol = out.volumes[volume];
            u32 dropped = 0;
            bool outside = false;

            for (size_t i = 0; i < vol.planes.size() && !outside; i++) {
                const auto& p = vol.planes[i];
                const f32 c = planeDistance(p, t.center);
                const f32 e = std::fabs(p[0]) * t.half.x + std::fabs(p[1]) * t.half.y + std::fabs(p[2]) * t.half.z;

                if (c - e > 0)
                    outside = true;
                else if (c + e < 0)
                    dropped |= 1u << i;
            }

            if (outside) continue;
            if (dropped) {
                ViewVolume reduced;
                for (size_t i = 0; i < vol.planes.size(); i++) {
                    if (dropped & (1u << i)) continue;
                    reduced.planes.push_back(vol.planes[i]);
                    if (i < vol.skip) reduced.skip++;
                }

                out.volumes.push_back(std::move(reduced));
                next = u32(out.volumes.size() - 1);
            }
        }

        traverseSector(v, next, false, cam, out, busy, occ, carried);
    }
}

// 0x50BE40: a portal against a volume, by its bounding sphere and vertices, and against the far
// distance along the camera's near plane.
bool SectorSystem::portalInVolume(const Portal& p, const ViewVolume& v, const SectorView& out) const {
    for (const auto& pl : v.planes) {
        const f32 d = planeDistance(pl, p.center);
        if (d > p.radius) return false;
        if (d >= 0) {
            bool allOutside = true;
            for (const Gear::Vec3& vert : p.vertices) allOutside &= planeDistance(pl, vert) >= 0;
            if (allOutside) return false;
        }
    }

    const f32 e = -planeDistance(out.nearPlane, p.center) - out.farDistance;
    if (e <= p.radius) {
        if (e < 0) return true;
        for (const Gear::Vec3& vert : p.vertices)
            if (planeDistance(out.nearPlane, vert) < 0) return true;
    }

    return false;
}

// 0x50B800: from the side the camera is on, a portal into `dest` narrows the volume to the part
// of the portal inside it and traverses dest through that (0x50C0C0). Within the near distance
// of the portal it isn't tested against the volume, and within 0.001 (or from behind, within
// 0.1 of the quad) the whole portal is used.
void SectorSystem::traversePortal(u32 index, u32 volume, u16 dest, const SectorCamera& cam, SectorView& out,
                                  std::vector<u8>& busy, OccluderPass* occ,
                                  const std::vector<Occluder*>& carried) const {
    const Portal& p = portals_[index];
    if (!p.linked || busy[index]) return;
    const f32 dist = Gear::dot(p.normal, cam.eye) + p.d;
    bool near = false, whole = false;
    const bool reverse = p.a != dest;

    if (!reverse) {  // into the positive side: the camera must be behind the plane
        if (dist < 0) {
            near = -cam.nearDistance < dist;
            whole = near && -0.001f < dist;
        } else {
            if (distanceToPolygon(cam.eye, p.vertices) > 0.1f) return;
            near = whole = true;
        }
    } else {
        if (dist > 0) {
            near = dist < cam.nearDistance;
            whole = near && dist < 0.001f;
        } else {
            if (distanceToPolygon(cam.eye, p.vertices) > 0.1f) return;
            near = whole = true;
        }
    }

    if (!near && !portalInVolume(p, out.volumes[volume], out)) return;

    // The portal's polygon, clipped in two lists that keep their storage from portal to portal (the polygon is
    // used up before the sector behind the portal is traversed, so that traversal can take them again)
    thread_local std::vector<Gear::Vec3> clipA, clipB;
    std::vector<Gear::Vec3>* current = &clipA;
    std::vector<Gear::Vec3>* other = &clipB;

    current->assign(p.vertices.begin(), p.vertices.end());
    if (!whole) {
        const ViewVolume& vol = out.volumes[volume];  // 0xB72650, from the first clipping plane
        for (size_t i = vol.skip; i < vol.planes.size() && current->size() >= 3; i++) {
            clipPolygonInto(*current, vol.planes[i], *other);
            std::swap(current, other);
        }
    }

    std::vector<Gear::Vec3>& poly = *current;
    if (poly.size() < 3) return;

    // 0x50C0C0: a plane through the camera and each edge. The game winds the quad so that they
    // face out; the planes are turned to face away from the polygon's centre, which is the same.
    if (reverse) std::reverse(poly.begin(), poly.end());
    Gear::Vec3 centroid;
    for (const Gear::Vec3& v : poly) centroid += v;
    centroid = centroid * (1.0f / f32(poly.size()));
    ViewVolume next;
    next.planes.reserve(poly.size());
    for (size_t i = 0; i < poly.size(); i++) {
        const Gear::Vec3& prev = poly[(i + poly.size() - 1) % poly.size()];
        std::array<f32, 4> pl = planeThrough(prev, cam.eye, poly[i]);
        if (planeDistance(pl, centroid) > 0)
            for (f32& c : pl) c = -c;
        next.planes.push_back(pl);
    }

    out.volumes.push_back(std::move(next));
    busy[index] = 1;
    traverseSector(dest, u32(out.volumes.size() - 1), true, cam, out, busy, occ, carried);
    busy[index] = 0;
}

std::string SectorSystem::describe(const SectorView& view) const {
    if (empty()) return "";
    if (view.cameraSectors.empty()) {
        if (view.everything) return "no sector (all drawn)";
        return Gear::format("no sector · checks %zu sectors against frustum", sectorCount());
    }

    std::string s = "sector ";
    for (size_t i = 0; i < view.cameraSectors.size(); i++) {
        if (i) s += ", ";
        s += Gear::format("%s (%u)", name(view.cameraSectors[i]).c_str(), view.cameraSectors[i]);
    }

    return s + Gear::format(" · sees %zu of %zu", view.visibleSectors() - (view.first[0] >= 0 ? 1 : 0), sectorCount());
}

void SectorSystem::print() const {
    size_t leaves = 0, entries = 0;
    for (const Node& n : tree_) {
        leaves += n.leaf;
        entries += n.sectors.size();
    }

    std::printf("sector tree: %zu nodes, %zu leaves holding %zu entries\n", tree_.size(), leaves, entries);
    for (size_t i = 1; i < sectors_.size(); i++) {
        const Sector& s = sectors_[i];
        if (!s.used) continue;
        std::printf("sector %3zu %-32s flags %03X level mask %02X%s%s box %8.2f %8.2f %7.2f .. %8.2f %8.2f %7.2f\n", i,
                    s.name.c_str(), s.flags, s.levelMask, s.located ? "" : " (not located)",
                    s.alwaysListed ? " (always listed)" : "", s.center.x - s.half.x, s.center.y - s.half.y,
                    s.center.z - s.half.z, s.center.x + s.half.x, s.center.y + s.half.y, s.center.z + s.half.z);
        if (!s.visible.empty()) {
            std::printf("           visible:");
            for (u16 v : s.visible) std::printf(" %u", v);
            std::printf("\n");
        }

        if (!s.active.empty()) {
            std::printf("           active:");
            for (u16 v : s.active) std::printf(" %u", v);
            std::printf("\n");
        }

        for (const Sector::Link& l : s.portals) {
            const Portal& pt = portals_[l.portal];
            std::printf("           portal %-28s -> %u", pt.name.c_str(), l.sector);
            if (Gear::switchGet("ZD_SECTORS_VERTICES")) {  // the portal's polygon
                for (const Gear::Vec3& v : pt.vertices) std::printf(" (%.2f %.2f %.2f)", v.x, v.y, v.z);
            }

            std::printf("\n");
        }
    }
}

}  // namespace LyN::K3D
