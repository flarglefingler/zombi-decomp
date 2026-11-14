// BasicRabbids, after rabbids/basic.fx: the G-buffer pass (tech_GBuffer) and the forward pass
// (tech_Forward).
//
// G-buffer targets: 0 albedo / 2 (BIAS_ALBEDO; a: 1 = dynamic, i.e. lit by SH instead of a
//          lightmap), 1 world normal, 2 precomputed lighting (lightmap or SH + ambient),
//          3 light params (GBufferWrite f4_Buffer1): specular intensity, specular power / 100,
//            cubemap specular intensity, cubemap blur.
// The PC build's basic.fx scales the normal-mapped normal by 0.00001 before adding the
// vertex normal (known-bugs.md #1), so the PC G-buffer holds the vertex normal. Like the
// Wii U, this pass uses the normal map (deviations.md #2; draws get no map when
// ZD_PC_NORMALS is set).

#include "include/CommonReg.h"
#include "include/OpGeom.h"
#include "include/ReadGBuffer.h"
#include "include/forwardLighting.h"
#include "rabbids/basic.h"
#include "rabbids/smog.h"
#include "postprocess/hdr.h"
#include "lighting/precompLighting.h"

// VS_ComputeVertexColor: colour 0 * 2 with USE_RLI1, otherwise 1; then the instance colour.
static inline float4 vertexColor(constant DrawUniforms& draw, GBufferVertexOut in) {
    float4 color = (draw.features2.x & 1) ? in.color * 2.0 : float4(1.0);
    if (draw.features2.x & 4) {
        color.rgb *= draw.extraParam.xyz;  // USE_INSTANCECOLOR2
    } else if (draw.features2.x & 2) {
        color *= draw.instanceColor;       // USE_INSTANCECOLOR
    }
    return color;
}

// PS_GetRGBAO: rgb self-illumination, a ambient occlusion.
static inline float4 getRgbao(constant DrawUniforms& draw, GBufferVertexOut in, texture2d<float> rgbaoTex, sampler samp) {
    float4 rgbao = float4(0.0, 0.0, 0.0, 1.0);
    uint mode = draw.features.x;
    if (mode != 0) {
        rgbao = rgbaoTex.sample(samp, draw.features.y ? in.uv1 : in.uv0);
        if (!(mode & 2)) {  // no USE_SELFILLUM: an AO-only map (BC4, value in r)
            rgbao.a = rgbao.r;
            rgbao.rgb = 0.0;
        }
        if (!(mode & 1)) rgbao.a = 1.0;  // no USE_AO
    }
    return rgbao;
}

// GM_vs_Main's body, from the object-space position, normal and tangent (GET_INSTANCE_POS_NRM_TGT's
// result: the vertex's own, or skinned)
static inline GBufferVertexOut gbufferVertex(float3 position, float3 normal, float4 tangent, float2 uv0, float2 uv1,
                                             float4 color, constant DrawUniforms& draw) {
    GBufferVertexOut out;
    float4 world = draw.model * float4(position, 1.0);
    out.position = draw.modelViewProj * float4(position, 1.0);
    out.worldPos = world.xyz;
    out.normal = (draw.model * float4(normal, 0.0)).xyz;
    // ComputeBumpVectorVS: binormal = cross(normal, tangent) * tangent.w
    float3 n = normalize(out.normal);
    float3 t = normalize((draw.model * float4(tangent.xyz, 0.0)).xyz);
    out.tangent = t;
    out.binormal = cross(n, t) * tangent.w;
    out.uv0 = uv0 * draw.uvScale.xy;
    out.uv1 = uv1;
    out.color = color;
    out.fade = out.position.w * out.position.w * draw.decalFade.x + draw.decalFade.y;
    return out;
}

// GM_vs_Main. The CrackDirt decals draw through it too (the z fade is theirs, crackDirt.fx
// vs_GM_CrackDirt), and so does the ZD_PICK pass.
vertex GBufferVertexOut GM_vs_Main(VertexIn in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant DrawUniforms& draw [[buffer(2)]]) {
    return gbufferVertex(in.position, in.normal, in.tangent, in.uv0, in.uv1, in.color, draw);
}

