#include "Navigation/Implementation.h"

#include <algorithm>

#include "Navigation/Path.h"
#include "Resource/ResourceContainer.h"

// Implementation (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Implementation.cpp                 (no class of its own)
//   EditorImplementation.cpp           (no class of its own)

namespace LyN::Navigation {

Implementation::Implementation() : pathfinder_(meshes_) {
    meshes_.linksSet(&links_);
    meshes_.actorsSet(&actors_);
}

Implementation::~Implementation() = default;

::navigation::Path* Implementation::pathNew() {
    // 0xB9C500: a path object, kept in the list (0xB98DD0)
    paths_.push_back(std::make_unique<PathImplementation>(*this));
    return paths_.back().get();
}

void Implementation::release(PathImplementation* path) {
    const auto it = std::find_if(paths_.begin(), paths_.end(), [path](const auto& p) { return p.get() == path; });
    if (it != paths_.end()) paths_.erase(it);
}

bool Implementation::linkMake(const ::navigation::LinkDescriptor& desc) {
    // 0xB9A5F0: the descriptor's ends as Pilot's endpoints (0x401510's defaults: the 2 m ray from
    // 1 m above, the 0.5 m near search, no hint), each searched for along its normal reversed, on
    // its surface and the link's layer; a segment link's second points after each; the link
    // enabled (state 1); NavMeshManager vt+0x7C with the near search; the layer kept by client id
    LyN::Pilot::NavLinkDesc pd;
    size_t k = 0;
    for (const ::navigation::LinkDescriptor::Extremity& x : desc.extremities) {
        LyN::Pilot::PathEndpoint& e = pd.ends[k];
        e.pos = {x.position.x, x.position.y, x.position.z, 0.0f};
        e.dir = {-x.normal.x, -x.normal.y, -x.normal.z, 0.0f};  // each lane's sign flipped
        e.surface = x.surfaceType;
        e.layer = desc.layer;
        if (desc.kind == 1) {
            pd.ends[k + 1] = e;  // 0x403880
            pd.ends[k + 1].pos = {x.position2.x, x.position2.y, x.position2.z, 0.0f};
            k++;
        }

        k++;
    }

    pd.kind = desc.kind;
    pd.typeLo = desc.type;
    pd.typeHi = 0;
    pd.oneWay = desc.uniDirectional != 0;
    pd.clientId = desc.id;
    pd.layer = desc.layer;
    pd.state = 1;  // (the constructor's −1, then 0xB9A93A)
    if (!meshes_.linkAdd(pd, true)) return false;
    layerOf_[desc.id] = desc.layer;  // +0x30 (0xB99CC0)

    return true;
}

bool Implementation::linkCreate(const ::navigation::LinkDescriptor* desc) {
    // 0xB9A580: 0xB9A5F0, and the id kept in the created set (+8, 0xB995C0)
    if (!linkMake(*desc)) return false;
    created_.insert(desc->id);
    return true;
}

bool Implementation::linkRemove(u64 id) {
    // 0xB9D4C0
    created_.erase(id);
    const auto it = layerOf_.find(id);
    if (it == layerOf_.end()) return false;
    meshes_.linkRemove(it->second, id);  // vt+0x84
    layerOf_.erase(it);

    return true;
}

const LyN::Pilot::NavLink* Implementation::firstLink(u64 id, u8* layer) const {
    // Every call by client id: its layer (+0x30), then its links on it (vt+0xA0), the first of them
    const auto it = layerOf_.find(id);
    if (it == layerOf_.end()) return nullptr;
    const std::vector<LyN::Pilot::NavLink*>* v = meshes_.linksOf(it->second, id);
    if (!v || v->empty()) return nullptr;
    if (layer) *layer = it->second;

    return v->front();
}

bool Implementation::linkInfoGet(u64 id, ::navigation::LinkInfo* out) {
    // 0xB9C380
    const LyN::Pilot::NavLink* l = firstLink(id, nullptr);
    if (!l) return false;
    out->id = id;
    out->unknown8 = l->kind;   // +0x18
    out->type = l->typeLo;     // +8
    out->flag10 = l->flags & 1;  // +0x25 bit 0: one-way
    out->enabled = (l->state & 1) != 0;

    // The layer of side 0's mesh (0x4041C0: mesh vt+0xC, +0x1F8), 0xFF once it's gone
    const LyN::Pilot::NavMesh* m = meshes_.meshOf(l->side[0].tri);
    out->layer = m ? m->layer() : 0xFF;
    return true;
}

bool Implementation::linkEnable(u64 id, bool on) {
    // 0xB9AEB0: the first link's state, bit 0 set or cleared, to every link of the client
    // (NavMeshManager vt+0x94)
    u8 layer = 0;
    const LyN::Pilot::NavLink* l = firstLink(id, &layer);
    if (!l) return false;
    const u32 low = on ? ((l->state & 0xFFFF) | 1) : (l->state & 0xFFFE);

    return meshes_.linkStateSet(layer, id, (l->state & 0xFFFF0000) | low);
}

bool Implementation::linkStateSet(u64 id, u16 state) {
    // 0xB9D600
    u8 layer = 0;
    const LyN::Pilot::NavLink* l = firstLink(id, &layer);
    if (!l) return false;

    return meshes_.linkStateSet(layer, id, (l->state & 0xFFFF) | (u32(state) << 16));
}

bool Implementation::linkStateGet(u64 id, u16* state) {
    // 0xB9C580
    const LyN::Pilot::NavLink* l = firstLink(id, nullptr);
    if (!l) return false;
    *state = u16(l->state >> 16);

    return true;
}

bool EditorImplementation::loadBlob(LyN::Resource::Reader& r, std::vector<u64>* ids) {
    const u16 count = r.readU16();
    const u16 version = r.readU16();
    if (version < 3) return false;
    for (u16 i = 0; i < count; i++) {
        const u64 id = navigation_.meshes().load(r);
        if (id == ~u64(0)) return false;
        ids->push_back(id);
    }

    return true;
}

void EditorImplementation::place(const std::vector<u64>& ids, const Gear::Mat4& owner) {
    for (u64 id : ids)
        if (LyN::Pilot::NavMesh* mesh = navigation_.meshes().meshMutable(id)) mesh->place(owner);
}

void EditorImplementation::destroyStatic(const std::vector<u64>& ids) {
    for (u64 id : ids) {
        const LyN::Pilot::NavMesh* m = navigation_.meshes().mesh(id);
        if (!m || m->actorId() != -1) continue;
        gone_.insert(id);
        navigation_.meshes().destroy(id);
    }
}

bool EditorImplementation::isValid(u64 id) const {
    if (gone_.count(id)) return true;
    const LyN::Pilot::NavMesh* m = navigation_.meshes().mesh(id);
    return m && (m->actorId() == -1 || navigation_.actors().frame(m->actorId()));
}

void EditorImplementation::release(const std::vector<u64>& ids) {
    for (u64 id : ids) {
        if (gone_.erase(id)) continue;
        navigation_.meshes().destroy(id);
    }
}

// vt+0x60 -> 0xB9A5F0
bool EditorImplementation::navLinkAdd(const ::navigation::LinkDescriptor& desc) { return navigation_.linkMake(desc); }

bool EditorImplementation::actorHasMeshes(u16 id) const {
    // 0xB9F440 -> NavMeshManager vt+0x78: any registered mesh with this actor id.
    for (const LyN::Pilot::NavMesh* mesh : navigation_.meshes().meshes())
        if (mesh->actorId() == id) return true;
    return false;
}

bool EditorImplementation::actorAdd(u16 id, const void* owner, const Gear::Mat4& frame) {
    return navigation_.actors().add(id, owner, frame);
}

void EditorImplementation::actorRemove(u16 id, const void* owner) { navigation_.actors().remove(id, owner); }

void EditorImplementation::actorPlace(u16 id, const void* owner, const Gear::Mat4& frame) {
    navigation_.actors().place(id, owner, frame);
}

}  // namespace LyN::Navigation
