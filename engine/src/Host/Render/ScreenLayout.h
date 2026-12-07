#pragma once

#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "Camera/View.h"

// ScreenLayout: where the game's 16:9 picture sits in the real window under the setting "Aspect: Letterbox (classic) /
// Fill" (docs/after-finishing/widescreen.md). Nothing in the original: it draws a 16:9 viewport centred in the window
// and clears the rest (docs/formats/postprocess.md, The game's viewport in the window; docs/deviations.md T313).
//
//   real viewport  the whole drawable
//   safe area      the largest centred 16:9 rectangle in it: the rectangle retail draws everything into
//                  (LyN::K3D::displayViewport, 0x48D2D0). The HUD's stage, the menus, STR's fractions and the pointer's
//                  fractions are all relative to it, and CAM_View3Dto2D gives fractions of it
//   margins        what the real viewport has outside the safe area on each side
//
// Under Letterbox the frame is the safe area (the whole frame is drawn into it and set into the window over black: the
// faithful line, bit for bit); under Fill the 3D scene, the post chain and the targets are the real viewport's, and the
// 2D layers are laid by the safe area, with the HUD's edge elements moved out by the margins.

namespace Host::Render {

struct Camera;

enum class AspectMode : u8 { Letterbox, Fill };

// The mode a run starts in: the build's choice (the CMake option ZD_ASPECT_DEFAULT, fill unless the build says letterbox)
#ifdef ZD_ASPECT_DEFAULT_LETTERBOX
constexpr AspectMode kDefaultAspectMode = AspectMode::Letterbox;
#else
constexpr AspectMode kDefaultAspectMode = AspectMode::Fill;
#endif

// The current mode: Fill until something sets it (ZD_ASPECT, then aspect.cfg in the config folder, read at start-up by
// Host/App/AspectSetting; the console's `aspect` command) through aspectModeSet, which takes effect with the next frame
AspectMode aspectMode();
void aspectModeSet(AspectMode mode);

// "letterbox" or "fill" (case-insensitive); false for anything else
bool aspectModeParse(const char* text, AspectMode& mode);
const char* aspectModeName(AspectMode mode);

// The edges of the real viewport a HUD element keeps its distance to
struct EdgeMargins {
    f32 left = 0, right = 0, top = 0, bottom = 0;  // pixels (or display pixels, where a caller scales them)
};

struct ScreenLayout {
    u32 windowWidth = 0, windowHeight = 0;  // the real viewport
    LyN::K3D::Viewport safe;                // the safe area, in window pixels
    bool fill = false;                      // Fill: the 3D frame is the real viewport

    // The frame's size: the real viewport under Fill, the safe area under Letterbox
    u32 frameWidth() const { return fill ? windowWidth : safe.width; }
    u32 frameHeight() const { return fill ? windowHeight : safe.height; }

    // True when the real viewport is larger than the safe area and Fill draws into it
    bool extended() const { return fill && !safe.covers(windowWidth, windowHeight); }

    EdgeMargins margins() const;

    // The safe area as fractions of the real viewport {x, y, width, height}
    void safeFractions(f32 out[4]) const;

    // A rectangle given as fractions of the safe area (a CAM view's rectangle) as fractions of the real viewport. A
    // rectangle in a corner of the safe area is moved by that corner's margins (it keeps its distance to the window's
    // edge, as the HUD's elements do)
    void mapRect(const f32 rect[4], f32 out[4]) const;

    // The vertical field of view for the real viewport given the field the game set for the safe area (4.2 of the doc)
    f32 fovY(f32 gameFovY) const;

    // The game's camera as the real viewport draws it: the field widened for a taller window, the game's own kept in
    // `gameFovY` (the item view distances and the LOD measure keep the retail numbers)
    Camera cameraFor(const Camera& game) const;

    // The accessors the co-op branch's name tags use. A world point through the game's camera: its pixel in the real
    // viewport and its fractions of the safe area (the numbers CAM_View3Dto2D gives); false behind the camera
    bool worldToWindow(const Camera& game, Gear::Vec3 world, f32& pixelX, f32& pixelY) const;
    void windowToSafe(f32 pixelX, f32 pixelY, f32& fractionX, f32& fractionY) const;
    void safeToWindow(f32 fractionX, f32 fractionY, f32& pixelX, f32& pixelY) const;
};

// The layout of a drawable of this size, for the game's screen ratio (K3D_RatioSet's, 3 for the game)
ScreenLayout screenLayout(u32 ratio, u32 windowWidth, u32 windowHeight);

}  // namespace Host::Render
