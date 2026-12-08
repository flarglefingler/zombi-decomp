#pragma once

// The frame's constants (FrameUniforms, the block every pass of a view reads): what the view's settings, camera and the
// debug switches make of them, as a function of its inputs. Plain C++: the Metal half only uploads the result.
// Was: the first half of Renderer::Impl::encodeScene (Render/Metal/Renderer.mm).
// Specified by docs/formats/postprocess.md (the effects), docs/formats/lighting.md (the fog, the smog, the exposure).

#include "Gear/Math/Math.h"
#include "Gear/Types.h"
#include "Render/Constants/GpuTypes.h"
#include "Render/Renderer.h"
#include "Render/ViewSettings/ViewSettings.h"

namespace Host::Render {

// What buildFrameUniforms reads. Nothing of the renderer's state: the caller (Renderer::Impl::encodeScene) fills it, so
// that the same inputs always make the same bytes.
struct FrameConstantsInput {
    const detail::ViewSettings* viewSettings = nullptr;
    const DebugSettings* debug = nullptr;
    const Gear::Mat4* projection = nullptr;  // the view's projection (zBufferParam reads its depth terms)
    const Gear::Mat4* viewProjection = nullptr;
    const f32* inverseViewProjection = nullptr;  // 16 floats, Renderer::Impl::passInverseViewProj's
    Gear::Vec3 cameraPosition;
    Gear::Vec3 cameraForward;
    f32 clipNear = 0;
    u32 width = 0;
    u32 height = 0;
    bool capture = false;  // an environment light's capture face: no debug view, the noise left alone
    f32 globalTime = 0;
    u32 frameIndex = 0;  // the noise's random table index, before this frame (encodeScene steps it after the build)
    u32 lightCount = 0;  // the lights of the frame the shaders loop over (already clamped to kMaxCulledLights)
    bool smogThisFrame = false;  // a smog volume is in view and the settings allow smog (0x4BE2E0 / 0x4BE060)
};

// The frame's constants. Every field the original code wrote is written here in the same order; the block is zero
// before, so a field no branch reaches stays 0.
detail::FrameUniforms buildFrameUniforms(const FrameConstantsInput& input);

}  // namespace Host::Render
