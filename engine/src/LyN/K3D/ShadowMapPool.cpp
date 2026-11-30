#include "K3D/ShadowMapPool.h"

namespace LyN::K3D {

ShadowMapPool::ShadowMapPool() {
    for (u32 pool = 0; pool < kLevels; pool++) pools_[pool].resize(kMapCounts[pool]);
}

// 0x49CC90 (flag 0): the owner's map is free and must be drawn again (+0x88 = 0), the owner holds none
void ShadowMapPool::release(Owner owner) {
    const auto held = holders_.find(owner);
    if (held == holders_.end()) return;

    Slot& slot = pools_[held->second.pool][held->second.index];
    slot.drawnTick = 0;
    slot.used = false;
    holders_.erase(held);
}

// 0x476DD0 -> 0x49D5C0 -> 0x49CC30 for each pool with the stamp limit 0xFFFFFFFF: each map with an owner (and not
// the static kind, +0x94 bit 14, which no shipped light has) is let go of
void ShadowMapPool::updateTick() {
    updateTick_++;
    for (u32 pool = 0; pool < kLevels; pool++) {
        for (Slot& slot : pools_[pool]) {
            if (slot.used && slot.stamp < 0xFFFFFFFFu) release(slot.owner);
        }
    }
}

// 0x4A0680: the first free slot by index, else the one with the smallest stamp below the draw frame's (the first of
// equal ones); -1 when every map was used this frame
int ShadowMapPool::choose(u32 pool) const {
    int best = -1;
    u32 bestStamp = drawStamp_;
    const std::vector<Slot>& slots = pools_[pool];
    for (u32 index = 0; index < slots.size(); index++) {
        const Slot& slot = slots[index];
        if (!slot.used) return int(index);

        if (slot.stamp < bestStamp) {
            best = int(index);
            bestStamp = slot.stamp;
        }
    }

    return best;
}

bool ShadowMapPool::acquire(Owner owner, int level, Map& map) {
    // the map the light holds stays while it was drawn in this update tick (+0x344 <= +0x88): its stamp is renewed
    const auto held = holders_.find(owner);
    if (held != holders_.end()) {
        Slot& slot = pools_[held->second.pool][held->second.index];
        if (updateTick_ <= slot.drawnTick) {
            slot.stamp = drawStamp_;
            map = held->second;
            return true;
        }
    }

    // the level's pool: 0x4A0500 branches on 1, 2 (their own), 3 (the sun's single map) and takes the first pool for
    // every other value; the sun's map is not in a pool and is not modelled
    const u32 pool = poolOf(level);
    const int pick = choose(pool);

    release(owner);
    if (pick < 0) return false;

    Slot& slot = pools_[pool][size_t(pick)];
    if (slot.used) release(slot.owner);  // 0x4A0500: the map's old owner lets go of it
    slot.used = true;
    slot.owner = owner;
    slot.stamp = drawStamp_;
    holders_[owner] = Map{pool, u32(pick)};
    map = holders_[owner];
    return true;
}

bool ShadowMapPool::drawn(Owner owner, bool& stale) {
    const auto held = holders_.find(owner);
    if (held == holders_.end()) return false;

    Slot& slot = pools_[held->second.pool][held->second.index];
    stale = slot.drawnTick < updateTick_;
    if (stale) slot.drawnTick = updateTick_;
    return true;
}

bool ShadowMapPool::holds(Owner owner, Map* map) const {
    const auto held = holders_.find(owner);
    if (held == holders_.end()) return false;

    if (map) *map = held->second;
    return true;
}

u32 ShadowMapPool::held(u32 pool) const {
    u32 count = 0;
    for (const Slot& slot : pools_[pool]) count += slot.used ? 1 : 0;
    return count;
}

}  // namespace LyN::K3D
