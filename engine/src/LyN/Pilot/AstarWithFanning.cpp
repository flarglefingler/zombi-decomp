#include "Pilot/AstarWithFanning.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Pilot/Geometry.h"
#include "Pilot/NavMeshManager.h"

// AstarWithFanning (source): Pilot's A* over the navmesh triangles. Four parts, in this order: the search's helpers
// and its expand functions (AStarWithFanning: one function per exe routine, each cited by its address), then the node
// map (AStarNodeHashMap: the pool of nodes and the 128 buckets they are found in), then the open list (AStarOpenList:
// the nodes to expand, kept in increasing f). The classes are in AstarWithFanning.h.
// Specified in docs/formats/nav.md 3.4 and 3.7.
// Was: AstarWithFanning.cpp (AStarWithFanning), AstarNodeHashMap.cpp (AStarNodeHashMap), AstarOpenList.cpp
//      (AStarOpenList).
//
// The unit is built with -ffp-contract=off; the expand functions below keep their float expressions in the exe's
// operation order and none of them is cut into steps (each mirrors one exe routine).

namespace LyN::Pilot {

namespace {

constexpr f32 kSameCost = 0.00100000005f;  // 0xD2506C

// What a function of the search returns (run, init, step and the expand functions; 0 is "still searching")
constexpr int kGoalReached = 1;  // the goal's corridor is in the result
constexpr int kNoPath = 2;       // searched out with no path, or a request that can't have one
constexpr int kOutOfNodes = 3;   // the pool is out of nodes, or there is no manager / mesh
constexpr int kPathNotBuilt = 4; // a path (or a partial one) that couldn't be built

// The coded warnings of the search and its node map ([Pilot]WRN....)
constexpr int kLogStartNotNavigable = 9010;  // 0x4190F0: the request's start surface is empty
constexpr int kLogDestNotNavigable = 9011;   // 0x4190F0: the request's dest surface shares nothing with the start's
constexpr int kLogNodeMapLoop = 9009;        // AStarNodeHashMap::FindNode (0x436DF0): a bucket's chain loops

// AStarNode::flags (+0x4E)
constexpr u8 kLinkNode = 1;  // a link node (a navlink), not a triangle's
constexpr u8 kApexFlag = 2;  // [I: set by link nodes only]
constexpr u8 kInOpen = 4;    // the node is in the open list

// Triangle::flags (0x436CE0)
constexpr u8 kTriangleImpassable = 8;     // bit 3: the triangle can't be entered
constexpr u8 kTriangleAreaTested = 0x10;  // bit 4: the area type is tested against the request's patch type

// NavLink::flags (+0x25)
constexpr u8 kLinkOneWay = 1;  // bit 0: side 0 to side 1 only
constexpr u8 kLinkActive = 2;  // bit 1: the link can be used

// PathEndpoint::flags (+0x47): bit 1 `InactiveMesh` (docs/formats/nav.md, the endpoint's flags)
constexpr u8 kEndpointInactiveMesh = 2;

// An id made of two halves: (mesh index << 16) | the triangle or vertex index
constexpr int kMeshIndexShift = 16;
constexpr int kNoIndex = 0xFFFF;          // a half with no value: no mesh, no triangle, no vertex
constexpr u32 kLowHalfMask = 0xFFFF;      // the low half: a triangle's or a vertex's index in its mesh
constexpr u64 kNoLink = ~u64(0);          // a triangle node's link id (and the find's "any" link)
constexpr f32 kVertexTolerance = 9.99999997e-07f;  // 1e-6: the positions at a vertex are equal within it (0x436240)
constexpr f32 kFloatMax = 3.40282347e+38f;         // the largest f32: the start of buildPartial's minimum

constexpr int kCornerCount = 3;  // a triangle's corners and its edges

// AStarNodeHashMap's pool
constexpr u32 kGrowth = 50;     // +0x200: nodes added when the pool runs dry
constexpr u32 kMax = 2000;      // +0x204: nodes at most
constexpr u32 kInitial = 1000;  // 0x41A4CA: nodes made up front

bool avoided(const PathRequest& request, u32 triangle) {
    return std::find(request.avoid.begin(), request.avoid.end(), triangle) != request.avoid.end();
}

// An existing node is updated only when the new way is cheaper by more than 0.001, or as cheap
// within it and shorter by more than one node (0x4364F9, 0x4363C0, 0x436701, 0x436A03)
bool better(f32 newF, const AStarNode* parent, const AStarNode* existing) {
    if (newF > existing->f) return false;
    if (kSameCost < std::fabs(newF - existing->f)) return true;
    return i32(parent->depth) < i32(existing->depth) - 1;
}

}  // namespace

int AStarWithFanning::run(const PathCostFilter& filter, const PathRequest& request, const NavIndex& start,
                          const NavIndex& end, PathResult* result) {
    // 0x418FB0
    filter_ = &filter;
    int status = init(request, start, end, result);
    if (status != 0) return status;

    while (open_.count() != 0 && status == 0) {
        status = step(request, result);
    }

    if (status != 0) return status;
    if (request.partial && !buildPartial(result)) return kPathNotBuilt;

    return open_.count() != 0 ? 0 : kNoPath;
}

int AStarWithFanning::init(const PathRequest& request, const NavIndex& start, const NavIndex& end, PathResult* result) {
    // 0x4190F0 ("ComputeAStarPath")
    if (request.start.surface == 0) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogStartNotNavigable,
                       "Error: Requested path with source position on non-navigable surface.");
        return kNoPath;
    }

    if ((request.dest.surface & request.start.surface) == 0) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, kLogDestNotNavigable,
                       "Error: Requested path with dest position on non-navigable surface.");
        return kNoPath;
    }

    const NavMesh* mesh = meshes_.meshOf(start.tri);
    goalTri_ = end.tri;
    goalWorld_ = end.pos;
    goalLocal_ = goalWorld_;
    frameMesh_ = mesh && mesh->isMoving() ? mesh->index() : kNoMeshFrame;
    if (mesh && mesh->isMoving()) goalLocal_ = mesh->toLocal(goalWorld_);
    nodes_.reset();  // 0x41A550
    open_.reset();

    return pushStart(request, start, result);
}

