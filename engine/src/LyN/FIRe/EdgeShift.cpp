#include "FIRe/EdgeShift.h"

#include <algorithm>

// The forwarding devices of EdgeShift.h. Specified by docs/after-finishing/widescreen.md 4.5.

namespace LyN::FIRe {

void AnchorTagDevice::drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) {
    if (anchor_ == Anchor::None) {
        inner_.drawTriangles(state, format, vertices, count);
        return;
    }

    DrawState tagged = state;
    tagged.anchor = anchor_;
    inner_.drawTriangles(tagged, format, vertices, count);
}

void edgeShiftApply(DrawState& state, const EdgeShift& shift) {
    Affine& matrix = state.matrix;
    switch (state.anchor) {
        case Anchor::None:
            return;
        case Anchor::Cover: {
            // The display's [0, w] x [0, h] stretched over the real viewport, [-left, w + right] x [-top, h + bottom]
            const f32 width = f32(shift.displayWidth);
            const f32 height = f32(shift.displayHeight);
            const f32 scaleX = (width + shift.left + shift.right) / width;
            const f32 scaleY = (height + shift.top + shift.bottom) / height;

            matrix.a *= scaleX;
            matrix.c *= scaleX;
            matrix.tx = matrix.tx * scaleX - shift.left;
            matrix.b *= scaleY;
            matrix.d *= scaleY;
            matrix.ty = matrix.ty * scaleY - shift.top;
            return;
        }

        case Anchor::Backdrop: {
            const f32 width = f32(shift.displayWidth);
            const f32 height = f32(shift.displayHeight);
            const f32 scale =
                std::max((width + shift.left + shift.right) / width, (height + shift.top + shift.bottom) / height);

            // about the display's centre, which stays the real viewport's centre
            const f32 centreX = width * 0.5f;
            const f32 centreY = height * 0.5f;
            matrix.a *= scale;
            matrix.c *= scale;
            matrix.tx = (matrix.tx - centreX) * scale + centreX + (shift.right - shift.left) * 0.5f;
            matrix.b *= scale;
            matrix.d *= scale;
            matrix.ty = (matrix.ty - centreY) * scale + centreY + (shift.bottom - shift.top) * 0.5f;
            return;
        }

        case Anchor::SpanX: {
            const f32 width = f32(shift.displayWidth);
            const f32 scaleX = (width + shift.left + shift.right) / width;

            matrix.a *= scaleX;
            matrix.c *= scaleX;
            matrix.tx = matrix.tx * scaleX - shift.left;
            return;
        }

        default:
            break;
    }

    switch (state.anchor) {
        case Anchor::Left:
        case Anchor::TopLeft:
        case Anchor::BottomLeft:
            matrix.tx -= shift.left;
            break;
        case Anchor::Right:
        case Anchor::TopRight:
        case Anchor::BottomRight:
            matrix.tx += shift.right;
            break;
        default:
            break;
    }

    switch (state.anchor) {
        case Anchor::Top:
        case Anchor::TopLeft:
        case Anchor::TopRight:
            matrix.ty -= shift.top;
            break;
        case Anchor::Bottom:
        case Anchor::BottomLeft:
        case Anchor::BottomRight:
            matrix.ty += shift.bottom;
            break;
        default:
            break;
    }
}

void EdgeShiftDevice::drawTriangles(const DrawState& state, VertexFormat format, const void* vertices, u32 count) {
    if (state.anchor == Anchor::None) {
        inner_.drawTriangles(state, format, vertices, count);
        return;
    }

    DrawState shifted = state;
    edgeShiftApply(shifted, shift_);
    inner_.drawTriangles(shifted, format, vertices, count);
}

}  // namespace LyN::FIRe
