#include "Pilot/NavLinks.h"

#include <cmath>
#include <cstring>
#include <vector>
#include <algorithm>
#include <array>
#include <cstdlib>

#include "Pilot/NavMesh.h"
#include "Gear/Logging/Log.h"
#include "Pilot/EdgeLinkBuilder.h"
#include "Pilot/NavMeshManager.h"
#include "Gear/Logging/DebugSwitches.h"

// NavLinks (source): the navlinks' Pilot id and the registry that keeps the links.
//   navLinkHash                   the CRC-32 of a link's key (the low word of its Pilot id)
//   GlobalNavLinksManager         the registry: add, find, remove by client, the lists by client and by triangle
//   NavMeshManager::link*         the NavMeshManager's side of the links: locate the ends, make the id, register
// Was: nav_link_id.cpp (the key's hash), global_nav_links_manager.cpp (the registry) and nav_link_builder.cpp (the
// NavMeshManager's link building, which is a part of NavMeshManager's members).

namespace LyN::Pilot {

namespace {

// CRC-32 (the reflected 0xEDB88320 polynomial, 0x59EEB0 with seed 0)
constexpr u32 kCrcPolynomial = 0xEDB88320u;  // the reflected CRC-32 polynomial
constexpr u32 kCrcSeed = 0xFFFFFFFFu;        // the register's start value (and the final complement's mask)
constexpr int kBitsPerByte = 8;

u32 crc32(const u8* data, size_t size) {
    u32 crc = kCrcSeed;
    for (size_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int k = 0; k < kBitsPerByte; k++) {
            crc = (crc >> 1) ^ (kCrcPolynomial & (0u - (crc & 1u)));
        }
    }

    return ~crc;
}

// 0x406250: a coordinate × 100 (pow(10, 2)), its integer part; a fraction beyond 0.99 rounds the
// part away from zero; the integer by truncation
i32 scaled(f32 coordinate) {
    const f32 scale = 100.0f;
    double whole = 0;
    const double fraction = std::modf(double(scale * coordinate), &whole);
    f32 rounded = f32(whole);

    if (1.0f - scale * 0.0001f < std::fabs(f32(fraction))) {
        rounded = f32((0.0 < f32(fraction) ? 1 : 0) * 2 - 1) + rounded;
    }

    return i32(rounded);
}

// 0x406220 (qsort's comparison of two points)
int compare(const i32* first, const i32* second) {
    return ((((first[0] - second[0]) * 10 - second[1]) + first[1]) * 10 - second[2]) + first[2];
}

template <class T>
void put(std::vector<u8>& out, T value) {
    u8 raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    out.insert(out.end(), raw, raw + sizeof(T));
}

// The key's points: a point link (kind 0) has two, a segment link (kind 1) four, each three integers
constexpr u32 kSegmentLinkKind = 1;
constexpr int kKeyPointCount = 4;
constexpr int kPointLinkPoints = 2;
constexpr int kSegmentLinkPoints = 4;
constexpr int kPointCoordinates = 3;

// A Pilot id's high word is the two meshes' indices: a triangle id's high half is its mesh index
constexpr int kMeshIndexShift = 16;

// A NavLink's flags (+0x25)
constexpr u8 kLinkOneWay = 1;  // bit 0: side 0 to side 1 only
constexpr u8 kLinkActive = 2;  // bit 1: active (the constructor's)

// The codes of the warnings the exe logs (Gear::logCoded, tag "Pilot")
constexpr int kLogLinkNotFound = 9001;           // "Navlink [...] (x, y, z) Source/Destination not found"
constexpr int kLogLinkAlreadyRegistered = 9005;  // "Link [...] already registered"
constexpr int kLogLinksNotFound = 9006;          // "Links not found"
constexpr int kLogNavLinksNotFound = 9007;       // "NavLinks not found."

}  // namespace