int AStarWithFanning::pushStart(const PathRequest& request, const NavIndex& start, PathResult* result) {
    // 0x434D20: the start's node (never in the open list), then its triangle expanded
    AStarNode* node = nodes_.alloc();
    if (!node) return kOutOfNodes;

    nodes_.insert(node, start.tri);
    node->flags &= u8(~kLinkNode);
    node->tri = start.tri;

    const f32 estimateToGoal = filter_->estimate(start.posLocal, goalLocal_);
    node->parent = nullptr;
    node->g = 0;
    node->f = estimateToGoal;
    node->depth = 1;
    node->pos = start.posLocal;
    node->posWorld = start.pos;
    node->flags &= u8(~kApexFlag);
    node->vertex = AStarNode::kNone;
    node->pointTri = start.tri;
    node->extra[0] = AStarNode::kNone;
    node->extra[1] = AStarNode::kNone;

    const NavMesh* mesh = meshes_.meshOf(node->tri);
    const int status = expandStart(node, *mesh, start.posLocal, request, result);
    if (status == 0) return open_.count() == 0 ? kNoPath : 0;

    return status;
}

int AStarWithFanning::step(const PathRequest& request, PathResult* result) {
    // 0x4192D0: the head expanded
    AStarNode* node = open_.pop();

    // A link node's mesh: its first triangle ancestor's (0x413D80; none, 0xFFFF)
    u16 meshIndex = u16(node->tri >> kMeshIndexShift);
    if (node->flags & kLinkNode) {
        meshIndex = kNoIndex;

        for (const AStarNode* ancestor = node->parent; ancestor; ancestor = ancestor->parent) {
            if (!(ancestor->flags & kLinkNode)) {
                meshIndex = u16(ancestor->tri >> kMeshIndexShift);
                break;
            }
        }
    }

    const NavMesh* mesh = meshes_.meshByIndex(meshIndex);
    if (!mesh) return kOutOfNodes;
    if (node->flags & kLinkNode) return expandLinkNode(node, *mesh);  // 0x4357E0

    return expandTriangle(node, *mesh, request, result);
}

bool AStarWithFanning::areaAllows(const Triangle& from, const Triangle& to, const PathRequest& request) const {
    // leaving an area-tested triangle the request's patch type refuses, the next one's area isn't
    // tested; otherwise an area-tested next triangle must be within it. The mask byte: from a
    // triangle sharing the request's mask, only into one that shares it too
    const u8 patch = request.start.patchType;
    const bool fromRefused = (from.flags & kTriangleAreaTested) && u8((from.areaType ^ patch) & ~patch);
    if (!fromRefused && (to.flags & kTriangleAreaTested) && u8((to.areaType ^ patch) & ~patch)) return false;

    const u8 mask = request.start.areaType;
    if ((from.mask & mask) && !(to.mask & mask)) return false;

    return true;
}

