// NavMeshManager's navlinks (vt+0x7C..0xA0): a link's ends located and the link registered with the
// GlobalNavLinksManager (the builder 0x4339F0: 0x433B90 → 0x44C7C0, 0x433CB0; the id 0x40EB20).
// docs/formats/nav.md 3.7.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Pilot/EdgeLinkBuilder.h"
#include "Pilot/nav_link_id.h"
#include "Pilot/NavMeshManager.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::Pilot {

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
    // 0x406530: nav_link_id.cpp)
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
