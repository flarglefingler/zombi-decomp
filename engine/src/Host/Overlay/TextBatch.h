#pragma once

#include <functional>

#include "Gear/Types.h"
#include "Render/GpuHandle.h"

// TextBatch (header): what the portable text renderer (Overlay/FreeType/TextRenderer.cpp, Windows and Linux) hands to the
// renderer backend to draw: the frame's quads and the glyph atlas as a plain RGBA texture, so the backend has only a
// textured quad to draw. Nothing in it names a GPU API. macOS does not use it: its text renderer draws with Metal itself
// (Overlay/MacOS/TextRenderer.mm).
// The backend registers one function with setTextDrawFunction when it starts (Vulkan: records the draw into the frame's
// command buffer over the target image); TextRenderer::draw(commandBuffer, texture) calls it with the same two handles it was
// given (Render/GpuHandle.h: the backend's own meaning for them) and the batch. Without one, draw() draws nothing.
//
// The pass the function has to make is shaders/zd/overlay/text.hlsl's, unchanged: one triangle list of `vertexCount`
// vertices, blended over the target with (source alpha, one minus source alpha) on the colour and the target's alpha left
// alone, the vertices read as 20-byte records, the target's size in pixels as its constant, the atlas sampled by a plain
// load at floor(uv) and read at `.r`.
// Ours, not the original's. Unverified: no backend draws it yet.

namespace Host::Overlay {

// One corner of a quad, the 20 bytes text.hlsl's vs_Text reads: the position in pixels from the target's top left, the uv in
// the atlas's pixels (a texel under floor(uv)), the colour as r, g, b, a bytes
struct TextVertex {
    f32 position[2];
    f32 uv[2];
    u8 color[4];
};

static_assert(sizeof(TextVertex) == 20, "the 20 bytes of a vertex that vs_Text reads (zd/overlay/text.hlsl)");

struct TextBatch {
    // The frame's size in pixels (the target's), the quads' coordinate space
    u32 targetWidth = 0;
    u32 targetHeight = 0;

    // The quads: two triangles each, six vertices a quad, in the order they were added (later over earlier)
    const TextVertex* vertices = nullptr;
    u32 vertexCount = 0;

    // The glyph atlas: atlasWidth x atlasHeight texels of RGBA8, rows from the top, 4 bytes a texel (r, g, b, a in memory
    // order). Every channel holds the coverage (255 solid, 0 empty), so the backend may read .r or .a. The cell at the top left
    // is solid, which the rectangles sample. It stays valid until the next call into the renderer.
    const u8* atlasRgba = nullptr;
    u32 atlasWidth = 0;
    u32 atlasHeight = 0;

    // Which text renderer's atlas this is (each renderer has its own, and the host has several: the status overlay, the console,
    // the developer menus): a number that stays the same for the renderer's life, so the backend keeps one texture for each
    u64 atlasId = 0;

    // Changes whenever that atlas's bytes do (a new font size, the first batch): the backend uploads the atlas again
    // when this is not the number it uploaded last for the atlasId, and keeps its texture otherwise
    u64 atlasVersion = 0;
};

using TextDrawFunction = std::function<void(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture,
                                            const TextBatch& batch)>;

// The backend's drawing of a batch; an empty function (the default) is none
void setTextDrawFunction(TextDrawFunction function);

}  // namespace Host::Overlay
