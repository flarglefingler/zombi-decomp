#pragma once

#include "Pilot/AstarNodeHashMap.h"
#include "Pilot/AstarOpenList.h"
#include "Pilot/global_nav_links_manager.h"
#include "Pilot/path_cost_filter.h"
#include "Pilot/path_request.h"

// AStarWithFanning (0x50 bytes, constructor 0x418EF0; the Pathfinder's +4): Pilot's A* over the
// navmesh triangles. A node is a triangle with a point it's reached at, the apex: entering a
// neighbour, a node keeps its parent's apex while the straight line from that apex to the goal
// crosses the shared edge (or the apex is the edge's vertex), and otherwise turns at the edge's
// vertex that makes the shorter way, or at the crossing where the mask byte changes. g is the
// length of the path through the apexes, f adds the straight distance to the goal. Nodes that keep
// their parent's apex go to the head of the open list, the others by f. A triangle's navlinks are
// edges too: a link node at the near end, then the far end's triangle. The result is the corridor
// of triangles and links (docs/formats/nav.md 3.4, 3.7).
namespace LyN::Pilot {

class NavMesh;
class NavMeshManager;
struct Triangle;

class AStarWithFanning {
public:
    explicit AStarWithFanning(const NavMeshManager& meshes) : meshes_(meshes) {}

    // 0x418FB0 with the cost filter (this[0]). 0: searched out, 1: the goal reached and its
    // corridor in `result`, 2: no path (a partial one built when the request allows it), 3: out
    // of nodes or no manager, 4: a path that couldn't be built.
    int run(const PathCostFilter& filter, const PathRequest& req, const NavIndex& start, const NavIndex& end,
            PathResult* result);

    // The nodes of the last search (tools: zd_nav prints how many it made).
    const AStarNodeHashMap& nodes() const { return nodes_; }

private:
    int init(const PathRequest& req, const NavIndex& start, const NavIndex& end, PathResult* result);
    int pushStart(const PathRequest& req, const NavIndex& start, PathResult* result);
    int step(const PathRequest& req, PathResult* result);
    int expandStart(AStarNode* node, const NavMesh& mesh, const Vec4& startPos, const PathRequest& req,
                    PathResult* result);
    int expandTriangle(AStarNode* node, const NavMesh& mesh, const PathRequest& req, PathResult* result);
    int expandEdge(AStarNode* node, const NavMesh& mesh, const Triangle& tri, u32 edge, const PathRequest& req);
    int expandLinks(AStarNode* node, const NavMesh& mesh, const PathRequest& req);
    int expandLinkNode(AStarNode* node, const NavMesh& mesh);

    // 0x404120: one of a link side's points in the world (through its mesh's frame when it moves)
    Vec4 sidePoint(const NavLink::Side& side, int index) const;
    static void setApex(AStarNode* n, const Vec4& pos, const Vec4& posWorld, bool apexFlag, u32 vertex, u32 pointTri,
                        u64 link);
    bool canEnter(const AStarNode* node, const NavMesh& mesh, const Triangle& tri, u32 next,
                  const PathRequest& req) const;
    bool areaAllows(const Triangle& from, const Triangle& to, const PathRequest& req) const;
    bool pointIsEdgeVertex(const AStarNode* node, const NavMesh& mesh, const u32 edge[2]) const;
    AStarNode* nodeFor(AStarNode* existing, u32 tri);
    int keepApex(AStarNode* existing, AStarNode* parent, u32 next, bool apexIsVertex);
    int turnAt(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const Vec4& point);
    int turnAtVertex(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const u32 edge[2],
                     const Vec4& p0, const Vec4& p1);
    static void copyApex(AStarNode* to, const AStarNode* from);
    bool buildPath(PathResult* result, const AStarNode* node) const;
    bool buildPartial(PathResult* result) const;

    const NavMeshManager& meshes_;
    const PathCostFilter* filter_ = nullptr;  // +0
    u16 frameMesh_ = 0xFFFF;                  // +4: the moving mesh whose frame the goal is in
    u32 goalTri_ = kNoTriangle;               // +0x1C
    Vec4 goalLocal_;                          // +0x20
    Vec4 goalWorld_;                          // +0x30
    AStarNodeHashMap nodes_;                  // +0x40 → +0
    AStarOpenList open_;                      // +0x40 → +4
};

}  // namespace LyN::Pilot
