#pragma once

#include <optional>
#include <vector>
#include <string>

#include "Resource/ResourceContainer.h"
#include "Abi/AiEngineInterface.h"
#include "Gear/Types.h"
#include "Gear/Math/Math.h"

// Worlds (.wor) and their render settings, as the exe loads them. Four parts, in this order:
//   1. the render settings a world (or a render-parameter volume, .rdp) carries: HdrSettings, PostProcessSettings,
//      RenderSettings, RenderParams (parseRenderParams);
//   2. the sector block after them: SectorFlags, Sector, Portal, SectorBlock (readSectors);
//   3. World, what a .wor holds (parse);
//   4. WorldCallbacks, the gamecode's callbacks by event of the world's frame.
// Was: world.h (the render settings and World), sector.h (the sector block), world_callbacks.h (WorldCallbacks).
// Specs: docs/formats/world.md, docs/formats/postprocess.md.

namespace LyN::World {

// Defaults of the render settings that are bit patterns (0x48A7A0).
namespace RenderDefaults {
constexpr u32 kColorWhite = 0xFFFFFFFF;         // bytes R, G, B, A all 255
constexpr u32 kColorGrey = 0xFF808080;          // bytes R, G, B = 128, A = 255
constexpr u8 kViewportsAll = 0xFF;              // +2: every viewport
constexpr u32 kGroupsAll = 0x3FFFFFFF;          // +0x10: every parameter group (RenderSettings::groups)
constexpr u32 kFogFlagSmog = 0x20;              // +0xFC: the default fog flags switch the smog on (bit 0 is the fog)
}  // namespace RenderDefaults

// HDR block of the render settings (0x47A920). Only the labelled vectors are named; the
// scalars are kept in file order until their consumers are found.
struct HdrSettings {
    u32 version = 0;
    f32 scalars[16] = {};         // in file order: +0x04 +0x08 +0x0C +0x14 +0x1C +0x24 [+0x18 +0x20 +0x28] +0x2C ...
    f32 blueShiftVector[4] = {};  // t_BlueShiftVector
    f32 luminanceVector[4] = {};  // t_LuminanceVector
    f32 gaussianVector[4] = {};   // t_GaussianVector
    f32 luminanceControl[4] = {}; // t_LuminanceControl: x, y clamp the adapted luminance (ReadExposure)
};

// The post-process object (0x4D4180): colour remap, desaturation, noise, vignette, ...
// Offsets are the object's; only the fields the renderer uses are kept.
struct PostProcessSettings {
    u32 version = 0;

    // +0x2F8: which post effects run. Bit i switches on the effect object in slot i of the post
    // chain (0x4B8170): 0 bloom + lens flares, 1 AA, 2 DOF, 3 refraction, 4 colour remap +
    // desaturation, 5 noise, 6 remanence, 7 box blur, 8 zoom blur, 11 shake, 12 zoom blur
    // extended, 13 TAA, 14 vignette, 15 fullscreen colour, 16 chromatic aberration. An effect
    // also has to pass its own test (0x4B99D0). The loader sets bits 2 and 4 from their switches.
    u32 effects = 0;
    f32 luminanceWeights[4] = {};   // +0x30

    // Bloom (0x4BAC30). The loader forces +0x4 (bloom on) to 1, so every settings block blooms.
    f32 bloomThreshold[4] = {0.75f, 0.75f, 0.75f, 0.65f};  // +0x40: f4_Threshold (rgb, luminance)
    f32 bloomWeight = 1;            // +0x50: blur weight for rgb (and f4_BloomBooster.x)
    f32 bloomAlphaWeight = 1;       // +0x54: blur weight for the luminance in alpha
    f32 bloomAspect = 1;            // +0x58: stretches the blur horizontally (> 1) or vertically
    f32 bloomBoosterA = 0.75f;      // +0x5C: also the feedback blend factor
    f32 bloomRadius = 6;            // +0x90: blur tap distance in quarter-size texels (0x488A80)
    u32 stars = 0;                  // +0xC: star glare passes (no shipped settings use them)
    u32 bloomFeedback = 0;          // +0x14: on PC this only scales the brightpass by +0x5C
    u32 autoLuminance = 0;          // +0x18: threshold follows the adapted luminance (FAKE_HDR_LUM)

