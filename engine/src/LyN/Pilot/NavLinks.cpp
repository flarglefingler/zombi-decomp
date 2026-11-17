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

// NavLinks (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   NavLinks.cpp                    (no class of its own)
//   NavLinks.cpp       (no class of its own)
//   NavLinks.cpp               (no class of its own)

namespace LyN::Pilot {

namespace {

// CRC-32 (the reflected 0xEDB88320 polynomial, 0x59EEB0 with seed 0)
u32 crc32(const u8* data, size_t n) {
    u32 c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }

    return ~c;
}

// 0x406250: a coordinate × 100 (pow(10, 2)), its integer part; a fraction beyond 0.99 rounds the
// part away from zero; the integer by truncation
i32 scaled(f32 f) {
    const f32 scale = 100.0f;
    double whole = 0;
    const double frac = std::modf(double(scale * f), &whole);
    f32 r = f32(whole);

    if (1.0f - scale * 0.0001f < std::fabs(f32(frac))) r = f32((0.0 < f32(frac) ? 1 : 0) * 2 - 1) + r;
    return i32(r);
}

// 0x406220 (qsort's comparison of two points)
int compare(const i32* a, const i32* b) { return ((((a[0] - b[0]) * 10 - b[1]) + a[1]) * 10 - b[2]) + a[2]; }

template <class T>
void put(std::vector<u8>& out, T v) {
    u8 b[sizeof(T)];
    std::memcpy(b, &v, sizeof(T));
    out.insert(out.end(), b, b + sizeof(T));
}

}  // namespace

u32 navLinkHash(const NavLinkKey& key) {
    // 0x406370: the points' integers (a point link has two; the rest are zero)
    i32 p[4][3] = {};
    const int used = key.kind == 1 ? 4 : 2;
    for (int i = 0; i < used; i++) {
        p[i][0] = scaled(key.point[i].x);
        p[i][1] = scaled(key.point[i].y);
        p[i][2] = scaled(key.point[i].z);
    }

    // 0x406530: qsort(…, 4, 12, 0x406220); four elements go through the CRT's short sort: the
    // greatest moved to the end, repeatedly
    for (int hi = 3; hi > 0; hi--) {
        int max = 0;
        for (int i = 1; i <= hi; i++)
            if (compare(p[i], p[max]) > 0) max = i;
        if (max != hi)
            for (int k = 0; k < 3; k++) std::swap(p[max][k], p[hi][k]);
    }

    // 0x406440: the points, the type (8 bytes), the kind, the one-way flag, the layer, then the
    // meshes' two words each
    std::vector<u8> bytes;
    for (const auto& pt : p)
        for (i32 v : pt) put(bytes, v);
    put(bytes, key.typeLo);
    put(bytes, key.typeHi);
    put(bytes, key.kind);
    put(bytes, u8(key.oneWay ? 1 : 0));
    put(bytes, key.layer);
    const u32 w18[2] = {u32(key.mesh[0] ? key.mesh[0]->actorId() : 0), u32(key.mesh[1] ? key.mesh[1]->actorId() : 0)};
    const u32 w24[2] = {key.mesh[0] ? key.mesh[0]->word118() : 0, key.mesh[1] ? key.mesh[1]->word118() : 0};
    put(bytes, w18[0]);
    put(bytes, w18[1]);
    put(bytes, w24[0]);
    put(bytes, w24[1]);

    return crc32(bytes.data(), bytes.size());
}

bool GlobalNavLinksManager::add(std::unique_ptr<NavLink> link) {
    // 0x41C150 (both meshes present; [I] the pending map, +0x48, for a link one of whose meshes is
    // missing isn't reproduced: the links are made once the level's meshes are loaded)
    if (links_.count(link->id)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9005, "Link [0x%016llX] already registered",
                       (unsigned long long)link->id);
        return false;
    }

    NavLink* l = link.get();
    links_[l->id] = std::move(link);
    clients_[l->layer & 7][l->clientId].push_back(l);  // 0x41DD50

    // 0x41D610: the triangles' lists (keyed by the triangle's low half)
    MeshLinks& m0 = meshes_[u16(l->side[0].tri >> 16)];
    m0.all[u16(l->side[0].tri)].push_back(l);
    m0.departures[u16(l->side[0].tri)].push_back(l);
    MeshLinks& m1 = meshes_[u16(l->side[1].tri >> 16)];
    m1.all[u16(l->side[1].tri)].push_back(l);
    if (!(l->flags & 1)) m1.departures[u16(l->side[1].tri)].push_back(l);

    return true;
}

