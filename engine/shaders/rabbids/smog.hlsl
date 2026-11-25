// Smog volumes, after rabbids/smog.fx: closed SmogRabbids meshes drawn into the smog buffer
// (tech_3D, "Smog Objects", 0x4BE2E0), then a fullscreen pass that fogs the scene by the
// thickness of smog in front of it (tech_2D, "Smog Final", 0x4BE060). Forward draws apply the
// same buffer themselves (rabbids/smog.hlsli).

#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "rabbids/smog.hlsli"

// VS_ExtraMat (the model), VS_Smog3D and the defines
struct SmogDraw {
    float4x4 model;
    float4 noise;  // VS_Smog3D.f4_Noise: x scale / 2 pi, y speed x the material clock, z intensity
    uint4 mode;    // x: 1 SMOG_NEGATIVE, 2 SMOG_SPRITE
};

ConstantBuffer<SmogDraw> smogDraw : SHADER_CBUFFER(2);
Texture2D<float> depth : SHADER_TEXTURE(0);
Texture2D<float4> smogBuffer : SHADER_TEXTURE(0);

// vs_3D_Output
struct SmogOut {
    float4 position : SV_Position;  // not invariant, as its Metal original was (noinvariant)
    float viewZ : TEXCOORD0;        // f4_ScreenPos.z: the un-divided clip z, about the view depth
};

// ComputeCos4: four cosines of angles in turns, as a polynomial (the same as SfxMat.fx's). Its constants are
// (1, -19.7392 + 0.4, 64.9394 + 1.0, -85.4568 + 3.125), written out as the float sums: the Metal compiler folds literal
// arithmetic in float, glslang in double, and the two disagree by one unit in the last place for the second one.
float4 cos4(float4 a) {
    const float4 k = float4(1.0, -19.339200973510742, 65.93939971923828, -82.33180236816406);
    a = frac(a) - 0.5;
    float4 a2 = a * a, a4 = a2 * a2, a6 = a4 * a2;
    return k.x + a2 * k.y + a4 * k.z + a6 * k.w;
}

// vs_3D: the world position with the vertical noise (ComputeGeomNoise, always on), pulled onto
// the near plane where it's behind it, so a volume around the camera still covers the screen.
SmogOut vs_3D(VertexIn input) {
    float4 world = mul(smogDraw.model, float4(input.position, 1.0));
    // 1.6802499294281006 is 1.175 * 1.43 folded in float (as the Metal compiler did)
    const float4 angle = world.xxyy * smogDraw.noise.x * float4(1.0, 1.43, 1.175, 1.6802499294281006) + smogDraw.noise.y * float4(1, -1, 1, -1);
    world.z += dot(cos4(angle), smogDraw.noise.z * float4(1.0, 0.75, 1.0, 0.75));
    const float dist = min(0.0, dot(world, frame.smogNearPlane));
    world.xyz -= frame.smogNearPlane.xyz * dist;
    SmogOut result;
    result.position = mul(frame.viewProj, world);
    result.viewZ = dot(world.xyz - frame.cameraPos.xyz, frame.cameraForward.xyz);
    return result;
}

// ps_3D: per face, its depth clamped to the scene's. Blended (max, max, max, add) into the
// buffer cleared to (0, -far, 0, 0): r the farthest depth, g minus the nearest, a the sum of
// +-depth by face, i.e. the thickness. PS_Smog3D.f4_Params.y scales it, but no code sets that
// register for this shader (known-bugs.md #14): frame.smog.w stands in for it.
float4 ps_3D(SmogOut input, bool front : SV_IsFrontFace) : SV_Target0 {
    const float2 uv = input.position.xy * frame.viewport.zw;
    const float z = min(input.viewZ, viewDepth(depth, uv));
    const bool negative = smogDraw.mode.x == 1;
    const float update = negative ? 0.0 : 1.0;
    const float accu = (negative ? -z : z) * frame.smog.w;
    // The far faces add, the near ones subtract (VFACE: D3D's front faces are the near ones). Metal's
    // front face is D3D's back face for this data (as for culling, Render/Metal/gbuffer.mm setCull).
    const float s = front ? 1.0 : -1.0;
    return float4(update * z, update * -z, -s, s * accu);
}

// ps_2D: the smog colour (the fog colour) with the transmission in alpha, blended like the fog.
// Its vs_2D is core/utils.hlsl's vs_Copy.
float4 ps_2D(float4 position : SV_Position) : SV_Target0 {
    const float4 smog = smogBuffer.Load(int3(uint2(position.xy), 0));
    // ZD_DEBUG_VIEW=9: the thickness, x 0.25 (red), x 2.5 (green), x 25 (blue)
    // (a negative sum, which fogs nothing, shows in red only)
    if (frame.counts.y == 9) {
        if (smog.a < 0.0) return float4(saturate(-smog.a * 2.5), 0.0, 0.0, 0.0);
        return float4(saturate(smog.a * 0.25), saturate(smog.a * 2.5), saturate(smog.a * 25.0), 0.0);
    }
    return float4(frame.worldFog.rgb, invSmogAmount(smog.a));
}