    // Bloom depth fog (+0x24, version >= 0x1F; ENABLE_BLOOM_DEPTH_FOG): blends the scene toward
    // a colour ramped by the bloom, by view depth, and scales the bloom merge. Bloom group.
    bool depthFog = false;          // +0x24
    u32 fogBloomRange = RenderDefaults::kColorWhite; // +0xBC: bytes r, g, b: bloom value where the ramp ends
    u32 fogColorLow = 0;            // +0xB4: ramp colour at bloom 0
    u32 fogColorHigh = RenderDefaults::kColorWhite;  // +0xB8: ramp colour at the range
    f32 fogSaturation = 1;          // +0xC0
    f32 bloomMergeScale = 1;        // +0xC4: multiplies the bloom in the merge
    f32 fogDensity = 1;             // +0xC8: exponent on the depth ramp
    f32 fogDepth[2] = {4, 50};      // +0xCC, +0xD0: depth ramp, metres
    f32 fogStrength = 1;            // +0xD4

    // Depth of field (slot 2; switch -> effects bit 2). DOF group.
    f32 dofNear[2] = {0.5f, 2};     // +0xF4, +0xF8: full near blur up to +0xF8, sharp from 2*F8 - F4
    f32 dofFar[2] = {40, 50};       // +0x100, +0x104: far blur from +0x104, full at 2*F104 - F100
    f32 dofBlurSpread = 2;          // +0x108: blur pass tap spread
    f32 dofBorder = 4;              // +0x10C: border pass tap distance, DOF texels
    f32 chromaticAberration = 0;    // +0x2F4: green / blue scaled by 1 - 0.01s / 1 - 0.02s about the centre

    // +0x128: what the PostProcessMask texture holds in r where no mask object draws (0x4B8950)
    f32 remapMaskDefault = 0;
    f32 boxBlurMaskDefault = 1;     // +0x1E8: the same, in g, for the box blur
    bool remapEnabled = false;      // the colour remap switch (effects bit 4)
    u32 remapCurves[4] = {};        // +0x138: .crv for red, green, blue, then a master curve
    f32 saturation = 1;             // +0x124: f4_SaturationParams.a (ENABLE_DESAT)

    // Refraction (slot 3, group 0x200): bit 1 adds REFRACTION_MASK (0x51F0A0), bit 3 draws the
    // perturbation texture at half size, sampled bilinear (0x51EEB0, 0x51F0E0). Shipped: 0 or 2.
    u32 refractionFlags = 0;        // +0x16C
    f32 zoomBlur[4] = {0.5f, 0.5f, 0, 0};  // +0x1C0..+0x1CC: centre, strength, opacity (0x51E9B0)
    f32 noise = 0;                  // +0x174: f4_NoiseParams = (noise / 4, -noise / 8)

    // Remanence (slot 6, group 0x1000, 0x5202E0; constructor defaults 0x487390): +0x190 the alpha weight
    // (PS_RemanenceCopy's alpha scale), +0x194 the cap the blend factor ramps to, in seconds of elapsed time,
    // +0x198 the colour scale (not in the file)
    f32 remanenceWeight = 0.25f;    // +0x190
    f32 remanenceCap = 0.1f;        // +0x194
    f32 remanenceScale = 1;         // +0x198
    u32 fullscreenFlags = 1;        // +0x2E4: bit 2 ignores the PostProcessMask
    u32 fullscreenColor = 0;        // +0x2E8: bytes R, G, B, A; the effect runs when non-zero
    f32 fullscreenMaskDefault = 0;  // +0x2EC
    u32 vignetteTexture = 0;        // +0x2CC
    f32 vignetteStrength = 0;       // +0x2D8
    f32 vignetteCenter = 0.5f;      // +0x2DC
    f32 vignetteWidth = 0.5f;       // +0x2E0
};

// Render settings (0x48A200): a world's, after its editor views, or a render-parameter
// volume's (.rdp). Applied to the view by 0x480C60.
struct RenderSettings {
    u32 version = 0;

