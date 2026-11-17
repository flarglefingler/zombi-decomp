#include "Pilot/NavMeshManager.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

// NavMeshManager (source): NavMeshManager registers the navmeshes by id and index (load, destroy, the lookups), finds
// the meshes near an endpoint, locates an endpoint on them (the hint's mesh first, then the nearest inside and outside
// point), answers the box query and gives the pathfinder's portals. ActorManager, at the end, keeps the frames of the
// actors that carry a moving navmesh (add, remove, place, frame, and a revision that counts the changes).
// Was: NavMeshManager.cpp (NavMeshManager) and ActorManager.cpp (ActorManager, now the last part: the order of the
// two is kept because moving ActorManager first changes the compiler's template instantiations).

namespace LyN::Pilot {

namespace {

// The warning codes this file logs ("Pilot" tag).
constexpr int kLogActorAlreadyRegistered = 9008;  // "Actor already registered : %d"
constexpr int kLogLoadRefused = 9012;             // a navmesh the load refused (the load's own message)
constexpr int kLogDestroyUnknown = 9013;          // no NavMesh with that ID
constexpr int kLogDestroyAlreadyNull = 9014;      // the NavMesh of that ID is already NULL

// An actor id is a u16 (0x413A20).
constexpr i32 kMaxActorId = 0xFFFF;

constexpr f32 kFltMax = 3.40282347e+38f;

}  // namespace

NavMeshManager::NavMeshManager() = default;
NavMeshManager::~NavMeshManager() = default;

u64 NavMeshManager::actorRevision() const { return actors_ ? actors_->revision() : 0; }

u64 NavMeshManager::load(LyN::Resource::Reader& reader) {
    // 0x40B8D0: the mesh made and loaded (0x427570), then registered in its slot (0x40C6D0; [I] the
    // post-load building, 0x42B590 / 0x42C5F0 / 0x40BBD0, and the partitioners' insertion aren't
    // reproduced: docs/formats/nav.md 6)
    try {
        std::unique_ptr<NavMesh> navMesh = NavMesh::load(reader, *this);
        navMesh->actorsSet(actors_);
        const u64 id = navMesh->id();
        byIndex_[navMesh->index()] = std::move(navMesh);

        return id;
    } catch (const Gear::LoadError& error) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogLoadRefused, "%s", error.what());

        return ~u64(0);
    }
}

bool NavMeshManager::destroy(u64 id) {
    // 0x40B2F0 → 0x40B3E0: the slot emptied; the id keeps its index
    const u16 index = indexOf(id);
    if (index == NavMesh::kNoMeshIndex) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogDestroyUnknown,
                       "Tried to destroy NavMesh with ID %lld, but no NavMesh with that ID exists in the manager.",
                       (long long)id);
        return false;
    }

    if (!byIndex_[index]) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogDestroyAlreadyNull,
                       "Tried to destroy NavMesh with ID %lld, but NavMesh associated with this ID is already NULL.",
                       (long long)id);
        return false;
    }

    byIndex_[index].reset();

    return true;
}

u16 NavMeshManager::indexOf(u64 id) const {
    const auto found = indices_.find(id);

    return found == indices_.end() ? NavMesh::kNoMeshIndex : found->second;
}

u16 NavMeshManager::indexFor(u64 id) {
    const u16 index = indexOf(id);
    if (index != NavMesh::kNoMeshIndex) return index;
    const u16 next = u16(byIndex_.size());
    byIndex_.emplace_back();
    indices_[id] = next;

    return next;
}

const NavMesh* NavMeshManager::mesh(u64 id) const {
    const u16 index = indexOf(id);

    return index == NavMesh::kNoMeshIndex ? nullptr : byIndex_[index].get();
}

NavMesh* NavMeshManager::meshMutable(u64 id) {
    const u16 index = indexOf(id);

    return index == NavMesh::kNoMeshIndex ? nullptr : byIndex_[index].get();
}

const NavMesh* NavMeshManager::meshByIndex(u16 index) const {
    return index < byIndex_.size() ? byIndex_[index].get() : nullptr;
}

const Triangle* NavMeshManager::triangle(u32 triangleId) const {
    const NavMesh* navMesh = meshOf(triangleId);

    return navMesh ? navMesh->triangle(u16(triangleId)) : nullptr;
}

std::vector<const NavMesh*> NavMeshManager::meshes() const {
    std::vector<const NavMesh*> result;
    for (const auto& navMesh : byIndex_)
        if (navMesh) result.push_back(navMesh.get());

    return result;
}

void NavMeshManager::query(const PathEndpoint& endpoint, std::vector<const NavMesh*>* out) const {
    // 0x40F9B0 → 0x423590: the NavMeshOrganizer (built around the origin, 1,500 m, 0x40AE10) asked
    // for the meshes of layer mask 1 << Layer met by the endpoint's segment, Backlength behind it
    // to Length ahead. [I] The organizer's tree isn't reproduced: the meshes of the layer whose
    // box, grown by Radius, meets the segment's box, by index.
    out->clear();
    const Vec4 segmentStart = endpoint.pos - endpoint.dir * endpoint.backlength;
    const Vec4 segmentEnd = endpoint.dir * endpoint.length + endpoint.pos;
    const f32 radius = endpoint.radius;

    for (const auto& navMesh : byIndex_) {
        if (!navMesh || navMesh->layer() != endpoint.layer) continue;
        const auto [low, high] = navMesh->worldBounds();
        auto overlaps = [radius](f32 start, f32 end, f32 boundsLow, f32 boundsHigh) {
            return std::fmax(start, end) >= boundsLow - radius && std::fmin(start, end) <= boundsHigh + radius;
        };

        if (overlaps(segmentStart.x, segmentEnd.x, low.x, high.x) &&
            overlaps(segmentStart.y, segmentEnd.y, low.y, high.y) &&
            overlaps(segmentStart.z, segmentEnd.z, low.z, high.z))
            out->push_back(navMesh.get());
    }
}

