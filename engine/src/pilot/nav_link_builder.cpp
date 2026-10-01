// NavMeshManager's navlinks (vt+0x7C..0xA0): a link's ends located and the link registered with the
// GlobalNavLinksManager (the builder 0x4339F0: 0x433B90 → 0x44C7C0, 0x433CB0; the id 0x40EB20).
// docs/formats/nav.md 3.7.
#include <algorithm>
#include <array>
#include <cstring>

#include "core/log.h"
#include "pilot/nav_mesh_manager.h"

namespace pilot {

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

template <class T>
void put(std::vector<u8>& out, T v) {
    u8 b[sizeof(T)];
    std::memcpy(b, &v, sizeof(T));
    out.insert(out.end(), b, b + sizeof(T));
}

}  // namespace

bool NavMeshManager::linkAdd(const NavLinkDesc& desc, bool allowNear) {
    // 0x40E910 → 0x433B90 (a point link: 0x44C7C0's record, then 0x433CB0)
    if (!links_) return false;
    if (desc.kind != 0) {
        // [I] A segment link (kind 1, 0x44CA90's sub-links along the segments) isn't reproduced:
        // the data's are all on the sound layer (7), which nothing searches
        LOG_WARN("Pilot: segment navlink [0x%016llX] not made", (unsigned long long)desc.clientId);
        return false;
    }
    auto link = std::make_unique<NavLink>();
    for (int i = 0; i < 2; i++) {
        PathEndpoint e = desc.ends[size_t(i)];
        e.layer = desc.layer;
        NavIndex idx;
        if (!locate(e, &idx, allowNear)) {  // vt+0xB8 (0x40D810)
            LOG_WARN("Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) %s not found", (unsigned long long)desc.clientId,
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
    // 0x40EB20: the Pilot id, the two meshes' indices over the CRC32 of the link's key (0x406370:
    // the meshes, its four points × 100 truncated and sorted, its type, kind, one-way flag and
    // layer, 0x406440's 78 bytes). [I] The key's byte order isn't traced: only the id's value
    // differs, which nothing reads but the refusal of a link identical to a registered one
    std::array<std::array<i32, 3>, 4> pts{};
    for (int i = 0; i < 2; i++) {
        const Vec4& a = link->side[i].p0;
        const Vec4& b = link->side[i].p1;
        pts[size_t(i * 2)] = {i32(a.x * 100.0f), i32(a.y * 100.0f), i32(a.z * 100.0f)};
        pts[size_t(i * 2 + 1)] = {i32(b.x * 100.0f), i32(b.y * 100.0f), i32(b.z * 100.0f)};
    }
    std::sort(pts.begin(), pts.end());
    std::vector<u8> key;
    const NavMesh* m0 = meshOf(link->side[0].tri);
    const NavMesh* m1 = meshOf(link->side[1].tri);
    put(key, m0 ? m0->id() : u64(0));
    put(key, m1 ? m1->id() : u64(0));
    for (const auto& p : pts)
        for (i32 v : p) put(key, v);
    put(key, link->typeLo);
    put(key, link->typeHi);
    put(key, link->kind);
    put(key, u8(desc.oneWay ? 1 : 0));
    put(key, link->layer);
    const u32 meshes = (u32(link->side[0].tri >> 16) << 16) | u32(link->side[1].tri >> 16);
    link->id = (u64(meshes) << 32) | crc32(key.data(), key.size());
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
        LOG_WARN("NavLinks not found.");
        return false;
    }
    for (NavLink* l : *v) l->state = state;
    return true;
}

const NavLink* NavMeshManager::linkFind(u64 id) const { return links_ ? links_->find(id) : nullptr; }

const std::vector<NavLink*>* NavMeshManager::linksOf(u8 layer, u64 clientId) const {
    return links_ ? links_->byClient(layer, clientId) : nullptr;
}

}  // namespace pilot
