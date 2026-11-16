#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "K3D/GpuSprite/shape_sprite_gen.h"
#include "K3D/MaterialAnimation/material_anim_commands.h"
#include "Objects/modifier.h"

// The shape sprite generator's modifier (component class 0x56, .ssg; vtable 0xCA6AF0, 0x30 bytes,
// made by 0x76FD80): its visual item (+0x2C, 0x4D0790) holds the K3D_ShapeSpriteGen
// (K3D/GpuSprite/shape_sprite_gen.h). The weather's list-5 objects carry six (gameplay/weather.md,
// 0x102BAF10 sets their subsystems). docs/formats/gpu_sprite.md.
namespace LyN::K3D {

class ShapeSpriteGenModifier final : public LyN::Objects::Modifier {
public:
    static constexpr u32 kComponent = 0x56;

    ShapeSpriteGenModifier(u32 fileKey, u32 objectKey, u32 headerFlags, std::shared_ptr<const ShapeSpriteGenFile> file);

    // Its messages still in the render command list go with it
    ~ShapeSpriteGenModifier() override;

    // Reads the .ssg (its loader 0xC15DF0). Throws core::LoadError.
    static std::unique_ptr<ShapeSpriteGenModifier> load(const LyN::BigFile::Library& library, u32 key, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override;

    // vt+0x1C (0x76FE90): the header's apply and render bits (0x63EBC0), the visual item made
    // (0x76FFB0) and, when its object applies (+0x14 & 0x400) and it's applied (+0xC & 2), put
    // in the render's update list (0x48D6C0 on DAT_00D940E0) for good: the class has no apply
    // change of its own (vt+0x9C, 0xBC68D0, does nothing); then the generator's reset (vt+0xC)
    void init() override;

    // The render's update list (0x48D630: each item's visual's vt+0x5C with the render's dt): the
    // generator's update at its object's matrix (the item's +0x20, 0x63F550 flag 2) for the views
    // (0x477FC0, below)
    void renderUpdate(f32 dt) override;

    // MDF_Seti (vt+0x7C, 0x835000): parameter 2 posts message 0x1A (on or off) to the render
    // command list (0xC16680 -> 0x477AF0); the others nothing
    void seti(u64 key, i64 value) override;

    // MDF_Setf (vt+0x80, 0x834F70): parameter 1 posts message 3 (the rate, 0xC166D0), 6 message 5
    // (a factor of the file's rate, 0xC16730)
    void setf(u64 key, f32 value) override;

    // MDF_Geti (vt+0x88, 0x834ED0): 2 whether the subsystem is on, 3 how many subsystems, 4 its ID
    i64 geti(u64 key) const override;

    // MDF_Getf (vt+0x8C, 0x834E60): 1 its rate, 5 its file's rate
    f32 getf(u64 key) const override;

    // In the render's update list (the tools' probes)
    bool registered() const { return registered_; }
    const ShapeSpriteGen* generator() const { return generator_.get(); }

private:
    // 0x76FFB0 / 0x770060: the visual item and its generator, made when first needed (MDF_Geti's
    // reads make it too)
    ShapeSpriteGen* generatorMake() const;
    void post(u32 parameter, u32 index, u32 bits);

    u32 headerFlags_ = 0;
    std::shared_ptr<const ShapeSpriteGenFile> file_;
    mutable std::unique_ptr<ShapeSpriteGen> generator_;
    MatAnimCommands* commands_ = nullptr;  // the render command list it posted to
    bool registered_ = false;
};

// The views the render collected this frame, as 0x477FC0 hands them to the generators: the
// viewports' (0x63BD40 -> 0x63C260 for each of the four without flag 0x80) whose render view
// isn't drawn to a texture (view flags 0xC1 clear: viewport flags 0x1800 clear), each with its
// matrix as CAM_ViewMatrixSet took it (0x4766D0 copies the viewport's +0x30, 0x4B5B40's rows
// X, -Z, Y, T: the third the sight, the fourth the eye)
std::vector<ShapeSpriteGen::View> generatorViews();

}  // namespace LyN::K3D