// GM_vs_Main with USE_GEOM1 (a skinned mesh, include/OpGeom.h): the position, normal and tangent
// through the vertex's bones first (OpGeomPosNrmTgt), then as GM_vs_Main. A skinned draw's model
// matrix is the skeleton's object's (k3d::VisualItem). A run-time object's skinned CrackDirt decal
// (the zombies' hair bands and beards) draws through it too: the PC cache has tech_CrackDirt_GM's
// vertex shaders with USE_GEOM1 (0x0124000000000012: USE_RLI1, USE_GEOM1, USE_COMPRESSED_POS).
vertex GBufferVertexOut GM_vs_Main_Skinning(SkinnedVertexIn in [[stage_in]],
                                            constant FrameUniforms& frame [[buffer(1)]],
                                            constant DrawUniforms& draw [[buffer(2)]],
                                            constant float4* palette [[buffer(kSkinPaletteBuffer)]]) {
    float4 skin[3];
    skinningMat(palette, in.geom0, in.geom1, skin);
    const float3 position = opGeomPos(in.position, skin);
    const float3 normal = opGeomDirection(in.normal, skin);
    const float4 tangent = float4(opGeomDirection(in.tangent.xyz, skin), in.tangent.w);
    // CommonReg.fxh sets VERTEX_HAS_UV2 0 under USE_GEOM0/1, so GM_vs_Main writes
    // f4_TexCoords01 = f2_TexCoord0.xyxy: a skinned draw's second UV (the RGBAO map with
    // USE_UV2DETAILS, the lightmap) is its first. The skinned vertex formats carry no second UV.
    return gbufferVertex(position, normal, tangent, in.uv0, in.uv0, in.color, draw);
}

// GetPrecompLightingAndShadow for the lightmap set the draw has: the plain lightmap (lmScale.w 1, USE_LIGHTMAP) or the three
// RNM maps (lmScale.w 2, USE_RNM: stages 9 to 11), which weigh the light by the pixel's tangent-space normal map normal,
// the map's own (convertNormalMap), not the world normal the G-buffer holds: the PC G-buffer ignores its normal maps for
// lighting (deviations.md #2) but not here, since the RNM weights come out of the normal map before GetWorldSpaceNormal's
// 1e-5 scale. DrawUniforms.lmOffset.w is the draw's normal map mode (0 none: the normal (0, 0, 1)), kept apart from
// features.w, which ZD_PC_NORMALS zeroes.
static inline float3 basicPrecomp(constant DrawUniforms& draw, constant FrameUniforms& frame, float2 uv0, float2 uv1,
                                  float3 n, float ao, float3 selfIllum, texture2d<float> lightmap,
                                  texture2d<float> rnm2, texture2d<float> rnm3, texture2d<float> normalMap, sampler samp) {
    if (draw.lmScale.w > 1.5) {
        const uint mode = uint(draw.lmOffset.w);
        const float3 m = mode != 0 ? convertNormalMap(normalMap.sample(samp, uv0), mode) : float3(0.0, 0.0, 1.0);
        return (rnmLightmap(draw, uv1, m, lightmap, rnm2, rnm3) + selfIllum) * kMaxRgb10a2Range;
    }
    return precompLighting(draw, frame, uv1, n, ao, selfIllum, lightmap);
}

// GM_ps_Main's body, after PS_ComputeAlbedo's diffuse. Without USE_UV1_PARAMS the shader uses
// half4(0, 0, 0, 1): no specular.
static inline GBufferOut writeGBuffer(GBufferVertexOut in, float4 albedo, constant DrawUniforms& draw,
                               constant FrameUniforms& frame, texture2d<float> lightmap, texture2d<float> rnm2,
                               texture2d<float> rnm3, texture2d<float> uv1Params, texture2d<float> rgbaoTex,
                               texture2d<float> normalMap, sampler samp) {
    if (in.worldPos.z > frame.debug.x) discard_fragment();
    float3 n = mappedNormal(draw, in, normalMap, samp);
    float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    // PS_ComputeAlbedo: albedo * lerp(1, vertex colour, UV1ParamsMap.a)
    albedo *= mix(float4(1.0), vertexColor(draw, in), params.a);
    float4 rgbao = getRgbao(draw, in, rgbaoTex, samp);
    float ao = rgbao.a;
    if (draw.features.z) {
        // USE_RIM (the rim normal is the vertex normal either way, see known-bugs.md #1)
        float3 viewDir = normalize(in.worldPos - frame.cameraPos.xyz);
        float nDotV = saturate(dot(-viewDir, n));
        float rim = pow(1.0 - nDotV, draw.rimParams.x) * draw.rimParams.y * params.r;
        ao += rim;
        albedo.rgb += rim * frame.rimColor.rgb;
    }
    GBufferOut out;
    // basic.fx GM_ps_Main writes the dynamic flag only for USE_SH variants. A static mesh
    // without a lightmap is still static; deferred dynamic-only lights must skip it.
    out.albedo = float4(albedo.rgb / kBiasAlbedoFactor, draw.params.x > 0.0 ? 1.0 : 0.0);
    out.lightParams = float4(params.r, params.g, draw.rimParams.w, params.b);
    // w: what the draw's depth range takes off (zd: 1 - MaxZ, 0 for the full range), so the
    // depth readers can undo it (zd/core/gbufferDepth.metal); the game keeps the view z there
    // instead (ReadGBuffer.fxh, SEPARATE_DEPTH 0 on PC), which a depth range doesn't change
    out.normal = float4(n, draw.params.w);
    out.precomp = float4(basicPrecomp(draw, frame, in.uv0, in.uv1, n, ao, rgbao.rgb, lightmap, rnm2, rnm3, normalMap, samp), 1.0);
    return out;
}

