#include "Tools/Dump/FrameConstantsCheck.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "Render/AmbientOcclusion/AmbientOcclusion.h"
#include "Render/Constants/FrameConstants.h"
#include "Render/PostProcessing/PostConstants.h"

// FrameConstantsCheck (source): the frame's constants block (FrameUniforms), the post chain's pass constants
// (remanence, DOF, bloom) and the AO's block for 512 fixed input sets, each hashed, against the golden file made from
// the code that stood inline before the move: Renderer::Impl::encodeScene (Render/Metal/Renderer.mm at 588225109, the
// first 190 lines after the view's matrices), encodeRemanence, encodeDof and encodeBloom (Render/Metal/PostProcessing.mm)
// and encodeAmbientOcclusion (Render/Metal/AmbientOcclusionBloom.mm), compiled over these same input sets. The new
// functions matched them byte for byte on all 512 (the frame constants also on the 159 frames of 30 regress renders,
// run side by side).
//
// ViewSettings holds Metal textures as references (Render/MetalForPlainCpp.h); this tool has no Metal, and the
// references it makes are marked pointers that nothing dereferences, so their counting is left to the two stubs below.
// Specified in docs/formats/postprocess.md and docs/formats/lighting.md.

void gpuObjectRetain(void*) {}
void gpuObjectRelease(void*) {}
long gpuObjectRetainCount(const void*) { return 1; }
const void* gpuBufferContents(const void*) { return nullptr; }
size_t gpuBufferLength(const void*) { return 0; }

namespace Host::Tools {

namespace {

using namespace Host::Render;
using detail::FrameUniforms;
using detail::ViewSettings;

constexpr u32 kCaseCount = 512;
constexpr u32 kSeedMultiplier = 0x9E3779B9u;  // the golden ratio's bits: spreads the case numbers over the generator
constexpr u32 kXorshiftLeft = 13;
constexpr u32 kXorshiftRight = 17;
constexpr u32 kXorshiftLeftSecond = 5;
constexpr u32 kUnitRange = 65536;  // the generator's unit values are in 0..1 in steps of 1/65536
constexpr u32 kUnitMask = 0xFFFF;
// FNV-1a, 64 bits (the same constants as the shadow pass's hash)
constexpr u64 kFnvOffset64 = 0xCBF29CE484222325ull;
constexpr u64 kFnvPrime64 = 0x100000001B3ull;
constexpr int kHalf = 2;

// A small deterministic generator: an integer xorshift, so that the same cases come out on every machine
struct Rng {
    u32 state;

    u32 next() {
        state ^= state << kXorshiftLeft;
        state ^= state >> kXorshiftRight;
        state ^= state << kXorshiftLeftSecond;

        return state;
    }

    bool chance(u32 oneIn) { return next() % oneIn == 0; }

    // 0..1 in steps of 1/65536 (exact in a float), now and then exactly 0 or 1 (the branches that test for it)
    f32 unit() {
        const u32 pick = next();
        if (pick % 16 == 0) return 0.0f;
        if (pick % 16 == 1) return 1.0f;

        return f32((pick >> 4) & kUnitMask) / f32(kUnitRange);
    }

    f32 span(f32 low, f32 high) { return low + (high - low) * unit(); }
};

struct Case {
    ViewSettings settings;
    DebugSettings debug;
    Gear::Mat4 projection;
    Gear::Mat4 viewProjection;
    f32 inverseViewProjection[16];
    FrameConstantsInput input;

