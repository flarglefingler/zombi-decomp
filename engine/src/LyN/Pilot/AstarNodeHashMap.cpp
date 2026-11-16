#include "Pilot/AstarNodeHashMap.h"

#include "Gear/Logging/Log.h"

namespace LyN::Pilot {

namespace {
constexpr u32 kGrowth = 50;    // +0x200
constexpr u32 kMax = 2000;     // +0x204
constexpr u32 kInitial = 1000; // 0x41A4CA
}  // namespace

AStarNodeHashMap::AStarNodeHashMap() {
    pool_.reserve(kMax);
    for (u32 i = 0; i < kInitial; i++) {
        pool_.push_back(std::make_unique<AStarNode>());
        free_.push_back(pool_.back().get());
    }
}

AStarNodeHashMap::~AStarNodeHashMap() = default;

void AStarNodeHashMap::reset() {
    buckets_.fill(nullptr);
    free_.clear();
    for (auto& n : pool_) free_.push_back(n.get());
    inUse_ = 0;
}

AStarNode* AStarNodeHashMap::alloc() {
    if (free_.empty()) {
        if (pool_.size() == kMax) return nullptr;
        const size_t grow = std::min<size_t>(kGrowth, kMax - pool_.size());
        for (size_t i = 0; i < grow; i++) {
            pool_.push_back(std::make_unique<AStarNode>());
            free_.push_back(pool_.back().get());
        }
    }

    AStarNode* n = free_.back();
    free_.pop_back();
    *n = AStarNode{};  // 0x4371E1: the fields reset (its flags' low three bits, the ids, the costs)
    inUse_++;

    return n;
}

AStarNode* AStarNodeHashMap::find(bool isLink, u32 tri, u64 link) const {
    const u32 key = isLink ? u32(link) : (tri & 0xFFFF);
    u32 walked = 0;
    for (AStarNode* n = buckets_[key & 0x7F]; n; n = n->next) {
        // a triangle node by its triangle, a link node by its link, whichever is asked for
        const bool nodeIsLink = n->flags & 1;
        if (!nodeIsLink && n->tri == tri) return n;
        if (nodeIsLink && n->link == link) return n;
        if (++walked > inUse_) {
            Gear::logCoded("Pilot", Gear::Severity::Warning, 9009,
                           "Infinite loop detected in AStarNodeHashMap::FindNode, nodeType:%d BucketIndex:%u",
                           int(isLink), key);
            return nullptr;
        }
    }

    return nullptr;
}

}  // namespace LyN::Pilot