bool AStarWithFanning::canEnter(const AStarNode* node, const NavMesh& mesh, const Triangle& triangle, u32 next,
                                const PathRequest& request) const {
    // 0x436CE0
    if (u16(next >> kMeshIndexShift) != mesh.index() && !(request.dest.flags & kEndpointInactiveMesh)) {
        // [I] every loaded mesh is active (NavMesh vt+0)
        if (!meshes_.meshOf(next)) return false;
    }

    if (u16(next) == kNoIndex || (next >> kMeshIndexShift) == kNoIndex) return false;
    if (avoided(request, next)) return false;

    const Triangle* nextTriangle = meshes_.triangle(next);
    if (!nextTriangle || (nextTriangle->flags & kTriangleImpassable)) return false;
    if (!areaAllows(triangle, *nextTriangle, request)) return false;

    // not back into the parent's triangle
    if (node->parent && !(node->parent->flags & kLinkNode) && next == node->parent->tri) return false;

    return true;
}

bool AStarWithFanning::pointIsEdgeVertex(const AStarNode* node, const NavMesh& mesh, const u32 edge[2]) const {
    // 0x436240: the node's apex is one of the edge's two vertices (by index in the same mesh, by
    // position within 1e-6 in another)
    if (u16(node->vertex) == kNoIndex) return false;
    if (u16(node->vertex >> kMeshIndexShift) == mesh.index()) {
        return edge[0] == u16(node->vertex) || edge[1] == u16(node->vertex);
    }

    const NavMesh* other = meshes_.meshByIndex(u16(node->vertex >> kMeshIndexShift));
    if (!other) return false;

    const Vec4& apex = other->vertex(u16(node->vertex));

    return nearlyEqual(mesh.vertex(edge[0]), apex, kVertexTolerance) ||
           nearlyEqual(mesh.vertex(edge[1]), apex, kVertexTolerance);
}

AStarNode* AStarWithFanning::nodeFor(AStarNode* existing, u32 triangle) {
    if (existing) return existing;

    AStarNode* node = nodes_.alloc();
    if (!node) return nullptr;

    nodes_.insert(node, triangle);
    node->flags &= u8(~kLinkNode);
    node->tri = triangle;

    return node;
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
        if (apexIsVertex && parent->vertex != existing->vertex && u16(existing->vertex) != kNoIndex) {
            const f32 stepCost = filter_->cost(parent->posWorld, existing->posWorld);
            newF = (existing->f - existing->g) + (parent->g + stepCost);
        }

        if (!better(newF, parent, existing)) return 0;
    }

    AStarNode* node = nodeFor(existing, next);
    if (!node) return kOutOfNodes;

    node->parent = parent;
    node->g = parent->g;
    node->f = parent->f;
    node->depth = u16(parent->depth + 1);
    copyApex(node, parent);
    open_.pushFrontIfAbsent(node);  // 0x436FA0

    return 0;
}

int AStarWithFanning::turnAt(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const Vec4& point) {
    // 0x436620: the apex moves to where the line to the goal crosses the edge (the mask byte
    // changes there)
    const f32 stepCost = filter_->cost(parent->pos, point);
    const f32 estimateToGoal = filter_->estimate(point, goalLocal_);
    const f32 totalCost = (stepCost + parent->g) + estimateToGoal;

    // the exe tests the parent's f here, not the new one
    if (existing && !better(parent->f, parent, existing)) return 0;

    AStarNode* node = nodeFor(existing, next);
    if (!node) return kOutOfNodes;

    node->parent = parent;
    node->depth = u16(parent->depth + 1);
    node->f = totalCost;
    node->g = parent->g + stepCost;
    node->pos = point;
    node->posWorld = mesh.toWorld(point);
    node->flags &= u8(~kApexFlag);
    node->vertex = (u32(mesh.index()) << kMeshIndexShift) | kNoIndex;
    node->pointTri = next;
    node->extra[0] = AStarNode::kNone;
    node->extra[1] = AStarNode::kNone;
    open_.insertSorted(node);  // 0x436F10

    return 0;
}