void GlobalNavLinksManager::detach(NavLink* link) {
    // 0x41D4A0: every occurrence erased, the others' order kept (0x41E2C0); a list left empty goes
    for (int s = 0; s < 2; s++) {
        const auto mi = meshes_.find(u16(link->side[s].tri >> 16));
        if (mi == meshes_.end()) continue;
        for (auto* lists : {&mi->second.departures, &mi->second.all}) {
            const auto ti = lists->find(u16(link->side[s].tri));
            if (ti == lists->end()) continue;
            std::vector<NavLink*>& v = ti->second;
            v.erase(std::remove(v.begin(), v.end(), link), v.end());
            if (v.empty()) lists->erase(ti);
        }

        if (mi->second.departures.empty() && mi->second.all.empty()) meshes_.erase(mi);
    }
}

bool GlobalNavLinksManager::removeClient(u8 layer, u64 clientId) {
    // 0x41C660
    auto& clients = clients_[layer & 7];
    const auto it = clients.find(clientId);
    if (it == clients.end() || it->second.empty()) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9006, "Links not found");
        if (it != clients.end()) clients.erase(it);
        return false;
    }

    for (NavLink* l : it->second) {
        detach(l);
        links_.erase(l->id);
    }

    clients.erase(it);
    return true;
}

NavLink* GlobalNavLinksManager::find(u64 id) const {
    const auto it = links_.find(id);
    return it == links_.end() ? nullptr : it->second.get();
}

const std::vector<NavLink*>* GlobalNavLinksManager::byClient(u8 layer, u64 clientId) const {
    const auto& clients = clients_[layer & 7];
    const auto it = clients.find(clientId);
    return it == clients.end() || it->second.empty() ? nullptr : &it->second;
}

const std::vector<NavLink*>* GlobalNavLinksManager::departures(u16 meshIndex, u16 tri) const {
    const auto mi = meshes_.find(meshIndex);
    if (mi == meshes_.end()) return nullptr;
    const auto ti = mi->second.departures.find(tri);
    return ti == mi->second.departures.end() ? nullptr : &ti->second;
}

// NavMeshManager's navlinks (vt+0x7C..0xA0): a link's ends located and the link registered with the
// GlobalNavLinksManager (the builder 0x4339F0: 0x433B90 → 0x44C7C0, 0x433CB0; the id 0x40EB20).
// docs/formats/nav.md 3.7.
bool NavMeshManager::linkAdd(const NavLinkDesc& desc, bool allowNear) {
    // 0x40E910 → 0x433B90 (a point link: 0x44C7C0's record, then 0x433CB0)
    if (!links_) return false;
    if (desc.kind != 0) {
        // 0x433B90 → 0x44CA90: a segment link's sub-links (edge_link_builder.cpp), each registered
        // as 0x40EA00 does (0x40EB20: its id is the hash it carries over the meshes' indices)
        std::vector<std::unique_ptr<NavLink>> made;

        // (ZD_NAV_NO_SEGMENT_LINKS, a diagnostic: the segment links left out, to compare a path or a
        // sound with and without them)
        if (Gear::switchGet("ZD_NAV_NO_SEGMENT_LINKS")) return false;
        if (!EdgeLinkBuilder(*this).build(desc, &made)) return false;
        for (auto& link : made) links_->add(std::move(link));  // 0x41C150 (a refusal isn't reported)

        return true;
    }

    auto link = std::make_unique<NavLink>();
    for (int i = 0; i < 2; i++) {
        PathEndpoint e = desc.ends[size_t(i)];
        e.layer = desc.layer;
        NavIndex idx;
        if (!locate(e, &idx, allowNear)) {  // vt+0xB8 (0x40D810)
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9001,
                           "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) %s not found", (unsigned long long)desc.clientId,
                           double(e.pos.x), double(e.pos.y), double(e.pos.z), i == 0 ? "Source" : "Destination");
            return false;
        }

        link->side[i].p0 = idx.posLocal;  // 0x403D00
        link->side[i].p1 = {};
        link->side[i].tri = idx.tri;
    }

    link->typeLo = desc.typeLo;
    link->typeHi = desc.typeHi;
    link->clientId = desc.clientId;
    link->kind = desc.kind;
    link->state = desc.state;
    link->layer = desc.layer;
    link->flags = u8(2 | (desc.oneWay ? 1 : 0));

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
    const u32 meshes = (u32(link->side[0].tri >> 16) << 16) | u32(link->side[1].tri >> 16);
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
    const std::vector<NavLink*>* v = links_ ? links_->byClient(layer, clientId) : nullptr;
    if (!v) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9007, "NavLinks not found.");
        return false;
    }

    for (NavLink* l : *v) l->state = state;
    return true;
}

const NavLink* NavMeshManager::linkFind(u64 id) const { return links_ ? links_->find(id) : nullptr; }

const std::vector<NavLink*>* NavMeshManager::linksOf(u8 layer, u64 clientId) const {
    return links_ ? links_->byClient(layer, clientId) : nullptr;
}

}  // namespace LyN::Pilot
