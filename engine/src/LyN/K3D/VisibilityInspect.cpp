// Tools only: the sector system's tree and sectors printed (zd_scene --sectors, docs/formats/world.md); the class's own
// code is Visibility.cpp. SectorSystem::print writes one line for the spatial tree (nodes, leaves, entries), then per
// registered sector its name, flags, level mask and box, its visible and active lists and its portals (with the
// portal's vertices when the debug variable for them is set).

#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "K3D/Visibility.h"

namespace LyN::K3D {

void SectorSystem::print() const {
    size_t leaves = 0, entries = 0;
    for (const Node& node : tree_) {
        leaves += node.leaf;
        entries += node.sectors.size();
    }

    std::printf("sector tree: %zu nodes, %zu leaves holding %zu entries\n", tree_.size(), leaves, entries);

    for (size_t i = 1; i < sectors_.size(); i++) {
        const Sector& sector = sectors_[i];
        if (!sector.used) continue;

        std::printf("sector %3zu %-32s flags %03X level mask %02X%s%s box %8.2f %8.2f %7.2f .. %8.2f %8.2f %7.2f\n", i,
                    sector.name.c_str(), sector.flags, sector.levelMask, sector.located ? "" : " (not located)",
                    sector.alwaysListed ? " (always listed)" : "", sector.center.x - sector.half.x,
                    sector.center.y - sector.half.y, sector.center.z - sector.half.z, sector.center.x + sector.half.x,
                    sector.center.y + sector.half.y, sector.center.z + sector.half.z);

        if (!sector.visible.empty()) {
            std::printf("           visible:");
            for (u16 visibleIndex : sector.visible) std::printf(" %u", visibleIndex);
            std::printf("\n");
        }

        if (!sector.active.empty()) {
            std::printf("           active:");
            for (u16 activeIndex : sector.active) std::printf(" %u", activeIndex);
            std::printf("\n");
        }

        for (const Sector::Link& link : sector.portals) {
            const Portal& portal = portals_[link.portal];
            std::printf("           portal %-28s -> %u", portal.name.c_str(), link.sector);

            if (Gear::switchGet("ZD_SECTORS_VERTICES")) {  // the portal's polygon
                for (const Gear::Vec3& vertex : portal.vertices) {
                    std::printf(" (%.2f %.2f %.2f)", vertex.x, vertex.y, vertex.z);
                }
            }

            std::printf("\n");
        }
    }
}

}  // namespace LyN::K3D
