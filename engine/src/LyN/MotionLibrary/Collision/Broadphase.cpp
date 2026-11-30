#include "MotionLibrary/Collision/Broadphase.h"

#include <algorithm>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/Narrowphase.h"

// The broadphase's pair finder (header: Broadphase.h): the pair test (0x914970), the canonical pair entry (0x8E30C0),
// the proxies' list, one update that finds, sorts and excludes the pairs and takes the difference with the last
// update's list (0x912970), and the excluded-pair set (0x911FF0, 0x915450, 0x914930).
// The k-d tree (KdTree.h) follows the proxies in and out; [I] the pairs are found by testing every body that can pair
// against every proxy (docs/deviations.md).

namespace LyN::MotionLibrary {

namespace {

// The proxy state byte (+0x4B): its low nibble is the sleep state, 0 awake, 1 ready to sleep, 2 asleep
constexpr u8 kSleepStateMask = 0xF;
constexpr u8 kSleepStateAsleep = 2;

FilterMasks filterMasks(const Proxy& proxy) { return {proxy.group, proxy.rules, proxy.localGroup, proxy.localRules}; }

bool asleep(const Proxy& proxy) { return (proxy.state & kSleepStateMask) == kSleepStateAsleep; }

// A body that can make a pair: one that moves and isn't keyframed, or a zone (the pair test
// skips every other combination)
bool canPair(const Body& body) {
    return (body.proxy.movable() && !(body.proxy.flags & Proxy::Keyframed)) || (body.proxy.flags & Proxy::Phantom);
}

bool boxesOverlap(const Aabb& a, const Aabb& b) {
    return b.min.x < a.max.x && a.min.x < b.max.x && b.min.y < a.max.y && a.min.y < b.max.y && b.min.z < a.max.z &&
           a.min.z < b.max.z;
}

// The radix sort's key (0x8E3410): serial B in the high half, serial A in the low half
u64 sortKey(const PairEntry& pair) { return u64(pair.serialB) << 32 | pair.serialA; }

}  // namespace

bool BroadPhase::test(const Body& bodyA, const Body& bodyB, u32 step) {
    const Proxy& proxyA = bodyA.proxy;
    const Proxy& proxyB = bodyB.proxy;
    const bool aStatic = !proxyA.movable();
    const bool bStatic = !proxyB.movable();
    const bool aAsleep = asleep(proxyA);
    const bool bAsleep = asleep(proxyB);

    // "Active": a static body moved this step, a moving one awake
    const bool aActive = aStatic ? proxyA.movedStep == step : !aAsleep;
    const bool bActive = bStatic ? proxyB.movedStep == step : !bAsleep;
    const bool phantom = (proxyA.flags & Proxy::Phantom) || (proxyB.flags & Proxy::Phantom);

    if (!phantom) {
        const bool noDetection = (proxyA.flags & Proxy::NoDetection) || (proxyB.flags & Proxy::NoDetection);
        const bool bothFixed =
            ((proxyB.flags & Proxy::Keyframed) || bStatic) && ((proxyA.flags & Proxy::Keyframed) || aStatic);

        if (noDetection || bothFixed || (!bActive && bStatic && aAsleep) || (bAsleep && !aActive && aStatic) ||
            (bAsleep && aAsleep))
            return false;
    }

    return collisionFilter(filterMasks(proxyA), filterMasks(proxyB), proxyA.entity == proxyB.entity,
                           proxyB.flags & Proxy::LocalOnly);
}

PairEntry BroadPhase::entry(Body& body, Body& other) {
    // The moving body first when only one moves, else the lower serial first
    const bool bodyMoves = body.proxy.movable();
    const bool otherMoves = other.proxy.movable();
    Body* first = &body;
    Body* second = &other;

    if (bodyMoves != otherMoves) {
        if (!bodyMoves) std::swap(first, second);
    } else if (other.proxy.serial < body.proxy.serial) {
        std::swap(first, second);
    }

    return {first, second, first->proxy.serial, second->proxy.serial};
}

void BroadPhase::add(Body& body) {
    if (std::find(proxies_.begin(), proxies_.end(), &body) != proxies_.end()) return;

    // 0x911F30 / 0x911E10: the proxy's serial leaves the list of the removed ones (0x913140's search, a memmove): it is
    // back, so its old pairs are lost pairs as any
    proxies_.push_back(&body);
    tree_.add(body);

    auto removedSerial = std::lower_bound(gone_.begin(), gone_.end(), body.proxy.serial);
    if (removedSerial != gone_.end() && *removedSerial == body.proxy.serial) gone_.erase(removedSerial);
}

void BroadPhase::remove(Body& body) {
    // vt+8 (0x9154B0). [I] The proxies' own list stands in for the tree's (0x9153B0). The pairs of the
    // new list (+0xAC, 16 bytes each) that name the body go at once, scanned last to first, each
    // replaced by the list's last entry (the order is not kept); the lists of this update and the
    // last are left alone (the next update's pair finder no longer finds the body, so its old pairs
    // come out of the difference as lost ones); its serial (proxy +0x4C) is kept, sorted (+0x6EC),
    // for the next update to take its lost pairs out (0x915660)
    auto found = std::find(proxies_.begin(), proxies_.end(), &body);
    if (found != proxies_.end()) {
        proxies_.erase(found);
        tree_.remove(body);
    }

    for (size_t i = added_.size(); i-- > 0;) {
        if (added_[i].a != &body && added_[i].b != &body) continue;

        added_[i] = added_.back();
        added_.pop_back();
    }

    gone_.insert(std::lower_bound(gone_.begin(), gone_.end(), body.proxy.serial), body.proxy.serial);
}

void BroadPhase::update() {
    // 0x913230: the tree first (0x916A60)
    tree_.update(step);

    // The lists swap: the last update's (with what was appended to it) becomes the old one
    std::swap(current_, old_);
    current_.clear();

    for (size_t i = 0; i < proxies_.size(); i++) {
        Body& body = *proxies_[i];
        if (!canPair(body)) continue;

        for (size_t j = 0; j < proxies_.size(); j++) {
            if (j == i) continue;

            Body& other = *proxies_[j];
            if (canPair(other) && j < i) continue;  // that pair was tested from the other body
            if (!test(body, other, step) || !boxesOverlap(body.proxy.aabb, other.proxy.aabb)) continue;

            current_.push_back(entry(body, other));
        }
    }

    std::sort(current_.begin(), current_.end(),
              [](const PairEntry& left, const PairEntry& right) { return sortKey(left) < sortKey(right); });

    if (!excluded_.empty()) {
        current_.erase(std::remove_if(current_.begin(), current_.end(),
                                      [&](const PairEntry& pair) {
                                          return std::binary_search(excluded_.begin(), excluded_.end(),
                                                                    std::make_pair(pair.serialA, pair.serialB));
                                      }),
                       current_.end());
    }

    // 0x912970: the merge of the old list and the new one, both taken as sorted
    added_.clear();
    removed_.clear();
    size_t oldIndex = 0;
    size_t currentIndex = 0;

    while (oldIndex < old_.size()) {
        if (currentIndex == current_.size()) {
            for (; oldIndex < old_.size(); oldIndex++) removed_.push_back(old_[oldIndex]);
            break;
        }

        const PairEntry& oldPair = old_[oldIndex];
        const PairEntry& newPair = current_[currentIndex];

        if (oldPair.serialA == newPair.serialA && oldPair.serialB == newPair.serialB) {
            oldIndex++;
            currentIndex++;
        } else if (newPair.serialB < oldPair.serialB ||
                   (newPair.serialB <= oldPair.serialB && newPair.serialA <= oldPair.serialA)) {
            added_.push_back(newPair);
            currentIndex++;
        } else {
            removed_.push_back(oldPair);
            oldIndex++;
        }
    }

    for (; currentIndex < current_.size(); currentIndex++) added_.push_back(current_[currentIndex]);

    // 0x915660: the lost pairs of the bodies removed since the last update are not lost ones (the
    // world drops their records itself, World::removeEntity), each serial's in turn, last to first,
    // the list's last entry taking the place
    for (u32 serial : gone_) {
        for (size_t k = removed_.size(); k-- > 0;) {
            if (removed_[k].serialA != serial && removed_[k].serialB != serial) continue;

            removed_[k] = removed_.back();
            removed_.pop_back();
        }
    }

    gone_.clear();
}

void BroadPhase::exclude(Body& a, Body& b) {
    const PairEntry pair = entry(a, b);
    const auto key = std::make_pair(pair.serialA, pair.serialB);
    excluded_.insert(std::lower_bound(excluded_.begin(), excluded_.end(), key), key);
}

bool BroadPhase::excluded(Body& a, Body& b) const {
    const PairEntry pair = entry(a, b);

    return std::binary_search(excluded_.begin(), excluded_.end(), std::make_pair(pair.serialA, pair.serialB));
}

void BroadPhase::include(Body& a, Body& b) {
    const PairEntry pair = entry(a, b);
    auto found = std::lower_bound(excluded_.begin(), excluded_.end(), std::make_pair(pair.serialA, pair.serialB));

    if (found != excluded_.end() && *found == std::make_pair(pair.serialA, pair.serialB)) excluded_.erase(found);
}

}  // namespace LyN::MotionLibrary
