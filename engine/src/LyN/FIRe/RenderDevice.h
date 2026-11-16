#pragma once

#include "FIRe/GradientRamp.h"
#include "FIRe/Swf/Records.h"

// What FIRe's player draws through: the render device, which K3D implements for it (the exe's
// vtable 0xC6BC58, 0x4BF600-0x4C3300; docs/formats/fire.md 2.4, 8.2) and the engine's Metal
// renderer implements here (Render/Metal/fire.mm). The player hands it triangle lists in one of
// four vertex formats (0x4BF970) with a draw's state: its matrix to the display, the colour
// constants of basic_Rendering.fx's Fire techniques, a texture and how to sample it, a blend mode.
namespace LyN::FIRe {

// 0x4BF970: 8, 16, 12 and 20 bytes a vertex
enum class VertexFormat : u8 {
    XY = 0,         // float x, y (tech_FireBasicTexUVGen: the UVs through mat_FireUV)
    XYUV = 1,       // + float u, v (tech_FireBasicTex)
    XYColor = 2,    // + a D3DCOLOR
    XYUVColor = 3,  // + u, v and the colour
};

// The device's blend states (0x4C1EA0), indexed in the order of the Flash IDE's blend mode menu
// (the names at 0xCFC468); the SWF's blend byte maps to them through 0xB0E700 and 0xC3C4E0
enum class BlendMode : u8 {
    Normal = 0,
    Layer = 1,
    Darken = 2,
    Multiply = 3,
    Lighten = 4,
    Screen = 5,
    Overlay = 6,
    Hardlight = 7,
    Add = 8,
    Subtract = 9,
    Difference = 10,
    Invert = 11,
    Alpha = 12,
    Erase = 13,
};

BlendMode blendModeOf(u8 swfBlendMode);

struct DrawState {
    // The vertices' coordinates (twips) to the display's pixels: the node's matrix after the
    // stage's (0xADF8F0: scaled to fit and centred, docs/formats/fire.md 8.2)
    Affine matrix;

    // VS_FireConst.colorTransformMul = SetColor's colour (vt+0x28, the draw's +0x50) times
    // SetColorTransform's multipliers (vt+0x38, +0x60); PS_ElemConst.colorTransformAdd its
    // additions (+0x90); 0-1 units
    f32 color[4] = {1, 1, 1, 1};
    f32 mult[4] = {1, 1, 1, 1};
    f32 add[4] = {0, 0, 0, 0};
    u32 texture = 0;          // a .tex key; 0: the default texture, white (solid fills)

    // A gradient fill's ramp (0xB3C4B0 -> the gradient texture, vt+0x3C 0x4BF660), sampled instead
    // of `texture`: linear with the wrap sampler (global sampler 6; 2, clamped, only while a bound
    // texture is the render target)
    const GradientRamp* ramp = nullptr;
    bool textureBc4 = false;  // TEX_IN_BC4: coverage in red (the font pages; texture flag 0x400)
    Affine uvMatrix;          // VertexFormat::XY: the vertices' coordinates (twips) to (u, v)
    bool smooth = true;       // SetBitmap's (vt+0x2C): bilinear, else nearest
    bool repeat = false;      // SetWrap's (vt+0x34): wrap, else clamp
    BlendMode blend = BlendMode::Normal;
};

class RenderDevice {
public:
    virtual ~RenderDevice() = default;

    // The display the player draws into, in pixels (the device's +0xA4 / +0xA8, 0x4C1620)
    virtual void displaySize(u32& width, u32& height) const = 0;

    // BeginDisplay (vt+0x04, 0x4BF7C0) and EndDisplay (vt+0x08, 0x4BFF70)
    virtual void beginDisplay() = 0;
    virtual void endDisplay() = 0;

    // A triangle list of `count` vertices of `format` (DrawUP, vt+0x1C, 0x4C0FB0)
    virtual void drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) = 0;

    // The masks in force, submitted as a chain each time it changes (0xAD8050): the first mask's
    // triangles (BeginSubmitMask, vt+0x4C, 0x4C1440), each further one's (NextNestedMask, vt+0x50,
    // 0x4C0240), then what they mask (EndSubmitMask, vt+0x54, 0x4BFE90), until DisableMask
    // (vt+0x5C, 0x4BFF40)
    virtual void beginSubmitMask() = 0;
    virtual void nextNestedMask() = 0;
    virtual void endSubmitMask() = 0;
    virtual void disableMask() = 0;
};

}  // namespace LyN::FIRe