int AStarWithFanning::turnAtVertex(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next,
                                   const u32 edge[2], const Vec4& point0, const Vec4& point1) {
    // 0x436880: the apex moves to the edge's vertex with the smaller cost plus estimate (the
    // second on a tie)
    const f32 cost0 = filter_->cost(parent->pos, point0);
    const f32 estimate0 = filter_->estimate(point0, goalLocal_);
    const f32 cost1 = filter_->cost(parent->pos, point1);
    const f32 estimate1 = filter_->estimate(point1, goalLocal_);
    const bool first = (estimate1 + cost1) > (estimate0 + cost0);
    const Vec4& point = first ? point0 : point1;
    const u32 vertex = first ? edge[0] : edge[1];
    const f32 costSoFar = parent->g + (first ? cost0 : cost1);
    const f32 totalCost = (first ? estimate0 : estimate1) + costSoFar;

    if (existing && !better(totalCost, parent, existing)) return 0;

    AStarNode* node = nodeFor(existing, next);
    if (!node) return kOutOfNodes;

    node->depth = u16(parent->depth + 1);
    node->parent = parent;
    node->g = costSoFar;
    node->f = totalCost;
    node->pos = point;
    node->posWorld = mesh.toWorld(point);
    node->flags &= u8(~kApexFlag);
    node->vertex = (u32(mesh.index()) << kMeshIndexShift) | (i32(vertex) < 0 ? kNoIndex : (vertex & kLowHalfMask));
    node->pointTri = next;
    node->extra[0] = AStarNode::kNone;
    node->extra[1] = AStarNode::kNone;
    open_.insertSorted(node);

    return 0;
}

int AStarWithFanning::expandStart(AStarNode* node, const NavMesh& mesh, const Vec4& startPos,
                                  const PathRequest& request, PathResult* result) {
    // 0x434E60: the start's point is inside its triangle. The edge the line to the goal leaves by
    // (0x434BE0: the first of edges 0, 1, 2 it crosses) is entered at the start's apex, or where
    // it crosses when the mask byte changes; the other two at their vertex on that edge (with no
    // such edge, at their vertex nearer the goal in XY).
    // Kept whole: this mirrors one exe routine, and its float expressions are in the exe's order.
    const u16 triangleIndex = u16(node->tri);
    const Triangle& triangle = *mesh.triangle(triangleIndex);
    if (filter_->isGoal(node->tri)) return buildPath(result, node) ? kGoalReached : kPathNotBuilt;

    i32 exitEdge = -1;
    f32 edgeT = 0;
    f32 lineT = 0;

    for (u32 i = 0; i < kCornerCount && exitEdge < 0; i++) {
        if (segmentsCross(mesh.vertex(triangle.v[i]), mesh.vertex(triangle.v[(i + 1) % kCornerCount]), startPos,
                          goalLocal_, &edgeT, &lineT)) {
            exitEdge = i32(i);
        }
    }

    const u32 exitVertexA = exitEdge >= 0 ? triangle.v[u32(exitEdge)] : AStarNode::kNone;
    const u32 exitVertexB = exitEdge >= 0 ? triangle.v[(u32(exitEdge) + 1) % kCornerCount] : AStarNode::kNone;

    for (u32 edge = 0; edge < kCornerCount; edge++) {
        u16 neighbourMesh, neighbourTriangle;
        mesh.neighbour(triangleIndex, edge, &neighbourMesh, &neighbourTriangle);
        const u32 next = (u32(neighbourMesh) << kMeshIndexShift) | neighbourTriangle;
        if (neighbourMesh != mesh.index() && !(request.dest.flags & kEndpointInactiveMesh) &&
            !meshes_.meshByIndex(neighbourMesh)) {
            continue;
        }

        if (neighbourTriangle == kNoIndex || neighbourMesh == kNoIndex) continue;
        if (avoided(request, next)) continue;

        const Triangle* nextTriangle = meshes_.triangle(next);
        if (!nextTriangle || (nextTriangle->flags & kTriangleImpassable) ||
            !areaAllows(triangle, *nextTriangle, request)) {
            continue;
        }

        AStarNode* newNode = nodes_.alloc();
        if (!newNode) return kOutOfNodes;

        nodes_.insert(newNode, next);
        newNode->flags &= u8(~kLinkNode);
        newNode->tri = next;

        if (i32(edge) == exitEdge) {
            if (nextTriangle->mask == triangle.mask) {
                newNode->depth = u16(node->depth + 1);
                newNode->parent = node;
                newNode->g = node->g;
                newNode->f = node->f;
                copyApex(newNode, node);  // 0x4361D0
                open_.pushFrontIfAbsent(newNode);
            } else {
                const Vec4 point = (goalLocal_ - node->pos) * lineT + node->pos;
                const f32 costSoFar = filter_->cost(node->pos, point) + node->g;
                const f32 estimateToGoal = filter_->estimate(point, goalLocal_);

                newNode->parent = node;
                newNode->depth = u16(node->depth + 1);
                newNode->g = costSoFar;
                newNode->f = estimateToGoal + costSoFar;
                newNode->pos = point;
                newNode->posWorld = mesh.toWorld(point);
                newNode->flags &= u8(~kApexFlag);
                newNode->vertex = (u32(mesh.index()) << kMeshIndexShift) | kNoIndex;
                newNode->pointTri = next;
                newNode->extra[0] = AStarNode::kNone;  // 0xD23438
                newNode->extra[1] = AStarNode::kNone;
                open_.insertSorted(newNode);
            }

            continue;
        }

        const u32 vertex0 = triangle.v[edge];
        const u32 vertex1 = triangle.v[(edge + 1) % kCornerCount];
        u32 vertex;

        if (exitEdge < 0) {
            const Vec4 toGoal0 = mesh.vertex(vertex0) - goalLocal_;
            const Vec4 toGoal1 = mesh.vertex(vertex1) - goalLocal_;
            const f32 distanceSquared0 = toGoal0.x * toGoal0.x + toGoal0.y * toGoal0.y;
            const f32 distanceSquared1 = toGoal1.x * toGoal1.x + toGoal1.y * toGoal1.y;

            vertex = distanceSquared1 > distanceSquared0 ? vertex0 : vertex1;
        } else {
            vertex = (vertex0 == exitVertexA || vertex0 == exitVertexB) ? vertex0 : vertex1;
        }

        const Vec4 point = mesh.vertex(vertex);
        const f32 costSoFar = filter_->cost(node->pos, point) + node->g;
        const f32 estimateToGoal = filter_->estimate(point, goalLocal_);

        newNode->parent = node;
        newNode->depth = u16(node->depth + 1);
        newNode->g = costSoFar;
        newNode->f = estimateToGoal + costSoFar;
        newNode->pos = point;
        newNode->posWorld = mesh.toWorld(point);
        newNode->flags &= u8(~kApexFlag);
        newNode->vertex = (u32(mesh.index()) << kMeshIndexShift) | (vertex & kLowHalfMask);
        newNode->pointTri = next;
        newNode->extra[0] = AStarNode::kNone;
        newNode->extra[1] = AStarNode::kNone;
        open_.insertSorted(newNode);
    }

    return expandLinks(node, mesh, request);
}

