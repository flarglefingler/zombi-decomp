#include "Pilot/AstarWithFanning.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Pilot/Geometry.h"
#include "Pilot/NavMeshManager.h"

// AstarWithFanning (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AstarWithFanning.cpp               (no class of its own)
//   AstarNodeHashMap.cpp               (no class of its own)
//   AstarOpenList.cpp                  (no class of its own)

namespace LyN::Pilot {

namespace {

constexpr f32 kSameCost = 0.00100000005f;  // 0xD2506C
constexpr u8 kLinkNode = 1, kApexFlag = 2;

bool avoided(const PathRequest& req, u32 tri) {
    return std::find(req.avoid.begin(), req.avoid.end(), tri) != req.avoid.end();
}

// An existing node is updated only when the new way is cheaper by more than 0.001, or as cheap
// within it and shorter by more than one node (0x4364F9, 0x4363C0, 0x436701, 0x436A03)
bool better(f32 newF, const AStarNode* parent, const AStarNode* existing) {
    if (newF > existing->f) return false;
    if (kSameCost < std::fabs(newF - existing->f)) return true;
    return i32(parent->depth) < i32(existing->depth) - 1;
}

}  // namespace

int AStarWithFanning::run(const PathCostFilter& filter, const PathRequest& req, const NavIndex& start,
                          const NavIndex& end, PathResult* result) {
    // 0x418FB0
    filter_ = &filter;
    int r = init(req, start, end, result);
    if (r != 0) return r;
    while (open_.count() != 0 && r == 0) r = step(req, result);
    if (r != 0) return r;
    if (req.partial && !buildPartial(result)) return 4;

    return open_.count() != 0 ? 0 : 2;
}

int AStarWithFanning::init(const PathRequest& req, const NavIndex& start, const NavIndex& end, PathResult* result) {
    // 0x4190F0 ("ComputeAStarPath")
    if (req.start.surface == 0) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9010,
                       "Error: Requested path with source position on non-navigable surface.");
        return 2;
    }

    if ((req.dest.surface & req.start.surface) == 0) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9011,
                       "Error: Requested path with dest position on non-navigable surface.");
        return 2;
    }

    const NavMesh* mesh = meshes_.meshOf(start.tri);
    goalTri_ = end.tri;
    goalWorld_ = end.pos;
    goalLocal_ = goalWorld_;
    frameMesh_ = mesh && mesh->isMoving() ? mesh->index() : 0xFFFF;
    if (mesh && mesh->isMoving()) goalLocal_ = mesh->toLocal(goalWorld_);
    nodes_.reset();  // 0x41A550
    open_.reset();

    return pushStart(req, start, result);
}

int AStarWithFanning::pushStart(const PathRequest& req, const NavIndex& start, PathResult* result) {
    // 0x434D20: the start's node (never in the open list), then its triangle expanded
    AStarNode* node = nodes_.alloc();
    if (!node) return 3;
    nodes_.insert(node, start.tri);
    node->flags &= u8(~kLinkNode);
    node->tri = start.tri;
    const f32 h = filter_->estimate(start.posLocal, goalLocal_);
    node->parent = nullptr;
    node->g = 0;
    node->f = h;
    node->depth = 1;
    node->pos = start.posLocal;
    node->posWorld = start.pos;
    node->flags &= u8(~kApexFlag);
    node->vertex = 0xFFFFFFFF;
    node->pointTri = start.tri;
    node->extra[0] = node->extra[1] = 0xFFFFFFFF;
    const NavMesh* mesh = meshes_.meshOf(node->tri);
    const int r = expandStart(node, *mesh, start.posLocal, req, result);
    if (r == 0) return open_.count() == 0 ? 2 : 0;

    return r;
}

