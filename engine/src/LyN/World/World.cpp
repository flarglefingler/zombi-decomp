#include "World/World.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Objects/GameObject.h"
#include "Objects/ObjectModifier.h"

// Reads a world (.wor), its render settings, and the world's callbacks. Parts, in this order:
//   1. the readers of the render settings (the four editor views are skipped, then the HDR, post-process and settings
//      blocks, and the tail of 0x48A200), shared by parse (a world's settings) and parseRenderParams (a .rdp's);
//   2. parse: a world's object list, references, render settings and sector block;
//   3. parseRenderParams: a render-parameter volume;
//   4. WorldCallbacks: the callbacks the gamecode hooks onto the events of the world's frame;
//   5. readSectors: the sector block (0x6EA230).
// Was: world.cpp (parse, parseRenderParams and the settings readers), world_callbacks.cpp (WorldCallbacks), sector.cpp
// (readSectors).
// Specs: docs/formats/world.md, docs/formats/postprocess.md.

namespace LyN::World {

namespace {

// ---- Constants of the readers -------------------------------------------------------------------------------------
// Each "version" constant below is the FIRST version of its block that stores the part named (the loader tests
// `version > N`, written here as `version >= N + 1`, the same test).

// The editor views at the start of the settings section (0x6151B0).
constexpr int kViewCount = 4;
constexpr u32 kViewMinVersion = 6;                    // older views are not supported
constexpr int kViewBodyBytes = 16 * 4 + 4 + 4 + 4 + 4;  // camMatrix, isoZoom, a float, u32_Flags, u32_DrawGlobalMask

// HDR block (0x47A920).
constexpr u32 kHdrVersionExtraScalars = 6;  // the three scalars [+0x18 +0x20 +0x28]
constexpr int kHdrLeadingScalars = 6;       // +0x04 +0x08 +0x0C +0x14 +0x1C +0x24
constexpr int kHdrExtraScalars = 3;         // +0x18 +0x20 +0x28
constexpr int kHdrTrailingScalars = 7;      // after the three vectors

// Post-process block (0x4D4180).
constexpr u32 kPostVersionBloomWeights = 1;
constexpr u32 kPostVersionDof = 2;
constexpr u32 kPostVersionRemap = 3;
constexpr u32 kPostVersionStars = 4;
constexpr u32 kPostVersionEffects = 5;
constexpr u32 kPostVersionSaturation = 6;
constexpr u32 kPostVersionRemanence = 7;
constexpr u32 kPostVersionNoise = 8;
constexpr u32 kPostVersionBloomCurve = 9;     // a .crv animating the bloom radius (none shipped)
constexpr u32 kPostVersionAutoLuminance = 10;
constexpr u32 kPostVersionBloomBooster = 11;
constexpr u32 kPostVersionSkipAfterBooster = 12;  // 8 bytes, 12 from kPostVersionSkipAfterBoosterLong
constexpr u32 kPostVersionZoomBlur = 0xD;
constexpr u32 kPostVersionBoxBlur = 0xE;
constexpr u32 kPostVersionRemapMask = 0xF;
constexpr u32 kPostVersionSkip28 = 0x10;
constexpr u32 kPostVersionSkip32 = 0x12;
constexpr u32 kPostVersionTextureReference = 0x13;
constexpr u32 kPostVersionCurveReferences = 0x14;
constexpr u32 kPostVersionSkip32Again = 0x15;
constexpr u32 kPostVersionOnlyWord = 0x16;    // one word, in version 0x16 only
constexpr u32 kPostVersionSkip16 = 0x19;
constexpr u32 kPostVersionRefraction = 0x1A;
constexpr u32 kPostVersionSkip24 = 0x1B;
constexpr u32 kPostVersionVignette = 0x1C;
constexpr u32 kPostVersionVignetteShape = 0x1D;
constexpr u32 kPostVersionFullscreenColor = 0x1E;
constexpr u32 kPostVersionDepthFog = 0x1F;
constexpr u32 kPostVersionSkipAfterBoosterLong = 0x20;
constexpr u32 kPostVersionFogStrength = 0x21;
constexpr u32 kPostVersionChromaticAberration = 0x22;
constexpr u32 kPostVersionDofTail = 0x23;

// Bits of PostProcessSettings::effects the loader sets from a block's own switches (see the field's comment).
constexpr u32 kEffectDof = 4u;           // bit 2
constexpr u32 kEffectColorRemap = 0x10u;  // bit 4

// Render settings block (0x48A200).
constexpr u32 kSettingsMinVersion = 0x13;  // older blocks are not supported
constexpr u32 kSettingsVersionGroups = 6;
constexpr u32 kSettingsVersionFades = 7;
constexpr u32 kSettingsVersionGroupBitsMoved = 0x10;  // below it the group bits are in the old layout
constexpr u32 kSettingsVersionExtraByte = 0x11;
constexpr u32 kSettingsVersionLayer = 0x12;
constexpr u32 kSettingsVersionHdrGroupFixed = 0x14;
constexpr u32 kSettingsVersionPrecompGroups = 0x15;
constexpr u32 kSettingsVersionPrecompGroupsUncapped = 0x17;
constexpr u32 kOldGroupsHighMask = 0x7FFF0000;  // the group bits of settings below kSettingsVersionGroupBitsMoved
constexpr u32 kOldGroupsLowMask = 0xFFFF;
constexpr u32 kGroupHdr = 0x2000;  // the HDR group, never overridden

// The camera block (0x489DE0).
constexpr u32 kCameraVersionTail = 2;
constexpr u32 kCameraVersionNear = 3;
constexpr u32 kCameraVersionDc = 4;
constexpr int kCameraSkippedBytes = 1 + 1 + 2 + 4 + 4;  // +0xE8, +0xE9, +0xEC, +0xF0 (0 in every block)
constexpr int kCameraTailBytes = 8;                     // +0xF4, +0xF8 (0 in every block)

// The fog and smog block (0x47A650).
constexpr u32 kFogVersionOldTexture = 2;
constexpr u32 kFogVersionSmogColor = 3;
constexpr u32 kFogVersionNewLayout = 4;  // below it the block has extra words, skipped
constexpr u32 kFogVersionSmogTexture = 5;
constexpr u32 kFogVersionSmogTexScale = 6;
constexpr u32 kFogVersionSmogPower = 7;
constexpr int kFogOldBytesAfterColor = 8;
constexpr int kFogOldBytesAfterDensity = 4;
constexpr int kFogOldBytesAfterMax = 0x20;
constexpr int kFogOldBytesBeforeTexture = 8;

// The anti-aliasing block (0x489BF0).
constexpr u32 kAaVersionWeights = 2;

// The block 0x48A040 after the anti-aliasing: below version 2 two words are skipped, from 2 one, from 3 two more.
constexpr u32 kBlock48A040VersionOneWord = 2;
constexpr u32 kBlock48A040VersionTail = 3;

// The end of 0x48A200 (readSettingsTail).
constexpr u32 kTailVersion48A170 = 0xE;
constexpr u32 kTailVersion48A720 = 0xF;
constexpr u32 kTailVersionBorder = 0x16;
constexpr u32 kBlock4D6EB0Version6 = 6;   // its own version: 6 has 2 groups of 8 words extra,
constexpr u32 kBlock4D6EB0Version7 = 7;   // 7 and later 4 groups,
constexpr u32 kBlock4D6EB0VersionTail = 8;  // above 7 two more words
constexpr int kBlock4D6EB0Words = 28;

// A render-parameter volume (.rdp).
constexpr u32 kModifierMagic = 0xC0DEC0DE;  // the header word of every .mdf
constexpr u16 kMdfVersionPadded = 3;         // the version with 2 extra bytes after it
constexpr u16 kMdfVersionBoxes = 2;          // from it the file ends with the volume's two boxes
constexpr size_t kBoxesBytes = 24;           // boxNear then boxFar, 3 floats each
constexpr int kBoxFarOffset = 12;

// The world's resource (.wor).
constexpr u32 kWorldVersionSettings = 2;  // from it the section 1 holds the render settings
constexpr const char* kWorldTag = "WOR_";
constexpr const char* kRenderParamsTag = "RDP";  // a render-parameter volume (.rdp)

// Callbacks: the world's frame events that run only while the modifier applies and its object is active (0x6056B0).
constexpr u32 kEventBeforeObjects = 2;  // before the object pass (0x603290)
constexpr u32 kEventAfterApply = 6;     // after the later apply pass (0x601280)
constexpr u32 kControlNotActive = 0x20000000u;  // 0x602FE0: an object with this control bit is not active to the pass

// The sector block (0x6EA230).
constexpr u32 kNameBytes = 0x40;  // a sector's and a portal's name (+0 of both)
constexpr u32 kSectorBlockMinVersion = 0xC;  // the "u_NbrUsedSector" branch
constexpr u32 kSectorIndexLimit = 0x100;  // u_SectorIndex is 1..255
constexpr u32 kMaxVisibleEntries = 0x40;  // au32_Visible / au32_Actif hold 0x40 words
constexpr u8 kHierarchyGrid = 1;  // t_GridDesc follows
constexpr u8 kHierarchyKdTree = 2;  // t_KDTreeDesc follows
constexpr u8 kVolumeBox = 0;
constexpr u8 kVolumeConvex = 1;
constexpr u8 kVolumeOrientedBox = 2;
constexpr int kGridDescBytes = 12;  // f_SubSectorSizeX, f_SubSectorSizeY, b_WorldAlign
constexpr int kKdTreeDescBytes = 4;  // f_MinWidth
constexpr int kBoxPaddingBytes = 4;  // 4 bytes skipped after t_Center
constexpr int kMatrixBytes = 16 * 4;  // getOOBox().at_Matrix

// One of the four editor views (0x6151B0). Only version 6 and later are supported:
// version, camMatrix, isoZoom, a float, _pt_View->u32_Flags, _pt_View->u32_DrawGlobalMask.
void skipView(LyN::Resource::Reader& reader) {
    u32 version = reader.readU32();
    if (version < kViewMinVersion) throw Gear::LoadError(Gear::format("view version %u not supported", version));
    reader.skip(kViewBodyBytes);
}

void readVec4(LyN::Resource::Reader& reader, f32 out[4]) {
    for (int i = 0; i < 4; i++) out[i] = reader.readF32();
}

HdrSettings readHdr(LyN::Resource::Reader& reader) {
    HdrSettings hdr;
    hdr.version = reader.readU32();
    int scalarCount = 0;
    for (int i = 0; i < kHdrLeadingScalars; i++) hdr.scalars[scalarCount++] = reader.readF32();
    if (hdr.version >= kHdrVersionExtraScalars) {
        for (int i = 0; i < kHdrExtraScalars; i++) hdr.scalars[scalarCount++] = reader.readF32();
    }

    // Note: a version 6 and later block has 17 scalars, one more than HdrSettings::scalars holds: the 17th write goes
    // one past the array, into the next member (blueShiftVector[0], already read). Kept as it is (no behaviour change).
    hdr.scalars[scalarCount++] = reader.readF32();
    readVec4(reader, hdr.blueShiftVector);
    readVec4(reader, hdr.luminanceVector);
    readVec4(reader, hdr.gaussianVector);
    for (int i = 0; i < kHdrTrailingScalars; i++) hdr.scalars[scalarCount++] = reader.readF32();
    readVec4(reader, hdr.luminanceControl);

    return hdr;
}

// The post-process object (0x4D4180). Version-gated in the same order as the engine; every
// world and .rdp in the game checks out against its reference table.
PostProcessSettings readPost(LyN::Resource::Reader& reader) {
    PostProcessSettings post;
    u32 version = post.version = reader.readU32();
    reader.readU32();
    if (version >= kPostVersionEffects) post.effects = reader.readU32();
    reader.skip(8);  // two words, not kept
    readVec4(reader, post.luminanceWeights);
    readVec4(reader, post.bloomThreshold);
    post.bloomRadius = reader.readF32();  // 0x488A80: +0x90
    if (version >= kPostVersionBloomCurve) reader.readU32();  //   a .crv animating it (none shipped)
    if (version >= kPostVersionBloomWeights) {
        post.bloomWeight = reader.readF32();
        post.bloomAlphaWeight = reader.readF32();
    }

    if (version >= kPostVersionStars) {
        post.stars = reader.readU32() & 1;
        post.bloomFeedback = reader.readU32() & 1;
        reader.readU32();  // +0x10 god rays
        reader.skip(16);  // +0x64 star length, +0x60 star gain, +0x68, +0x6C
        post.bloomAspect = reader.readF32();
    }

    if (version >= kPostVersionAutoLuminance) {
        post.autoLuminance = reader.readU32();
        reader.skip(16);  // +0xA0..+0xAC
    }

    if (version >= kPostVersionBloomBooster) post.bloomBoosterA = reader.readF32();
    if (version >= kPostVersionSkipAfterBooster) {
        reader.skip(version >= kPostVersionSkipAfterBoosterLong ? 12 : 8);  // 3 words from 0x20, else 2
    }

    if (version >= kPostVersionSkip24) reader.skip(24);  // six words, not kept
    if (version >= kPostVersionDof) {
        bool dof = (reader.readU32() & 1) != 0;  // the DOF switch sets effects bit 2
        post.effects = (post.effects & ~kEffectDof) | (dof ? kEffectDof : 0u);
        reader.readF32();  // +0xF0 (f4_DOFParams2, which no PC shader reads)
        post.dofNear[0] = reader.readF32();
        post.dofNear[1] = reader.readF32();
        reader.readF32();  // +0xFC (f4_DOFParams2)
        post.dofFar[0] = reader.readF32();
        post.dofFar[1] = reader.readF32();
        post.dofBlurSpread = reader.readF32();
        post.dofBorder = reader.readF32();
        if (version >= kPostVersionDofTail) reader.readU32();  // +0x110, unused by the DOF
    }

    if (version >= kPostVersionRemap) {
        post.remapEnabled = (reader.readU32() & 1) != 0;
        post.effects = (post.effects & ~kEffectColorRemap) | (post.remapEnabled ? kEffectColorRemap : 0u);
        for (u32& curve : post.remapCurves) curve = reader.readU32();
    }

    if (version >= kPostVersionSaturation) post.saturation = reader.readF32();
    if (version >= kPostVersionRemapMask) post.remapMaskDefault = reader.readF32();  // +0x128
    if (version >= kPostVersionRefraction) post.refractionFlags = reader.readU32();  // +0x16C

    // remanence (slot 6): +0x190, +0x194 and +0x1A0 are in the file, +0x198 keeps the constructor's 1 (0x487390)
    if (version >= kPostVersionRemanence) {
        post.remanenceWeight = reader.readF32();
        post.remanenceCap = reader.readF32();
        reader.skip(4);  // +0x1A0: copied by the group's blend (0x6A9260), read by no effect traced
    }

    if (version >= kPostVersionNoise) post.noise = reader.readF32();
    if (version >= kPostVersionZoomBlur) readVec4(reader, post.zoomBlur);
    if (version >= kPostVersionBoxBlur) {
        reader.skip(8);  // +0x1E0, +0x1E4
        post.boxBlurMaskDefault = reader.readF32();  // +0x1E8: the box blur's mask default (0x4B9D40)
        reader.skip(4);  // +0x1EC
    }

    if (version >= kPostVersionSkip28) reader.skip(28);  // seven words, not kept
    if (version >= kPostVersionSkip32) {
        reader.skip(32);  // eight words, not kept
        if (version >= kPostVersionTextureReference) reader.skip(20);  // texture reference, 4 values
        if (version >= kPostVersionCurveReferences) reader.skip(20);  // 4 curve references, 1 value
    }

    if (version >= kPostVersionSkip32Again) reader.skip(32);  // eight words, not kept
    if (version == kPostVersionOnlyWord) reader.readU32();
    if (version >= kPostVersionSkip16) reader.skip(16);  // four words, not kept
    if (version >= kPostVersionVignette) {
        reader.readU32();  // +0x2C8
        post.vignetteStrength = reader.readF32();
        post.vignetteTexture = reader.readU32();
    }

    if (version >= kPostVersionVignetteShape) {
        post.vignetteCenter = reader.readF32();
        post.vignetteWidth = reader.readF32();
    }

    if (version >= kPostVersionFullscreenColor) {  // fullscreen colour
        post.fullscreenFlags = reader.readU32();
        post.fullscreenColor = reader.readU32();
        post.fullscreenMaskDefault = reader.readF32();
    }

    if (version >= kPostVersionDepthFog) {
        post.depthFog = (reader.readU32() & 1) != 0;
        post.fogBloomRange = reader.readU32();
        post.fogColorLow = reader.readU32();
        post.fogColorHigh = reader.readU32();
        post.fogSaturation = reader.readF32();
        post.bloomMergeScale = reader.readF32();
        post.fogDensity = reader.readF32();
        post.fogDepth[0] = reader.readF32();
        post.fogDepth[1] = reader.readF32();
        if (version >= kPostVersionFogStrength) post.fogStrength = reader.readF32();
    }

    if (version >= kPostVersionChromaticAberration) {  // 0x488A00, on the sub-object at +0x2F0
        reader.readU32();
        post.chromaticAberration = reader.readF32();
    }

    return post;
}

RenderSettings readSettings(LyN::Resource::Reader& reader) {
    RenderSettings settings;
    settings.version = reader.readU32();
    if (settings.version < kSettingsMinVersion) {
        throw Gear::LoadError(Gear::format("render settings version %u not supported", settings.version));
    }

    reader.readU8();  // +0
    settings.priority = reader.readU8();
    if (settings.version >= kSettingsVersionLayer) settings.layer = reader.readU8();  // +4
    settings.viewports = reader.readU8();
    reader.readU8();  // +3
    settings.color9C = reader.readU32();
    settings.ambient = reader.readU32();
    settings.colorA4 = reader.readU32();
    if (settings.version >= kSettingsVersionExtraByte) reader.skip(1);
    settings.lightFactor = reader.readF32();
    settings.envIntensity = reader.readF32();
    settings.rimColor = reader.readU32();

    // +0xB0..+0xBC (version 0x15 on), above 1 taken as 1 below version 0x17 (0x48A459)
    if (settings.version >= kSettingsVersionPrecompGroups)
        for (f32& group : settings.precompGroups) {
            group = reader.readF32();
            if (settings.version < kSettingsVersionPrecompGroupsUncapped && group > 1.0f) group = 1.0f;
        }

    // 0x489B10: version, switch and contrast. The view ignores the last word.
    reader.readU32();
    settings.ao.enabled = reader.readU32();
    settings.ao.contrast = reader.readF32();
    settings.ao.reserved = reader.readU32();

    // 0x489DE0: the camera block (+0xD4..+0xF8; group 0x10)
    u32 blockVersion = reader.readU32();
    settings.camera.far = reader.readF32();  // +0xD4
    if (blockVersion >= kCameraVersionNear) settings.camera.near = reader.readF32();  // +0xD8
    if (blockVersion >= kCameraVersionDc) settings.camera.dc = reader.readF32();  // +0xDC
    settings.camera.distanceScale = reader.readF32();  // +0xE0
    settings.camera.objectDistance = reader.readF32();  // +0xE4

    // +0xE8, +0xE9, +0xEC, +0xF0
    reader.skip(kCameraSkippedBytes);
    if (blockVersion >= kCameraVersionTail) reader.skip(kCameraTailBytes);  // +0xF4, +0xF8

    // 0x47A650: fog and smog (+0xFC)
    blockVersion = reader.readU32();
    settings.fog.flags = reader.readU32();
    settings.fog.color = reader.readU32();
    if (blockVersion < kFogVersionNewLayout) reader.skip(kFogOldBytesAfterColor);
    settings.fog.density = reader.readF32();
    if (blockVersion < kFogVersionNewLayout) reader.skip(kFogOldBytesAfterDensity);
    settings.fog.maxFog = reader.readF32();
    if (blockVersion < kFogVersionNewLayout) reader.skip(kFogOldBytesAfterMax);
    if (blockVersion >= kFogVersionOldTexture) {
        if (blockVersion < kFogVersionNewLayout) reader.skip(kFogOldBytesBeforeTexture);
        reader.readU32();  // an old texture reference, dropped
    }

    if (blockVersion < kFogVersionSmogColor) {
        settings.fog.color2 = settings.fog.color;
        settings.fog.smogDensity = settings.fog.density;
    } else {
        settings.fog.color2 = reader.readU32();
        settings.fog.smogDensity = reader.readF32();
    }

    if (blockVersion >= kFogVersionSmogTexture) settings.fog.smogTexture = reader.readU32();
    if (blockVersion >= kFogVersionSmogTexScale) {
        settings.fog.smogTexScale[0] = reader.readF32();
        settings.fog.smogTexScale[1] = reader.readF32();
    }

    if (blockVersion >= kFogVersionSmogPower) settings.fog.smogPower = reader.readF32();

    settings.hdr = readHdr(reader);  // 0x47A920

    // 0x489BF0: anti-aliasing
    blockVersion = reader.readU32();
    settings.aa.enabled = reader.readU32() != 0;
    settings.aa.flags = reader.readU32();
    if (blockVersion >= kAaVersionWeights) {
        for (f32& weight : settings.aa.weights) weight = reader.readF32();
        settings.aa.threshold = reader.readF32();
        settings.aa.zWeight = reader.readF32();
        settings.aa.step = reader.readF32();
    }

    // 0x48A040
    blockVersion = reader.readU32();
    reader.readU32();
    if (blockVersion < kBlock48A040VersionOneWord)
        reader.skip(8);
    else
        reader.readU32();
    if (blockVersion >= kBlock48A040VersionTail) reader.skip(8);

    settings.post = readPost(reader);  // 0x4D4180
    if (settings.version >= kSettingsVersionGroups) settings.groups = reader.readU32();
    if (settings.version < kSettingsVersionGroupBitsMoved) {
        settings.groups = ((settings.groups >> 1) & kOldGroupsHighMask) | (settings.groups & kOldGroupsLowMask);
    }

    if (settings.version >= kSettingsVersionFades) {
        settings.fadeIn = reader.readF32();
        settings.fadeOut = reader.readF32();
    }

    // the HDR group is never overridden
    if (settings.version >= kSettingsVersionHdrGroupFixed) settings.groups &= ~kGroupHdr;
    return settings;
}

// The end of 0x48A200 after the groups and fade times: 0x48A170 (a switch, a value when it's
// set, then 0x4D6EB0's block; settings +0x624) and 0x48A720 (two words; +0x1FC), not used yet,
// then, from version 0x16, 0x489B10 again at settings +0x748: the border (group 0x20000000).
// A world's sectors follow it.
void readSettingsTail(LyN::Resource::Reader& reader, RenderSettings& settings) {
    if (settings.version >= kTailVersion48A170) {
        if (reader.readU32() != 0) reader.skip(4);  // 0x48A170
        const u32 blockVersion = reader.readU32();  // 0x4D6EB0 (called with version -1: its own version is read)
        reader.skip(kBlock4D6EB0Words * 4);
        if (blockVersion == kBlock4D6EB0Version6) reader.skip(2 * 8 * 4);
        if (blockVersion >= kBlock4D6EB0Version7) reader.skip(4 * 8 * 4);
        if (blockVersion >= kBlock4D6EB0VersionTail) reader.skip(8);
    }

    if (settings.version >= kTailVersion48A720) reader.skip(8);  // 0x48A720
    if (settings.version >= kTailVersionBorder) {  // 0x489B10 (0x48A6D1)
        reader.readU32();  // the block's own version
        settings.border.enabled = reader.readU32();
        settings.border.size = reader.readF32();
        settings.border.color = reader.readU32();
    }
}

}  // namespace

World parse(u32 key, const LyN::Resource::Resource& resource) {
    resource.expectTag(kWorldTag);
    World world;
    world.key = key;
    world.refs = resource.refs();
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) world.objectKeys.push_back(ref.key);
    }

    if (resource.version() >= kWorldVersionSettings) {
        try {
            LyN::Resource::Reader reader(resource.data());
            for (int i = 0; i < kViewCount; i++) skipView(reader);
            world.settings = readSettings(reader);

            // zd_WOR_Load (0x6A39BA): the sectors follow when the settings have a version (0x6EA230)
            try {
                readSettingsTail(reader, *world.settings);
                world.sectors = readSectors(reader);
            } catch (const Gear::LoadError& error) {
                Gear::logCoded("WORld", Gear::Severity::Warning, 9005, "world $k%08X: sectors not read: %s", key,
                               error.what());
            }
        } catch (const Gear::LoadError& error) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9006, "world $k%08X: render settings not read: %s", key,
                           error.what());
        }
    }

    return world;
}