// GM_ps_Main
fragment GBufferOut GM_ps_Main(GBufferVertexOut in [[stage_in]],
                               constant FrameUniforms& frame [[buffer(1)]],
                               constant DrawUniforms& draw [[buffer(2)]],
                               texture2d<float> diffuse [[texture(0)]],
                               texture2d<float> lightmap [[texture(1)]],
                               texture2d<float> uv1Params [[texture(2)]],
                               texture2d<float> rgbao [[texture(3)]],
                               texture2d<float> normalMap [[texture(4)]],
                               texture2d<float> rnm2 [[texture(5)]],
                               texture2d<float> rnm3 [[texture(6)]],
                               sampler samp [[sampler(0)]]) {
    // PS_ComputeAlbedo: diffuse * f4_Diffuse1Multiplier
    return writeGBuffer(in, diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier, draw, frame, lightmap, rnm2, rnm3,
                        uv1Params, rgbao, normalMap, samp);
}

// GM_ps_Main with USE_ALPHATEST
fragment GBufferOut GM_ps_Main_AlphaTest(GBufferVertexOut in [[stage_in]],
                                         constant FrameUniforms& frame [[buffer(1)]],
                                         constant DrawUniforms& draw [[buffer(2)]],
                                         texture2d<float> diffuse [[texture(0)]],
                                         texture2d<float> lightmap [[texture(1)]],
                                         texture2d<float> uv1Params [[texture(2)]],
                                         texture2d<float> rgbao [[texture(3)]],
                                         texture2d<float> normalMap [[texture(4)]],
                                         texture2d<float> rnm2 [[texture(5)]],
                                         texture2d<float> rnm3 [[texture(6)]],
                                         sampler samp [[sampler(0)]]) {
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    if (c.a < draw.params.y) discard_fragment();  // clip(albedo.a - f4_AlphaThreshold)
    return writeGBuffer(in, c, draw, frame, lightmap, rnm2, rnm3, uv1Params, rgbao, normalMap, samp);
}


// tech_Forward (FW_vs_Main / FW_ps_Main): BasicRabbids with a transparency mode, alpha blended
// in the forward pass with blend state 0x25..0x28 (pipeline state). With DO_DIFFUSE_LIGHTING or
// DO_SPECULAR_LIGHTING (flags 0x80 / 0x100) a draw is lit: precomputed lighting plus up to 3 omni
// and 6 spot lights per vertex, Phong specular on them and the box environment cube maps, with
// the normal map. Without either it only gets its self-illumination and the ambient (x AO).
// Units as in rabbids/SfxMat.metal: the scene target holds the colour before PackColor.

// FW_vs_Output
struct ForwardVertexOut {
    float4 position [[position, invariant]];  // ISOLATE (see CMakeLists.txt)
    float3 worldPos;
    float3 normal;       // f4_WNrmBinZ.xyz: world normal, normalised per vertex
    float3 tangent;      // f3_Tangent
    float3 binormal;     // f4_vtxLightingBinX.w, f4_WLDirBinY.w, f4_WNrmBinZ.w
    float2 uv0;
    float2 uv1;
    float4 color;        // vertex colour 0, raw
    float3 vtxLighting;  // f4_vtxLightingBinX.xyz
    float3 lightDir;     // f4_WLDirBinY.xyz
    float2 envAtt;       // f4_ViewPosEnv0Att.w, f4_Env1Att.w (x MAX_RGB10A2_RANGE)
};