    // The pass constants' inputs, from a generator of their own so that the frame constants' cases stay as they were
    bool created = false;  // remanence: the accumulation buffer was just made
    bool feedbackPrev = false;  // bloom: the last frame had the feedback on
    f32 halfWidth = 0;
    u32 bloomWidth = 0;
    u32 bloomHeight = 0;
    f32 fovY = 0;
    Gear::Mat4 view;
};

void fillSettings(Rng& rng, ViewSettings& vs) {
    for (f32& v : vs.ambient) v = rng.unit();
    for (f32& v : vs.fillColor) v = rng.unit();
    for (f32& v : vs.rimColor) v = rng.unit();
    vs.lightFactor = rng.span(0.0f, 2.0f);
    vs.envIntensity = rng.span(0.0f, 2.0f);
    vs.ao = rng.chance(kHalf);
    vs.aoContrast = rng.unit();
    vs.exposure = rng.span(0.1f, 2.0f);
    vs.saturation = rng.span(0.0f, 2.0f);
    vs.noise = rng.unit();
    vs.remap = rng.chance(kHalf);
    for (auto& entry : vs.remapLut)
        for (f32& v : entry) v = rng.unit();
    if (rng.chance(kHalf)) vs.vignette = id<MTLTexture>::adopt(reinterpret_cast<void*>(1));
    if (rng.chance(kHalf)) vs.vignetteOld = id<MTLTexture>::adopt(reinterpret_cast<void*>(1));
    vs.vignetteBlend = rng.span(-0.5f, 1.5f);
    vs.vignetteStrength = rng.unit();
    vs.vignetteCenter = rng.unit();
    vs.vignetteWidth = rng.chance(8) ? 0.0f : rng.unit();
    vs.zoomBlur[2] = rng.span(0.0f, 0.1f);
    vs.zoomBlur[3] = rng.span(0.0f, 0.1f);
    vs.bloomWeight = rng.chance(4) ? 0.0f : rng.unit();
    vs.bloomAlphaWeight = rng.chance(4) ? 0.0f : rng.unit();
    vs.effects = rng.next();
    vs.chromaticAberration = rng.chance(4) ? 0.0f : rng.span(0.0f, 5.0f);

    ViewSettings::BloomExtra& bloom = vs.bloomExtra;
    bloom.depthFog = rng.chance(kHalf);
    bloom.fogBloomRange = rng.chance(4) ? 0u : rng.next();
    bloom.fogColorLow = rng.next();
    bloom.fogColorHigh = rng.next();
    bloom.fogSaturation = rng.unit();
    bloom.mergeScale = rng.unit();
    bloom.fogDensity = rng.unit();
    bloom.fogDepth[0] = rng.span(0.0f, 10.0f);
    bloom.fogDepth[1] = rng.chance(8) ? bloom.fogDepth[0] : rng.span(10.0f, 100.0f);
    bloom.fogStrength = rng.unit();

    vs.fog.on = rng.chance(kHalf);
    for (f32& v : vs.fog.color) v = rng.unit();
    vs.fog.density = rng.span(0.0f, 100.0f);
    vs.fog.maxFog = rng.unit();
    vs.fog.smogDensity = rng.span(0.0f, 20.0f);
    vs.fog.smogPower = rng.span(0.0f, 4.0f);

    vs.fullscreenColor = rng.chance(4) ? 0u : rng.next();
    for (f32& v : vs.aa.weights) v = rng.chance(8) ? 0.0f : rng.unit();
    vs.aa.threshold = rng.unit();
    vs.aa.step = rng.unit();
    vs.aa.zWeight = rng.unit();
    vs.aa.flags = rng.next();
}

Case makeCase(u32 index) {
    Rng rng{(index + 1) * kSeedMultiplier | 1u};
    Case c;
    fillSettings(rng, c.settings);
    c.debug.toneMap = rng.chance(4);
    c.debug.debugView = rng.chance(2) ? 0u : rng.next() % 11;
    c.debug.sectionCut = rng.chance(2) ? 1e30f : rng.span(-10.0f, 10.0f);
    c.debug.noBloom = rng.chance(4);
    c.debug.noVignetteBlend = rng.chance(4);
    c.debug.smogScale = rng.span(0.5f, 2.0f);
    for (f32& v : c.projection.m) v = rng.span(-3.0f, 3.0f);
    for (f32& v : c.viewProjection.m) v = rng.span(-3.0f, 3.0f);
    for (f32& v : c.inverseViewProjection) v = rng.span(-3.0f, 3.0f);

    FrameConstantsInput& in = c.input;
    in.viewSettings = &c.settings;
    in.debug = &c.debug;
    in.projection = &c.projection;
    in.viewProjection = &c.viewProjection;
    in.inverseViewProjection = c.inverseViewProjection;
    in.cameraPosition = {rng.span(-100.0f, 100.0f), rng.span(-100.0f, 100.0f), rng.span(-100.0f, 100.0f)};
    in.cameraForward = {rng.span(-1.0f, 1.0f), rng.span(-1.0f, 1.0f), rng.span(-1.0f, 1.0f)};
    in.clipNear = rng.span(0.01f, 1.0f);
    in.width = 320 + rng.next() % 3000;
    in.height = 240 + rng.next() % 2000;
    in.capture = rng.chance(4);
    in.globalTime = rng.span(0.0f, 1000.0f);
    in.frameIndex = rng.chance(8) ? 0xFFFFFFFFu - rng.next() % 4 : rng.next() % 100000;
    in.lightCount = rng.next() % 200;
    in.smogThisFrame = rng.chance(kHalf);

    Rng passRng{(index + 1) * kSeedMultiplier * kSeedMultiplier | 1u};
    ViewSettings& vs = c.settings;
    vs.remanenceScale = passRng.unit();
    vs.remanenceWeight = passRng.unit();
    vs.dof.nearRamp[0] = passRng.span(0.0f, 2.0f);
    vs.dof.nearRamp[1] = passRng.span(2.0f, 5.0f);
    vs.dof.farRamp[0] = passRng.span(20.0f, 40.0f);
    vs.dof.farRamp[1] = passRng.span(40.0f, 90.0f);
    vs.dof.blurSpread = passRng.span(0.0f, 5.0f);
    vs.dof.border = passRng.span(0.0f, 8.0f);
    vs.bloomExtra.feedback = passRng.chance(kHalf);
    vs.bloomExtra.feedbackFactor = passRng.unit();
    vs.bloomExtra.radius = passRng.span(1.0f, 12.0f);
    for (f32& v : vs.bloomThreshold) v = passRng.unit();
    vs.bloomAspect = passRng.chance(kHalf) ? passRng.span(0.5f, 1.0f) : passRng.span(1.0f, 3.0f);
    c.created = passRng.chance(kHalf);
    c.feedbackPrev = passRng.chance(kHalf);
    c.halfWidth = f32(160 + passRng.next() % 1500);
    c.bloomWidth = 64 + passRng.next() % 1000;
    c.bloomHeight = 64 + passRng.next() % 600;
    c.fovY = passRng.span(0.4f, 2.0f);
    for (f32& v : c.view.m) v = passRng.span(-1.0f, 1.0f);

    return c;
}

// FNV-1a over a block's bytes, continuing `hash`
template <typename T>
u64 hashMore(u64 hash, const T& block) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&block);
    for (size_t i = 0; i < sizeof(block); i++) hash = (hash ^ bytes[i]) * kFnvPrime64;

