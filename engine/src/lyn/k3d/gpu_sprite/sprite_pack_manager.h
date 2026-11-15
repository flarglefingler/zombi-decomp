#pragma once

#include <memory>
#include <vector>

#include "k3d/gpu_sprite/sprite_pack.h"

// The GPU sprite packs' manager (the device's object at DAT_00D941D0, vtable 0xC6AB54; made by
// 0x498DC0): a group of packs per GPUSprite material, which the shape sprite generators hand
// their new sprites to (0x498F30), and the clock the packs' sprites live by (+0x18, a double the
// render's update advances by its dt after the generators ran, 0x480830 -> 0x499180).
// docs/formats/gpu_sprite.md.
namespace k3d {

class zd_SpritePackManager {
public:
    // A material's packs (16 bytes: the packs, their count and room, the material)
    struct Group {
        u32 materialKey = 0;
        std::vector<std::unique_ptr<SpritePack>> packs;
    };

    // 0x498F30: `n` sprites of the material `materialKey` from a generator whose item has the
    // viewport mask `viewportMask`, first into the material's packs of that mask that take more
    // and whose centre is within 25 m of the next sprite, the rest into packs taken from the
    // free ones of any group (0x4991A0) or made, each centred on its first sprite
    void submit(const SpriteRecord* sprites, u32 n, u32 materialKey, const MaterialLayer::GpuSprite& material,
                u32 viewportMask);

    // 0x499180: +0x18 += dt
    void advance(f32 dt) { clock_ += f64(dt); }
    f64 clock() const { return clock_; }

    // The packs by material, for the draw (render/metal/gpu_sprites.mm), which drops each drawn
    // pack's expired sprites first (0x548A90 -> 0x4EBE20)
    const std::vector<std::unique_ptr<Group>>& groups() const { return groups_; }

    // The tools' probes: the packs, and the sprites in them still within their lifetime at the
    // clock (without dropping any: only a pack's draw and its adds' tests do, 0x4EBE20)
    u32 zd_PackCount() const;
    u32 zd_LiveSpriteCount() const;

private:
    // 0x4991A0
    SpritePack* take(u32 viewportMask);

    std::vector<std::unique_ptr<Group>> groups_;  // +8, count +0xC
    f64 clock_ = 0;                               // +0x18
};

}  // namespace k3d
