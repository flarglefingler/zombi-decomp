#pragma once

#include <memory>
#include <vector>

#include "Pilot/global_nav_links_manager.h"

// Pilot's segment links ("edge links", the descriptor's kind 1: two segments, each a pair of
// endpoints, that the A* may jump between). A segment link becomes many navlinks: the triangles
// along each segment give sub-segments, and every source sub-segment is linked to every
// destination one. 0x44CA90 builds them (called by 0x433B90 for NavMeshManager vt+0x7C); the
// sections are 0x44D2F0 (the triangles along a segment), 0x44DB50 (the sub-segments), 0x44D5A0
// (the covered ones dropped), 0x44E350 / 0x44DFD0 (the pairs). docs/formats/nav.md 3.7.
namespace LyN::Pilot {

class NavMeshManager;

class EdgeLinkBuilder {
public:
    explicit EdgeLinkBuilder(const NavMeshManager& meshes) : meshes_(meshes) {}

    // The links of one descriptor, in the order the exe registers them (a pair's sides oriented,
    // a pair already made refused by its hash). False, with a warning as the exe's, when the
    // segments' triangles aren't found or no pair gives a link.
    bool build(const NavLinkDesc& desc, std::vector<std::unique_ptr<NavLink>>* out) const;

private:
    const NavMeshManager& meshes_;
};

}  // namespace LyN::Pilot
