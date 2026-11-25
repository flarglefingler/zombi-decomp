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
#include "include/CommonReg.hlsli"
#include "include/OpGeom.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "include/forwardLighting.hlsli"
#include "rabbids/smog.hlsli"
#include "postprocess/hdr.hlsli"
#include "lighting/precompLighting.hlsli"

// BasicRabbids flags (+0x50) the forward pass uses (DrawUniforms.forward.x)
static const uint kBasicSmog = 0x4;
static const uint kBasicFog = 0x8;
static const uint kBasicDiffuseLighting = 0x80;
static const uint kBasicSpecularLighting = 0x100;

// The textures of a BasicRabbids draw (the slots of the draw's setup) and its sampler
Texture2D<float4> diffuseTex : SHADER_TEXTURE(0);
Texture2D<float4> lightmapTex : SHADER_TEXTURE(1);
Texture2D<float4> uv1ParamsTex : SHADER_TEXTURE(2);
Texture2D<float4> rgbaoTex : SHADER_TEXTURE(3);
Texture2D<float4> normalMapTex : SHADER_TEXTURE(4);
Texture2D<float4> rnm2Tex : SHADER_TEXTURE(5);
Texture2D<float4> rnm3Tex : SHADER_TEXTURE(6);
TextureCube<float4> env0Tex : SHADER_TEXTURE(8);
TextureCube<float4> env1Tex : SHADER_TEXTURE(9);
Texture2D<float4> smogBufferTex : SHADER_TEXTURE(12);  // samp_SmogBuffer
SamplerState samp : SHADER_SAMPLER(0);

// GM_vs_Output. The CrackDirt decals and the ZD_PICK pass draw through GM_vs_Main too, with pixel stages that are still
// Metal: the members are matched by name.
struct GBufferVertexOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float3 tangent : TEXCOORD2;
    float3 binormal : TEXCOORD3;
    float2 uv0 : TEXCOORD4;
    float2 uv1 : TEXCOORD5;
    float4 color : TEXCOORD6;  // vertex colour 0, raw
    float fade : TEXCOORD7;    // crackDirt.fx z fade, before saturate
};

// convertNormalMap (system.fxh): the tangent-space normal a map texel holds (mode 1 RGB, 2 BC5: USE_NORMALMAP_BC5).
float3 convertNormalMap(float4 texel, uint mode) {
    float3 m;
    if (mode == 2) {  // USE_NORMALMAP_BC5
        m.xy = texel.xy * 2.0 - 1.0;
        m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
    } else {
        m = texel.xyz * 2.0 - 1.0;
    }
    return m;
}

// convertNormalMap then GetWorldSpaceNormal (basic.fx).
float3 mappedNormal(GBufferVertexOut input) {
    float3 n = normalize(input.normal);
    if (draw.features.w == 0) return n;
    const float3 m = convertNormalMap(normalMapTex.Sample(samp, input.uv0), draw.features.w);
    return normalize(m.x * normalize(input.tangent) + m.y * normalize(input.binormal) + m.z * n);
}

// VS_ComputeVertexColor: colour 0 * 2 with USE_RLI1, otherwise 1; then the instance colour.
float4 vertexColor(float4 vertexColor0) {
    float4 color = (draw.features2.x & 1) ? vertexColor0 * 2.0 : float4(1.0, 1.0, 1.0, 1.0);
    if (draw.features2.x & 4) {
        color.rgb *= draw.extraParam.xyz;  // USE_INSTANCECOLOR2
    } else if (draw.features2.x & 2) {
        color *= draw.instanceColor;  // USE_INSTANCECOLOR
    }
    return color;
}

// PS_GetRGBAO: rgb self-illumination, a ambient occlusion.
float4 getRgbao(float2 uv0, float2 uv1) {
    float4 rgbao = float4(0.0, 0.0, 0.0, 1.0);
    uint mode = draw.features.x;
    if (mode != 0) {
        rgbao = rgbaoTex.Sample(samp, draw.features.y ? uv1 : uv0);
        if (!(mode & 2)) {  // no USE_SELFILLUM: an AO-only map (BC4, value in r)
            rgbao.a = rgbao.r;
            rgbao.rgb = 0.0;
        }
        if (!(mode & 1)) rgbao.a = 1.0;  // no USE_AO
    }
    return rgbao;
}

