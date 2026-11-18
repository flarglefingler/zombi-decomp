#pragma once

#include <vector>
#include <memory>
#include <unordered_map>

#include "FIRe/Swf/Records.h"
#include "Gear/Types.h"

// The draw pass of FIRe's player: the display list drawn onto the render device, the ramp texture of a gradient
// fill, and the shape tessellator's front end.
//   MaskCoverage  how many masks the draws met by what they put in the stencil (the regression's counts)
//   GradientKey   the stops and kind of a gradient fill, the input of its ramp
//   GradientRamp  the ramp texture made from a key (0xAB51D0, 0xB48650)
//   ShapeMesh     one shape's triangle lists, a batch per fill or stroke style
//   ShapeMeshes   the meshes of a shape for each scale and matrix it is drawn at (0xB3CCE0 and its neighbours)
// Was: Draw.h / Draw.cpp, GradientRamp.h / GradientRamp.cpp, Tessellator.h / Tessellator.cpp.
// Specified by docs/formats/fire.md (8.7 tessellation, 8.8 masks, 8.9 gradients, 8.13 the stage matrix).

namespace LyN::FIRe {

class Player;
class RenderDevice;
struct Shape;

// A player's display list drawn through a render device: each object depth by depth, its matrix
// and colour transform concatenated down from the root, masks around the depths they clip, shapes
// as their tessellated fills, text fields as glyph quads from the font atlases.
void drawPlayer(Player& player, RenderDevice& device);

// How many masks the draws met by what they put in the stencil (docs/formats/fire.md 8.8): no
// record (a clip without children), an empty record (children, nothing to draw), or shapes; the
// regression's coverage counts (zd_fire --masks)
struct MaskCoverage {
    static constexpr u32 kContentKinds = 3;  // no record, empty record, shapes

    u64 count[kContentKinds] = {};
};

MaskCoverage& maskCoverage();

// The stage (twips) to the display (0xADF8F0): scaled to fit, centred (showAll), the translation
// floored to a whole pixel; in quarter pixels, 16.16 (docs/formats/fire.md 8.13)
Matrix stageMatrix(const Rect& stage, u32 width, u32 height);

// the same as the device's float matrix of twips to pixels
Affine stageFit(const Rect& stage, u32 width, u32 height);

// 0x4C1620: the render device's display size by the screen ratio it was set to (K3D_RatioSet, +4): 0 the
// viewport's width and height, 1 800 x 600, 3 800 x 450, 4 800 x 500, 6 the view's target size, any
// other 512 x 512. The game's ratio is 3 (the gamecode sets it, 0x102E09A0), so FIRe lays its stage out
// on 800 x 450 display pixels whatever the window; 0x4C0800 then stretches that display over the view's
// rectangle (Host/Render/Metal/UserInterface.mm).
void fireDisplaySize(u32 ratio, u32 viewportWidth, u32 viewportHeight, u32 targetWidth, u32 targetHeight, u32& width,
                     u32& height);

// The image FIRe's resource host makes of a gradient (docs/formats/fire.md 8.9): the stops of a
// DefineShape gradient fill (up to 16: a ratio byte and an RGBA colour each) and its kind become a
// texture the fill samples as it draws (0xB3C4B0). The kind is linear (0), radial (1) or focal (2);
// the spread and interpolation modes of the SWF are not read and the focal point is skipped
// (0xAE7770), so a focal gradient is a radial one.
struct GradientKey {
    static constexpr u32 kMaxStops = 16;  // up to 16 stops, a ratio byte and an RGBA colour each
    static constexpr u32 kChannels = 4;   // R, G, B, A

    u8 ratio[kMaxStops] = {};
    u8 rgba[kMaxStops][kChannels] = {};  // R, G, B, A as the stops give them
    u8 count = 0;
    u8 mode = 0;  // 0 linear, 1 radial, 2 focal
};

struct GradientRamp {
    u64 id = 0;  // a hash of the key: what a renderer caches the texture by
    u32 width = 0;
    u32 height = 0;

    // A8R8G8B8 (0xAB51D0 asks 0xB48650 for its format 1): a texel's dword is alpha << 24 | red <<
    // 16 | green << 8 | blue. Left at the texture's initial colour (0xFF0000FF as the device stores
    // it, red) where 0xAB51D0 refuses the size.
    std::vector<u32> pixels;
    bool refused = false;
};

// FNV-1a over the key's stops, count and kind
u64 gradientKeyHash(const GradientKey& key);

// 0xAB52A0: the size of the texture. A linear ramp is a row, as wide as the finest colour step
// asks (a power of two, 2048 over the smallest ratio step, and at least 16 a stop); a radial one
// is a square of twice that width. At most 1024.
void gradientRampSize(const GradientKey& key, u32& width, u32& height);

// 0xAB51D0 (the checks) -> 0xB48650 (the colours): the ramp of a key. `format` is the texel layout
// 0xB48650 takes (0 RGBA, 1 ARGB as the game's textures, 2 ABGR); the host asks for 1.
GradientRamp makeGradientRamp(const GradientKey& key, u32 format = 1);

// A shape's fills and strokes as triangle lists, one batch per style in the order FIRe draws them
// (by style id: each table's fills, then its lines): the exe's own tessellation (docs/formats/fire.md
// 8.7).
struct ShapeMesh {
    struct Batch {
        bool line = false;    // a stroke (Shape::lines) or a fill (Shape::fills)
        u32 style = 0;        // 0-based index into the shape's fills or lines
        std::vector<f32> xy;  // triangle list, x y per vertex
    };

    std::vector<Batch> batches;

    // A fill's vertices are in integer units of the mesh's scale: toTwips takes them to twips
    // (0xB3DD30: the mesh's +0x34 / 65536, 2^32 / scale). A stroke's are in the units the matrix's
    // output has, quarter pixels, with the matrix applied already: drawn with its translation alone.
    f32 toTwips = 1.0f;
};

// FIRe tessellates a shape once for the scale it is drawn at: the square root of the placement
// matrix's determinant as 16.16 (0xB53950), the first one asked for kept as the shape's own, a
// mesh made at that scale doubled or halved as far as the request needs (0xB3CCE0, 0xB539F0,
// 0xB539B0), the curves flattened to the tolerance of the device's quarter pixels and the fills
// swept over integer rows (0xB3CDB0). A stroke is made for the matrix itself (0xB3D270,
// 0xB521E0).
class ShapeMeshes {
public:
    explicit ShapeMeshes(const Shape& shape);
    ~ShapeMeshes();
    ShapeMeshes(ShapeMeshes&&) noexcept;

    // The mesh for a draw with the matrix (twips to quarter pixels, a b c d in 16.16), or null where
    // the matrix has no determinant (0xB3DAB0 draws nothing)
    const ShapeMesh* at(const i32 matrix[4]);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace LyN::FIRe