int AStarWithFanning::step(const PathRequest& req, PathResult* result) {
    // 0x4192D0: the head expanded
    AStarNode* node = open_.pop();

    // A link node's mesh: its first triangle ancestor's (0x413D80; none, 0xFFFF)
    u16 meshIndex = u16(node->tri >> 16);
    if (node->flags & kLinkNode) {
        meshIndex = 0xFFFF;
        for (const AStarNode* p = node->parent; p; p = p->parent)
            if (!(p->flags & kLinkNode)) {
                meshIndex = u16(p->tri >> 16);
                break;
            }
    }

    const NavMesh* mesh = meshes_.meshByIndex(meshIndex);
    if (!mesh) return 3;
    if (node->flags & kLinkNode) return expandLinkNode(node, *mesh);  // 0x4357E0
    return expandTriangle(node, *mesh, req, result);
}

bool AStarWithFanning::areaAllows(const Triangle& from, const Triangle& to, const PathRequest& req) const {
    // leaving an area-tested triangle the request's patch type refuses, the next one's area isn't
    // tested; otherwise an area-tested next triangle must be within it. The mask byte: from a
    // triangle sharing the request's mask, only into one that shares it too
    const u8 patch = req.start.patchType;
    const bool fromRefused = (from.flags & 0x10) && u8((from.areaType ^ patch) & ~patch);
    if (!fromRefused && (to.flags & 0x10) && u8((to.areaType ^ patch) & ~patch)) return false;
    const u8 mask = req.start.areaType;
    if ((from.mask & mask) && !(to.mask & mask)) return false;

    return true;
}

bool AStarWithFanning::canEnter(const AStarNode* node, const NavMesh& mesh, const Triangle& tri, u32 next,
                                const PathRequest& req) const {
    // 0x436CE0
    if (u16(next >> 16) != mesh.index() && !(req.dest.flags & 2)) {
        // [I] every loaded mesh is active (NavMesh vt+0)
        if (!meshes_.meshOf(next)) return false;
    }

    if (u16(next) == 0xFFFF || (next >> 16) == 0xFFFF) return false;
    if (avoided(req, next)) return false;
    const Triangle* to = meshes_.triangle(next);
    if (!to || (to->flags & 8)) return false;
    if (!areaAllows(tri, *to, req)) return false;

    // not back into the parent's triangle
    if (node->parent && !(node->parent->flags & kLinkNode) && next == node->parent->tri) return false;
    return true;
}

bool AStarWithFanning::pointIsEdgeVertex(const AStarNode* node, const NavMesh& mesh, const u32 edge[2]) const {
    // 0x436240: the node's apex is one of the edge's two vertices (by index in the same mesh, by
    // position within 1e-6 in another)
    if (u16(node->vertex) == 0xFFFF) return false;
    if (u16(node->vertex >> 16) == mesh.index()) return edge[0] == u16(node->vertex) || edge[1] == u16(node->vertex);
    const NavMesh* other = meshes_.meshByIndex(u16(node->vertex >> 16));
    if (!other) return false;
    const Vec4& p = other->vertex(u16(node->vertex));

    return nearlyEqual(mesh.vertex(edge[0]), p, 9.99999997e-07f) ||
           nearlyEqual(mesh.vertex(edge[1]), p, 9.99999997e-07f);
}

AStarNode* AStarWithFanning::nodeFor(AStarNode* existing, u32 tri) {
    if (existing) return existing;
    AStarNode* n = nodes_.alloc();
    if (!n) return nullptr;
    nodes_.insert(n, tri);
    n->flags &= u8(~kLinkNode);
    n->tri = tri;

    return n;
}

void AStarWithFanning::copyApex(AStarNode* to, const AStarNode* from) {
    to->pos = from->pos;
    to->posWorld = from->posWorld;
    to->flags = u8((to->flags & ~kApexFlag) | (from->flags & kApexFlag));
    to->vertex = from->vertex;
    to->pointTri = from->pointTri;
    to->extra[0] = from->extra[0];
    to->extra[1] = from->extra[1];
}

