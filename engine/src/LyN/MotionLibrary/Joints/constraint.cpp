#include "MotionLibrary/Joints/constraint.h"

#include <algorithm>

#include "MotionLibrary/Body.h"

namespace LyN::MotionLibrary {

Constraint::Constraint(Body& first, Body* second) {
    // 0x8777A0: a moving body before a static one, else the lower serial first (the second only
    // when strictly lower)
    Body* a = &first;
    Body* b = second;
    if (second) {
        const bool firstMoves = first.proxy.movable(), secondMoves = second->proxy.movable();
        if (!firstMoves && secondMoves) {
            a = second;
            b = &first;
        } else if (firstMoves == secondMoves && second->proxy.serial < first.proxy.serial) {
            a = second;
            b = &first;
        }
    }

    bodyA = a;
    bodyB = b;
    serialA = a->proxy.serial;
    serialB = b ? b->proxy.serial : 0;
    swapped = a != &first;
    if (first.proxy.movable() && second && second->proxy.movable()) {
        first.activate();
        second->activate();
    }
}

void linkConstraint(Constraint& c) {
    c.bodyA->constraints.push_back(&c);
    if (c.bodyB) c.bodyB->constraints.push_back(&c);
}

void unlinkConstraint(Constraint& c) {
    for (Body* b : {c.bodyA, c.bodyB}) {
        if (!b) continue;
        auto it = std::find(b->constraints.begin(), b->constraints.end(), &c);
        if (it != b->constraints.end()) b->constraints.erase(it);
    }
}

bool joinsIslands(const Constraint& c) {
    if (!c.bodyA->enabled() || (c.bodyB && !c.bodyB->enabled())) return false;
    if (!c.bodyA->keyframed()) return true;
    return c.bodyB && c.bodyB->proxy.movable() && !c.bodyB->keyframed();
}

}  // namespace LyN::MotionLibrary