RenderParams parseRenderParams(const LyN::Resource::Resource& resource) {
    resource.expectTag(kRenderParamsTag);
    auto data = resource.data();
    LyN::Resource::Reader reader(data);
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError("render parameters without 0xC0DEC0DE header");
    u16 mdfVersion = reader.readU16();
    if (mdfVersion == kMdfVersionPadded) reader.skip(2);
    const u32 flags = reader.readU32();  // mu32_Flags
    reader.skip(8);  // type, id, reference slot
    RenderParams params;
    params.applied = (flags & 1) != 0;
    params.settings = readSettings(reader);
    readSettingsTail(reader, params.settings);
    if (mdfVersion >= kMdfVersionBoxes) {
        // The boxes are the last 24 bytes.
        if (data.size() < reader.pos() + kBoxesBytes) {
            throw Gear::LoadError("render parameters too short for their boxes");
        }

        const u8* box = data.data() + data.size() - kBoxesBytes;
        for (int i = 0; i < 3; i++) {
            params.boxNear[i] = Gear::readF32(box + 4 * i);
            params.boxFar[i] = Gear::readF32(box + kBoxFarOffset + 4 * i);
        }

        params.hasBox = true;
    }

    return params;
}

void WorldCallbacks::add(LyN::Objects::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback) {
    // 0x60C860: a record pushed at the head of the list
    if (list >= kListCount || !aiModifier || !callback) return;
    lists_[list].insert(lists_[list].begin(), {event, aiModifier, callback});
}