int AStarWithFanning::keepApex(AStarNode* existing, AStarNode* parent, u32 next, bool apexIsVertex) {
    // 0x4364D0 (the line to the goal crosses the edge) and 0x436330 (the apex is the edge's
    // vertex): the next triangle reached at the parent's apex, at its cost
    if (existing) {
        f32 newF = parent->f;
        if (apexIsVertex && parent->vertex != existing->vertex && u16(existing->vertex) != 0xFFFF) {
            const f32 c = filter_->cost(parent->posWorld, existing->posWorld);
            newF = (existing->f - existing->g) + (parent->g + c);
        }

        if (!better(newF, parent, existing)) return 0;
    }

    AStarNode* n = nodeFor(existing, next);
    if (!n) return 3;
    n->parent = parent;
    n->g = parent->g;
    n->f = parent->f;
    n->depth = u16(parent->depth + 1);
    copyApex(n, parent);
    open_.pushFrontIfAbsent(n);  // 0x436FA0

    return 0;
}

int AStarWithFanning::turnAt(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const Vec4& point) {
    // 0x436620: the apex moves to where the line to the goal crosses the edge (the mask byte
    // changes there)
    const f32 c = filter_->cost(parent->pos, point);
    const f32 h = filter_->estimate(point, goalLocal_);
    const f32 f = (c + parent->g) + h;

    // the exe tests the parent's f here, not the new one
    if (existing && !better(parent->f, parent, existing)) return 0;
    AStarNode* n = nodeFor(existing, next);
    if (!n) return 3;
    n->parent = parent;
    n->depth = u16(parent->depth + 1);
    n->f = f;
    n->g = parent->g + c;
    n->pos = point;
    n->posWorld = mesh.toWorld(point);
    n->flags &= u8(~kApexFlag);
    n->vertex = (u32(mesh.index()) << 16) | 0xFFFF;
    n->pointTri = next;
    n->extra[0] = n->extra[1] = 0xFFFFFFFF;
    open_.insertSorted(n);  // 0x436F10

    return 0;
}

int AStarWithFanning::turnAtVertex(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next,
                                   const u32 edge[2], const Vec4& p0, const Vec4& p1) {
    // 0x436880: the apex moves to the edge's vertex with the smaller cost plus estimate (the
    // second on a tie)
    const f32 c0 = filter_->cost(parent->pos, p0);
    const f32 h0 = filter_->estimate(p0, goalLocal_);
    const f32 c1 = filter_->cost(parent->pos, p1);
    const f32 h1 = filter_->estimate(p1, goalLocal_);
    const bool first = (h1 + c1) > (h0 + c0);
    const Vec4& point = first ? p0 : p1;
    const u32 vertex = first ? edge[0] : edge[1];
    const f32 g = parent->g + (first ? c0 : c1);
    const f32 f = (first ? h0 : h1) + g;

    if (existing && !better(f, parent, existing)) return 0;
    AStarNode* n = nodeFor(existing, next);
    if (!n) return 3;
    n->depth = u16(parent->depth + 1);
    n->parent = parent;
    n->g = g;
    n->f = f;
    n->pos = point;
    n->posWorld = mesh.toWorld(point);
    n->flags &= u8(~kApexFlag);
    n->vertex = (u32(mesh.index()) << 16) | (i32(vertex) < 0 ? 0xFFFF : (vertex & 0xFFFF));
    n->pointTri = next;
    n->extra[0] = n->extra[1] = 0xFFFFFFFF;
    open_.insertSorted(n);

    return 0;
}

