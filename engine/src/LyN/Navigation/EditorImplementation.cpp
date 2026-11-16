#include "Navigation/EditorImplementation.h"

#include "Navigation/Implementation.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Navigation {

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
