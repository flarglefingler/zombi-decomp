#include "cam/view.h"

#include <algorithm>

namespace cam {

namespace {
View g_views[kViewCount];

View* at(i64 index) { return index >= 0 && size_t(index) < kViewCount ? &g_views[index] : nullptr; }
}  // namespace

const View* view(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }

void CAM_ViewFocalSet(i64 viewport, f32 focal) {
    // 0x64A190: below 0.05 gives 0.05, above 2.8 gives 2.8
    if (View* v = at(viewport)) v->focal = std::clamp(focal, 0.05f, 2.8f);
}

void CAM_ViewMatrixSet(i64 viewport, zd_OBJ* camera) {
    if (View* v = at(viewport); v && camera) camera->zd_MatrixGetM44(&v->matrix);
}

}  // namespace cam