int AStarWithFanning::expandStart(AStarNode* node, const NavMesh& mesh, const Vec4& startPos, const PathRequest& req,
                                  PathResult* result) {
    // 0x434E60: the start's point is inside its triangle. The edge the line to the goal leaves by
    // (0x434BE0: the first of edges 0, 1, 2 it crosses) is entered at the start's apex, or where
    // it crosses when the mask byte changes; the other two at their vertex on that edge (with no
    // such edge, at their vertex nearer the goal in XY)
    const u16 triIndex = u16(node->tri);
    const Triangle& tri = *mesh.triangle(triIndex);
    if (filter_->isGoal(node->tri)) return buildPath(result, node) ? 1 : 4;
    i32 exit = -1;
    f32 t = 0, u = 0;
    for (u32 i = 0; i < 3 && exit < 0; i++)
        if (segmentsCross(mesh.vertex(tri.v[i]), mesh.vertex(tri.v[(i + 1) % 3]), startPos, goalLocal_, &t, &u))
            exit = i32(i);
    const u32 exitA = exit >= 0 ? tri.v[u32(exit)] : 0xFFFFFFFF;
    const u32 exitB = exit >= 0 ? tri.v[(u32(exit) + 1) % 3] : 0xFFFFFFFF;

    for (u32 c = 0; c < 3; c++) {
        u16 nbMesh, nbTri;
        mesh.neighbour(triIndex, c, &nbMesh, &nbTri);
        const u32 next = (u32(nbMesh) << 16) | nbTri;
        if (nbMesh != mesh.index() && !(req.dest.flags & 2) && !meshes_.meshByIndex(nbMesh)) continue;
        if (nbTri == 0xFFFF || nbMesh == 0xFFFF) continue;
        if (avoided(req, next)) continue;
        const Triangle* to = meshes_.triangle(next);
        if (!to || (to->flags & 8) || !areaAllows(tri, *to, req)) continue;
        AStarNode* n = nodes_.alloc();
        if (!n) return 3;
        nodes_.insert(n, next);
        n->flags &= u8(~kLinkNode);
        n->tri = next;
        if (i32(c) == exit) {
            if (to->mask == tri.mask) {
                n->depth = u16(node->depth + 1);
                n->parent = node;
                n->g = node->g;
                n->f = node->f;
                copyApex(n, node);  // 0x4361D0
                open_.pushFrontIfAbsent(n);
            } else {
                const Vec4 point = (goalLocal_ - node->pos) * u + node->pos;
                const f32 g = filter_->cost(node->pos, point) + node->g;
                const f32 h = filter_->estimate(point, goalLocal_);

                n->parent = node;
                n->depth = u16(node->depth + 1);
                n->g = g;
                n->f = h + g;
                n->pos = point;
                n->posWorld = mesh.toWorld(point);
                n->flags &= u8(~kApexFlag);
                n->vertex = (u32(mesh.index()) << 16) | 0xFFFF;
                n->pointTri = next;
                n->extra[0] = n->extra[1] = 0xFFFFFFFF;  // 0xD23438
                open_.insertSorted(n);
            }

            continue;
        }

        const u32 v0 = tri.v[c], v1 = tri.v[(c + 1) % 3];
        u32 v;
        if (exit < 0) {
            const Vec4 d0 = mesh.vertex(v0) - goalLocal_, d1 = mesh.vertex(v1) - goalLocal_;
            const f32 s0 = d0.x * d0.x + d0.y * d0.y, s1 = d1.x * d1.x + d1.y * d1.y;
            v = s1 > s0 ? v0 : v1;
        } else {
            v = (v0 == exitA || v0 == exitB) ? v0 : v1;
        }

        const Vec4 point = mesh.vertex(v);
        const f32 g = filter_->cost(node->pos, point) + node->g;
        const f32 h = filter_->estimate(point, goalLocal_);

        n->parent = node;
        n->depth = u16(node->depth + 1);
        n->g = g;
        n->f = h + g;
        n->pos = point;
        n->posWorld = mesh.toWorld(point);
        n->flags &= u8(~kApexFlag);
        n->vertex = (u32(mesh.index()) << 16) | (v & 0xFFFF);
        n->pointTri = next;
        n->extra[0] = n->extra[1] = 0xFFFFFFFF;
        open_.insertSorted(n);
    }

    return expandLinks(node, mesh, req);
}

