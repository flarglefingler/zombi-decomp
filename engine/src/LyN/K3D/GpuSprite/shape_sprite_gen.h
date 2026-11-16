#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/GpuSprite/shape_sprite_gen_file.h"
#include "K3D/Material.h"

namespace LyN::K3D {

class Assets;
class SpritePackManager;

// K3D_ShapeSpriteGen (0xC15020, vtable 0xD1FFF8, 0x3C bytes): the class-86 modifier's visual
// (K3D/GpuSprite/shape_sprite_gen_modifier.h). Every render update (0xC16A30) each subsystem
// that's on spawns sprites on the shape's triangles near a point ahead of each camera, at its rate
// per square metre per second, and hands them to the packs of its GPUSprite material.
// docs/formats/gpu_sprite.md.
class ShapeSpriteGen {
public:
    // A camera as the generator takes it: a render view's matrix (+0x88, 0x477FC0), whose third
    // row is the camera's sight and whose fourth its eye
    struct View {
        Gear::Vec3 eye, sight;
    };

    // A subsystem's run-time state (the file's 0x74-byte record)
    struct State {
        u32 flags = 0;   // +0: the file's, 0x10 on
        f32 rate = 0;    // +0xC: the current rate (the file's +8 at the reset, 0xC152E0)
        i32 spawnedPerSecond = 0;  // +0x68: the last update's spawns over its dt
        u8 materialIndex = 0;      // +4 (command 1)
    };

    ShapeSpriteGen(std::shared_ptr<const ShapeSpriteGenFile> file, Assets& assets);

    // vt+0xC (0xC152E0): every subsystem's rate back to its file's and on as its flag 8 says
    void reset();

    // vt+4 (0xC16270), the render command list's message 0x100C01 (K3D/MaterialAnimation/
    // material_anim_commands.h) with (index << 24) | parameter: 0x1A sets flag 0x10 (on), 3 the
    // rate, 5 the rate as a factor of the file's (the others, the editor's, aren't mirrored)
    void command(u32 parameter, u32 index, u32 bits);

    // MDF_Geti / MDF_Getf through the modifier (0x834ED0, 0x834E60) read these at once
    u32 subsystemCount() const { return u32(states_.size()); }  // +0x34
    bool on(u32 index) const;                // 0xC15700: flag 0x10
    f32 rate(u32 index) const;               // 0xC157D0: +0xC
    f32 baseRate(u32 index) const;           // 0xC157F0: +8
    u32 id(u32 index) const;                 // 0xC15810: +0x70
    const std::vector<State>& states() const { return states_; }
    const ShapeSpriteGenFile& file() const { return *file_; }

    // vt+0x5C (0xC16A30), from the render's update list (0x48D630) with the item's world matrix
    // (+0x20), its viewport mask (+0x1C), the frame's views and the render's dt (clamped to 0.05)
    void update(const Gear::Mat4& world, u32 viewportMask, const std::vector<View>& views, f32 dt,
                SpritePackManager& packs);

private:
    // 0xC15740: subsystem `index`'s material, the first layer of its .mat entry if it's a GPUSprite
    const MaterialLayer* material(u32 index, u32* mtaKey) const;

    std::shared_ptr<const ShapeSpriteGenFile> file_;
    Assets& assets_;
    std::vector<State> states_;
};

}  // namespace LyN::K3D