int AStarWithFanning::expandTriangle(AStarNode* node, const NavMesh& mesh, const PathRequest& request,
                                     PathResult* result) {
    // 0x419830
    const Triangle& triangle = *mesh.triangle(u16(node->tri));
    if (filter_->isGoal(node->tri)) {
        result->cost = node->f;
        return buildPath(result, node) ? kGoalReached : kPathNotBuilt;
    }

    // 0x41A320: the goal in this mesh's frame (a static mesh: the world's)
    const u16 frame = mesh.isMoving() ? mesh.index() : kNoMeshFrame;
    if (frame != frameMesh_) {
        frameMesh_ = frame;
        goalLocal_ = mesh.toLocal(goalWorld_);
    }

    for (u32 edge = 0; edge < kCornerCount; edge++) {
        const int status = expandEdge(node, mesh, triangle, edge, request);
        if (status != 0) return status;
    }

    return expandLinks(node, mesh, request);
}

int AStarWithFanning::expandEdge(AStarNode* node, const NavMesh& mesh, const Triangle& triangle, u32 edge,
                                 const PathRequest& request) {
    // 0x4355F0
    u16 neighbourMesh, neighbourTriangle;
    mesh.neighbour(u16(node->tri), edge, &neighbourMesh, &neighbourTriangle);
    const u32 next = (u32(neighbourMesh) << kMeshIndexShift) | neighbourTriangle;
    if (!canEnter(node, mesh, triangle, next, request)) return 0;

    AStarNode* existing = nodes_.find(false, next, kNoLink);
    const u32 vertices[2] = {triangle.v[edge], triangle.v[(edge + 1) % kCornerCount]};
    if (!(node->flags & kApexFlag) && pointIsEdgeVertex(node, mesh, vertices)) {
        return keepApex(existing, node, next, true);
    }

    const Vec4& point0 = mesh.vertex(vertices[0]);
    const Vec4& point1 = mesh.vertex(vertices[1]);
    const Triangle* nextTriangle = meshes_.triangle(next);
    f32 lineT, edgeT;

    if (segmentsCross(node->pos, goalLocal_, point0, point1, &lineT, &edgeT)) {
        if (nextTriangle->mask == triangle.mask) return keepApex(existing, node, next, false);

        const Vec4 point = (goalLocal_ - node->pos) * lineT + node->pos;

        return turnAt(existing, node, mesh, next, point);
    }

    return turnAtVertex(existing, node, mesh, next, vertices, point0, point1);
}