int AStarWithFanning::expandTriangle(AStarNode* node, const NavMesh& mesh, const PathRequest& req, PathResult* result) {
    // 0x419830
    const Triangle& tri = *mesh.triangle(u16(node->tri));
    if (filter_->isGoal(node->tri)) {
        result->cost = node->f;
        return buildPath(result, node) ? 1 : 4;
    }

    // 0x41A320: the goal in this mesh's frame (a static mesh: the world's)
    const u16 frame = mesh.isMoving() ? mesh.index() : 0xFFFF;
    if (frame != frameMesh_) {
        frameMesh_ = frame;
        goalLocal_ = mesh.toLocal(goalWorld_);
    }

    for (u32 edge = 0; edge < 3; edge++) {
        const int r = expandEdge(node, mesh, tri, edge, req);
        if (r != 0) return r;
    }

    return expandLinks(node, mesh, req);
}

int AStarWithFanning::expandEdge(AStarNode* node, const NavMesh& mesh, const Triangle& tri, u32 edge,
                                 const PathRequest& req) {
    // 0x4355F0
    u16 nbMesh, nbTri;
    mesh.neighbour(u16(node->tri), edge, &nbMesh, &nbTri);
    const u32 next = (u32(nbMesh) << 16) | nbTri;
    if (!canEnter(node, mesh, tri, next, req)) return 0;
    AStarNode* existing = nodes_.find(false, next, ~u64(0));
    const u32 verts[2] = {tri.v[edge], tri.v[(edge + 1) % 3]};
    if (!(node->flags & kApexFlag) && pointIsEdgeVertex(node, mesh, verts)) return keepApex(existing, node, next, true);
    const Vec4& p0 = mesh.vertex(verts[0]);
    const Vec4& p1 = mesh.vertex(verts[1]);
    const Triangle* to = meshes_.triangle(next);
    f32 t, u;

    if (segmentsCross(node->pos, goalLocal_, p0, p1, &t, &u)) {
        if (to->mask == tri.mask) return keepApex(existing, node, next, false);
        const Vec4 point = (goalLocal_ - node->pos) * t + node->pos;
        return turnAt(existing, node, mesh, next, point);
    }

    return turnAtVertex(existing, node, mesh, next, verts, p0, p1);
}

void AStarWithFanning::setApex(AStarNode* n, const Vec4& pos, const Vec4& posWorld, bool apexFlag, u32 vertex,
                               u32 pointTri, u64 link) {
    // 0x4361D0: the node's point, whether it's a link's end (flag 2), its vertex id, the triangle
    // it's placed for and the link it's an end of (+0x38)
    n->pos = pos;
    n->posWorld = posWorld;
    n->flags = u8((n->flags & ~kApexFlag) | (apexFlag ? kApexFlag : 0));
    n->vertex = vertex;
    n->pointTri = pointTri;
    n->extra[0] = u32(link);
    n->extra[1] = u32(link >> 32);
}

Vec4 AStarWithFanning::sidePoint(const NavLink::Side& side, int index) const {
    const NavMesh* mesh = meshes_.meshOf(side.tri);
    const Vec4& p = index ? side.p1 : side.p0;
    return mesh && mesh->isMoving() ? mesh->toWorld(p) : p;
}

