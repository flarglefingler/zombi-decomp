#pragma once

// FIRe's render device on Metal (Render/Metal/fire.mm, now UserInterface.mm): what K3D's implementation of FIRe's
// callbacks does in the exe (vtable 0xC6BC58, 0x4BF600-0x4C3300; docs/formats/fire.md 2.4, 8.2),
// for the player the renderer draws over its frame (Renderer::setFire). Private to the renderer.
//
// FirePass collects the triangles of one display (one of the game's FIRe movies: the menus, the HUD) as commands and
// draws them into a render pass over the frame's target, with the masks FIRe asks for kept in the stencil. Its
// pipelines are made on first use or ahead of time by prepare().

#include "Render/MetalForPlainCpp.h"

#include <functional>
#include <map>
#include <vector>

#include "FIRe/Interface.h"
#include "Render/Metal/FrameBuffers.h"

#include "Render/FireRecording.h"
#include "Render/ScreenLayout.h"

namespace Host::Render {

class FirePass : public LyN::FIRe::RenderDevice {
public:
    // library: shaders/material/G0/basic_Rendering's; textures: a .tex by key, uploaded as stored;
    // buffers: where the displays' vertices go (recycled once the frame's command buffer completes)
    FirePass(id<MTLDevice> device, id<MTLLibrary> library, std::function<id<MTLTexture>(u32)> textures,
             FrameBuffers& buffers);
    ~FirePass() override;

    // The player's display over the target (the frame's output, targetWidth x targetHeight), in the command buffer, in
    // a view's rectangle of it (CAM_ViewRectSet's x, y, width, height; {0, 0, 1, 1} the whole)
    // `ratio` is the game's screen ratio, which sets the display's size (fire::fireDisplaySize)
    // `frame` is the renderer's frame (FrameBuffers). The players of one loop of encode()s share a render
    // pass where the stencil's clear can't be seen (a display whose first draws use no stencil), so a pass
    // stays open after encode() until finish(), which the caller calls before it encodes anything else.
    // `margins`: under the setting Fill, what the target has outside `rect` in pixels on each side (null under
    // Letterbox and for a rectangle that is not the whole safe area): the draws the movie tagged with a screen edge
    // (FIRe/EdgeAnchors.h) are moved out by their edge's margin and drawn over the target, the others stay in `rect`
    void encode(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> target, u32 targetWidth, u32 targetHeight, u32 ratio,
                const FireRecording& player, const f32 rect[4], const f32* clip, u64 frame,
                const EdgeMargins* margins = nullptr);

    // The display's size for the game's ratio and a target of this size (0x4C1620); the recording of a player is made for
    // it (ZD_FIRE_DISPLAY_RATIO overrides the ratio)
    static void displayFor(u32 ratio, u32 targetWidth, u32 targetHeight, u32& width, u32& height);
    void finish();

    // Makes the next of the pipelines the game's movies draw with that isn't made yet (the ones a draw makes on
    // its first use otherwise, 0.1 to 14 ms each in the middle of a frame); true once all of them are made. The
    // loader's prewarm calls it a pipeline at a time, in its slices, so no FIRe pipeline is made at a draw.
    bool prepare();

    // fire::RenderDevice
    void displaySize(u32& width, u32& height) const override;
    void beginDisplay() override;
    void endDisplay() override;
    void drawTriangles(const LyN::FIRe::DrawState& state, LyN::FIRe::VertexFormat format, const void* vertices,
                       u32 count) override;
    void beginSubmitMask() override;
    void nextNestedMask() override;
    void endSubmitMask() override;
    void disableMask() override;

private:
    // The game's display size, 800 x 450 (0x4C1620), until a ratio says otherwise
    static constexpr u32 kDisplayWidthDefault = 800;
    static constexpr u32 kDisplayHeightDefault = 450;

    // The stencil reference with no mask (+0x304): 0x7F after BeginDisplay
    static constexpr u32 kReferenceIdle = 0x7F;

    // The depth-stencil modes: none, a mask's first (ALWAYS, REPLACE), a further mask's (EQUAL,
    // INCR), the masked draws' (EQUAL, KEEP)
    enum Stencil : u8 {
        kNone,
        kReplace,
        kIncrement,
        kTest,
    };

    struct Command {
        LyN::FIRe::DrawState state;
        LyN::FIRe::VertexFormat format;
        size_t offset;  // into vertices_
        u32 count;
        Stencil stencil;
        u8 reference;
        bool clearStencil;  // before it (0x5A0460 flag 0x20)
        bool wide = false;  // an anchored element's draw: scissored to the target, not the display's rectangle
    };

    static u32 pipelineKey(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState, bool mask);
    bool pipelineMade(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState, bool mask) const;
    id<MTLRenderPipelineState> pipeline(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState,
                                        bool mask);
    id<MTLSamplerState> sampler(bool smooth, bool repeat);
    void flush();

    id<MTLDevice> device_;
    FrameBuffers& buffers_;
    id<MTLLibrary> library_;
    std::function<id<MTLTexture>(u32)> textures_;
    std::map<u32, id<MTLRenderPipelineState>> pipelines_;
    bool preparing_ = false;  // prepare() is making a pipeline (the profile's log says which)
    id<MTLSamplerState> samplers_[2][2] = {};
    id<MTLDepthStencilState> stencilStates_[4] = {};
    id<MTLTexture> stencil_;
    id<MTLTexture> rampTexture(const LyN::FIRe::GradientRamp& ramp);
    std::map<u64, id<MTLTexture>> ramps_;  // the gradient ramps, by the key's hash (FIRe/Draw.h)
    id<MTLTexture> white_;  // the default texture (solid fills)

    // the frame's pass and the display being recorded, encoded at EndDisplay
    id<MTLCommandBuffer> cb_ = nil;
    u64 frame_ = 0;

    // The render pass open for the frame's displays (finish() ends it) and the target it draws into
    id<MTLRenderCommandEncoder> encoder_ = nil;
    id<MTLTexture> encoderTarget_ = nil;

    // The view's rectangle in the target's pixels (0x48CDA0: each edge round(size x r + 0.5)), left,
    // top, width, height
    u32 rect_[4] = {0, 0, 0, 0};
    MTLScissorRect scissor_{};
    MTLScissorRect wideScissor_{};  // the whole target, for the anchored draws
    bool extended_ = false;         // margins were given: the draws' scissor follows their anchor
    id<MTLTexture> target_ = nil;
    u32 width_ = 0;   // the target
    u32 height_ = 0;
    u32 displayWidth_ = kDisplayWidthDefault;  // the display (0x4C1620)
    u32 displayHeight_ = kDisplayHeightDefault;
    bool smoothAll_ = false;  // the player's flag 4: every bitmap smoothed (0x4BF700)
    std::vector<Command> commands_;
    std::vector<u8> vertices_;
    Stencil stencilMode_ = kNone;
    u32 reference_ = kReferenceIdle;  // +0x304
    bool clearPending_ = false;
};

}  // namespace Host::Render