void AStarWithFanning::setApex(AStarNode* node, const Vec4& pos, const Vec4& posWorld, bool apexFlag, u32 vertex,
                               u32 pointTri, u64 link) {
    // 0x4361D0: the node's point, whether it's a link's end (flag 2), its vertex id, the triangle
    // it's placed for and the link it's an end of (+0x38)
    node->pos = pos;
    node->posWorld = posWorld;
    node->flags = u8((node->flags & ~kApexFlag) | (apexFlag ? kApexFlag : 0));
    node->vertex = vertex;
    node->pointTri = pointTri;
    node->extra[0] = u32(link);
    node->extra[1] = u32(link >> 32);
}

Vec4 AStarWithFanning::sidePoint(const NavLink::Side& side, int index) const {
    const NavMesh* mesh = meshes_.meshOf(side.tri);
    const Vec4& point = index ? side.p1 : side.p0;

    return mesh && mesh->isMoving() ? mesh->toWorld(point) : point;
}

int AStarWithFanning::expandLinks(AStarNode* node, const NavMesh& mesh, const PathRequest& request) {
    // 0x435BE0: the links leaving the node's triangle (GlobalNavLinksManager 0x41D210), in their
    // order: active, of a type the request allows, with the state bits it needs, from side 0 when
    // one-way, to a far triangle on a mesh of its surface that isn't avoided ([V] the far
    // triangle's area, mask and impassable bit, and the link's layer, aren't tested:
    // docs/known-bugs.md #68). Each makes or improves the link's node at the near end: g to there,
    // f with the straight jump to the far end and the estimate from it (no fixed cost)
    const GlobalNavLinksManager* links = meshes_.links();
    if (!links) return 0;

    const u32 nodeTriangle = node->tri;
    const std::vector<NavLink*>* departing = links->departures(mesh.index(), u16(nodeTriangle));
    if (!departing) return 0;

    for (NavLink* link : *departing) {
        if (!(link->flags & kLinkActive)) continue;

        const u64 requestLinkTypes = request.start.navlinkType;
        if (((u32(requestLinkTypes) & link->typeLo) | (u32(requestLinkTypes >> 32) & link->typeHi)) == 0) continue;
        if ((link->state & request.start.navLinkState) != request.start.navLinkState) continue;

        // (+0xB4, the links to avoid: always empty)
        // (its list holds only its own triangles' links, so a side is always found)
        int side;
        if (link->side[0].tri == nodeTriangle) {
            side = 0;
        } else if (link->side[1].tri == nodeTriangle) {
            side = 1;
        } else {
            side = -1;
        }

        if (side < 0) continue;
        if ((link->flags & kLinkOneWay) && side != 0) continue;

        const NavLink::Side& nearSide = link->side[side];
        const NavLink::Side& farSide = link->side[1 - side];
        const NavMesh* farMesh = meshes_.meshOf(farSide.tri);

        if (!farMesh) continue;
        if ((request.start.surface & u32(farMesh->kind())) == 0) continue;

        // ([I] every loaded mesh is active, vt+0)
        if (avoided(request, farSide.tri)) continue;

        // 0x435BE0: the near end in this mesh, both ends through their own frames. A point link
        // (kind 0) has them as its sides' points; a segment link's near end is the point of the
        // near segment nearest this node's apex, its far end the point of the far segment nearest
        // the goal (0x407690)
        Vec4 nearLocal = nearSide.p0;
        Vec4 nearWorld = mesh.toWorld(nearSide.p0);
        Vec4 farWorld = farMesh->toWorld(farSide.p0);

        if (link->kind != 0) {
            Vec4 closestNear, closestFar;
            closestOnSegment(node->posWorld, sidePoint(nearSide, 0), sidePoint(nearSide, 1), &closestNear);
            closestOnSegment(goalWorld_, sidePoint(farSide, 0), sidePoint(farSide, 1), &closestFar);
            nearWorld = closestNear;
            nearLocal = mesh.isMoving() ? mesh.toLocal(closestNear) : closestNear;
            farWorld = closestFar;
        }

        const f32 costToLink = filter_->cost(node->pos, nearLocal);
        const f32 costSoFar = node->g + costToLink;
        const f32 jumpCost = filter_->cost(nearWorld, farWorld);  // vt+0x10 (0x413CB0 → vt+0xC)
        const f32 estimateToGoal = filter_->estimate(farWorld, goalWorld_);
        const f32 totalCost = (estimateToGoal + jumpCost) + costSoFar;
        AStarNode* linkNode = nodes_.find(true, kNoTriangle, link->id);  // by its Pilot id alone

        if (linkNode) {
            if (!better(totalCost, node, linkNode)) continue;
        } else {
            // 0x436E80
            linkNode = nodes_.alloc();
            if (!linkNode) return kOutOfNodes;

            nodes_.insert(linkNode, u32(link->id));
            linkNode->flags |= kLinkNode;
            linkNode->link = link->id;
        }

        linkNode->g = costSoFar;  // (without the jump, which f holds)
        linkNode->depth = u16(node->depth + 1);
        linkNode->parent = node;
        linkNode->f = totalCost;
        setApex(linkNode, nearLocal, nearWorld, true, (u32(mesh.index()) << kMeshIndexShift) | u32(side), nodeTriangle,
                link->id);
        open_.insertSorted(linkNode);  // 0x436F10
    }

    return 0;
}