int AStarWithFanning::expandLinks(AStarNode* node, const NavMesh& mesh, const PathRequest& req) {
    // 0x435BE0: the links leaving the node's triangle (GlobalNavLinksManager 0x41D210), in their
    // order: active, of a type the request allows, with the state bits it needs, from side 0 when
    // one-way, to a far triangle on a mesh of its surface that isn't avoided ([V] the far
    // triangle's area, mask and impassable bit, and the link's layer, aren't tested:
    // docs/known-bugs.md #68). Each makes or improves the link's node at the near end: g to there,
    // f with the straight jump to the far end and the estimate from it (no fixed cost)
    const GlobalNavLinksManager* links = meshes_.links();
    if (!links) return 0;
    const u32 tri = node->tri;
    const std::vector<NavLink*>* list = links->departures(mesh.index(), u16(tri));
    if (!list) return 0;
    for (NavLink* link : *list) {
        if (!(link->flags & 2)) continue;
        const u64 rt = req.start.navlinkType;
        if (((u32(rt) & link->typeLo) | (u32(rt >> 32) & link->typeHi)) == 0) continue;
        if ((link->state & req.start.navLinkState) != req.start.navLinkState) continue;

        // (+0xB4, the links to avoid: always empty)
        const int side = link->side[0].tri == tri ? 0 : (link->side[1].tri == tri ? 1 : -1);
        if (side < 0) continue;  // (its list holds only its own triangles' links)
        if ((link->flags & 1) && side != 0) continue;
        const NavLink::Side& nearSide = link->side[side];
        const NavLink::Side& farSide = link->side[1 - side];
        const NavMesh* farMesh = meshes_.meshOf(farSide.tri);

        if (!farMesh) continue;
        if ((req.start.surface & u32(farMesh->kind())) == 0) continue;

        // ([I] every loaded mesh is active, vt+0)
        if (avoided(req, farSide.tri)) continue;

        // 0x435BE0: the near end in this mesh, both ends through their own frames. A point link
        // (kind 0) has them as its sides' points; a segment link's near end is the point of the
        // near segment nearest this node's apex, its far end the point of the far segment nearest
        // the goal (0x407690)
        Vec4 P = nearSide.p0, Pw = mesh.toWorld(nearSide.p0), Q = farMesh->toWorld(farSide.p0);
        if (link->kind != 0) {
            Vec4 cpNear, cpFar;
            closestOnSegment(node->posWorld, sidePoint(nearSide, 0), sidePoint(nearSide, 1), &cpNear);
            closestOnSegment(goalWorld_, sidePoint(farSide, 0), sidePoint(farSide, 1), &cpFar);
            Pw = cpNear;
            P = mesh.isMoving() ? mesh.toLocal(cpNear) : cpNear;
            Q = cpFar;
        }

        const f32 c1 = filter_->cost(node->pos, P);
        const f32 g = node->g + c1;
        const f32 lc = filter_->cost(Pw, Q);  // vt+0x10 (0x413CB0 → vt+0xC)
        const f32 h = filter_->estimate(Q, goalWorld_);
        const f32 f = (h + lc) + g;
        AStarNode* n = nodes_.find(true, kNoTriangle, link->id);  // by its Pilot id alone

        if (n) {
            if (!better(f, node, n)) continue;
        } else {
            // 0x436E80
            n = nodes_.alloc();
            if (!n) return 3;
            nodes_.insert(n, u32(link->id));
            n->flags |= kLinkNode;
            n->link = link->id;
        }

        n->g = g;  // (without the jump, which f holds)
        n->depth = u16(node->depth + 1);
        n->parent = node;
        n->f = f;
        setApex(n, P, Pw, true, (u32(mesh.index()) << 16) | u32(side), tri, link->id);
        open_.insertSorted(n);  // 0x436F10
    }

    return 0;
}