// FW_vs_Main's body, from the object-space position, normal and tangent (the vertex's own, or skinned)
static inline ForwardVertexOut forwardVertex(float3 position, float3 normal, float4 tangent, float2 uv0, float2 uv1,
                                             float4 color, constant FrameUniforms& frame, constant DrawUniforms& draw,
                                             constant GpuLight* lights) {
    ForwardVertexOut out;
    float4 world = draw.model * float4(position, 1.0);
    out.position = draw.modelViewProj * float4(position, 1.0);
    out.worldPos = world.xyz;
    out.uv0 = uv0;
    out.uv1 = uv1;
    out.color = color;
    const float3 n = normalize((draw.model * float4(normal, 0.0)).xyz);
    out.normal = n;
    // The forward binormal is cross(T, N), the G-buffer's cross(N, T) (known-bugs.md #13)
    const float3 t = normalize((draw.model * float4(tangent.xyz, 0.0)).xyz);
    out.tangent = t;
    out.binormal = normalize(cross(t, n) * tangent.w);
    out.vtxLighting = 0.0;
    out.lightDir = n * 0.0001;
    out.envAtt = 0.0;
    const uint flags = draw.forward.x;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        accumulateLighting(frame, lights, draw.forwardLights, draw.forwardCounts.x, draw.forwardCounts.y, world.xyz, n, true,
                           out.vtxLighting, out.lightDir);
        // DO_ENV_LIGHTING: ComputeEnvLighting x MAX_RGB10A2_RANGE
        if (draw.forwardCounts.z) out.envAtt.x = envAttenuation(lights[draw.forwardCounts.z - 1], world.xyz);
        if (draw.forwardCounts.w) out.envAtt.y = envAttenuation(lights[draw.forwardCounts.w - 1], world.xyz);
        out.envAtt *= kMaxRgb10a2Range;
    }
    return out;
}

vertex ForwardVertexOut FW_vs_Main(VertexIn in [[stage_in]],
                                   constant FrameUniforms& frame [[buffer(1)]],
                                   constant DrawUniforms& draw [[buffer(2)]],
                                   constant GpuLight* lights [[buffer(3)]]) {
    return forwardVertex(in.position, in.normal, in.tangent, in.uv0, in.uv1, in.color, frame, draw, lights);
}

// FW_vs_Main with USE_GEOM1 (a run-time object's skinned mesh: the PC cache's tech_Forward vertex
// shaders with it, e.g. 0x01240000000930AD, the zombies' eyes' and the visors' define sets): the
// position, normal and tangent through the vertex's bones first (OpGeomPosNrmTgt), then as FW_vs_Main.
vertex ForwardVertexOut FW_vs_Main_Skinning(SkinnedVertexIn in [[stage_in]],
                                            constant FrameUniforms& frame [[buffer(1)]],
                                            constant DrawUniforms& draw [[buffer(2)]],
                                            constant GpuLight* lights [[buffer(3)]],
                                            constant float4* palette [[buffer(kSkinPaletteBuffer)]]) {
    float4 skin[3];
    skinningMat(palette, in.geom0, in.geom1, skin);
    const float3 position = opGeomPos(in.position, skin);
    const float3 normal = opGeomDirection(in.normal, skin);
    const float4 tangent = float4(opGeomDirection(in.tangent.xyz, skin), in.tangent.w);
    // FW_vs_Main's own VERTEX_HAS_UV2 0 branch under USE_GEOM0/1 (basic.fx): the second UV is
    // the first, as in GM_vs_Main_Skinning.
    return forwardVertex(position, normal, tangent, in.uv0, in.uv0, in.color, frame, draw, lights);
}