bool NavMeshManager::locate(const PathEndpoint& endpoint, NavIndex* out, bool allowNear) const {
    // 0x40D810. First the hint's mesh, without the near search (0x4111A0)
    const NavMesh* hintMesh = nullptr;
    if (u16(endpoint.hint >> NavMesh::kMeshIndexShift) != NavMesh::kNoMeshIndex) {
        hintMesh = meshByIndex(u16(endpoint.hint >> NavMesh::kMeshIndexShift));
        if (hintMesh && hintMesh->locate(endpoint, out, false)) return true;
    }

    // Then every mesh near it: the nearest point a ray found (inside) and the nearest the near
    // search found, by their squared distance to the endpoint; the hint's mesh only near-searched,
    // and last
    std::vector<const NavMesh*> nearby;
    query(endpoint, &nearby);
    NavIndex candidate;  // one candidate for every mesh, as the exe's (its +0x34 isn't reset)
    NavIndex bestInside;
    NavIndex bestOutside;
    f32 insideDistance = kFltMax;
    f32 outsideDistance = kFltMax;

    for (size_t i = 0; i < nearby.size(); i++) {
        const NavMesh* navMesh = nearby[i];
        if (navMesh == hintMesh) {
            if (!allowNear) continue;
            if (i < nearby.size() - 1) {
                nearby.push_back(navMesh);
                continue;
            }

            if (navMesh->locateNear(endpoint, &candidate)) {
                const Vec4 offset = candidate.pos - endpoint.pos;
                const f32 squaredDistance = dot(offset, offset);
                if (outsideDistance > squaredDistance) {
                    bestOutside = candidate;
                    outsideDistance = squaredDistance;
                }
            }

            continue;
        }

        if (!navMesh->locate(endpoint, &candidate, allowNear)) continue;
        const Vec4 offset = candidate.pos - endpoint.pos;
        const f32 squaredDistance = dot(offset, offset);
        if (candidate.inside) {
            if (insideDistance > squaredDistance) {
                bestInside = candidate;
                insideDistance = squaredDistance;
            }
        } else if (outsideDistance > squaredDistance) {
            bestOutside = candidate;
            outsideDistance = squaredDistance;
        }
    }

    const NavIndex& chosen = allowNear && !(insideDistance <= outsideDistance) ? bestOutside : bestInside;
    *out = chosen;

    return out->tri != kNoTriangle;
}

void NavMeshManager::queryBox(const BoxQuery& boxQuery, std::vector<u32>* hits) const {
    // 0x4112D0: 0x40FBE0 gathers the meshes (the organizer's two walks, 0x424A00 and 0x424720; [I]
    // by index here), then each one's vt+0x8C
    hits->clear();
    for (const auto& navMesh : byIndex_)
        if (navMesh && navMesh->meetsBox(boxQuery)) navMesh->queryBox(boxQuery, hits);
}

bool NavMeshManager::portal(u32 triangleA, u32 triangleB, Vec4* left, Vec4* right) const {
    // 0x40E620: the edge of a whose neighbour is b, then vt+0xD0 (0x40E720): its vertices
    // v[i] and v[i + 1] in a's winding
    const NavMesh* navMesh = meshOf(triangleA);
    if (!navMesh) return false;
    const Triangle* triangleOfA = navMesh->triangle(u16(triangleA));
    for (u32 i = 0; i < 3; i++) {
        u16 neighbourMesh;
        u16 neighbourTriangle;
        navMesh->neighbour(u16(triangleA), i, &neighbourMesh, &neighbourTriangle);
        if (neighbourTriangle == u16(triangleB) && neighbourMesh == u16(triangleB >> NavMesh::kMeshIndexShift)) {
            *left = navMesh->vertex(triangleOfA->v[i]);
            *right = navMesh->vertex(triangleOfA->v[(i + 1) % 3]);
            return true;
        }
    }

    return false;
}

bool ActorManager::add(u16 id, const void* owner, const Gear::Mat4& frame) {
    // 0x413A60: an existing id is refused, not replaced.
    if (!actors_.emplace(id, Actor{owner, frame}).second) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogActorAlreadyRegistered, "Actor already registered : %d",
                       id);
        return false;
    }

    revision_++;

    return true;
}

void ActorManager::remove(u16 id, const void* owner) {
    // 0x413BA0, through EditorImplementation 0xBA0290.
    const auto found = actors_.find(id);
    if (found != actors_.end() && found->second.owner == owner) {
        actors_.erase(found);
        revision_++;
    }
}

void ActorManager::place(u16 id, const void* owner, const Gear::Mat4& frame) {
    // 0xB9FAD0 -> 0xBC5700 -> 0x405210.
    const auto found = actors_.find(id);
    if (found != actors_.end() && found->second.owner == owner) {
        if (!std::equal(std::begin(frame.m), std::end(frame.m), std::begin(found->second.frame.m))) revision_++;
        found->second.frame = frame;
    }
}

const Gear::Mat4* ActorManager::frame(i32 id) const {
    // 0x413A20: the exact id, null when absent.
    if (id < 0 || id > kMaxActorId) return nullptr;
    const auto found = actors_.find(u16(id));

    return found == actors_.end() ? nullptr : &found->second.frame;
}

}  // namespace LyN::Pilot