    // Which parameter groups this block overrides, and how strongly (0x48A200 header and tail).
    // The view keeps, per group, the highest-priority active source (0x6A6940); groups 0x2
    // colours (ambient, light factor, rim...), 0x4 fog, 0x80 bloom, 0x100 DOF, 0x400 colour
    // remap + saturation, 0x800 noise, 0x4000000 vignette, 0x8000000 fullscreen colour,
    // 0x10000000 chromatic aberration (see postprocess.md for the full list).
    u8 priority = 0;              // +1
    u8 viewports = RenderDefaults::kViewportsAll;  // +2
    u8 layer = 0;                 // +4: stacking order of render-parameter volumes (0x6ACED0)
    u32 groups = RenderDefaults::kGroupsAll;  // +0x10
    f32 fadeIn = 0, fadeOut = 0;  // +8, +0xC: seconds for a group to cross-fade to / away from this block
    u32 color9C = 0;      // +0x9C: the background (FillHole, 0x4BCA80) colour, bytes R, G, B (group 0x2)
    u32 ambient = 0;      // +0xA0 -> ps_GlobalLighting.f4_Ambient (bytes R, G, B)
    u32 colorA4 = 0;      // +0xA4
    f32 lightFactor = 1;  // +0xAC: multiplies lights flagged LightFlags::kScaleByWorldFactor

    // +0xB0..+0xBC: the precomputed light's factor per lightmap group (the .vii's +0x10D), 1 by
    // default (0x48A7A0); the visual's update gives its render instance its group's (0x529FF0, the
    // instance's +0xC0), which scales its lightmap's scale and offset or its SH (0x5AF630, 0x522550)
    f32 precompGroups[4] = {1, 1, 1, 1};
    f32 envIntensity = 1; // +0xC0: environment light multiplier (f4_ViewBoxCenter.w, 0x4B1490)
    u32 rimColor = RenderDefaults::kColorWhite;  // +0xC4 -> ps_GlobalLighting.f4_rimColor

    // 0x489B10: ambient occlusion (group 0x8). The third word at +0xD0 is saved but the
    // PC view setter only consumes the switch and contrast (0x480C82, 0x480C8F).
    struct AmbientOcclusion {
        u32 enabled = 0;             // +0xC8 -> view +0x2E68
        f32 contrast = 0.55f;        // +0xCC -> view +0x2E6C
        u32 reserved = 0;            // +0xD0
    } ao;

    // The camera block (0x489DE0, settings +0xD4..+0xF8; group 0x10, copied whole). Applied to
    // the camera every frame (0x4B5FB0). Defaults: 0x48A7A0.
    struct Camera {
        f32 far = 10000;               // +0xD4: the far clip plane (0x4A0910; only when > 0)
        f32 near = 0.05f;              // +0xD8 (v > 2): the near clip plane, kept in [far x 5e-6, far x 0.999]
        f32 dc = 1;                    // +0xDC (v > 3): camera +0x120 (0x4A0C50)

        // +0xE0: the objects' own view distances, in percent (view +0x2F0 = / 100, 0x47C7B0)
        f32 distanceScale = 100;
        f32 objectDistance = 100000;   // +0xE4: nothing beyond this view depth is collected (view +0x358, 0x476EC0)
    } camera;

    // Fog and smog (0x47A650, settings +0xFC; group 0x4). Every shipped block is version 7.
    struct Fog {
        u32 flags = RenderDefaults::kFogFlagSmog;  // +0xFC: 1 fog, 0x20 smog, 0x40000000 smog debug
        u32 color = RenderDefaults::kColorGrey;  // +0x100: bytes R, G, B, A (no gamma)
        f32 density = 0;              // +0x108: k; the fog lets through (1 - k/10000)^metres
        f32 maxFog = 0;               // +0x10C: m; at most this much fog
        u32 color2 = RenderDefaults::kColorGrey;  // +0x104 (no PC reader found)
        f32 smogDensity = 10;         // +0x110
        f32 smogPower = 1;            // +0x114
        f32 smogTexScale[2] = {0.1f, 0.1f};  // +0x118, +0x11C
        u32 smogTexture = 0;          // +0x120
    } fog;
    HdrSettings hdr;

