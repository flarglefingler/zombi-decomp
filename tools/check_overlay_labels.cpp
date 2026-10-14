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
    // Coincident targets must not move into unrelated screen-space slots.
    layout.begin(bounds, {hud, diagnostics}, 8);
    const auto a = layout.place(10, 490, 340, 260, 80);
    const auto b = layout.place(20, 490, 340, 260, 80);
    assert(a && !b);
    for (auto box : {*a}) {
        inside(box, bounds);
        assert(!overlaps(box, hud) && !overlaps(box, diagnostics));
    }
    layout.end();
    assert(layout.priority(10) < layout.priority(20));
    assert(layout.priority(20) == layout.priority(30));
    // A small camera/target movement and shorter text retain the first label's priority/width.
    // The hidden label cannot displace it or float elsewhere.
    layout.begin(bounds, {hud, diagnostics}, 8);
    const auto movedA = layout.place(10, 491, 341, 180, 80);
    const auto movedB = layout.place(20, 491, 341, 180, 80);
    assert(movedA && !movedB);
    assert(movedA->x == a->x + 1 && movedA->y == a->y + 1 && movedA->w == a->w);

    layout.end();
    // Near-edge anchors and a window resize must omit the label, never slide it inward.
    const LabelBox small{8, 8, 404, 284};
    layout.begin(small, {}, 8);
    const auto edge = layout.place(10, 410, 9, 260, 80);
    assert(!edge);
    layout.end();
    assert(!layout.visible(10) && !layout.visible(20));
    // Leaving an edge immediately restores the label at its world anchor.
    layout.begin(bounds, {}, 8);
    const auto returned = layout.place(10, 500, 400, 260, 80);
    assert(returned && returned->x == 370 && returned->y == 312);
    layout.end();
    // Fixed world head (x=2,z=2), camera looking along +Y, eye z=1.6, focal length 600 px.
    // Move the camera farther away: screen projection contracts towards the centre. The label's
    // centre/bottom must stay tied to that projection at every distance.
    for (float distance : {4.f, 8.f, 16.f, 32.f, 8.f, 4.f}) {
        const float x = 500 + 600 * 2 / distance, y = 350 - 600 * .4f / distance;
        layout.begin(bounds, {}, 8);
        const auto projected = layout.place(10, x, y, 260, 80);
        assert(projected && projected->x + projected->w * .5f == x);
        assert(projected->y + projected->h + 8 == y);
        layout.end();
    }
    // An occupied anchor is omitted, then restored there once the obstacle leaves.
    layout.begin(bounds, {{360, 300, 300, 100}}, 8);
    assert(!layout.place(10, 500, 400, 260, 80));
    layout.end();
    layout.begin(bounds, {}, 8);
    const auto restored = layout.place(10, 500, 400, 260, 80);
    assert(restored && restored->x == 370 && restored->y == 312);
    layout.end();
    // Impossible density is rejected safely, with neither overlap nor negative clamp bounds.
    layout.begin({0, 0, 100, 80}, {}, 8);
    assert(layout.place(1, 50, 80, 200, 72));
    assert(!layout.place(2, 50, 80, 100, 72));
    assert(!layout.place(3, 50, 40, 100, 81));
    layout.end();
    layout.clear();
    assert(!layout.visible(1));
    std::puts("PASS: world anchors at near/far distances, overlap priority, edge return, resizing, capacity, expiry");
}
