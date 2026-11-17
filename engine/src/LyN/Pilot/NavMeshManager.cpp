#include "Pilot/NavMeshManager.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

// NavMeshManager (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   NavMeshManager.cpp                 (no class of its own)
//   ActorManager.cpp                   (no class of its own)

namespace LyN::Pilot {

namespace {
constexpr f32 kFltMax = 3.40282347e+38f;
}

NavMeshManager::NavMeshManager() = default;
NavMeshManager::~NavMeshManager() = default;

u64 NavMeshManager::actorRevision() const { return actors_ ? actors_->revision() : 0; }

u64 NavMeshManager::load(LyN::Resource::Reader& r) {
    // 0x40B8D0: the mesh made and loaded (0x427570), then registered in its slot (0x40C6D0; [I] the
    // post-load building, 0x42B590 / 0x42C5F0 / 0x40BBD0, and the partitioners' insertion aren't
    // reproduced: docs/formats/nav.md 6)
    try {
        std::unique_ptr<NavMesh> m = NavMesh::load(r, *this);
        m->actorsSet(actors_);
        const u64 id = m->id();
        byIndex_[m->index()] = std::move(m);

        return id;
    } catch (const Gear::LoadError& e) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9012, "%s", e.what());
        return ~u64(0);
    }
}

bool NavMeshManager::destroy(u64 id) {
    // 0x40B2F0 → 0x40B3E0: the slot emptied; the id keeps its index
    const u16 index = indexOf(id);
    if (index == 0xFFFF) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9013,
                       "Tried to destroy NavMesh with ID %lld, but no NavMesh with that ID exists in the manager.",
                       (long long)id);
        return false;
    }

    if (!byIndex_[index]) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9014,
                       "Tried to destroy NavMesh with ID %lld, but NavMesh associated with this ID is already NULL.",
                       (long long)id);
        return false;
    }

    byIndex_[index].reset();
    return true;
}

u16 NavMeshManager::indexOf(u64 id) const {
    const auto it = indices_.find(id);
    return it == indices_.end() ? 0xFFFF : it->second;
}

u16 NavMeshManager::indexFor(u64 id) {
    const u16 index = indexOf(id);
    if (index != 0xFFFF) return index;
    const u16 next = u16(byIndex_.size());
    byIndex_.emplace_back();
    indices_[id] = next;

    return next;
}

const NavMesh* NavMeshManager::mesh(u64 id) const {
    const u16 index = indexOf(id);
    return index == 0xFFFF ? nullptr : byIndex_[index].get();
}

NavMesh* NavMeshManager::meshMutable(u64 id) {
    const u16 index = indexOf(id);
    return index == 0xFFFF ? nullptr : byIndex_[index].get();
}

const NavMesh* NavMeshManager::meshByIndex(u16 index) const {
    return index < byIndex_.size() ? byIndex_[index].get() : nullptr;
}

const Triangle* NavMeshManager::triangle(u32 tri) const {
    const NavMesh* m = meshOf(tri);
    return m ? m->triangle(u16(tri)) : nullptr;
}

std::vector<const NavMesh*> NavMeshManager::meshes() const {
    std::vector<const NavMesh*> out;
    for (const auto& m : byIndex_)
        if (m) out.push_back(m.get());
    return out;
}

void NavMeshManager::query(const PathEndpoint& e, std::vector<const NavMesh*>* out) const {
    // 0x40F9B0 → 0x423590: the NavMeshOrganizer (built around the origin, 1,500 m, 0x40AE10) asked
    // for the meshes of layer mask 1 << Layer met by the endpoint's segment, Backlength behind it
    // to Length ahead. [I] The organizer's tree isn't reproduced: the meshes of the layer whose
    // box, grown by Radius, meets the segment's box, by index.
    out->clear();
    const Vec4 a = e.pos - e.dir * e.backlength;
    const Vec4 b = e.dir * e.length + e.pos;
    const f32 r = e.radius;

    for (const auto& m : byIndex_) {
        if (!m || m->layer() != e.layer) continue;
        const auto [lo, hi] = m->worldBounds();
        auto overlaps = [r](f32 s0, f32 s1, f32 l, f32 h) {
            return std::fmax(s0, s1) >= l - r && std::fmin(s0, s1) <= h + r;
        };

        if (overlaps(a.x, b.x, lo.x, hi.x) && overlaps(a.y, b.y, lo.y, hi.y) && overlaps(a.z, b.z, lo.z, hi.z))
            out->push_back(m.get());
    }
}