    // Edge anti-aliasing (0x489BF0, settings +0x1DC; group 0x40): an edge detect and an
    // FXAA-like smooth, run as the post chain's first pass when enabled.
    struct AntiAliasing {
        bool enabled = false;         // +0x1DC
        u32 flags = 0;                // +0x1E0: bit 0 shows the detected edges
        f32 weights[3] = {1, 1, 1};   // +0x1E4..+0x1EC: luminance weights (normalised when used)
        f32 threshold = 0.1f;         // +0x1F0
        f32 zWeight = 0.1f;           // +0x1F4
        f32 step = 0.5f;              // +0x1F8
    } aa;
    PostProcessSettings post;

    // 0x489B10 again, at settings +0x748 (version 0x16 on; group 0x20000000): the border the view
    // draws over its finished image (0x4B8F70 -> 0x4B9C20), the cinematics' black bars. Only
    // CINE_FX_BackBorder.rdp (ID 0x1A5) has it on: 4 per cent, black.
    struct Border {
        u32 enabled = 0;  // +0x748: bit 0 draws it
        f32 size = 0;     // +0x74C: each bar's share of the view's height, in per cent (at most 50)
        u32 color = 0;    // +0x750: bytes R, G, B, A
    } border;
};

// Render-parameter volume (.rdp, tag RDP): an object component (class 40, loader 0x7ABCA0)
// whose settings replace the world's inside its box. The boxes are in the object's local
// space (the object's transform scales them), inner (full effect) and outer.
struct RenderParams {
    RenderSettings settings;
    f32 boxNear[3] = {};  // po_New->m_boxNear
    f32 boxFar[3] = {};   // po_New->m_boxFar
    bool hasBox = false;

