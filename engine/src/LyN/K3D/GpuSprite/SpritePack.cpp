// SpritePack: the sprite pack's ring (SpritePack: init, retire, add, the full / empty tests) and the manager that
// hands the generators' sprites to the packs of their material (SpritePackManager: submit, take).
// Was: sprite_pack.cpp (SpritePack) and sprite_pack_manager.cpp (SpritePackManager); each part keeps its own
// comments, addresses and markers.
// docs/formats/gpu_sprite.md.
#include "K3D/GpuSprite/SpritePack.h"

#include <algorithm>

namespace LyN::K3D {

namespace {

// 0x4EBDB0: a pack older than this (in seconds) takes no more sprites
constexpr f32 kMaxPackAge = 256.0f;

// 0x4EB7E0: the box grows by this fraction of its size past a sprite that falls outside it
constexpr f32 kBoxGrowthFraction = 0.1f;

}  // namespace

// (was sprite_pack.cpp)
SpritePack::SpritePack() : ring_(kCapacity), births_(kCapacity) {}

void SpritePack::init(u32 materialKey, const MaterialLayer::GpuSprite& material, f64 clock) {
    // 0x4EBC10
    materialKey_ = materialKey;
    lifetime_ = material.lifetime;  // +0x38 = the material's +0xA0
    timeBase_ = clock;              // +0x40 = the manager's +0x18
    head_ = count_ = 0;             // +0x50, +0x54
    boxMin_ = boxMax_ = {};         // +0x110..+0x124
    margin_ = material.extent;      // +0x134 = the material's +0xCC
}

u32 SpritePack::retire(f32 packAge) {
    // 0x4EBE20: from the oldest, while it's been alive longer than the lifetime
    while (count_ != 0) {
        if (packAge - births_[head_] <= lifetime_) break;
        count_--;
        head_ = (head_ + 1) % kCapacity;
    }

    return count_;
}

u32 SpritePack::liveCount(f64 clock) const {
    const f32 packAge = age(clock);
    u32 live = 0;
    for (u32 i = 0, slot = head_; i < count_; i++, slot = (slot + 1) % kCapacity) {
        if (packAge - births_[slot] <= lifetime_) live++;
    }

    return live;
}

bool SpritePack::full(f64 clock) {
    // 0x4EBDB0
    const f32 packAge = age(clock);
    if (kMaxPackAge < packAge) return true;
    if (count_ < kCapacity) return false;

    return kCapacity <= retire(packAge);
}

void SpritePack::add(const SpriteRecord* sprites, u32 spriteCount, f64 clock) {
    // 0x4EB7E0: the box, grown by a tenth of its size past each sprite (with the margin); the
    // first sprite of an empty pack starts it. The X test takes the margin into its upper bound,
    // the Y and Z tests don't (the original's comparisons, kept).
    bool first = count_ == 0;
    for (u32 i = 0; i < spriteCount; i++) {
        const f32 x = sprites[i].position[0], y = sprites[i].position[1], z = sprites[i].position[2];
        const f32 margin = margin_;
        if (first) {
            first = false;
            boxMin_ = {x - margin, y - margin, z - margin};
            boxMax_ = {x + margin, y + margin, z + margin};
            continue;
        }

        if (const f32 lowX = x - margin; boxMin_.x > lowX) {
            boxMin_.x = lowX - (boxMax_.x - boxMin_.x) * kBoxGrowthFraction;
        } else if (const f32 highX = x + margin; highX > boxMax_.x) {
            boxMax_.x = (boxMax_.x - boxMin_.x) * kBoxGrowthFraction + highX;
        }

        if (const f32 lowY = y - margin; boxMin_.y > lowY) {
            boxMin_.y = lowY - (boxMax_.y - boxMin_.y) * kBoxGrowthFraction;
        } else if (y > boxMax_.y) {
            boxMax_.y = (boxMax_.y - boxMin_.y) * kBoxGrowthFraction + (y + margin);
        }

        if (const f32 lowZ = z - margin; boxMin_.z > lowZ) {
            boxMin_.z = lowZ - (boxMax_.z - boxMin_.z) * kBoxGrowthFraction;
        } else if (z > boxMax_.z) {
            boxMax_.z = (boxMax_.z - boxMin_.z) * kBoxGrowthFraction + (z + margin);
        }
    }

    // The pack's time, then the slots from (head + count) % capacity, wrapping (0x4EBA80 twice)
    const f32 time = age(clock);
    u32 slot = (head_ + count_) % kCapacity;
    for (u32 i = 0; i < spriteCount; i++) {
        SpriteRecord record = sprites[i];
        record.life = 1.0f / record.life;  // f4_SpeedTimeLenght.w
        record.birth = time;               // f4_Direction1Time.w
        ring_[slot] = record;
        births_[slot] = time;
        slot = slot + 1 == kCapacity ? 0 : slot + 1;
    }

    count_ += spriteCount;
    // [the item's volume set to the box and its sectors found again when the box grew (0x4EBE80):
    // the renderer finds them from the box each frame, Render/Metal/gpu_sprites.mm]
}

// (was sprite_pack_manager.cpp)
SpritePack* SpritePackManager::take(u32 viewportMask) {
    // 0x4991A0: the first pack of any group that holds no sprite once its expired ones are
    // dropped (0x4EBD80, which drops them from every pack it asks), out of its group (the group's
    // last pack takes its place); else a new one of 1,000 (0x4EB580)
    for (auto& group : groups_) {
        for (size_t i = 0; i < group->packs.size(); i++) {
            if (!group->packs[i]->empty(clock_)) continue;

            SpritePack* pack = group->packs[i].release();
            if (i + 1 != group->packs.size()) group->packs[i] = std::move(group->packs.back());
            group->packs.pop_back();
            pack->viewportMaskSet(viewportMask);  // +0x1C, +0x88

            return pack;
        }
    }

    auto* newPack = new SpritePack();
    newPack->viewportMaskSet(viewportMask);

    return newPack;
}

void SpritePackManager::submit(const SpriteRecord* sprites, u32 spriteCount, u32 materialKey,
                               const MaterialLayer::GpuSprite& material, u32 viewportMask) {
    // 0x498F30
    if (spriteCount == 0) return;

    // the material's group, made when it has none
    Group* group = nullptr;
    for (auto& existing : groups_) {
        if (existing->materialKey == materialKey) {
            group = existing.get();
            break;
        }
    }

    if (!group) {
        groups_.push_back(std::make_unique<Group>());
        group = groups_.back().get();
        group->materialKey = materialKey;
    }

    // first into the group's packs of that mask that take more and whose centre is near the next sprite
    u32 used = 0;
    const f32 radius = SpritePack::kRadius;
    for (size_t i = 0; i < group->packs.size(); i++) {
        SpritePack& pack = *group->packs[i];
        if (pack.viewportMask() == viewportMask) {
            const SpriteRecord& sprite = sprites[used];
            const Gear::Vec3 packCenter = pack.center();
            const f32 dy = packCenter.y - sprite.position[1], dx = packCenter.x - sprite.position[0],
                      dz = packCenter.z - sprite.position[2];

            if (!pack.full(clock_) && dy * dy + dx * dx + dz * dz < radius * radius) {
                const u32 taken = std::min(pack.room(), spriteCount - used);
                pack.add(sprites + used, taken, clock_);
                used += taken;
            }
        }

        if (spriteCount <= used) return;
    }

    // the rest into packs taken from the free ones of any group or made, each centred on its first sprite
    while (used < spriteCount) {
        SpritePack* freshPack = take(viewportMask);
        freshPack->init(materialKey, material, clock_);  // 0x4EBC10
        freshPack->centerSet({sprites[used].position[0], sprites[used].position[1], sprites[used].position[2]});
        group->packs.emplace_back(freshPack);
        const u32 taken = std::min(freshPack->room(), spriteCount - used);
        freshPack->add(sprites + used, taken, clock_);
        used += taken;
    }
}

u32 SpritePackManager::packCount() const {
    u32 packs = 0;
    for (const auto& group : groups_) packs += u32(group->packs.size());

    return packs;
}

u32 SpritePackManager::liveSpriteCount() const {
    u32 live = 0;
    for (const auto& group : groups_) {
        for (const auto& pack : group->packs) live += pack->liveCount(clock_);
    }

    return live;
}

}  // namespace LyN::K3D
