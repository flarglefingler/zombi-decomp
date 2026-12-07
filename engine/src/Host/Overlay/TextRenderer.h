#pragma once

#include <memory>
#include <string>

#include "Gear/Types.h"
#include "Render/GpuHandle.h"

// Our plain text over the finished frame (the status overlay's, and the text of the retail game's
// developer menus, Host/DebugFeatures): a monospace system font (SF Mono, through AppKit and
// CoreText) drawn once into a glyph atlas, and the frame's flat rectangles and glyphs as quads, in
// pixels from the top left, blended over the output with a small Metal pipeline of its own
// (its shader is shaders/zd/overlay/text.hlsl: it's ours, so it is under zd/ in the game's shaders/ folder).
// Not the game's FIRe HUD.
namespace Host::Overlay {

struct Color {
    u8 r = 255, g = 255, b = 255, a = 255;
};

class TextRenderer {
public:
    // crisp: the glyphs drawn without anti-aliasing, a bitmap font's hard pixels (the status
    // overlay's); the developer menus' text keeps the smooth glyphs
    explicit TextRenderer(bool crisp = false);
    ~TextRenderer();

    // A frame's batch over a target of this size, in a font of this many pixels
    void begin(u32 width, u32 height, f32 fontPixels);
    f32 charWidth() const;
    f32 lineHeight() const;
    void rect(f32 x, f32 y, f32 w, f32 h, Color color);

    // A line of text with its top at y; UTF-8 (a byte that isn't is read as Latin-1, as the game's
    // names are), characters the atlas lacks as '?'. At most maxColumns characters; the x after it.
    f32 text(f32 x, f32 y, const std::string& s, Color color, size_t maxColumns = size_t(-1));

    // Encodes the batch over the texture (Metal: commandBuffer an id<MTLCommandBuffer>, texture an
    // id<MTLTexture>); nothing when it's empty
    void draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture);

    // How many characters a UTF-8 string holds (as text() reads it)
    static size_t columns(const std::string& s);

    // The byte offset of character `column` in s (s.size() past the end)
    static size_t byteOffset(const std::string& s, size_t column);

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::Overlay
