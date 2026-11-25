// A vector chosen by a scalar condition, component by component. Ours (no .fx counterpart): an HLSL `c ? a : b` on vectors
// becomes SPIR-V's OpSelect on vectors, which SPIRV-Cross writes as Metal's `select(b, a, bool3(c))`, and that call does not
// carry the fast-math flags (nnan, ninf) of the `c ? a : b` the hand-written Metal shaders had: the GPU compiler then
// builds different code from the same arithmetic, and SfxMat's particles, explosion smoke and glass differed from the
// Metal build's by up to 10 levels in a few pixels (docs/after-finishing/shader-rewrite.md, Result of step 5). One scalar
// select a component comes out as the Metal ternary, with its flags. Every `c ? a : b` that chooses a vector by a scalar
// condition in the shaders is written this way (step 6 did the rest: rabbids/basic.hlsl, material/basicOpaque.hlsl,
// include/forwardLighting.hlsli, include/Shadows.hlsli, lighting/lensFlare.hlsl, lighting/deferredLight.hlsl,
// material/ProjectorMaterial.hlsl and postprocess/postprocess_main.hlsl). Left as ternaries: a choice per component (a vector
// condition, as postprocess_bloom.hlsl's `c > t ? c : 0`), which is a vector select on purpose, and the FIRe stages'
// choices by a specialisation constant (material/G0/basic_Rendering.hlsl), which the pipeline folds when it is made.
#ifndef ZD_SELECT_HLSLI
#define ZD_SELECT_HLSLI

float2 scalarSelect(bool c, float2 a, float2 b) {
    return float2(c ? a.x : b.x, c ? a.y : b.y);
}

float3 scalarSelect(bool c, float3 a, float3 b) {
    return float3(c ? a.x : b.x, c ? a.y : b.y, c ? a.z : b.z);
}

float4 scalarSelect(bool c, float4 a, float4 b) {
    return float4(c ? a.x : b.x, c ? a.y : b.y, c ? a.z : b.z, c ? a.w : b.w);
}

#endif
