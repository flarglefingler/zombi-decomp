#include "navigation/implementation.h"

#include <algorithm>

#include "navigation/path.h"

namespace navigation {

Implementation::Implementation() : pathfinder_(meshes_) {}
Implementation::~Implementation() = default;

zd_Path* Implementation::zd_PathNew() {
    // 0xB9C500: a path object, kept in the list (0xB98DD0)
    paths_.push_back(std::make_unique<Path>(*this));
    return paths_.back().get();
}

void Implementation::release(Path* path) {
    const auto it = std::find_if(paths_.begin(), paths_.end(), [path](const auto& p) { return p.get() == path; });
    if (it != paths_.end()) paths_.erase(it);
}

bool Implementation::zd_LinkCreate(const zd_LinkDescriptor* desc) {
    // 0xB9A580 → 0xB9A5F0 (the descriptor's two sides into Pilot's, NavMeshManager vt+0x7C)
    return links_.add(*desc);
}

bool Implementation::zd_LinkRemove(u64 id) { return links_.remove(id); }  // 0xB9D4C0

bool Implementation::zd_LinkInfoGet(u64 id, zd_LinkInfo* out) {
    // 0xB9C380. [I] The Pilot link's +0x18, +8 and +0x25 and its layer are read from the
    // descriptor: the kind, the type, the one-way flag, the layer
    pilot::GlobalNavLinksManager::Link* l = links_.find(id);
    if (!l) return false;
    out->id = id;
    out->unknown8 = l->desc.kind;
    out->type = l->desc.type;
    out->flag10 = l->desc.uniDirectional & 1;
    out->enabled = (l->state & 1) != 0;
    out->layer = l->desc.layer;
    return true;
}

bool Implementation::zd_LinkEnable(u64 id, bool on) {
    // 0xB9AEB0: the state's bit 0 (NavMeshManager vt+0x94)
    pilot::GlobalNavLinksManager::Link* l = links_.find(id);
    if (!l) return false;
    const u32 low = on ? ((l->state & 0xFFFF) | 1) : (l->state & 0xFFFE);
    l->state = (l->state & 0xFFFF0000) | low;
    return true;
}

bool Implementation::zd_LinkStateSet(u64 id, u16 state) {
    // 0xB9D600
    pilot::GlobalNavLinksManager::Link* l = links_.find(id);
    if (!l) return false;
    l->state = (l->state & 0xFFFF) | (u32(state) << 16);
    return true;
}

bool Implementation::zd_LinkStateGet(u64 id, u16* state) {
    // 0xB9C580
    pilot::GlobalNavLinksManager::Link* l = links_.find(id);
    if (!l) return false;
    *state = u16(l->state >> 16);
    return true;
}

}  // namespace navigation
