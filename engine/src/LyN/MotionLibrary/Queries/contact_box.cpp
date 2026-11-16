#include "MotionLibrary/Queries/contact_box.h"

#include "MotionLibrary/Queries/contact_polytope.h"

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kLowest = -3.4028235e38f;  // 0xCB28F0

// The corners' signs (0xD25180, 0xCB2800, 0xCB2810, 0xCB2830, 0xCB2850, 0xCB2840, 0xCB2820, 0xCB2860)
const V4 kCorners[8] = {{1, 1, 1, 0},   {-1, 1, 1, 0},  {1, -1, 1, 0},  {1, 1, -1, 0},
                        {1, -1, -1, 0}, {-1, 1, -1, 0}, {-1, -1, 1, 0}, {-1, -1, -1, 0}};

// The edges' corners (0xCB2750)
const u32 kEdges[12][2] = {{0, 1}, {0, 2}, {0, 3}, {7, 6}, {7, 5}, {7, 4},
                           {1, 5}, {1, 6}, {2, 4}, {2, 6}, {3, 4}, {3, 5}};

}  // namespace

u32 silhouetteEdges(const BoxCast& box, V4 n, BoxEdge out[12]) {
    V4 corner[8];

    // The two largest products with n (the first of equals), tracked as the loop does: a corner above
    // the largest becomes it and the old largest the second; else a corner above the second replaces it
    f32 best = kLowest, second = kLowest;
    u32 bestIndex = 0, secondIndex = 0;
    for (u32 i = 0; i < 8; i++) {
        const V4 t = kCorners[i] * box.halfExtents;
        const V4 rotated = box.z * t.zzzz() + (box.y * t.yyyy() + box.x * t.xxxx());
        const f32 along = (n * rotated).hsumYXZ();

        corner[i] = rotated + box.centre;
        const bool aboveBest = best < along;
        const bool aboveSecond = second < along;
        if (aboveBest) {
            second = best;
            secondIndex = bestIndex;
            best = along;
            bestIndex = i;
        } else if (aboveSecond) {
            second = along;
            secondIndex = i;
        }
    }

    u32 count = 0;
    for (const auto& e : kEdges) {
        // (a − second)(b − second)(a − best)(b − best) ≠ 0 in 32-bit arithmetic
        const i32 product = (i32(e[0]) - i32(secondIndex)) * (i32(e[1]) - i32(secondIndex)) *
                            (i32(e[0]) - i32(bestIndex)) * (i32(e[1]) - i32(bestIndex));
        if (product == 0) continue;
        out[count++] = {corner[e[0]], corner[e[1]]};
    }

    return count;
}

size_t boxAgainstFace(const CastMotion& motion, const BoxCast& box, V4 normal, const V4* sides, u32 count, V4 plane,
                      f32 radius, std::vector<Contact>& out) {
    BoxEdge edges[12];
    const u32 n = silhouetteEdges(box, normal, edges);
    for (u32 i = 0; i < n; i++) {
        segmentAgainstFace(motion, edges[i].p0, edges[i].p1, sides, count, plane, radius, out);
        if (out.size() == motion.maxHits) break;
    }

    return out.size();
}

}  // namespace LyN::MotionLibrary