// GM_vs_Main's body, from the object-space position, normal and tangent (the vertex's own, or skinned)
GBufferVertexOut gbufferVertex(float3 position, float3 normal, float4 tangent, float2 uv0, float2 uv1, float4 color) {
    GBufferVertexOut result;
    float4 world = mul(draw.model, float4(position, 1.0));
    result.position = mul(draw.modelViewProj, float4(position, 1.0));
    result.worldPos = world.xyz;
    result.normal = mul(draw.model, float4(normal, 0.0)).xyz;
    // ComputeBumpVectorVS: binormal = cross(normal, tangent) * tangent.w
    float3 n = normalize(result.normal);
    float3 t = normalize(mul(draw.model, float4(tangent.xyz, 0.0)).xyz);
    result.tangent = t;
    result.binormal = cross(n, t) * tangent.w;
    result.uv0 = uv0 * draw.uvScale.xy;
    result.uv1 = uv1;
    result.color = color;
    result.fade = result.position.w * result.position.w * draw.decalFade.x + draw.decalFade.y;
    return result;
}

// GM_vs_Main. The CrackDirt decals draw through it too (the z fade is theirs, crackDirt.fx
// vs_GM_CrackDirt), and so does the ZD_PICK pass.
GBufferVertexOut GM_vs_Main(VertexIn input) {
    return gbufferVertex(input.position, input.normal, input.tangent, input.uv0, input.uv1, input.color);
}

// GM_vs_Main with USE_GEOM1 (a skinned mesh, include/OpGeom.hlsli): the position, normal and tangent
// through the vertex's bones first (OpGeomPosNrmTgt), then as GM_vs_Main. A skinned draw's model
// matrix is the skeleton's object's (k3d::VisualItem). A run-time object's skinned CrackDirt decal
// (the zombies' hair bands and beards) draws through it too: the PC cache has tech_CrackDirt_GM's
// vertex shaders with USE_GEOM1 (0x0124000000000012: USE_RLI1, USE_GEOM1, USE_COMPRESSED_POS).
GBufferVertexOut GM_vs_Main_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    const float3 position = opGeomPos(input.position, skin);
    const float3 normal = opGeomDirection(input.normal, skin);
    const float4 tangent = float4(opGeomDirection(input.tangent.xyz, skin), input.tangent.w);
    // CommonReg.fxh sets VERTEX_HAS_UV2 0 under USE_GEOM0/1, so GM_vs_Main writes
    // f4_TexCoords01 = f2_TexCoord0.xyxy: a skinned draw's second UV (the RGBAO map with
    // USE_UV2DETAILS, the lightmap) is its first. The skinned vertex formats carry no second UV.
    return gbufferVertex(position, normal, tangent, input.uv0, input.uv0, input.color);
}

// GetPrecompLightingAndShadow for the lightmap set the draw has: the plain lightmap (lmScale.w 1, USE_LIGHTMAP) or the three
// RNM maps (lmScale.w 2, USE_RNM: stages 9 to 11), which weigh the light by the pixel's tangent-space normal map normal,
// the map's own (convertNormalMap), not the world normal the G-buffer holds: the PC G-buffer ignores its normal maps for
// lighting (deviations.md #2) but not here, since the RNM weights come out of the normal map before GetWorldSpaceNormal's
// 1e-5 scale. DrawUniforms.lmOffset.w is the draw's normal map mode (0 none: the normal (0, 0, 1)), kept apart from
// features.w, which ZD_PC_NORMALS zeroes.
float3 basicPrecomp(float2 uv0, float2 uv1, float3 n, float ao, float3 selfIllum) {
    if (draw.lmScale.w > 1.5) {
        const uint mode = uint(draw.lmOffset.w);
        const float3 m = mode != 0 ? convertNormalMap(normalMapTex.Sample(samp, uv0), mode) : float3(0.0, 0.0, 1.0);
        return (rnmLightmap(uv1, m, lightmapTex, rnm2Tex, rnm3Tex) + selfIllum) * kMaxRgb10a2Range;
    }
    return precompLighting(uv1, n, ao, selfIllum, lightmapTex);
}