void WorldCallbacks::remove(const LyN::Objects::Modifier* aiModifier) {
    // 0x6059A0
    for (std::vector<Callback>& list : lists_)
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const Callback& record) { return record.aiModifier == aiModifier; }),
                   list.end());
}

void WorldCallbacks::run(u32 event) const {
    // 0x6056B0; each record's function (0x706220) calls the class's callback on the modifier's
    // instance. For events 1, 2 and 6 only while the modifier applies (+0xC & 2) and (unless its
    // +0xC & 0x40) its object is active (0x602FE0, as the object pass reads it: applied (0x400) and
    // not 0x20000000, every sector taken as active; [I] and not destroyed); +0xC & 0x40 isn't
    // mirrored; a modifier without an object (a world's own) runs
    for (const std::vector<Callback>& list : lists_)
        for (const Callback& record : list) {
            if (record.event != event) continue;
            if (event == kAfterPhysics || event == kEventBeforeObjects || event == kEventAfterApply) {
                if (!record.aiModifier->applied()) continue;
                const LyN::Objects::GameObject* object = record.aiModifier->owner();
                if (object && (!(object->control & LyN::Objects::GameObject::kControlApplied) ||
                               (object->control & kControlNotActive) || object->destroyed))
                    continue;
            }

            if (ai::Model* model = record.aiModifier->model()) record.callback(model);
        }
}

