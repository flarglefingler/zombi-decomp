#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Material.h"

// K3D_SpritePack ("Sprite pack visual"; the item 0x4EB580, vtable 0xC6CFC0, 0x140 bytes, and its
// visual, vtable 0xC6CF18, 0x60 bytes): a ring of up to 1,000 GPU sprites of one GPUSprite
// material, which the GPU moves and fades from their birth (material/GPUSprite.fx); the CPU only
// adds them and drops the oldest once the material's lifetime has passed. The packs' manager
// (K3D/GpuSprite/sprite_pack_manager.h) fills them. docs/formats/gpu_sprite.md.
namespace LyN::K3D {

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
    f32 age(f64 clock) const { return f32(clock - base_); }

    // 0x4EBE20: the oldest sprites dropped while `age` is beyond their birth by more than the
    // lifetime; how many are left
    u32 retire(f32 age);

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

    // 0x4EB7E0: `n` sprites (no more than the room left), their box grown, each written at its
    // ring slot with its life inverted and the pack's time as its birth (0x4EBA80)
    void add(const SpriteRecord* sprites, u32 n, f64 clock);
    u32 room() const { return kCapacity - count_; }

    u32 materialKey() const { return materialKey_; }
    u32 viewportMask() const { return viewportMask_; }
    void viewportMaskSet(u32 mask) { viewportMask_ = mask; }
    Gear::Vec3 center() const { return center_; }
    void centerSet(Gear::Vec3 c) { center_ = c; }

    // The box (+0x110, +0x11C) the item's volume and sectors follow (0x4EBE80), only grown
    Gear::Vec3 boxMin() const { return min_; }
    Gear::Vec3 boxMax() const { return max_; }

    // The ring: `count` sprites from `head`, wrapping at kCapacity, oldest first
    u32 head() const { return head_; }
    u32 count() const { return count_; }
    const SpriteRecord& at(u32 slot) const { return ring_[slot]; }

private:
    u32 materialKey_ = 0;     // the visual's +0x28 (the GPUSprite layer of this .mta)
    u32 viewportMask_ = 0;    // +0x1C / +0x88: the generator item's
    f32 lifetime_ = 1;        // the visual's +0x38
    f64 base_ = 0;            // the visual's +0x40
    u32 head_ = 0, count_ = 0;  // the visual's +0x50, +0x54
    std::vector<SpriteRecord> ring_;  // the vertex buffer (+0x34), one record per four vertices
    std::vector<f32> births_;         // +0x4C
    Gear::Vec3 min_, max_;            // +0x110, +0x11C
    Gear::Vec3 center_;               // +0x128
    f32 margin_ = 1;                  // +0x134
};

}  // namespace LyN::K3D