u32 navLinkHash(const NavLinkKey& key) {
    // 0x406370: the points' integers (a point link has two; the rest are zero)
    i32 points[kKeyPointCount][kPointCoordinates] = {};
    const int used = key.kind == kSegmentLinkKind ? kSegmentLinkPoints : kPointLinkPoints;
    for (int i = 0; i < used; i++) {
        points[i][0] = scaled(key.point[i].x);
        points[i][1] = scaled(key.point[i].y);
        points[i][2] = scaled(key.point[i].z);
    }

    // 0x406530: qsort(…, 4, 12, 0x406220); four elements go through the CRT's short sort: the
    // greatest moved to the end, repeatedly
    for (int last = kKeyPointCount - 1; last > 0; last--) {
        int greatest = 0;
        for (int i = 1; i <= last; i++) {
            if (compare(points[i], points[greatest]) > 0) {
                greatest = i;
            }
        }

        if (greatest != last) {
            for (int k = 0; k < kPointCoordinates; k++) {
                std::swap(points[greatest][k], points[last][k]);
            }
        }
    }

    // 0x406440: the points, the type (8 bytes), the kind, the one-way flag, the layer, then the
    // meshes' two words each
    std::vector<u8> bytes;
    for (const auto& point : points) {
        for (i32 coordinate : point) {
            put(bytes, coordinate);
        }
    }

    put(bytes, key.typeLo);
    put(bytes, key.typeHi);
    put(bytes, key.kind);
    put(bytes, u8(key.oneWay ? 1 : 0));
    put(bytes, key.layer);

    // vt+0x18 (the actor id) and vt+0x24 (+0x118) of each side's mesh
    const u32 actorIds[2] = {u32(key.mesh[0] ? key.mesh[0]->actorId() : 0),
                             u32(key.mesh[1] ? key.mesh[1]->actorId() : 0)};
    const u32 words118[2] = {key.mesh[0] ? key.mesh[0]->word118() : 0, key.mesh[1] ? key.mesh[1]->word118() : 0};

    put(bytes, actorIds[0]);
    put(bytes, actorIds[1]);
    put(bytes, words118[0]);
    put(bytes, words118[1]);

    return crc32(bytes.data(), bytes.size());
}

bool GlobalNavLinksManager::add(std::unique_ptr<NavLink> link) {
    // 0x41C150 (both meshes present; [I] the pending map, +0x48, for a link one of whose meshes is
    // missing isn't reproduced: the links are made once the level's meshes are loaded)
    if (links_.count(link->id)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogLinkAlreadyRegistered,
                       "Link [0x%016llX] already registered", (unsigned long long)link->id);
        return false;
    }

    NavLink* registered = link.get();
    links_[registered->id] = std::move(link);
    clients_[registered->layer & kLayerMask][registered->clientId].push_back(registered);  // 0x41DD50

    // 0x41D610: the triangles' lists (keyed by the triangle's low half)
    MeshLinks& side0Lists = meshes_[u16(registered->side[0].tri >> kMeshIndexShift)];
    side0Lists.all[u16(registered->side[0].tri)].push_back(registered);
    side0Lists.departures[u16(registered->side[0].tri)].push_back(registered);

    MeshLinks& side1Lists = meshes_[u16(registered->side[1].tri >> kMeshIndexShift)];
    side1Lists.all[u16(registered->side[1].tri)].push_back(registered);
    if (!(registered->flags & kLinkOneWay)) {
        side1Lists.departures[u16(registered->side[1].tri)].push_back(registered);
    }

    return true;
}

void GlobalNavLinksManager::detach(NavLink* link) {
    // 0x41D4A0: every occurrence erased, the others' order kept (0x41E2C0); a list left empty goes
    for (int side = 0; side < 2; side++) {
        const auto meshIt = meshes_.find(u16(link->side[side].tri >> kMeshIndexShift));
        if (meshIt == meshes_.end()) {
            continue;
        }

        for (auto* lists : {&meshIt->second.departures, &meshIt->second.all}) {
            const auto triangleIt = lists->find(u16(link->side[side].tri));
            if (triangleIt == lists->end()) {
                continue;
            }

            std::vector<NavLink*>& list = triangleIt->second;
            list.erase(std::remove(list.begin(), list.end(), link), list.end());
            if (list.empty()) {
                lists->erase(triangleIt);
            }
        }

        if (meshIt->second.departures.empty() && meshIt->second.all.empty()) {
            meshes_.erase(meshIt);
        }
    }
}

bool GlobalNavLinksManager::removeClient(u8 layer, u64 clientId) {
    // 0x41C660
    auto& clients = clients_[layer & kLayerMask];
    const auto it = clients.find(clientId);
    if (it == clients.end() || it->second.empty()) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogLinksNotFound, "Links not found");
        if (it != clients.end()) {
            clients.erase(it);
        }

        return false;
    }

    for (NavLink* link : it->second) {
        detach(link);
        links_.erase(link->id);
    }

    clients.erase(it);
    return true;
}

NavLink* GlobalNavLinksManager::find(u64 id) const {
    const auto it = links_.find(id);
    return it == links_.end() ? nullptr : it->second.get();
}

const std::vector<NavLink*>* GlobalNavLinksManager::byClient(u8 layer, u64 clientId) const {
    const auto& clients = clients_[layer & kLayerMask];
    const auto it = clients.find(clientId);
    return it == clients.end() || it->second.empty() ? nullptr : &it->second;
}

