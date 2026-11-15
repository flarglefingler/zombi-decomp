#include "rabbids/camera/cam_mode_params.h"

namespace rabbids {

zd_CamModeParams zd_CamModeParamsCustom(zd_OBJ* object, i32 actionSet, const core::Mat4& matrix, f32 firstToThird,
                                        f32 thirdToFirst, f32 focal, bool flag2C, bool flag2D, bool collide) {
    // 0x100F5290 (on a block 0x100F46A0 made)
    zd_CamModeParams q;
    q.camMode = 5;
    q.object = object;  // 0x1000B810
    q.matrix = matrix;
    q.firstToThirdTime = firstToThird;
    q.flag2C = flag2C;
    q.thirdToFirstTime = thirdToFirst;
    q.flag2D = flag2D;
    q.focal = focal;
    q.collide = collide;
    q.actions.clear();

    // The action sets: 0, 100, ..., 1000 the four actions after 20 times the hundreds (0x100F55EE's
    // range), 1 to 4 above them one of the four (0x100F5650)
    if (actionSet >= 0 && actionSet <= 1004) {
        const i32 g = actionSet / 100, sub = actionSet % 100;
        if (sub == 0)
            for (i32 a = 20 * g + 1; a <= 20 * g + 4; a++) q.actions.push_back(a);
        else if (sub <= 4)
            q.actions.push_back(20 * g + sub);
    }

    return q;
}

}  // namespace rabbids