int AStarWithFanning::expandLinkNode(AStarNode* ln, const NavMesh& mesh) {
    // 0x4357E0: the far end's triangle reached at the far end's point, over the jump. The far node
    // is tested against the link node's f, not the new one (known-bugs.md #66, as #45 at a crossing),
    // and its vertex id takes the departure mesh's index (#67)
    if (!(ln->flags & kLinkNode)) return 3;
    const GlobalNavLinksManager* links = meshes_.links();
    const NavLink* link = links ? links->find(ln->link) : nullptr;
    if (!link) return 3;
    if (!(ln->flags & kApexFlag)) return 3;
    const u32 side = u16(ln->vertex);
    const u32 far = 1 - side;
    const u32 farTri = link->side[far].tri;

    if (!meshes_.meshByIndex(u16(farTri >> 16))) return 0;
    AStarNode* t = nodes_.find(false, farTri, ~u64(0));
    if (t) {
        if (!better(ln->f, ln, t)) return 0;
    } else {
        t = nodeFor(nullptr, farTri);  // 0x436ED0
        if (!t) return 3;
    }

    const NavMesh* farMesh = meshes_.meshOf(farTri);
    const NavMesh* nearMesh = meshes_.meshOf(link->side[side].tri);
    Vec4 A = link->side[far].p0;
    Vec4 B = farMesh->toWorld(link->side[far].p0);
    Vec4 C = nearMesh ? nearMesh->toWorld(link->side[side].p0) : link->side[side].p0;

    if (link->kind != 0) {
        // the far segment's point nearest the goal; the near end is the link node's own point
        closestOnSegment(goalWorld_, sidePoint(link->side[far], 0), sidePoint(link->side[far], 1), &B);
        A = farMesh->isMoving() ? farMesh->toLocal(B) : B;
        C = ln->posWorld;
    }

    const f32 lc = filter_->cost(C, B);
    const f32 g = ln->g + lc;
    const f32 h = filter_->estimate(B, goalWorld_);

    t->parent = ln;
    t->depth = u16(ln->depth + 1);
    t->g = g;
    t->f = h + g;
    setApex(t, A, B, true, (u32(mesh.index()) << 16) | far, farTri, link->id);
    open_.insertSorted(t);

    return 0;
}

bool AStarWithFanning::buildPath(PathResult* result, const AStarNode* node) const {
    // 0x41A220: the corridor from the start's triangle to the node's, by the parents
    result->corridor.clear();
    u32 n = 0;
    for (const AStarNode* p = node; p; p = p->parent) {
        if (n > nodes_.inUse()) return false;
        n++;
    }

    result->corridor.resize(n);
    u32 i = n;
    for (const AStarNode* p = node; p; p = p->parent) {
        CorridorEntry& e = result->corridor[--i];
        e.isLink = p->flags & kLinkNode;
        if (e.isLink == 1) {
            e.link = p->link;
            e.tri = p->parent->tri;
        } else {
            e.tri = p->tri;
        }
    }

    return true;
}

bool AStarWithFanning::buildPartial(PathResult* result) const {
    // 0x4198F0: the reached triangle whose centre is nearest the goal (the first of equals, bucket
    // by bucket), its centre the path's end
    f32 best = 3.40282347e+38f;
    const AStarNode* bestNode = nullptr;
    Vec4 bestCentre;

    for (const AStarNode* head : nodes_.buckets()) {
        for (const AStarNode* n = head; n; n = n->next) {
            if (n->flags & kLinkNode) continue;
            if (u16(n->tri) == 0xFFFF || (n->tri >> 16) == 0xFFFF) continue;
            const Triangle* t = meshes_.triangle(n->tri);
            const Vec4 centre = t ? t->centre : Vec4{};
            const Vec4 d = goalWorld_ - centre;  // [I] a static mesh's frame
            const f32 dd = dot(d, d);

            if (best > dd) {
                best = dd;
                bestNode = n;
                bestCentre = centre;
            }
        }
    }

    if (!bestNode) return true;
    result->endPos = bestCentre;
    return buildPath(result, bestNode);
}

namespace {
constexpr u32 kGrowth = 50;    // +0x200
constexpr u32 kMax = 2000;     // +0x204
constexpr u32 kInitial = 1000; // 0x41A4CA
}  // namespace

AStarNodeHashMap::AStarNodeHashMap() {
    pool_.reserve(kMax);
    for (u32 i = 0; i < kInitial; i++) {
        pool_.push_back(std::make_unique<AStarNode>());
        free_.push_back(pool_.back().get());
    }
}

AStarNodeHashMap::~AStarNodeHashMap() = default;

void AStarNodeHashMap::reset() {
    buckets_.fill(nullptr);
    free_.clear();
    for (auto& n : pool_) free_.push_back(n.get());
    inUse_ = 0;
}

