#pragma once

#include "FIRe/Interface.h"

// Two render devices that forward every call to another one, for the widescreen setting "Aspect: Fill"
// (docs/after-finishing/widescreen.md, 4.5). Nothing in the original.
//   AnchorTagDevice  the draw walk's: stamps the anchor of the HUD element being drawn on each draw
//   EdgeShiftDevice  the replay's: moves each anchored draw out by the margin of its edge, in display pixels, or scales a
//                    Cover draw so the display's rectangle covers the real viewport

namespace LyN::FIRe {

class AnchorTagDevice final : public RenderDevice {
public:
    explicit AnchorTagDevice(RenderDevice& inner) : inner_(inner) {}

    void anchorSet(Anchor anchor) { anchor_ = anchor; }
    Anchor anchor() const { return anchor_; }

    void displaySize(u32& width, u32& height) const override { inner_.displaySize(width, height); }
    void beginDisplay() override { inner_.beginDisplay(); }
    void endDisplay() override { inner_.endDisplay(); }
    void drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) override;
    void beginSubmitMask() override { inner_.beginSubmitMask(); }
    void nextNestedMask() override { inner_.nextNestedMask(); }
    void endSubmitMask() override { inner_.endSubmitMask(); }
    void disableMask() override { inner_.disableMask(); }

private:
    RenderDevice& inner_;
    Anchor anchor_ = Anchor::None;
};

// What the real viewport has outside the display on each side, in display pixels, and the display's size
struct EdgeShift {
    f32 left = 0, right = 0, top = 0, bottom = 0;
    u32 displayWidth = 0, displayHeight = 0;

    bool none() const { return left == 0 && right == 0 && top == 0 && bottom == 0; }
};

// The draw's matrix moved or scaled as its anchor says (nothing for Anchor::None)
void edgeShiftApply(DrawState& state, const EdgeShift& shift);

class EdgeShiftDevice final : public RenderDevice {
public:
    EdgeShiftDevice(RenderDevice& inner, const EdgeShift& shift) : inner_(inner), shift_(shift) {}

    void displaySize(u32& width, u32& height) const override { inner_.displaySize(width, height); }
    void beginDisplay() override { inner_.beginDisplay(); }
    void endDisplay() override { inner_.endDisplay(); }
    void drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) override;
    void beginSubmitMask() override { inner_.beginSubmitMask(); }
    void nextNestedMask() override { inner_.nextNestedMask(); }
    void endSubmitMask() override { inner_.endSubmitMask(); }
    void disableMask() override { inner_.disableMask(); }

private:
    RenderDevice& inner_;
    EdgeShift shift_;
};

}  // namespace LyN::FIRe
