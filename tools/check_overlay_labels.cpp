// Host-only layout regression. No game data or GPU needed.
// c++ -std=c++17 -Iengine/src -Iengine/src/host tools/check_overlay_labels.cpp -o /tmp/zd-label-check
#include <cassert>
#include <cstdio>
#include "devconsole/label_layout.h"

using devconsole::LabelBox;
using devconsole::LabelLayout;

static bool overlaps(LabelBox a, LabelBox b) {
    return a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
}
static void inside(LabelBox b, LabelBox bounds) {
    assert(b.x >= bounds.x && b.y >= bounds.y);
    assert(b.x + b.w <= bounds.x + bounds.w && b.y + b.h <= bounds.y + bounds.h);
}

int main() {
    const LabelBox bounds{8, 8, 984, 684}, hud{8, 8, 300, 220}, diagnostics{690, 8, 302, 340};
    LabelLayout layout;
    // Coincident targets must both be placed, outside each other and both mode-5 panels.
    layout.begin(bounds, {hud, diagnostics}, 8);
    const auto a = layout.place(10, 490, 340, 260, 80);
    const auto b = layout.place(20, 490, 340, 260, 80);
    assert(a && b && !overlaps(*a, *b));
    for (auto box : {*a, *b}) {
        inside(box, bounds);
        assert(!overlaps(box, hud) && !overlaps(box, diagnostics));
    }
    layout.end();
    assert(layout.priority(10) < layout.priority(20));
    assert(layout.priority(20) < layout.priority(30));
    // A small camera/target movement and shorter text should translate retained placements,
    // not exchange winners or collapse the rectangles and reclaim each other's slots.
    layout.begin(bounds, {hud, diagnostics}, 8);
    const auto movedA = layout.place(10, 491, 341, 180, 80);
    const auto movedB = layout.place(20, 491, 341, 180, 80);
    assert(movedA && movedB);
    assert(movedA->x == a->x + 1 && movedA->y == a->y + 1 && movedA->w == a->w);
    assert(movedB->x == b->x + 1 && movedB->y == b->y + 1 && movedB->w == b->w);
    assert(!overlaps(*movedA, *movedB));
    layout.end();
    // Near-edge anchors and a window resize remain bounded.
    const LabelBox small{8, 8, 404, 284};
    layout.begin(small, {}, 8);
    const auto edge = layout.place(10, 410, 9, 260, 80);
    assert(edge);
    inside(*edge, small);
    layout.end();
    assert(layout.visible(10) && !layout.visible(20));
    // Impossible density is rejected safely, with neither overlap nor negative clamp bounds.
    layout.begin({0, 0, 100, 80}, {}, 8);
    assert(layout.place(1, 50, 40, 200, 80));
    assert(!layout.place(2, 50, 40, 100, 80));
    assert(!layout.place(3, 50, 40, 100, 81));
    layout.end();
    layout.clear();
    assert(!layout.visible(1));
    std::puts("PASS: label overlap, stable placement/priority, edges, resizing, capacity, expiry");
}
