// Smog volumes, after rabbids/smog.fx: closed SmogRabbids meshes drawn into the smog buffer
// (tech_3D, "Smog Objects", 0x4BE2E0), then a fullscreen pass that fogs the scene by the
// thickness of smog in front of it (tech_2D, "Smog Final", 0x4BE060). Forward draws apply the
// same buffer themselves (include/smog.h).

#include "include/readGBuffer.h"
#include "include/sfxMat.h"
#include "include/smog.h"

struct SmogDraw {
    float4x4 model;
    float4 noise;     // VS_Smog3D.f4_Noise: x scale / 2 pi, y speed x the material clock, z intensity
    uint4 mode;       // x: 1 SMOG_NEGATIVE, 2 SMOG_SPRITE
};

struct SmogOut {
    float4 position [[position]];
    float viewZ;      // f4_ScreenPos.z: the un-divided clip z, about the view depth
};

// vs_3D: the world position with the vertical noise (ComputeGeomNoise, always on), pulled onto
// the near plane where it's behind it, so a volume around the camera still covers the screen.
vertex SmogOut vs_smog(VertexIn in [[stage_in]],
                       constant FrameUniforms& frame [[buffer(1)]],
                       constant SmogDraw& d [[buffer(2)]]) {
    float4 world = d.model * float4(in.position, 1.0);
    const float4 angle = world.xxyy * d.noise.x * float4(1.0, 1.43, 1.175, 1.175 * 1.43) + d.noise.y * float4(1, -1, 1, -1);
    world.z += dot(cos4(angle), d.noise.z * float4(1.0, 0.75, 1.0, 0.75));
    const float dist = min(0.0, dot(world, frame.smogNearPlane));
    world.xyz -= frame.smogNearPlane.xyz * dist;
    SmogOut out;
    out.position = frame.viewProj * world;
    out.viewZ = dot(world.xyz - frame.cameraPos.xyz, frame.cameraForward.xyz);
    return out;
}

// ps_3D: per face, its depth clamped to the scene's. Blended (max, max, max, add) into the
// buffer cleared to (0, -far, 0, 0): r the farthest depth, g minus the nearest, a the sum of
// +-depth by face, i.e. the thickness. PS_Smog3D.f4_Params.y scales it, but no code sets that
// register for this shader (known-bugs.md #14): frame.smog.w stands in for it.
fragment float4 fs_smog_3d(SmogOut in [[stage_in]],
                           bool front [[front_facing]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           constant SmogDraw& d [[buffer(2)]],
                           depth2d<float> depth [[texture(0)]]) {
    const float2 uv = in.position.xy * frame.viewport.zw;
    const float z = min(in.viewZ, viewDepth(frame, depth, uv));
    const bool negative = d.mode.x == 1;
    const float update = negative ? 0.0 : 1.0;
    const float accu = (negative ? -z : z) * frame.smog.w;
    // The far faces add, the near ones subtract (VFACE: D3D's front faces are the near ones). Metal's
    // front face is D3D's back face for this data (as for culling, renderer.mm setCull).
    const float s = front ? 1.0 : -1.0;
    return float4(update * z, update * -z, -s, s * accu);
}

// ps_2D: the smog colour (the fog colour) with the transmission in alpha, blended like the fog.
fragment float4 fs_smog_2d(QuadOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           texture2d<float> smogBuffer [[texture(0)]]) {
    const float4 smog = smogBuffer.read(uint2(in.position.xy));
    // ZD_DEBUG_VIEW=9: the thickness, x 0.25 (red), x 2.5 (green), x 25 (blue)
    // (a negative sum, which fogs nothing, shows in red only)
    if (frame.counts.y == 9)
        return smog.a < 0.0 ? float4(saturate(-smog.a * 2.5), 0.0, 0.0, 0.0)
                            : float4(saturate(smog.a * 0.25), saturate(smog.a * 2.5), saturate(smog.a * 25.0), 0.0);
    return float4(frame.worldFog.rgb, invSmogAmount(frame, smog.a));
}