// GM_ps_Main's body, after PS_ComputeAlbedo's diffuse. Without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1): no
// specular.
GBufferOut writeGBuffer(GBufferVertexOut input, float4 albedo) {
    if (input.worldPos.z > frame.debug.x) discard;
    float3 n = mappedNormal(input);
    float4 params = draw.params.z > 0.0 ? uv1ParamsTex.Sample(samp, input.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    // PS_ComputeAlbedo: albedo * lerp(1, vertex colour, UV1ParamsMap.a)
    albedo *= lerp(float4(1.0, 1.0, 1.0, 1.0), vertexColor(input.color), params.a);
    float4 rgbao = getRgbao(input.uv0, input.uv1);
    float ao = rgbao.a;
    if (draw.features.z) {
        // USE_RIM (the rim normal is the vertex normal either way, see known-bugs.md #1)
        float3 viewDir = normalize(input.worldPos - frame.cameraPos.xyz);
        float nDotV = saturate(dot(-viewDir, n));
        float rim = pow(1.0 - nDotV, draw.rimParams.x) * draw.rimParams.y * params.r;
        ao += rim;
        albedo.rgb += rim * frame.rimColor.rgb;
    }
    GBufferOut result;
    // basic.fx GM_ps_Main writes the dynamic flag only for USE_SH variants. A static mesh
    // without a lightmap is still static; deferred dynamic-only lights must skip it.
    result.albedo = float4(albedo.rgb / kBiasAlbedoFactor, draw.params.x > 0.0 ? 1.0 : 0.0);
    result.lightParams = float4(params.r, params.g, draw.rimParams.w, params.b);
    // w: what the draw's depth range takes off (zd: 1 - MaxZ, 0 for the full range), so the
    // depth readers can undo it (zd/core/gbufferDepth.metal); the game keeps the view z there
    // instead (ReadGBuffer.fxh, SEPARATE_DEPTH 0 on PC), which a depth range doesn't change
    result.normal = float4(n, draw.params.w);
    result.precomp = float4(basicPrecomp(input.uv0, input.uv1, n, ao, rgbao.rgb), 1.0);
    return result;
}

// GM_ps_Main
GBufferOut GM_ps_Main(GBufferVertexOut input) {
    // PS_ComputeAlbedo: diffuse * f4_Diffuse1Multiplier
    return writeGBuffer(input, diffuseTex.Sample(samp, input.uv0) * draw.diffuseMultiplier);
}

// GM_ps_Main with USE_ALPHATEST
GBufferOut GM_ps_Main_AlphaTest(GBufferVertexOut input) {
    float4 c = diffuseTex.Sample(samp, input.uv0) * draw.diffuseMultiplier;
    if (c.a < draw.params.y) discard;  // clip(albedo.a - f4_AlphaThreshold)
    return writeGBuffer(input, c);
}

// tech_Forward (FW_vs_Main / FW_ps_Main): BasicRabbids with a transparency mode, alpha blended
// in the forward pass with blend state 0x25..0x28 (pipeline state). With DO_DIFFUSE_LIGHTING or
// DO_SPECULAR_LIGHTING (flags 0x80 / 0x100) a draw is lit: precomputed lighting plus up to 3 omni
// and 6 spot lights per vertex, Phong specular on them and the box environment cube maps, with
// the normal map. Without either it only gets its self-illumination and the ambient (x AO).
// Units as in rabbids/SfxMat.metal: the scene target holds the colour before PackColor.

// FW_vs_Output
struct ForwardVertexOut {
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 normal : TEXCOORD1;       // f4_WNrmBinZ.xyz: world normal, normalised per vertex
    float3 tangent : TEXCOORD2;      // f3_Tangent
    float3 binormal : TEXCOORD3;     // f4_vtxLightingBinX.w, f4_WLDirBinY.w, f4_WNrmBinZ.w
    float2 uv0 : TEXCOORD4;
    float2 uv1 : TEXCOORD5;
    float4 color : TEXCOORD6;        // vertex colour 0, raw
    float3 vtxLighting : TEXCOORD7;  // f4_vtxLightingBinX.xyz
    float3 lightDir : TEXCOORD8;     // f4_WLDirBinY.xyz
    float2 envAtt : TEXCOORD9;       // f4_ViewPosEnv0Att.w, f4_Env1Att.w (x MAX_RGB10A2_RANGE)
};

// FW_vs_Main's body, from the object-space position, normal and tangent (the vertex's own, or skinned)
ForwardVertexOut forwardVertex(float3 position, float3 normal, float4 tangent, float2 uv0, float2 uv1, float4 color) {
    ForwardVertexOut result;
    float4 world = mul(draw.model, float4(position, 1.0));
    result.position = mul(draw.modelViewProj, float4(position, 1.0));
    result.worldPos = world.xyz;
    result.uv0 = uv0;
    result.uv1 = uv1;
    result.color = color;
    const float3 n = normalize(mul(draw.model, float4(normal, 0.0)).xyz);
    result.normal = n;
    // The forward binormal is cross(T, N), the G-buffer's cross(N, T) (known-bugs.md #13)
    const float3 t = normalize(mul(draw.model, float4(tangent.xyz, 0.0)).xyz);
    result.tangent = t;
    result.binormal = normalize(cross(t, n) * tangent.w);
    result.vtxLighting = 0.0;
    result.lightDir = n * 0.0001;
    result.envAtt = 0.0;
    const uint flags = draw.forward.x;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        accumulateLighting(draw.forwardCounts.x, draw.forwardCounts.y, world.xyz, n, true, result.vtxLighting,
                           result.lightDir);
        // DO_ENV_LIGHTING: ComputeEnvLighting x MAX_RGB10A2_RANGE
        if (draw.forwardCounts.z) result.envAtt.x = envAttenuation(lights[draw.forwardCounts.z - 1], world.xyz);
        if (draw.forwardCounts.w) result.envAtt.y = envAttenuation(lights[draw.forwardCounts.w - 1], world.xyz);
        result.envAtt *= kMaxRgb10a2Range;
    }
    return result;
}

