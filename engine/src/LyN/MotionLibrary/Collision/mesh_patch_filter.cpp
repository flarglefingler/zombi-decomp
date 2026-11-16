#include "MotionLibrary/Collision/mesh_patch_filter.h"

#include <cmath>
#include <vector>

namespace LyN::MotionLibrary {

void filterPatches(Contact* c, u32& count) {
    std::vector<u16> patches;
    for (u32 i = 0; i < count; i++) {
        bool seen = false;
        for (u16 p : patches) seen = seen || p == c[i].patch();
        if (!seen) patches.push_back(c[i].patch());
    }

    for (u16 patch : patches) {
        f32 best = 3.4028235e38f;
        Vec3 n{0, 0, 0};
        for (u32 i = 0; i < count; i++) {
            if (c[i].patch() == patch && c[i].separation < best) {
                n = c[i].normal;
                best = c[i].separation;
            }
        }

        for (u32 i = 0; i < count;) {
            const Contact& k = c[i];
            if (k.patch() == patch && (0.001f < std::fabs(k.normal.x - n.x) || 0.001f < std::fabs(k.normal.y - n.y) ||
                                       0.001f < std::fabs(k.normal.z - n.z))) {
                c[i] = c[count - 1];
                count--;
                continue;
            }

            i++;
        }
    }
}

}  // namespace LyN::MotionLibrary
