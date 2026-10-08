#include "mot/collision/broadphase.h"

#include <algorithm>

#include "mot/body.h"
#include "mot/collision/collision_filter.h"

namespace mot {

namespace {

FilterMasks masks(const Proxy& p) { return {p.group, p.rules, p.localGroup, p.localRules}; }

bool asleep(const Proxy& p) { return (p.state & 0xF) == 2; }

// A body that can make a pair: one that moves and isn't keyframed, or a zone (the pair test
// skips every other combination)
bool canPair(const Body& b) {
    return (b.proxy.movable() && !(b.proxy.flags & Proxy::Keyframed)) || (b.proxy.flags & Proxy::Phantom);
}

bool boxesOverlap(const Aabb& a, const Aabb& b) {
    return b.min.x < a.max.x && a.min.x < b.max.x && b.min.y < a.max.y && a.min.y < b.max.y && b.min.z < a.max.z &&
           a.min.z < b.max.z;
}

u64 sortKey(const PairEntry& e) { return u64(e.serialB) << 32 | e.serialA; }

}  // namespace

bool BroadPhase::test(const Body& body1, const Body& body2, u32 step) {
    const Proxy& a = body1.proxy;
    const Proxy& b = body2.proxy;
    const bool aStatic = !a.movable(), bStatic = !b.movable();
    const bool aAsleep = asleep(a), bAsleep = asleep(b);
    // "Active": a static body moved this step, a moving one awake
    const bool aActive = aStatic ? a.movedStep == step : !aAsleep;
    const bool bActive = bStatic ? b.movedStep == step : !bAsleep;
    const bool phantom = (a.flags & Proxy::Phantom) || (b.flags & Proxy::Phantom);
    if (!phantom) {
        const bool noDetection = (a.flags & Proxy::NoDetection) || (b.flags & Proxy::NoDetection);
        const bool bothFixed = ((b.flags & Proxy::Keyframed) || bStatic) && ((a.flags & Proxy::Keyframed) || aStatic);
        if (noDetection || bothFixed || (!bActive && bStatic && aAsleep) || (bAsleep && !aActive && aStatic) ||
            (bAsleep && aAsleep))
            return false;
    }
    return collisionFilter(masks(a), masks(b), a.entity == b.entity, b.flags & Proxy::LocalOnly);
}

PairEntry BroadPhase::entry(Body& p, Body& q) {
    // The moving body first when only one moves, else the lower serial first
    const bool pMoves = p.proxy.movable(), qMoves = q.proxy.movable();
    Body* first = &p;
    Body* second = &q;
    if (pMoves != qMoves) {
        if (!pMoves) std::swap(first, second);
    } else if (q.proxy.serial < p.proxy.serial) {
        std::swap(first, second);
    }
    return {first, second, first->proxy.serial, second->proxy.serial};
}

void BroadPhase::add(Body& body) {
    if (std::find(proxies_.begin(), proxies_.end(), &body) == proxies_.end()) proxies_.push_back(&body);
}

void BroadPhase::remove(Body& body) {
    auto it = std::find(proxies_.begin(), proxies_.end(), &body);
    if (it != proxies_.end()) proxies_.erase(it);
    // [I] Its pairs out of the lists at once, so that no later difference hands them on (the world
    // drops its records itself, World::removeEntity; the tree's removal, vt+8, isn't decoded): a
    // body removed with its entity is freed (a destroyed object's MOTION)
    for (std::vector<PairEntry>* list : {&current_, &old_, &added_, &removed_})
        list->erase(std::remove_if(list->begin(), list->end(),
                                   [&](const PairEntry& e) { return e.a == &body || e.b == &body; }),
                    list->end());
}

void BroadPhase::update() {
    // The lists swap: the last update's (with what was appended to it) becomes the old one
    std::swap(current_, old_);
    current_.clear();
    for (size_t i = 0; i < proxies_.size(); i++) {
        Body& p = *proxies_[i];
        if (!canPair(p)) continue;
        for (size_t j = 0; j < proxies_.size(); j++) {
            if (j == i) continue;
            Body& q = *proxies_[j];
            if (canPair(q) && j < i) continue;  // that pair was tested from q
            if (!test(p, q, step) || !boxesOverlap(p.proxy.aabb, q.proxy.aabb)) continue;
            current_.push_back(entry(p, q));
        }
    }
    std::sort(current_.begin(), current_.end(), [](const PairEntry& x, const PairEntry& y) { return sortKey(x) < sortKey(y); });
    if (!excluded_.empty()) {
        current_.erase(std::remove_if(current_.begin(), current_.end(),
                                      [&](const PairEntry& e) {
                                          return std::binary_search(excluded_.begin(), excluded_.end(),
                                                                    std::make_pair(e.serialA, e.serialB));
                                      }),
                       current_.end());
    }
    // 0x912970: the merge of the old list and the new one, both taken as sorted
    added_.clear();
    removed_.clear();
    size_t i = 0, j = 0;
    while (i < old_.size()) {
        if (j == current_.size()) {
            for (; i < old_.size(); i++) removed_.push_back(old_[i]);
            break;
        }
        const PairEntry& o = old_[i];
        const PairEntry& n = current_[j];
        if (o.serialA == n.serialA && o.serialB == n.serialB) {
            i++;
            j++;
        } else if (n.serialB < o.serialB || (n.serialB <= o.serialB && n.serialA <= o.serialA)) {
            added_.push_back(n);
            j++;
        } else {
            removed_.push_back(o);
            i++;
        }
    }
    for (; j < current_.size(); j++) added_.push_back(current_[j]);
}

void BroadPhase::exclude(Body& a, Body& b) {
    const PairEntry e = entry(a, b);
    const auto key = std::make_pair(e.serialA, e.serialB);
    excluded_.insert(std::lower_bound(excluded_.begin(), excluded_.end(), key), key);
}

bool BroadPhase::excluded(Body& a, Body& b) const {
    const PairEntry e = entry(a, b);
    return std::binary_search(excluded_.begin(), excluded_.end(), std::make_pair(e.serialA, e.serialB));
}

void BroadPhase::include(Body& a, Body& b) {
    const PairEntry e = entry(a, b);
    auto it = std::lower_bound(excluded_.begin(), excluded_.end(), std::make_pair(e.serialA, e.serialB));
    if (it != excluded_.end() && *it == std::make_pair(e.serialA, e.serialB)) excluded_.erase(it);
}

}  // namespace mot
