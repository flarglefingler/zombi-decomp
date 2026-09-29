// Particles: the quads the CPU builds each frame (vfx/particles.cpp), shaded like any
// SplashRabbids draw (rabbids/sfxMat.metal) with the particle's normalised age in NORMAL.w for
// USE_PARTICLE_TIME. Positions are already in the world (SfxUniforms.model is the identity).

#include "include/sfxMat.h"

struct ParticleVertexIn {
    float3 position [[attribute(0)]];
    float2 uv       [[attribute(1)]];
    float3 normal   [[attribute(2)]];
    float life      [[attribute(3)]];
    float4 color    [[attribute(4)]];  // bytes, normalised
};

vertex SfxVertexOut vs_particle(ParticleVertexIn in [[stage_in]],
                                constant FrameUniforms& frame [[buffer(1)]],
                                constant SfxUniforms& u [[buffer(2)]],
                                constant GpuLight* lights [[buffer(3)]]) {
    SfxVertexIn v;
    v.position = in.position;
    v.normal = in.normal;
    v.tangent = float4(1.0, 0.0, 0.0, 1.0);
    v.uv0 = in.uv;
    v.uv1 = in.uv;
    v.color = in.color;
    v.lifetime = in.life;
    return sfxVertex(v, frame, u, lights);
}
