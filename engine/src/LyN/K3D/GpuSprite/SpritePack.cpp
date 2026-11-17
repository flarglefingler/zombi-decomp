#include "K3D/GpuSprite/SpritePack.h"

#include <algorithm>

// SpritePack (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sprite_pack.cpp                    (no class of its own)
//   sprite_pack_manager.cpp            (no class of its own)

namespace LyN::K3D {

SpritePack::SpritePack() : ring_(kCapacity), births_(kCapacity) {}

void SpritePack::init(u32 materialKey, const MaterialLayer::GpuSprite& material, f64 clock) {
    // 0x4EBC10
    materialKey_ = materialKey;
    lifetime_ = material.lifetime;  // +0x38 = the material's +0xA0
    base_ = clock;                  // +0x40 = the manager's +0x18
    head_ = count_ = 0;             // +0x50, +0x54
    min_ = max_ = {};               // +0x110..+0x124
    margin_ = material.extent;      // +0x134 = the material's +0xCC
}

u32 SpritePack::retire(f32 age) {
    // 0x4EBE20: from the oldest, while it's been alive longer than the lifetime
    while (count_ != 0) {
        if (age - births_[head_] <= lifetime_) break;
        count_--;
        head_ = (head_ + 1) % kCapacity;
    }

    return count_;
}

u32 SpritePack::liveCount(f64 clock) const {
    const f32 a = age(clock);
    u32 n = 0;
    for (u32 i = 0, slot = head_; i < count_; i++, slot = (slot + 1) % kCapacity)
        if (a - births_[slot] <= lifetime_) n++;

    return n;
}

bool SpritePack::full(f64 clock) {
    // 0x4EBDB0
    const f32 a = age(clock);
    if (256.0f < a) return true;
    if (count_ < kCapacity) return false;

    return kCapacity <= retire(a);
}

void SpritePack::add(const SpriteRecord* sprites, u32 n, f64 clock) {
    // 0x4EB7E0: the box, grown by a tenth of its size past each sprite (with the margin); the
    // first sprite of an empty pack starts it. The X test takes the margin into its upper bound,
    // the Y and Z tests don't (the original's comparisons, kept).
    bool first = count_ == 0;
    for (u32 i = 0; i < n; i++) {
        const f32 x = sprites[i].position[0], y = sprites[i].position[1], z = sprites[i].position[2];
        const f32 m = margin_;
        if (first) {
            first = false;
            min_ = {x - m, y - m, z - m};
            max_ = {x + m, y + m, z + m};
            continue;
        }

        if (const f32 t = x - m; min_.x > t) {
            min_.x = t - (max_.x - min_.x) * 0.1f;
        } else if (const f32 u = x + m; u > max_.x) {
            max_.x = (max_.x - min_.x) * 0.1f + u;
        }

        if (const f32 t = y - m; min_.y > t) {
            min_.y = t - (max_.y - min_.y) * 0.1f;
        } else if (y > max_.y) {
            max_.y = (max_.y - min_.y) * 0.1f + (y + m);
        }

        if (const f32 t = z - m; min_.z > t) {
            min_.z = t - (max_.z - min_.z) * 0.1f;
        } else if (z > max_.z) {
            max_.z = (max_.z - min_.z) * 0.1f + (z + m);
        }
    }

    // The pack's time, then the slots from (head + count) % capacity, wrapping (0x4EBA80 twice)
    const f32 time = age(clock);
    u32 slot = (head_ + count_) % kCapacity;
    for (u32 i = 0; i < n; i++) {
        SpriteRecord r = sprites[i];
        r.life = 1.0f / r.life;  // f4_SpeedTimeLenght.w
        r.birth = time;          // f4_Direction1Time.w
        ring_[slot] = r;
        births_[slot] = time;
        slot = slot + 1 == kCapacity ? 0 : slot + 1;
    }

    count_ += n;
    // [the item's volume set to the box and its sectors found again when the box grew (0x4EBE80):
    // the renderer finds them from the box each frame, Render/Metal/gpu_sprites.mm]
}

SpritePack* SpritePackManager::take(u32 viewportMask) {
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

void SpritePackManager::submit(const SpriteRecord* sprites, u32 n, u32 materialKey,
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
            const Gear::Vec3 c = pack.center();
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

u32 SpritePackManager::packCount() const {
    u32 n = 0;
    for (const auto& g : groups_) n += u32(g->packs.size());
    return n;
}

u32 SpritePackManager::liveSpriteCount() const {
    u32 n = 0;
    for (const auto& g : groups_)
        for (const auto& p : g->packs) n += p->liveCount(clock_);
    return n;
}

}  // namespace LyN::K3D