ForwardVertexOut FW_vs_Main(VertexIn input) {
    return forwardVertex(input.position, input.normal, input.tangent, input.uv0, input.uv1, input.color);
}

// FW_vs_Main with USE_GEOM1 (a run-time object's skinned mesh: the PC cache's tech_Forward vertex
// shaders with it, e.g. 0x01240000000930AD, the zombies' eyes' and the visors' define sets): the
// position, normal and tangent through the vertex's bones first (OpGeomPosNrmTgt), then as FW_vs_Main.
ForwardVertexOut FW_vs_Main_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    const float3 position = opGeomPos(input.position, skin);
    const float3 normal = opGeomDirection(input.normal, skin);
    const float4 tangent = float4(opGeomDirection(input.tangent.xyz, skin), input.tangent.w);
    // FW_vs_Main's own VERTEX_HAS_UV2 0 branch under USE_GEOM0/1 (basic.fx): the second UV is
    // the first, as in GM_vs_Main_Skinning.
    return forwardVertex(position, normal, tangent, input.uv0, input.uv0, input.color);
}

float4 FW_ps_Main(ForwardVertexOut input) : SV_Target0 {
    // PS_ComputeAlbedo; without USE_UV1_PARAMS the shader uses half4(0, 0, 0, 1)
    const float4 params = draw.params.z > 0.0 ? uv1ParamsTex.Sample(samp, input.uv0) : float4(0.0, 0.0, 0.0, 1.0);
    float4 c = diffuseTex.Sample(samp, input.uv0) * draw.diffuseMultiplier;
    c *= lerp(float4(1.0, 1.0, 1.0, 1.0), vertexColor(input.color), params.a);
    const float4 rgbao = getRgbao(input.uv0, input.uv1);
    const uint flags = draw.forward.x;
    float3 color;
    if (flags & (kBasicDiffuseLighting | kBasicSpecularLighting)) {
        // USE_BUMP_TEXTURE: GetWorldSpaceNormal on the interpolated T, B, N
        float3 normal;
        if (draw.features.w != 0) {
            const float4 texel = normalMapTex.Sample(samp, input.uv0);
            float3 m;
            if (draw.features.w == 2) {  // USE_NORMALMAP_BC5
                m.xy = texel.xy * 2.0 - 1.0;
                m.z = sqrt(max(1.0 + dot(m.xy, -m.xy), 0.0));
            } else {
                m = texel.xyz * 2.0 - 1.0;
            }
            normal = normalize(m.x * input.tangent + m.y * input.binormal + m.z * input.normal);
        } else {
            normal = normalize(input.normal);
        }
        const float3 vertexLighting = input.vtxLighting;
        const float3 lightDir = normalize(input.lightDir);
        float3 pixelLighting = 0.0;
        if (flags & kBasicDiffuseLighting) pixelLighting += dot(normal, lightDir) * vertexLighting;
        const float3 viewDir = normalize(input.worldPos - frame.cameraPos.xyz);
        const float specIntensity = params.r;
        const float3 reflected = reflect(viewDir, normal);
        float3 specLight = 0.0;
        if (flags & kBasicSpecularLighting) {
            specLight = pow(saturate(dot(lightDir, reflected)), params.g * 100.0) * vertexLighting;
        }
        const float3 precomp = basicPrecomp(input.uv0, input.uv1, normal, rgbao.a, rgbao.rgb);
        color = c.rgb * (precomp + pixelLighting);
        if (flags & kBasicSpecularLighting) {
            // BOX_ENV0/1: the cube maps at the blur level from the _ENC map
            const float lod = params.b * 4.0;
            if (draw.forwardCounts.z)
                color += env0Tex.SampleLevel(samp, reflected, lod).rgb * input.envAtt.x * specIntensity * draw.rimParams.w;
            if (draw.forwardCounts.w)
                color += env1Tex.SampleLevel(samp, reflected, lod).rgb * input.envAtt.y * specIntensity * draw.rimParams.w;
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
    const float z = dot(input.worldPos - frame.cameraPos.xyz, frame.cameraForward.xyz);
    // the additive blend states 0x27 / 0x28 carry fog mode 1: fog (and smog) towards black (0x5AFA10)
    const float3 fogColor = draw.forward.y ? float3(0.0, 0.0, 0.0) : frame.worldFog.rgb;
    if ((flags & kBasicFog) && frame.worldFogRange.y > 0.0) {
        color = lerp(fogColor, color, fogTransmission(z));
    }
    if (flags & kBasicSmog) {
        color = applySmog(color, fogColor, z, uint2(input.position.xy), smogBufferTex);
    }
    // PackColor into the RGB10A2 target
    return float4(clamp(color, 0.0, kMaxRgb10a2Range), saturate(c.a));
}
