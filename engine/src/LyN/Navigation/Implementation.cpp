#include "Navigation/Implementation.h"

#include <algorithm>

#include "Navigation/Path.h"
#include "Resource/ResourceContainer.h"

// Implementation (source): the exe's `navigation::` interface over Pilot.
//   Implementation          makes Pilot's managers, hands out path objects, and keeps the gamecode's links by client id
//                           (create, remove, info, enable, state)
//   EditorImplementation    loads a .nav's Pilot blob, places and destroys its meshes, adds its navlinks, and
//                           forwards the actors' lifecycle to the ActorManager
// Was: Implementation.cpp (Implementation) and EditorImplementation.cpp (the editor interface, the second part).

namespace LyN::Navigation {

namespace {

// A navlink's state (NavLink::state): the low half is Pilot's, the high half the gamecode's
constexpr u32 kLinkStateEnabled = 1;                // bit 0: enabled
constexpr u32 kLinkStatePilotMask = 0xFFFF;         // the low half
constexpr u32 kLinkStateDisabledMask = 0xFFFE;      // the low half without bit 0
constexpr u32 kLinkStateGamecodeMask = 0xFFFF0000;  // the high half
constexpr int kLinkStateGamecodeShift = 16;         // the gamecode's state in the high half

constexpr u8 kLinkFlagOneWay = 1;      // NavLink::flags (+0x25) bit 0: one-way
constexpr int kLayerGone = 0xFF;       // the layer reported for a link whose side 0's mesh is gone
constexpr u16 kMinBlobVersion = 3;     // a .nav's Pilot blob below this version holds no meshes (0xBC6340)
constexpr u64 kMeshRefused = ~u64(0);  // what NavMeshManager::load returns for a mesh it refuses

}  // namespace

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
    const auto it =
        std::find_if(paths_.begin(), paths_.end(), [path](const auto& owned) { return owned.get() == path; });
    if (it != paths_.end()) paths_.erase(it);
}

bool Implementation::linkMake(const ::navigation::LinkDescriptor& desc) {
    // 0xB9A5F0: the descriptor's ends as Pilot's endpoints (0x401510's defaults: the 2 m ray from
    // 1 m above, the 0.5 m near search, no hint), each searched for along its normal reversed, on
    // its surface and the link's layer; a segment link's second points after each; the link
    // enabled (state 1); NavMeshManager vt+0x7C with the near search; the layer kept by client id
    LyN::Pilot::NavLinkDesc pilotDesc;
    size_t endIndex = 0;
    for (const ::navigation::LinkDescriptor::Extremity& extremity : desc.extremities) {
        LyN::Pilot::PathEndpoint& endpoint = pilotDesc.ends[endIndex];
        endpoint.pos = {extremity.position.x, extremity.position.y, extremity.position.z, 0.0f};
        endpoint.dir = {-extremity.normal.x, -extremity.normal.y, -extremity.normal.z,
                        0.0f};  // each lane's sign flipped
        endpoint.surface = extremity.surfaceType;
        endpoint.layer = desc.layer;
        if (desc.kind == 1) {
            pilotDesc.ends[endIndex + 1] = endpoint;  // 0x403880
            pilotDesc.ends[endIndex + 1].pos = {extremity.position2.x, extremity.position2.y, extremity.position2.z,
                                                0.0f};
            endIndex++;
        }

        endIndex++;
    }

    pilotDesc.kind = desc.kind;
    pilotDesc.typeLo = desc.type;
    pilotDesc.typeHi = 0;
    pilotDesc.oneWay = desc.uniDirectional != 0;
    pilotDesc.clientId = desc.id;
    pilotDesc.layer = desc.layer;
    pilotDesc.state = kLinkStateEnabled;  // (the constructor's −1, then 0xB9A93A)
    if (!meshes_.linkAdd(pilotDesc, true)) return false;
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
    const std::vector<LyN::Pilot::NavLink*>* clientLinks = meshes_.linksOf(it->second, id);
    if (!clientLinks || clientLinks->empty()) return nullptr;
    if (layer) *layer = it->second;

    return clientLinks->front();
}

bool Implementation::linkInfoGet(u64 id, ::navigation::LinkInfo* out) {
    // 0xB9C380
    const LyN::Pilot::NavLink* link = firstLink(id, nullptr);
    if (!link) return false;
    out->id = id;
    out->unknown8 = link->kind;                   // +0x18
    out->type = link->typeLo;                     // +8
    out->flag10 = link->flags & kLinkFlagOneWay;  // +0x25 bit 0: one-way
    out->enabled = (link->state & kLinkStateEnabled) != 0;

    // The layer of side 0's mesh (0x4041C0: mesh vt+0xC, +0x1F8), 0xFF once it's gone
    const LyN::Pilot::NavMesh* mesh = meshes_.meshOf(link->side[0].tri);
    out->layer = mesh ? mesh->layer() : kLayerGone;
    return true;
}

bool Implementation::linkEnable(u64 id, bool on) {
    // 0xB9AEB0: the first link's state, bit 0 set or cleared, to every link of the client
    // (NavMeshManager vt+0x94)
    u8 layer = 0;
    const LyN::Pilot::NavLink* link = firstLink(id, &layer);
    if (!link) return false;
    const u32 low =
        on ? ((link->state & kLinkStatePilotMask) | kLinkStateEnabled) : (link->state & kLinkStateDisabledMask);

    return meshes_.linkStateSet(layer, id, (link->state & kLinkStateGamecodeMask) | low);
}

bool Implementation::linkStateSet(u64 id, u16 state) {
    // 0xB9D600
    u8 layer = 0;
    const LyN::Pilot::NavLink* link = firstLink(id, &layer);
    if (!link) return false;

    return meshes_.linkStateSet(layer, id,
                                (link->state & kLinkStatePilotMask) | (u32(state) << kLinkStateGamecodeShift));
}

bool Implementation::linkStateGet(u64 id, u16* state) {
    // 0xB9C580
    const LyN::Pilot::NavLink* link = firstLink(id, nullptr);
    if (!link) return false;
    *state = u16(link->state >> kLinkStateGamecodeShift);

    return true;
}

bool EditorImplementation::loadBlob(LyN::Resource::Reader& reader, std::vector<u64>* ids) {
    const u16 count = reader.readU16();
    const u16 version = reader.readU16();
    if (version < kMinBlobVersion) return false;
    for (u16 i = 0; i < count; i++) {
        const u64 id = navigation_.meshes().load(reader);
        if (id == kMeshRefused) return false;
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
        const LyN::Pilot::NavMesh* mesh = navigation_.meshes().mesh(id);
        if (!mesh || mesh->actorId() != -1) continue;
        gone_.insert(id);
        navigation_.meshes().destroy(id);
    }
}

bool EditorImplementation::isValid(u64 id) const {
    if (gone_.count(id)) return true;
    const LyN::Pilot::NavMesh* mesh = navigation_.meshes().mesh(id);
    return mesh && (mesh->actorId() == -1 || navigation_.actors().frame(mesh->actorId()));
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
