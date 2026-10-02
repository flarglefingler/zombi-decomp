#include "fire/as/display_bounds.h"

#include <algorithm>
#include <cmath>

#include "fire/as/runtime.h"
#include "fire/display_list/movie_clip.h"
#include "fire/swf/shape.h"
#include "fire/display_list/text_field.h"
#include "fire/text_layout.h"

namespace fire::as {

namespace {

Rect transformed(const Rect& r, const Matrix& m) {
    f32 xs[4], ys[4];
    m.apply(f32(r.xMin), f32(r.yMin), xs[0], ys[0]);
    m.apply(f32(r.xMax), f32(r.yMin), xs[1], ys[1]);
    m.apply(f32(r.xMin), f32(r.yMax), xs[2], ys[2]);
    m.apply(f32(r.xMax), f32(r.yMax), xs[3], ys[3]);
    Rect out;
    out.xMin = i32(std::floor(*std::min_element(xs, xs + 4)));
    out.xMax = i32(std::ceil(*std::max_element(xs, xs + 4)));
    out.yMin = i32(std::floor(*std::min_element(ys, ys + 4)));
    out.yMax = i32(std::ceil(*std::max_element(ys, ys + 4)));
    return out;
}

void unite(Rect& a, const Rect& b, bool& any) {
    if (!any) {
        a = b;
        any = true;
        return;
    }
    a.xMin = std::min(a.xMin, b.xMin);
    a.yMin = std::min(a.yMin, b.yMin);
    a.xMax = std::max(a.xMax, b.xMax);
    a.yMax = std::max(a.yMax, b.yMax);
}

}  // namespace

bool ownBounds(Runtime& rt, DisplayObject& d, Rect& out) {
    switch (d.kind()) {
        case DisplayObject::Kind::Shape:
            out = static_cast<ShapeObject&>(d).shape().bounds;
            return true;
        case DisplayObject::Kind::TextField:
            out = rt.host().layout(static_cast<TextField&>(d)).bounds;
            return true;
        case DisplayObject::Kind::MorphShape:
            return false;
        case DisplayObject::Kind::MovieClip: {
            bool any = false;
            for (const auto& [depth, child] : static_cast<MovieClip&>(d).children()) {
                Rect b;
                if (boundsInParent(rt, *child, b)) unite(out, b, any);
            }
            return any;
        }
    }
    return false;
}

bool boundsInParent(Runtime& rt, DisplayObject& d, Rect& out) {
    Rect own;
    if (!ownBounds(rt, d, own)) return false;
    out = transformed(own, d.matrix());
    return true;
}

}  // namespace fire::as