namespace {

Gear::Vec3 readVec3(LyN::Resource::Reader& reader) {
    const f32 x = reader.readF32();
    const f32 y = reader.readF32();
    const f32 z = reader.readF32();

    return {x, y, z};
}

}  // namespace

// 0x6EA230, the "u_NbrUsedSector" branch (versions 12 and later): per sector its index and the
// pt_Sec fields, then the portals. The older branch (a fixed table of tmpMaxSecto sectors) isn't
// in the shipped data.
SectorBlock readSectors(LyN::Resource::Reader& reader, Gear::Vec3 offset) {
    SectorBlock block;
    block.version = reader.readU32();
    if (block.version < kSectorBlockMinVersion) {
        throw Gear::LoadError(Gear::format("sector block version %u not supported", block.version));
    }

    const u32 count = reader.readU32();  // u_NbrUsedSector

    for (u32 i = 0; i < count; i++) {
        Sector sector;
        sector.index = reader.readU16();  // u_SectorIndex
        if (sector.index >= kSectorIndexLimit) {
            throw Gear::LoadError(Gear::format("sector index %u out of range", sector.index));
        }

        sector.name = reader.readFixedString(kNameBytes);
        sector.flags = reader.readU32();
        sector.level = reader.readU8();
        sector.hierarchy = reader.readU8();
        sector.volumeType = reader.readU8();
        sector.meshHeight = reader.readF32();

        // t_GridDesc: f_SubSectorSizeX, f_SubSectorSizeY, b_WorldAlign
        if (sector.hierarchy == kHierarchyGrid) reader.skip(kGridDescBytes);

        // t_KDTreeDesc.f_MinWidth
        if (sector.hierarchy == kHierarchyKdTree) reader.skip(kKdTreeDescBytes);

        u32 entryCount = reader.readU32();
        if (entryCount > kMaxVisibleEntries) {
            throw Gear::LoadError(Gear::format("sector %u: %u visible entries", sector.index, entryCount));
        }

        for (u32 k = 0; k < entryCount; k++) {
            const u32 visibleIndex = reader.readU32();  // au32_Visible[j]: a sector index, 0 for an empty slot
            if (visibleIndex) sector.visible.push_back(u16(visibleIndex));
        }

        entryCount = reader.readU32();
        if (entryCount > kMaxVisibleEntries) {
            throw Gear::LoadError(Gear::format("sector %u: %u active entries", sector.index, entryCount));
        }

        for (u32 k = 0; k < entryCount; k++) {
            const u32 activeIndex = reader.readU32();  // au32_Actif[j]
            if (activeIndex) sector.active.push_back(u16(activeIndex));
        }

        if (sector.volumeType == kVolumeBox || sector.volumeType == kVolumeOrientedBox) {
            // getAABox() / getOOBox().t_Box (0x548740): t_Min, t_Max, t_Center, then 4 bytes skipped
            const Gear::Vec3 localMin = readVec3(reader);
            const Gear::Vec3 localMax = readVec3(reader);
            const Gear::Vec3 center = readVec3(reader) + offset;  // the loader moves the centre by the world's offset

            reader.skip(kBoxPaddingBytes);
            sector.boxMin = center + localMin;
            sector.boxMax = center + localMax;
            if (sector.volumeType == kVolumeOrientedBox) reader.skip(kMatrixBytes);  // getOOBox().at_Matrix
        } else if (sector.volumeType == kVolumeConvex) {
            for (Gear::Vec3& point : sector.convex) point = readVec3(reader) + offset;  // getConvex().at_Points
        } else {
            throw Gear::LoadError(Gear::format("sector %u: volume type %u", sector.index, sector.volumeType));
        }

        block.sectors.push_back(std::move(sector));
    }

    const u32 portalCount = reader.readU32();  // mu32_NumPortals
    for (u32 i = 0; i < portalCount; i++) {
        Portal portal;
        portal.name = reader.readFixedString(kNameBytes);
        portal.sector1 = reader.readU32();
        portal.sector2 = reader.readU32();
        portal.flags = reader.readU32();
        for (Gear::Vec3& vertex : portal.vertices) vertex = readVec3(reader) + offset;
        block.portals.push_back(std::move(portal));
    }

    return block;
}

}  // namespace LyN::World
