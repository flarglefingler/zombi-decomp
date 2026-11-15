#include "k3d/gpu_sprite/sprite_pack_manager.h"

#include <algorithm>

namespace k3d {

SpritePack* zd_SpritePackManager::take(u32 viewportMask) {
    // 0x4991A0: the first pack of any group that holds no sprite once its expired ones are
    // dropped (0x4EBD80, which drops them from every pack it asks), out of its group (the group's
    // last pack takes its place); else a new one of 1,000 (0x4EB580)
    for (auto& g : groups_) {
        for (size_t i = 0; i < g->packs.size(); i++) {
            if (!g->packs[i]->empty(clock_)) continue;
            SpritePack* p = g->packs[i].release();
            if (i + 1 != g->packs.size()) g->packs[i] = std::move(g->packs.back());
            g->packs.pop_back();
            p->viewportMaskSet(viewportMask);  // +0x1C, +0x88

            return p;
        }
    }

    auto* p = new SpritePack();
    p->viewportMaskSet(viewportMask);
    return p;
}

void zd_SpritePackManager::submit(const SpriteRecord* sprites, u32 n, u32 materialKey,
                                  const MaterialLayer::GpuSprite& material, u32 viewportMask) {
    // 0x498F30
    if (n == 0) return;
    Group* group = nullptr;
    for (auto& g : groups_)
        if (g->materialKey == materialKey) {
            group = g.get();
            break;
        }
    if (!group) {
        groups_.push_back(std::make_unique<Group>());
        group = groups_.back().get();
        group->materialKey = materialKey;
    }

    u32 used = 0;
    const f32 r = SpritePack::kRadius;
    for (size_t i = 0; i < group->packs.size(); i++) {
        SpritePack& pack = *group->packs[i];
        if (pack.viewportMask() == viewportMask) {
            const SpriteRecord& s = sprites[used];
            const core::Vec3 c = pack.center();
            const f32 dy = c.y - s.position[1], dx = c.x - s.position[0], dz = c.z - s.position[2];

            if (!pack.full(clock_) && dy * dy + dx * dx + dz * dz < r * r) {
                const u32 k = std::min(pack.room(), n - used);
                pack.add(sprites + used, k, clock_);
                used += k;
            }
        }

        if (n <= used) return;
    }
    while (used < n) {
        SpritePack* pack = take(viewportMask);
        pack->init(materialKey, material, clock_);  // 0x4EBC10
        pack->centerSet({sprites[used].position[0], sprites[used].position[1], sprites[used].position[2]});
        group->packs.emplace_back(pack);
        const u32 k = std::min(pack->room(), n - used);
        pack->add(sprites + used, k, clock_);
        used += k;
    }
}

u32 zd_SpritePackManager::zd_PackCount() const {
    u32 n = 0;
    for (const auto& g : groups_) n += u32(g->packs.size());
    return n;
}

u32 zd_SpritePackManager::zd_LiveSpriteCount() const {
    u32 n = 0;
    for (const auto& g : groups_)
        for (const auto& p : g->packs) n += p->zd_LiveCount(clock_);
    return n;
}

}  // namespace k3d