    return hash;
}

u64 hashOf(const FrameUniforms& block) { return hashMore(kFnvOffset64, block); }

// The post chain's pass blocks of a case, in the order the chain draws them (remanence, DOF, the bloom's brightpass
// and its eight blurs)
u64 postHashOf(const Case& c) {
    const ViewSettings& vs = c.settings;
    u64 hash = kFnvOffset64;
    hash = hashMore(hash, remanencePassUniforms(vs, c.created));
    hash = hashMore(hash, dofFirstPassUniforms(vs.dof));
    hash = hashMore(hash, dofBorderPassUniforms(vs.dof, c.halfWidth));
    hash = hashMore(hash, dofBlurPassUniforms(vs.dof));
    hash = hashMore(hash, bloomBrightpassUniforms(vs, c.bloomWidth, c.bloomHeight, c.feedbackPrev));
    for (int pass = 0; pass < kBloomPassCount; pass++)
        hash = hashMore(hash, bloomBlurPassUniforms(vs, c.bloomWidth, c.bloomHeight, pass));

    return hash;
}

// The AO block as each of its draws reads it (the order of Renderer::Impl::encodeAmbientOcclusion), and the sizes
u64 aoHashOf(const Case& c) {
    const AoQuarterSize quarter = aoQuarterSize(c.input.width, c.input.height);
    AoUniforms ao = buildAoUniforms(c.fovY, c.view, c.input.width, c.input.height, quarter);
    u64 hash = hashMore(kFnvOffset64, quarter);
    aoSetSampleOffsets(ao, 0);
    hash = hashMore(hash, ao);
    aoSetSampleOffsets(ao, kAoHalfSampleCount);
    hash = hashMore(hash, ao);
    ao.blur[2] *= 2.0f;
    ao.blur[3] *= 2.0f;
    hash = hashMore(hash, ao);
    aoSetBlurShift(ao, kAoEdgeShiftPixels, quarter);
    hash = hashMore(hash, ao);
    aoSetBlurShift(ao, kAoResolveShiftPixels, quarter);

    return hashMore(hash, ao);
}

}  // namespace

int frameConstantsCheck(const char* goldenPath) {
    std::ifstream golden(goldenPath);
    std::vector<std::array<u64, 3>> expected;
    std::string line;
    while (std::getline(golden, line)) {
        if (line.empty() || line[0] == '#') continue;
        char* end = nullptr;
        std::array<u64, 3> hashes{};
        for (u64& hash : hashes) {
            hash = std::strtoull(end ? end : line.c_str(), &end, 16);
        }

        expected.push_back(hashes);
    }

    if (expected.size() != kCaseCount) {
        std::printf("FAIL  %s holds %zu hashes, the check makes %u cases\n", goldenPath, expected.size(), kCaseCount);
        return 1;
    }

    int failed = 0;
    for (u32 index = 0; index < kCaseCount; index++) {
        const Case c = makeCase(index);
        const std::array<u64, 3> got = {hashOf(buildFrameUniforms(c.input)), postHashOf(c), aoHashOf(c)};
        static const char* const kNames[3] = {"frame constants", "post chain constants", "AO constants"};
        for (int part = 0; part < 3; part++) {
            if (got[part] == expected[index][part]) continue;

            std::printf("FAIL  %s, case %u: hash %016llx, the original code's %016llx\n", kNames[part], index,
                        static_cast<unsigned long long>(got[part]),
                        static_cast<unsigned long long>(expected[index][part]));
            failed++;
        }
    }

    if (!failed)
        std::printf("ok    frame, post chain and AO constants: %u cases, each block byte for byte the original code's\n",
                    kCaseCount);

    return failed;
}

}  // namespace Host::Tools
