#include "view_pointer_check.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>

#include "Input/Input.h"
#include "Camera/display_viewport.h"

namespace Host::Tools {

int viewPointerCheck() {
    struct Size {
        i32 w, h;
    };

    // 16:9 (identity), taller (letterboxed), wider (pillarboxed), and the shapes between
    const Size sizes[] = {{1280, 720},  {1440, 900}, {2560, 1080}, {1920, 1200}, {3440, 1440},
                          {1000, 1000}, {1366, 768}, {800, 600},   {2880, 1800}, {1728, 1117}};
    const f32 fractions[] = {0.05f, 0.1f, 0.25f, 0.4f, 0.5f, 0.6f, 0.75f, 0.9f, 0.95f};
    int bad = 0;

    for (const Size& s : sizes) {
        const LyN::K3D::Viewport vp = LyN::K3D::displayViewport(3, u32(s.w), u32(s.h));
        f32 worst = 0;
        for (f32 f : fractions) {
            // the cursor at fraction f down and across the viewport (whole pixels, as a cursor is)
            const f32 cx = std::floor(f32(vp.x) + f * f32(vp.width)), cy = std::floor(f32(vp.y) + f * f32(vp.height));
            f32 px = 0, py = 0;
            LyN::Input::pointerInWindow(cx, cy, s.w, s.h, px, py);

            // what the menus see, in viewport pixels, against where the cursor is in the viewport
            const f32 ex = std::fabs(px * f32(vp.width) - (cx - f32(vp.x)));
            const f32 ey = std::fabs(py * f32(vp.height) - (cy - f32(vp.y)));
            worst = std::max(worst, std::max(ex, ey));
        }

        // a cursor in a bar reads outside 0..1 (the window's corner, when there are bars)
        f32 bx = 0, by = 0;
        LyN::Input::pointerInWindow(0, 0, s.w, s.h, bx, by);
        const bool bars = !vp.covers(u32(s.w), u32(s.h));
        const bool barOut = !bars || bx < 0 || by < 0;

        // The exe's two rectangles differ by their own roundings: the pointer's is the window's height / 9 x 16
        // and width >> 4 x 9 in integers (0x45EE70), the viewport's round(H x A + 0.5) (0x48D2D0), so the
        // sizes that aren't multiples of 16 and 9 differ by up to that many pixels, plus the origin's pixel
        const i32 rectW = std::min((s.h / 9) * 16, s.w), rectH = std::min((s.w >> 4) * 9, s.h);
        const f32 bound = f32(std::max(std::abs(i32(vp.width) - rectW), std::abs(i32(vp.height) - rectH))) + 1.0f;
        std::printf(
            "view pointer %dx%d: viewport %u,%u %ux%u, pointer rectangle %dx%d: a cursor on its rows and columns "
            "reads within %.2f px (the exe's own roundings allow %.0f)%s\n",
            s.w, s.h, vp.x, vp.y, vp.width, vp.height, rectW, rectH, worst, bound,
            barOut ? "" : " (the corner isn't read as in a bar)");
        if (worst > bound + 0.01f || !barOut) bad++;
    }

    std::printf("view pointer: %d of %zu window sizes beyond what the exe's roundings allow\n", bad,
                sizeof(sizes) / sizeof(sizes[0]));
    return bad == 0 ? 0 : 1;
}

}  // namespace Host::Tools
