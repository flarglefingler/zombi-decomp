#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Material.h"

// SpritePack: the GPU sprites and where they live.
//   SpriteRecord       one sprite as a generator builds it and a pack stores it (0x54 bytes, 0xC16A30)
//   SpritePack         a ring of up to 1,000 sprites of one GPUSprite material (K3D_SpritePack, 0x4EB580)
//   SpritePackManager  the device's group of packs per material: takes the generators' sprites (0x498F30) and
//                      keeps the clock the packs' sprites live by
// Was: sprite_pack.h / sprite_pack.cpp (SpriteRecord, SpritePack) and sprite_pack_manager.h /
// sprite_pack_manager.cpp (SpritePackManager); each part keeps its own comments, addresses and markers.
// docs/formats/gpu_sprite.md.

namespace LyN::K3D {

// K3D_SpritePack ("Sprite pack visual"; the item 0x4EB580, vtable 0xC6CFC0, 0x140 bytes, and its
// visual, vtable 0xC6CF18, 0x60 bytes): a ring of up to 1,000 GPU sprites of one GPUSprite
// material, which the GPU moves and fades from their birth (material/GPUSprite.fx); the CPU only
// adds them and drops the oldest once the material's lifetime has passed. The packs' manager
// (K3D/GpuSprite/SpritePack.h) fills them. docs/formats/gpu_sprite.md.
// A sprite as 0xC16A30 builds it and the pack stores it (0x54 bytes; the visual's vertex format
// 0x20489, stream 0: 0x4C51F0's FLOAT3 position, D3DCOLOR, FLOAT4 TEXCOORD0, FLOAT4 TEXCOORD1,
// SHORT4 TEXCOORD2, FLOAT4 TEXCOORD3, FLOAT3 TEXCOORD6). The pack writes each four times, one
// per corner; stream 1, the device's "Internal/globalGeomSpriteExtrusion" (0x481F00), gives the
// corners' SHORT2 TEXCOORD4: (-1, -1), (1, -1), (1, 1), (-1, 1).
struct SpriteRecord {
    f32 position[3] = {};     // +0x00 f4_Position: world space
    u32 color = 0;            // +0x0C f4_Color1 (D3DCOLOR, alpha in the top byte)
    f32 speed[3] = {};        // +0x10 f4_SpeedTimeLenght.xyz
    f32 life = 0;             // +0x1C f4_SpeedTimeLenght.w: the generator writes the life, the pack 1 / it
    f32 scale[2] = {};        // +0x20 f4_ScaleRotAnim.xy
    f32 rotation = 0;         // +0x28 f4_ScaleRotAnim.z
    f32 phase = 0;            // +0x2C f4_ScaleRotAnim.w
    i16 symmetry[2] = {1, 1};  // +0x30 f4_SymSubSpr.xy
    u16 subSprite[2] = {};    // +0x34 f4_SymSubSpr.zw
    f32 direction1[3] = {};   // +0x38 f4_Direction1Time.xyz
    f32 birth = 0;            // +0x44 f4_Direction1Time.w: written by the pack (0x4EBA80)
    f32 direction2[3] = {};   // +0x48 f4_Direction2
};

static_assert(sizeof(SpriteRecord) == 0x54);

class SpritePack {
public:
    static constexpr u32 kCapacity = 1000;  // 0x4991A0: 0x4EB580(manager, 1000)
    static constexpr f32 kRadius = 25;      // +0x138: how far from its centre a pack takes sprites

    SpritePack();

    // 0x4EBC10: given a material: its lifetime (+0x38, the material's +0xA0), the manager's clock
    // as its time base (+0x40), empty, its box zeroed, the box's margin (+0x134) the material's
    // +0xCC, the radius 25
    void init(u32 materialKey, const MaterialLayer::GpuSprite& material, f64 clock);

    // 0x4EBD50: the manager's clock against the pack's base
    f32 age(f64 clock) const { return f32(clock - timeBase_); }

    // 0x4EBE20: the oldest sprites dropped while `age` is beyond their birth by more than the
    // lifetime; how many are left
    u32 retire(f32 packAge);

    // 0x4EBDB0: whether it takes no more sprites: older than 256 s, or full once retired
    bool full(f64 clock);

    // 0x4EBD80: whether it holds none once retired (the manager reuses it)
    bool empty(f64 clock) { return retire(age(clock)) == 0; }

