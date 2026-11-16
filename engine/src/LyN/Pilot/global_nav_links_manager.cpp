#include "Pilot/global_nav_links_manager.h"

#include <algorithm>

#include "Gear/Logging/Log.h"

namespace LyN::Pilot {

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

}  // namespace LyN::Pilot