int AStarWithFanning::expandLinkNode(AStarNode* linkNode, const NavMesh& mesh) {
    // 0x4357E0: the far end's triangle reached at the far end's point, over the jump. The far node
    // is tested against the link node's f, not the new one (known-bugs.md #66, as #45 at a crossing),
    // and its vertex id takes the departure mesh's index (#67)
    if (!(linkNode->flags & kLinkNode)) return kOutOfNodes;

    const GlobalNavLinksManager* links = meshes_.links();
    const NavLink* link = links ? links->find(linkNode->link) : nullptr;
    if (!link) return kOutOfNodes;
    if (!(linkNode->flags & kApexFlag)) return kOutOfNodes;

    const u32 side = u16(linkNode->vertex);
    const u32 far = 1 - side;
    const u32 farTriangle = link->side[far].tri;

    if (!meshes_.meshByIndex(u16(farTriangle >> kMeshIndexShift))) return 0;

    AStarNode* farNode = nodes_.find(false, farTriangle, kNoLink);
    if (farNode) {
        if (!better(linkNode->f, linkNode, farNode)) return 0;
    } else {
        farNode = nodeFor(nullptr, farTriangle);  // 0x436ED0
        if (!farNode) return kOutOfNodes;
    }

    const NavMesh* farMesh = meshes_.meshOf(farTriangle);
    const NavMesh* nearMesh = meshes_.meshOf(link->side[side].tri);
    Vec4 farLocal = link->side[far].p0;
    Vec4 farWorld = farMesh->toWorld(link->side[far].p0);
    Vec4 nearWorld = nearMesh ? nearMesh->toWorld(link->side[side].p0) : link->side[side].p0;

    if (link->kind != 0) {
        // the far segment's point nearest the goal; the near end is the link node's own point
        closestOnSegment(goalWorld_, sidePoint(link->side[far], 0), sidePoint(link->side[far], 1), &farWorld);
        farLocal = farMesh->isMoving() ? farMesh->toLocal(farWorld) : farWorld;
        nearWorld = linkNode->posWorld;
    }

    const f32 jumpCost = filter_->cost(nearWorld, farWorld);
    const f32 costSoFar = linkNode->g + jumpCost;
    const f32 estimateToGoal = filter_->estimate(farWorld, goalWorld_);

    farNode->parent = linkNode;
    farNode->depth = u16(linkNode->depth + 1);
    farNode->g = costSoFar;
    farNode->f = estimateToGoal + costSoFar;
    setApex(farNode, farLocal, farWorld, true, (u32(mesh.index()) << kMeshIndexShift) | far, farTriangle, link->id);
    open_.insertSorted(farNode);

    return 0;
}

bool AStarWithFanning::buildPath(PathResult* result, const AStarNode* node) const {
    // 0x41A220: the corridor from the start's triangle to the node's, by the parents
    result->corridor.clear();

    u32 count = 0;
    for (const AStarNode* ancestor = node; ancestor; ancestor = ancestor->parent) {
        if (count > nodes_.inUse()) return false;
        count++;
    }

    result->corridor.resize(count);

    u32 i = count;
    for (const AStarNode* ancestor = node; ancestor; ancestor = ancestor->parent) {
        CorridorEntry& entry = result->corridor[--i];
        entry.isLink = ancestor->flags & kLinkNode;
        if (entry.isLink == 1) {
            entry.link = ancestor->link;
            entry.tri = ancestor->parent->tri;
        } else {
            entry.tri = ancestor->tri;
        }
    }

    return true;
}

