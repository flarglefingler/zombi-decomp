#include "k3d/render_params_manager.h"

#include <algorithm>

namespace k3d {

namespace {
// The views a block applies to: its viewports byte (+2) when its groups have bit 0, else every view
u32 viewMask(const RenderParamsManager::Block& b) { return (b.groups & 1) ? b.viewports : 0xFFu; }
}  // namespace

void RenderParamsManager::globalAdd(const Block* block) {
    // 0x6A68C0
    if (std::find(globals_.begin(), globals_.end(), block) == globals_.end()) globals_.push_back(block);
}

void RenderParamsManager::blockForget(const Block* block) {
    // 0x6ABC10: out of the list; each view's group entry that shows it shows the defaults
    std::erase(globals_, block);
    for (View& v : views_)
        for (u32 g = 0; g < kGroups; ++g)
            if (v.source[g] == block) {
                v.source[g] = &defaults_;
                v.fades[g].to = defaults_.key;  // (the fade's clock goes on)
            }
}

void RenderParamsManager::viewUpdate(u32 index, f32 now) {
    // 0x6A6940
    View& v = views_[index];
    const u32 viewBit = 1u << index;
    // The highest priority of each group among the blocks this view sees
    std::array<u8, kGroups> best{};
    for (const Block* b : globals_) {
        if (!(viewMask(*b) & viewBit)) continue;
        for (u32 g = 0; g < kGroups; ++g)
            if ((b->groups & (1u << g)) && best[g] <= b->priority) best[g] = b->priority;
    }
    // Rose or held (the incoming block's fade-in) or fell (the outgoing one's fade-out)
    std::array<bool, kGroups> rising{};
    for (u32 g = 0; g < kGroups; ++g) {
        rising[g] = best[g] >= v.priority[g];
        v.priority[g] = best[g];
    }
    // The defaults first, then the list. [I] The blocks' per-view "changed" bits (+0x14 + view * 4,
    // all set when a block is made, a group's cleared when it takes it) aren't kept: they would only
    // start a fade again for a block that already shows the group, which no block does before its
    // first take
    auto take = [&](const Block* b) {
        if (!(viewMask(*b) & viewBit)) return;
        for (u32 g = 0; g < kGroups; ++g) {
            if (!(b->groups & (1u << g)) || b->priority != best[g] || v.source[g] == b) continue;
            const Block* old = v.source[g] ? v.source[g] : &defaults_;
            Fade& f = v.fades[g];
            f.duration = rising[g] ? b->fadeIn : old->fadeOut;
            f.start = now;
            f.from = old->key;
            f.to = b->key;
            v.source[g] = b;
        }
    };
    take(&defaults_);
    for (const Block* b : globals_) take(b);
    v.now = now;
    v.updated = true;
}

}  // namespace k3d