    // 0x548A90, the visual's draw, starts with retire(age(clock)): the renderer calls this for each
    // pack it draws (Render/Metal/gpu_sprites.mm), so a pack out of view keeps its expired sprites
    // (and takes fewer new ones) until it's drawn or full() tests it
    void drawRetire(f64 clock) { retire(age(clock)); }

    // How many are within their lifetime at the clock, without dropping any (the tools' probes)
    u32 liveCount(f64 clock) const;

    // 0x4EB7E0: `spriteCount` sprites (no more than the room left), their box grown, each written at its
    // ring slot with its life inverted and the pack's time as its birth (0x4EBA80)
    void add(const SpriteRecord* sprites, u32 spriteCount, f64 clock);
    u32 room() const { return kCapacity - count_; }

    u32 materialKey() const { return materialKey_; }
    u32 viewportMask() const { return viewportMask_; }
    void viewportMaskSet(u32 mask) { viewportMask_ = mask; }
    Gear::Vec3 center() const { return center_; }
    void centerSet(Gear::Vec3 newCenter) { center_ = newCenter; }

    // The box (+0x110, +0x11C) the item's volume and sectors follow (0x4EBE80), only grown
    Gear::Vec3 boxMin() const { return boxMin_; }
    Gear::Vec3 boxMax() const { return boxMax_; }

    // The ring: `count` sprites from `head`, wrapping at kCapacity, oldest first
    u32 head() const { return head_; }
    u32 count() const { return count_; }
    const SpriteRecord& at(u32 slot) const { return ring_[slot]; }

private:
    u32 materialKey_ = 0;   // the visual's +0x28 (the GPUSprite layer of this .mta)
    u32 viewportMask_ = 0;  // +0x1C / +0x88: the generator item's
    f32 lifetime_ = 1;      // the visual's +0x38
    f64 timeBase_ = 0;      // the visual's +0x40
    u32 head_ = 0;          // the visual's +0x50
    u32 count_ = 0;         // the visual's +0x54
    std::vector<SpriteRecord> ring_;  // the vertex buffer (+0x34), one record per four vertices
    std::vector<f32> births_;         // +0x4C
    Gear::Vec3 boxMin_, boxMax_;      // +0x110, +0x11C
    Gear::Vec3 center_;               // +0x128
    f32 margin_ = 1;                  // +0x134
};

// (was sprite_pack_manager.h)
// The GPU sprite packs' manager (the device's object at DAT_00D941D0, vtable 0xC6AB54; made by
// 0x498DC0): a group of packs per GPUSprite material, which the shape sprite generators hand
// their new sprites to (0x498F30), and the clock the packs' sprites live by (+0x18, a double the
// render's update advances by its dt after the generators ran, 0x480830 -> 0x499180).
// docs/formats/gpu_sprite.md.
class SpritePackManager {
public:
    // A material's packs (16 bytes: the packs, their count and room, the material)
    struct Group {
        u32 materialKey = 0;
        std::vector<std::unique_ptr<SpritePack>> packs;
    };

    // 0x498F30: `spriteCount` sprites of the material `materialKey` from a generator whose item has the
    // viewport mask `viewportMask`, first into the material's packs of that mask that take more
    // and whose centre is within 25 m of the next sprite, the rest into packs taken from the
    // free ones of any group (0x4991A0) or made, each centred on its first sprite
    void submit(const SpriteRecord* sprites, u32 spriteCount, u32 materialKey, const MaterialLayer::GpuSprite& material,
                u32 viewportMask);

    // 0x499180: +0x18 += dt
    void advance(f32 dt) { clock_ += f64(dt); }
    f64 clock() const { return clock_; }

    // The packs by material, for the draw (Render/Metal/gpu_sprites.mm), which drops each drawn
    // pack's expired sprites first (0x548A90 -> 0x4EBE20)
    const std::vector<std::unique_ptr<Group>>& groups() const { return groups_; }

    // The tools' probes: the packs, and the sprites in them still within their lifetime at the
    // clock (without dropping any: only a pack's draw and its adds' tests do, 0x4EBE20)
    u32 packCount() const;
    u32 liveSpriteCount() const;

private:
    // 0x4991A0
    SpritePack* take(u32 viewportMask);

    std::vector<std::unique_ptr<Group>> groups_;  // +8, count +0xC
    f64 clock_ = 0;                               // +0x18
};

}  // namespace LyN::K3D