bool AStarWithFanning::buildPartial(PathResult* result) const {
    // 0x4198F0: the reached triangle whose centre is nearest the goal (the first of equals, bucket
    // by bucket), its centre the path's end
    f32 best = kFloatMax;
    const AStarNode* bestNode = nullptr;
    Vec4 bestCentre;

    for (const AStarNode* head : nodes_.buckets()) {
        for (const AStarNode* node = head; node; node = node->next) {
            if (node->flags & kLinkNode) continue;
            if (u16(node->tri) == kNoIndex || (node->tri >> kMeshIndexShift) == kNoIndex) continue;

            const Triangle* triangle = meshes_.triangle(node->tri);
            const Vec4 centre = triangle ? triangle->centre : Vec4{};
            const Vec4 toGoal = goalWorld_ - centre;  // [I] a static mesh's frame
            const f32 distanceSquared = dot(toGoal, toGoal);

            if (best > distanceSquared) {
                best = distanceSquared;
                bestNode = node;
                bestCentre = centre;
            }
        }
    }

    if (!bestNode) return true;

    result->endPos = bestCentre;

    return buildPath(result, bestNode);
}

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

    for (auto& node : pool_) {
        free_.push_back(node.get());
    }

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

    AStarNode* node = free_.back();
    free_.pop_back();
    *node = AStarNode{};  // 0x4371E1: the fields reset (its flags' low three bits, the ids, the costs)
    inUse_++;

    return node;
}

AStarNode* AStarNodeHashMap::find(bool isLink, u32 tri, u64 link) const {
    const u32 key = isLink ? u32(link) : (tri & kLowHalfMask);
    u32 walked = 0;

    for (AStarNode* node = buckets_[key & kBucketMask]; node; node = node->next) {
        // a triangle node by its triangle, a link node by its link, whichever is asked for
        const bool nodeIsLink = node->flags & kLinkNode;
        if (!nodeIsLink && node->tri == tri) return node;
        if (nodeIsLink && node->link == link) return node;

        if (++walked > inUse_) {
            Gear::logCoded("Pilot", Gear::Severity::Warning, kLogNodeMapLoop,
                           "Infinite loop detected in AStarNodeHashMap::FindNode, nodeType:%d BucketIndex:%u",
                           int(isLink), key);
            return nullptr;
        }
    }

    return nullptr;
}

i32 AStarOpenList::newSlot() {
    if (free_ != -1) {
        const i32 slot = free_;
        free_ = slots_[size_t(slot)].next;

        return slot;
    }

    slots_.push_back({});

    return i32(slots_.size() - 1);
}

void AStarOpenList::pushFront(AStarNode* node) {
    const i32 slot = newSlot();
    slots_[size_t(slot)] = {node, head_};
    count_++;
    head_ = slot;
}

void AStarOpenList::insertAfter(i32 after, AStarNode* node) {
    const i32 slot = newSlot();
    slots_[size_t(slot)] = {node, slots_[size_t(after)].next};
    slots_[size_t(after)].next = slot;
    count_++;
}

void AStarOpenList::remove(AStarNode* node) {
    i32 previous = head_;
    if (slots_[size_t(previous)].node == node) {
        head_ = slots_[size_t(previous)].next;
        slots_[size_t(previous)].next = free_;
        count_--;
        free_ = previous;

        return;
    }

    for (i32 current = slots_[size_t(previous)].next; current >= 0 && size_t(current) < slots_.size();
         current = slots_[size_t(current)].next) {
        if (slots_[size_t(current)].node == node) {
            slots_[size_t(previous)].next = slots_[size_t(current)].next;
            slots_[size_t(current)].next = free_;
            count_--;
            free_ = current;

            return;
        }

        previous = current;
    }
}

AStarNode* AStarOpenList::pop() {
    const i32 slot = head_;
    AStarNode* node = slots_[size_t(slot)].node;
    head_ = slots_[size_t(slot)].next;
    slots_[size_t(slot)].next = free_;
    count_--;
    free_ = slot;
    node->flags &= u8(~kInOpen);

    return node;
}

void AStarOpenList::insertSorted(AStarNode* node) {
    if (node->flags & kInOpen) remove(node);

    node->flags |= kInOpen;

    i32 current = head_;
    if (current >= 0 && size_t(current) < slots_.size() && slots_[size_t(current)].node->f < node->f) {
        for (;;) {
            const i32 next = slots_[size_t(current)].next;
            if (next == -1) break;

            const AStarNode* nextNode = slots_[size_t(next)].node;
            if (!nextNode || !(nextNode->f < node->f)) break;

            current = next;
        }

        insertAfter(current, node);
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
