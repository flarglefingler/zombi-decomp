// Tools only: the sector system's tree and sectors printed (zd_scene --sectors, docs/formats/world.md); the class's own
// code is Visibility.cpp.

#include <cstdio>

#include "Gear/Logging/DebugSwitches.h"
#include "K3D/Visibility.h"

namespace LyN::K3D {

void SectorSystem::print() const {
    size_t leaves = 0, entries = 0;
    for (const Node& n : tree_) {
        leaves += n.leaf;
        entries += n.sectors.size();
    }

    std::printf("sector tree: %zu nodes, %zu leaves holding %zu entries\n", tree_.size(), leaves, entries);
    for (size_t i = 1; i < sectors_.size(); i++) {
        const Sector& s = sectors_[i];
        if (!s.used) continue;
        std::printf("sector %3zu %-32s flags %03X level mask %02X%s%s box %8.2f %8.2f %7.2f .. %8.2f %8.2f %7.2f\n", i,
                    s.name.c_str(), s.flags, s.levelMask, s.located ? "" : " (not located)",
                    s.alwaysListed ? " (always listed)" : "", s.center.x - s.half.x, s.center.y - s.half.y,
                    s.center.z - s.half.z, s.center.x + s.half.x, s.center.y + s.half.y, s.center.z + s.half.z);
        if (!s.visible.empty()) {
            std::printf("           visible:");
            for (u16 v : s.visible) std::printf(" %u", v);
            std::printf("\n");
        }

        if (!s.active.empty()) {
            std::printf("           active:");
            for (u16 v : s.active) std::printf(" %u", v);
            std::printf("\n");
        }

        for (const Sector::Link& l : s.portals) {
            const Portal& pt = portals_[l.portal];
            std::printf("           portal %-28s -> %u", pt.name.c_str(), l.sector);
            if (Gear::switchGet("ZD_SECTORS_VERTICES")) {  // the portal's polygon
                for (const Gear::Vec3& v : pt.vertices) std::printf(" (%.2f %.2f %.2f)", v.x, v.y, v.z);
            }

            std::printf("\n");
        }
    }
}

}  // namespace LyN::K3D