bool NavMeshManager::locate(const PathEndpoint& e, NavIndex* out, bool allowNear) const {
    // 0x40D810. First the hint's mesh, without the near search (0x4111A0)
    const NavMesh* hintMesh = nullptr;
    if (u16(e.hint >> 16) != 0xFFFF) {
        hintMesh = meshByIndex(u16(e.hint >> 16));
        if (hintMesh && hintMesh->locate(e, out, false)) return true;
    }

    // Then every mesh near it: the nearest point a ray found (inside) and the nearest the near
    // search found, by their squared distance to the endpoint; the hint's mesh only near-searched,
    // and last
    std::vector<const NavMesh*> list;
    query(e, &list);
    NavIndex cand;  // one candidate for every mesh, as the exe's (its +0x34 isn't reset)
    NavIndex in, outside;
    f32 bestIn = kFltMax, bestOut = kFltMax;

    for (size_t i = 0; i < list.size(); i++) {
        const NavMesh* m = list[i];
        if (m == hintMesh) {
            if (!allowNear) continue;
            if (i < list.size() - 1) {
                list.push_back(m);
                continue;
            }

            if (m->locateNear(e, &cand)) {
                const Vec4 d = cand.pos - e.pos;
                const f32 dd = dot(d, d);
                if (bestOut > dd) {
                    outside = cand;
                    bestOut = dd;
                }
            }

            continue;
        }

        if (!m->locate(e, &cand, allowNear)) continue;
        const Vec4 d = cand.pos - e.pos;
        const f32 dd = dot(d, d);
        if (cand.inside) {
            if (bestIn > dd) {
                in = cand;
                bestIn = dd;
            }
        } else if (bestOut > dd) {
            outside = cand;
            bestOut = dd;
        }
    }

    const NavIndex& chosen = allowNear && !(bestIn <= bestOut) ? outside : in;
    *out = chosen;
    return out->tri != kNoTriangle;
}

void NavMeshManager::queryBox(const BoxQuery& q, std::vector<u32>* hits) const {
    // 0x4112D0: 0x40FBE0 gathers the meshes (the organizer's two walks, 0x424A00 and 0x424720; [I]
    // by index here), then each one's vt+0x8C
    hits->clear();
    for (const auto& m : byIndex_)
        if (m && m->meetsBox(q)) m->queryBox(q, hits);
}

bool NavMeshManager::portal(u32 a, u32 b, Vec4* left, Vec4* right) const {
    // 0x40E620: the edge of a whose neighbour is b, then vt+0xD0 (0x40E720): its vertices
    // v[i] and v[i + 1] in a's winding
    const NavMesh* m = meshOf(a);
    if (!m) return false;
    const Triangle* t = m->triangle(u16(a));
    for (u32 i = 0; i < 3; i++) {
        u16 mesh, tri;
        m->neighbour(u16(a), i, &mesh, &tri);
        if (tri == u16(b) && mesh == u16(b >> 16)) {
            *left = m->vertex(t->v[i]);
            *right = m->vertex(t->v[(i + 1) % 3]);
            return true;
        }
    }

    return false;
}

bool ActorManager::add(u16 id, const void* owner, const Gear::Mat4& frame) {
    // 0x413A60: an existing id is refused, not replaced.
    if (!actors_.emplace(id, Actor{owner, frame}).second) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9008, "Actor already registered : %d", id);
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
    if (id < 0 || id > 0xFFFF) return nullptr;
    const auto found = actors_.find(u16(id));
    return found == actors_.end() ? nullptr : &found->second.frame;
}

}  // namespace LyN::Pilot