const std::vector<NavLink*>* GlobalNavLinksManager::departures(u16 meshIndex, u16 triangle) const {
    const auto meshIt = meshes_.find(meshIndex);
    if (meshIt == meshes_.end()) {
        return nullptr;
    }

    const auto triangleIt = meshIt->second.departures.find(triangle);
    return triangleIt == meshIt->second.departures.end() ? nullptr : &triangleIt->second;
}

// NavMeshManager's navlinks (vt+0x7C..0xA0): a link's ends located and the link registered with the
// GlobalNavLinksManager (the builder 0x4339F0: 0x433B90 → 0x44C7C0, 0x433CB0; the id 0x40EB20).
// docs/formats/nav.md 3.7.
bool NavMeshManager::linkAdd(const NavLinkDesc& desc, bool allowNear) {
    // 0x40E910 → 0x433B90 (a point link: 0x44C7C0's record, then 0x433CB0)
    if (!links_) {
        return false;
    }

    if (desc.kind != 0) {
        // 0x433B90 → 0x44CA90: a segment link's sub-links (edge_link_builder.cpp), each registered
        // as 0x40EA00 does (0x40EB20: its id is the hash it carries over the meshes' indices)
        std::vector<std::unique_ptr<NavLink>> made;

        // (ZD_NAV_NO_SEGMENT_LINKS, a diagnostic: the segment links left out, to compare a path or a
        // sound with and without them)
        if (Gear::switchGet("ZD_NAV_NO_SEGMENT_LINKS")) {
            return false;
        }

        if (!EdgeLinkBuilder(*this).build(desc, &made)) {
            return false;
        }

        for (auto& link : made) {
            links_->add(std::move(link));  // 0x41C150 (a refusal isn't reported)
        }

        return true;
    }

    auto link = std::make_unique<NavLink>();
    for (int i = 0; i < 2; i++) {
        PathEndpoint endpoint = desc.ends[size_t(i)];
        endpoint.layer = desc.layer;
        NavIndex located;
        if (!locate(endpoint, &located, allowNear)) {  // vt+0xB8 (0x40D810)
            Gear::logCoded("Pilot", Gear::Severity::Warning, kLogLinkNotFound,
                           "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) %s not found", (unsigned long long)desc.clientId,
                           double(endpoint.pos.x), double(endpoint.pos.y), double(endpoint.pos.z),
                           i == 0 ? "Source" : "Destination");

            return false;
        }

        link->side[i].p0 = located.posLocal;  // 0x403D00
        link->side[i].p1 = {};
        link->side[i].tri = located.tri;
    }

    link->typeLo = desc.typeLo;
    link->typeHi = desc.typeHi;
    link->clientId = desc.clientId;
    link->kind = desc.kind;
    link->state = desc.state;
    link->layer = desc.layer;
    link->flags = u8(kLinkActive | (desc.oneWay ? kLinkOneWay : 0));

    // 0x40EB20: the Pilot id: the two meshes' indices over the hash of the link's key (0x406370..
    // 0x406530: NavLinks.cpp)
    NavLinkKey key;
    key.mesh[0] = meshOf(link->side[0].tri);
    key.mesh[1] = meshOf(link->side[1].tri);
    key.point[0] = link->side[0].p0;
    key.point[1] = link->side[1].p0;
    key.point[2] = link->side[0].p1;
    key.point[3] = link->side[1].p1;
    key.typeLo = link->typeLo;
    key.typeHi = link->typeHi;
    key.kind = link->kind;
    key.oneWay = desc.oneWay;
    key.layer = link->layer;

    const u32 meshes =
        (u32(link->side[0].tri >> kMeshIndexShift) << kMeshIndexShift) | u32(link->side[1].tri >> kMeshIndexShift);
    link->id = (u64(meshes) << 32) | navLinkHash(key);
    links_->add(std::move(link));  // 0x41C150 (a refusal isn't reported: known-bugs.md #69)

    return true;
}

bool NavMeshManager::linkRemove(u8 layer, u64 clientId) {
    // 0x40EE00 → 0x41C660
    return links_ && links_->removeClient(layer, clientId);
}

bool NavMeshManager::linkStateSet(u8 layer, u64 clientId, u32 state) {
    // 0x40F140
    const std::vector<NavLink*>* clientLinks = links_ ? links_->byClient(layer, clientId) : nullptr;
    if (!clientLinks) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogNavLinksNotFound, "NavLinks not found.");
        return false;
    }

    for (NavLink* link : *clientLinks) {
        link->state = state;
    }

    return true;
}

const NavLink* NavMeshManager::linkFind(u64 id) const { return links_ ? links_->find(id) : nullptr; }

const std::vector<NavLink*>* NavMeshManager::linksOf(u8 layer, u64 clientId) const {
    return links_ ? links_->byClient(layer, clientId) : nullptr;
}

}  // namespace LyN::Pilot
