#include "FIRe/Tessellation/coverage.h"
#include "FIRe/Tessellation/mesh.h"

#include "FIRe/Tessellation/Strip.h"
#include "FIRe/Tessellation/Sweep.h"

namespace LyN::FIRe::Tessellation {

std::vector<std::vector<f32>> tessellateFills(const std::vector<FillPaths>& records, u32 scale) {
    const size_t count = records.size();
    std::vector<std::vector<f32>> out(count);
    std::vector<Arena> arenas(count);
    std::vector<RegionList> lists(count);
    std::vector<bool> swept(count, false);

    for (size_t i = 0; i < count; i++) {
        const FillPaths& record = records[i];
        if (record.paths.empty()) continue;
        if (record.flags & 1) continue;  // a stroke: its mesh is the stroker's
        EdgeNode* edges = buildEdges(arenas[i], scale, record);
        if (!edges) continue;
        swept[i] = sweep(arenas[i], edges, kTolerance, lists[i]);
    }

    // the fills that share an edge with another are cut at the rows where the regions of them all
    // begin or end (0xB3D920)
    std::vector<const RegionList*> shared;
    for (size_t i = 0; i < count; i++)
        if (swept[i] && (records[i].flags & 0x20)) shared.push_back(&lists[i]);
    RowMask mask;
    const bool haveMask = !shared.empty() && buildRowMask(shared, mask);

    for (size_t i = 0; i < count; i++) {
        if (!swept[i]) continue;
        const bool cut = (records[i].flags & 0x20) && haveMask;
        if (cut) coverage().maskedFills++;
        if (records[i].flags & 0x20) coverage().fillsSharedEdge++;
        if (records[i].flags & 0x80) coverage().fillsWinding++;
        hairlines(lists[i], out[i]);
        triangulate(lists[i], cut ? &mask : nullptr, out[i]);
    }

    return out;
}

}  // namespace LyN::FIRe::Tessellation