fragment float4 FW_ps_Main(ForwardVertexOut in [[stage_in]],
                           constant FrameUniforms& frame [[buffer(1)]],
                           constant DrawUniforms& draw [[buffer(2)]],
                           texture2d<float> diffuse [[texture(0)]],
                           texture2d<float> lightmap [[texture(1)]],
                           texture2d<float> uv1Params [[texture(2)]],
                           texture2d<float> rgbaoTex [[texture(3)]],
                           texture2d<float> normalMap [[texture(4)]],
                           texture2d<float> rnm2 [[texture(5)]],
                           texture2d<float> rnm3 [[texture(6)]],
                           texturecube<float> env0 [[texture(8)]],
                           texturecube<float> env1 [[texture(9)]],
                           texture2d<float> smogBuffer [[texture(12)]],  // samp_SmogBuffer
                           sampler samp [[sampler(0)]]) {
    GBufferVertexOut base;
    base.uv0 = in.uv0;
    base.uv1 = in.uv1;
    base.color = in.color;
    // PS_ComputeAlbedo; without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1)
    const float4 params = draw.params.z > 0.0 ? uv1Params.sample(samp, in.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    float4 c = diffuse.sample(samp, in.uv0) * draw.diffuseMultiplier;
    c *= mix(float4(1.0), vertexColor(draw, base), params.a);
    const float4 rgbao = getRgbao(draw, base, rgbaoTex, samp);
    const uint flags = draw.forward.x;
    float3 color;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        // USE_BUMP_TEXTURE: GetWorldSpaceNormal on the interpolated T, B, N
        float3 normal;
        if (draw.features.w != 0) {
            const float4 texel = normalMap.sample(samp, in.uv0);
            float3 m;
            if (draw.features.w == 2) {  // USE_NORMALMAP_BC5
                m.xy = texel.xy * 2.0 - 1.0;
                m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
            } else {
                m = texel.xyz * 2.0 - 1.0;
            }
            normal = normalize(m.x * in.tangent + m.y * in.binormal + m.z * in.normal);
        } else {
            normal = normalize(in.normal);
        }
        const float3 vertexLighting = in.vtxLighting;
        const float3 lightDir = normalize(in.lightDir);
        float3 pixelLighting = 0.0;
        if (flags & kBasicDiffuseLighting) pixelLighting += dot(normal, lightDir) * vertexLighting;
        const float3 viewDir = normalize(in.worldPos - frame.cameraPos.xyz);
        const float specIntensity = params.r;
        const float3 reflected = reflect(viewDir, normal);
        float3 specLight = 0.0;
        if (flags & kBasicSpecularLighting) {
            specLight = pow(saturate(dot(lightDir, reflected)), params.g * 100.0) * vertexLighting;
        }
        const float3 precomp = basicPrecomp(draw, frame, in.uv0, in.uv1, normal, rgbao.a, rgbao.rgb, lightmap, rnm2, rnm3, normalMap, samp);
        color = c.rgb * (precomp + pixelLighting);
        if (flags & kBasicSpecularLighting) {
            // BOX_ENV0/1: the cube maps at the blur level from the _ENC map
            const float lod = params.b * 4.0;
            if (draw.forwardCounts.z) color += env0.sample(samp, reflected, level(lod)).rgb * in.envAtt.x * specIntensity * draw.rimParams.w;
            if (draw.forwardCounts.w) color += env1.sample(samp, reflected, level(lod)).rgb * in.envAtt.y * specIntensity * draw.rimParams.w;
            color += specIntensity * specLight;
        }
        if (draw.features.z) {  // USE_RIM
            const float nDotV = saturate(dot(-viewDir, normal));
            const float rim = pow(1.0 - nDotV, draw.rimParams.x) * draw.rimParams.y * params.r;
            color += rim * frame.rimColor.rgb;
        }
    } else {
        // Self-illumination and ambient only
        color = c.rgb * (rgbao.rgb * kMaxRgb10a2Range + rgbao.a * frame.ambient.rgb);
    }
    // ComputeForwardFogAndSmog: USE_FOG, then USE_SMOG, when the material allows them
    const float z = dot(in.worldPos - frame.cameraPos.xyz, frame.cameraForward.xyz);
    // the additive blend states 0x27 / 0x28 carry fog mode 1: fog (and smog) towards black (0x5AFA10)
    const float3 fogColor = draw.forward.y ? float3(0.0) : frame.worldFog.rgb;
    if ((flags & kBasicFog) && frame.worldFogRange.y > 0.0) {
        color = mix(fogColor, color, fogTransmission(frame, z));
    }
    if (flags & kBasicSmog) {
        color = applySmog(frame, color, fogColor, z, uint2(in.position.xy), smogBuffer);
    }
    // PackColor into the RGB10A2 target
    return float4(clamp(color, 0.0, kMaxRgb10a2Range), saturate(c.a));
}