    // Modifier header mu32_Flags bit 0: applied when the level starts (0x63EBC0); otherwise a
    // script switches it on (MDF_ControlApplySet).
    bool applied = true;
};

RenderParams parseRenderParams(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Bits of pt_Sec->flags, as 0x6028F0 hands them to the visibility manager.
namespace SectorFlags {
constexpr u32 kUsed = 0x1;           // the sector exists (0x6EB110 registers only these)
constexpr u32 kNoOccluders = 0x20;   // clears the sector's +0xC: it doesn't gather occluders
constexpr u32 kNotLocated = 0x40;    // +0xD: not in the spatial tree, so nothing is found in it by position
constexpr u32 kAlwaysListed = 0x180; // +0xE: a visible list takes it whole, without testing its box
}  // namespace SectorFlags

// One sector (pt_Sec, 0x2C4 bytes in memory). The shipped ones are all axis-aligned boxes
// (u8_VolumeType 0) at level 0 with no sub-sector hierarchy.
struct Sector {
    u16 index = 0;          // u_SectorIndex: 1..255, shared by every loaded world
    std::string name;       // +0 (0x40 bytes)
    u32 flags = 0;          // pt_Sec->flags (+0x40), see SectorFlags
    u8 level = 0;           // pt_Sec->u8_Level (+0x2AC): the visibility manager's level mask is 1 << level
    u8 hierarchy = 0;       // pt_Sec->u8_Hierarchy (+0x2AD): 0 plain, 1 grid, 2 KD tree
    u8 volumeType = 0;      // pt_Sec->u8_VolumeType (+0x2AE): 0 box, 1 convex (8 points), 2 oriented box
    f32 meshHeight = 10;    // pt_Sec->f_SectoMeshHeight (+0x2B0)
    std::vector<u16> visible;  // pt_Sec->au32_Visible (+0x44): the sectors seen from this one, empty slots dropped
    std::vector<u16> active;   // pt_Sec->au32_Actif (+0x144): the sectors kept updating while this one is
    Gear::Vec3 boxMin, boxMax;  // getAABox(): t_Center + t_Min / t_Max (the centre is 0 in every file)
    Gear::Vec3 convex[8];       // getConvex() (volume type 1; none shipped)
};

// A portal between two sectors (mpt_Portals[j], 0x80 bytes in memory): a quad the camera can
// see from one sector into the other.
struct Portal {
    std::string name;       // +0 (0x40 bytes)
    u32 sector1 = 0, sector2 = 0;  // u32_Secto1 / u32_Secto2
    u32 flags = 0;          // u32_Flags (0 in every file; the registration 0x601F70 doesn't read it)
    Gear::Vec3 vertices[4]; // at_Vertex[0..3]
};

// A world's sectors and portals: the block after the render settings in a .wor's section 1
// (0x6EA230, called from zd_WOR_Load when the settings have a version). Only the areas'
// `*_SECTO` worlds have any (11 worlds, 344 sectors, 340 portals); every other world stores an
// empty block. What the engine does with them is K3D/Visibility.h. Format notes:
// docs/formats/world.md (Sectors).
struct SectorBlock {
    u32 version = 0;        // 12 in every shipped world
    std::vector<Sector> sectors;
    std::vector<Portal> portals;
};

// Reads the block at the reader (0x6EA230, versions 12 and later; older blocks throw). The
// world's position offset is added to the boxes and portals, like the loader does.
SectorBlock readSectors(LyN::Resource::Reader& r, Gear::Vec3 offset = {});  // throws core::LoadError

// Worlds (.wor, tag WOR_, version 3). A level is several worlds loaded together
// (_LA level art, _LD level design, _LGT lighting, _SND sound, _VFX effects, ...).
// Loader: zd_WOR_Load (0x6A35F0). Format notes: docs/formats/world.md.
struct World {
    u32 key = 0;
    std::vector<u32> objectKeys;  // references the generic loader resolves (the object list)
    std::vector<LyN::Resource::Ref> refs;   // everything the world references, including its .mdf
    std::optional<RenderSettings> settings;  // missing when the section uses an unsupported layout
    std::optional<SectorBlock> sectors;      // after the settings (0x6EA230); empty but for the *_SECTO worlds
};

World parse(u32 key, const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::World

namespace LyN::Objects {
class Modifier;
}

// The world's callbacks by event (the world object DAT_00D32724: 64 lists at +0x9B6C, filled by
// 0x60C860, run by 0x6056B0): the gamecode hooks an AI instance's callback onto an event of the
// world's frame through ai::EngineInterface vt+0x4C (0x6DA230). The frame (0x603290) runs event 2
// before the object pass; 6 and 3 after the later apply pass (0x601280); 1 ("after physics")
// after the old-transform pass (0x610BE0) and the physics step (0x647E00); then 4. The player's
// actor hooks rabbids::Entity's AfterPhysics_CB on event 1 (0x1025CA20).
namespace LyN::World {

class WorldCallbacks {
public:
    // Event 1: after the physics step (AfterPhysics_CB)
    static constexpr u32 kAfterPhysics = 1;

    // 0x60C860: a callback of `aiModifier`'s instance on `event`, at the head of list `list`
    // (0..63).
    void add(LyN::Objects::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback);

    // 0x6056B0: every list in order, each from its head, the callbacks of that event; for events
    // 1, 2 and 6 only while the modifier applies and its object is active (0x602FE0, as the object
    // pass reads it, wor::Objects).
    void run(u32 event) const;

    // 0x6059A0: every record of `aiModifier` taken out of every list (an AI modifier's teardown,
    // 0x706450(0) from its destructor 0x7049A0)
    void remove(const LyN::Objects::Modifier* aiModifier);

private:
    static constexpr u32 kListCount = 64;  // the world's callback lists (+0x9B6C)

    struct Callback {  // 0x24 bytes
        u32 event = 0;
        LyN::Objects::Modifier* aiModifier = nullptr;
        ai::ModifierCallback callback = nullptr;
    };

    std::vector<Callback> lists_[kListCount];  // each newest first
};

}  // namespace LyN::World
