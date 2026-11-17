#pragma once

#include <vector>

#include "FIRe/Tessellation/Sweep.h"

// The triangles of a fill's regions: `triangulate` zips each band's two edges into triangles (0xB3D420), `hairlines`
// makes the triangles of no area that go first (0xB3E2B0) and RowMask / `buildRowMask` hold the rows where fills that
// share an edge are cut (0xB3D920). docs/formats/fire.md 8.7, step 5.
// Was: strip.h, strip.cpp.

namespace LyN::FIRe::Tessellation {

// The rows where a fill with an edge shared with another fill is cut: the first row (16.16 >> 16)
// and a bit per row from it (0xB3D920)
struct RowMask {
    i32 firstRow = 0;
    std::vector<u32> bits;

    bool has(i32 row) const;
};

// 0xB3D920: the rows where the regions of the fills that share an edge begin or end
bool buildRowMask(const std::vector<const RegionList*>& shared, RowMask& mask);

// 0xB3E2B0: the triangles with no area that go before a fill's others: where a region's first or
// last row has the corner of another region of the fill between its two ends, the fan from the
// left end through the corners to the right end, along the row.
void hairlines(const RegionList& regions, std::vector<f32>& out);

// 0xB3D420: the triangles of a fill's regions, two floats a vertex (16.16 coordinates / 65536,
// i.e. in integer units of the mesh's scale), each band cut at the rows of `mask` when there is
// one. The vertex order is the exe's (0xB52FA0 zipping the two chains of a band, 0xB52B80
// writing a triangle).
void triangulate(const RegionList& regions, const RowMask* mask, std::vector<f32>& out);

}  // namespace LyN::FIRe::Tessellation