AStarNode* AStarNodeHashMap::alloc() {
    if (free_.empty()) {
        if (pool_.size() == kMax) return nullptr;
        const size_t grow = std::min<size_t>(kGrowth, kMax - pool_.size());
        for (size_t i = 0; i < grow; i++) {
            pool_.push_back(std::make_unique<AStarNode>());
            free_.push_back(pool_.back().get());
        }
    }

    AStarNode* n = free_.back();
    free_.pop_back();
    *n = AStarNode{};  // 0x4371E1: the fields reset (its flags' low three bits, the ids, the costs)
    inUse_++;

    return n;
}

AStarNode* AStarNodeHashMap::find(bool isLink, u32 tri, u64 link) const {
    const u32 key = isLink ? u32(link) : (tri & 0xFFFF);
    u32 walked = 0;
    for (AStarNode* n = buckets_[key & 0x7F]; n; n = n->next) {
        // a triangle node by its triangle, a link node by its link, whichever is asked for
        const bool nodeIsLink = n->flags & 1;
        if (!nodeIsLink && n->tri == tri) return n;
        if (nodeIsLink && n->link == link) return n;
        if (++walked > inUse_) {
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9009,
                           "Infinite loop detected in AStarNodeHashMap::FindNode, nodeType:%d BucketIndex:%u",
                           int(isLink), key);
            return nullptr;
        }
    }

    return nullptr;
}

namespace {
constexpr u8 kInOpen = 4;
}

i32 AStarOpenList::newSlot() {
    if (free_ != -1) {
        const i32 i = free_;
        free_ = slots_[size_t(i)].next;
        return i;
    }

    slots_.push_back({});
    return i32(slots_.size() - 1);
}

void AStarOpenList::pushFront(AStarNode* node) {
    const i32 i = newSlot();
    slots_[size_t(i)] = {node, head_};
    count_++;
    head_ = i;
}

void AStarOpenList::insertAfter(i32 after, AStarNode* node) {
    const i32 i = newSlot();
    slots_[size_t(i)] = {node, slots_[size_t(after)].next};
    slots_[size_t(after)].next = i;
    count_++;
}

void AStarOpenList::remove(AStarNode* node) {
    i32 prev = head_;
    if (slots_[size_t(prev)].node == node) {
        head_ = slots_[size_t(prev)].next;
        slots_[size_t(prev)].next = free_;
        count_--;
        free_ = prev;

        return;
    }

    for (i32 cur = slots_[size_t(prev)].next; cur >= 0 && size_t(cur) < slots_.size(); cur = slots_[size_t(cur)].next) {
        if (slots_[size_t(cur)].node == node) {
            slots_[size_t(prev)].next = slots_[size_t(cur)].next;
            slots_[size_t(cur)].next = free_;
            count_--;
            free_ = cur;

            return;
        }

        prev = cur;
    }
}

AStarNode* AStarOpenList::pop() {
    const i32 i = head_;
    AStarNode* n = slots_[size_t(i)].node;
    head_ = slots_[size_t(i)].next;
    slots_[size_t(i)].next = free_;
    count_--;
    free_ = i;
    n->flags &= u8(~kInOpen);

    return n;
}

void AStarOpenList::insertSorted(AStarNode* node) {
    if (node->flags & kInOpen) remove(node);
    node->flags |= kInOpen;
    i32 cur = head_;
    if (cur >= 0 && size_t(cur) < slots_.size() && slots_[size_t(cur)].node->f < node->f) {
        for (;;) {
            const i32 next = slots_[size_t(cur)].next;
            if (next == -1) break;
            const AStarNode* n = slots_[size_t(next)].node;
            if (!n || !(n->f < node->f)) break;
            cur = next;
        }

        insertAfter(cur, node);
    } else {
        pushFront(node);
    }
}

void AStarOpenList::pushFrontIfAbsent(AStarNode* node) {
    // 0x436FA0: for a node in the list, the slot it's in and the head are found, and swapped only
    // when exactly one of them is a valid index, which never happens; so it stays
    if (node->flags & kInOpen) return;
    node->flags |= kInOpen;
    pushFront(node);
}

}  // namespace LyN::Pilot
