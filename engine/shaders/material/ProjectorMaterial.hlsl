// After material/ProjectorMaterial.fx tech_ProjMat: K3D_material_Projector's draw (the zombies' wound
// blood, K3D/MaterialAnimation/material_anim_projector.h), the part's mesh drawn again in the forward pass with up to
// four textures projected onto it (USE_PROJ2..4), masking a lit, bump-mapped diffuse. FW_vs_Main for
// rigid meshes and FW_vs_Main_Skinning (USE_GEOM1: every variant the PC cache has) for skinned ones;
// FW_ps_Main. The defines are feature bits (ProjUniforms.features.x), set by the renderer as the draw
// setup 0x4FDDB0 sets them.
//
// What the PC cache's variants do that the source's comments wouldn't say (known-bugs.md #76, #77):
// - the draw isn't compiled with USE_ALPHABLEND, so GetPrecompLightingAndShadow treats the world normal
//   as a view-space one (the SH taken on it through ps_GlobalLighting.mViewI, c28..c30: the view's
//   axes, right, down, forward) and leaves the precomputed lighting in packed units (no × 4: a quarter
//   of the ambient other forward draws get);
// - the tangent is the stream's raw UBYTE4N (0..1, neither decoded nor skinned): the bump's basis leans,
//   and where the binormal's sign byte is 0 the binormal is zero (D3D9's nrm of a zero vector: 0 × ∞ =
//   0 on the PC's drivers [I]).
// Units: real units, PackColor (× 0.25) left out, as the SfxMat port does (rabbids/SfxMat.hlsl).

#include "include/CommonReg.hlsli"
#include "include/OpGeom.hlsli"
#include "include/forwardLighting.hlsli"
#include "postprocess/hdr.hlsli"
#include "zd/core/select.hlsli"

static const uint kProjDistFade = 1u << 0;          // USE_DIST_FADE
static const uint kProjAngularFade = 1u << 1;       // USE_ANGULAR_FADE
static const uint kProjForce = 1u << 2;             // FORCE_PROJECTION
static const uint kProjAlphaTest = 1u << 3;         // USE_ALPHATEST
static const uint kProjDiffuseLighting = 1u << 4;   // DO_DIFFUSE_LIGHTING
static const uint kProjSpecularLighting = 1u << 5;  // DO_SPECULAR_LIGHTING
static const uint kProjDiffuse = 1u << 6;           // USE_DIFFUSE
static const uint kProjBump = 1u << 7;              // USE_BUMP_TEXTURE
static const uint kProjBc5 = 1u << 8;               // USE_NORMALMAP_BC5
static const uint kProjUvTransform = 1u << 9;       // USE_UV_TRANSFORM

struct ProjUniforms {
    float4x4 model;          // VS_Object_w.m_matWorld (the binding's matrix for a skinned draw)
    float4x4 modelViewProj;  // VS_Object_param.m_matWorldViewProj
    // VS_MatConst (c17): mat_worldToTexture1..4 (three registers each: (x, y, z, 1) · register j is the
    // texture coordinate j), f4_ProjDirection1..4
    float4 worldToTexture[12];
    float4 projDirection[4];
    float4 uvMat[2];         // mat_UV1 (VS c47, c48): the UV mapper's two rows
    // PS_MatConst (c5)
    float4 distFade12;       // xy projector 1, zw projector 2
    float4 distFade34;
    float4 globalFade;       // each projection's fade
    float4 thresholdSelfIllum;
    float4 diffuseColor;
    float4 specParam;        // spec intensity, spec power, env blur, env intensity
    float4 viewI[3];         // ps_GlobalLighting.mViewI (c28..c30): the view's axes in the world
    float4 sh[4];            // PS_SHData
    uint4 features;          // x: kProj* bits, y: 1 = USE_SH, z: the projections (1..4)
    uint4 lights[3];         // forward lights (indices into the light buffer)
    uint4 lightCounts;       // x omni, y spot
};

ConstantBuffer<ProjUniforms> u : SHADER_CBUFFER(2);
Texture2D<float4> proj1 : SHADER_TEXTURE(0);
Texture2D<float4> proj2 : SHADER_TEXTURE(1);
Texture2D<float4> proj3 : SHADER_TEXTURE(2);
Texture2D<float4> proj4 : SHADER_TEXTURE(3);
Texture2D<float4> diffuseTex : SHADER_TEXTURE(4);
Texture2D<float4> normalMapTex : SHADER_TEXTURE(5);
SamplerState samp : SHADER_SAMPLER(0);
SamplerState projSampler : SHADER_SAMPLER(1);

struct ProjVertexOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float4 baseTexCoords : TEXCOORD0;    // f4_BaseTexCoords
    float4 texCoords1 : TEXCOORD1;       // f4_TexCoords1..4: xy the projected UVs, z the depth, w the angular term
    float4 texCoords2 : TEXCOORD2;
    float4 texCoords3 : TEXCOORD3;
    float4 texCoords4 : TEXCOORD4;
    float3 tangent : TEXCOORD5;          // f3_Tangent
    float4 vtxLightingBinX : TEXCOORD6;  // f4_vtxLightingBinX
    float4 wLDirBinY : TEXCOORD7;        // f4_WLDirBinY
    float4 wNrmBinZ : TEXCOORD8;         // f4_WNrmBinZ
    float3 viewDir : TEXCOORD9;          // f3_ViewDir
    float3 worldPos : TEXCOORD10;
};

float4 projCoords(uint k, float3 worldPos, float3 worldNrm) {
    const uint f = u.features.x;
    const float4 p = float4(worldPos, 1.0);
    float4 t;
    t.x = dot(p, u.worldToTexture[3 * k]);
    t.y = dot(p, u.worldToTexture[3 * k + 1]);
    t.z = (f & kProjDistFade) ? dot(p, u.worldToTexture[3 * k + 2]) : 0.0;
    t.w = (f & kProjAngularFade) ? dot(worldNrm, u.projDirection[k].xyz) : 0.0;
    return t;
}

// FW_vs_Main's body, after GET_INSTANCE_POS_NRM: the position and normal in object space (skinned for
// USE_GEOM1), the tangent as the stream has it
ProjVertexOut projVertex(float3 pos, float3 normal, float4 tangent, float2 uv0) {
    const uint f = u.features.x;
    ProjVertexOut result;
    result.position = mul(u.modelViewProj, float4(pos, 1.0));
    const float3 worldPos = mul(u.model, float4(pos, 1.0)).xyz;
    const float3 worldNrm = normalize(mul(u.model, float4(normal, 0.0)).xyz);
    result.worldPos = worldPos;
    result.baseTexCoords = 0.0;
    // ComputeSourceUV1(AndTangent): mapper 0's rows on (u, v, 0, 1)
    result.baseTexCoords.xy = uv0;
    if (f & kProjUvTransform)
        result.baseTexCoords.xy = float2(dot(float4(uv0, 0.0, 1.0), u.uvMat[0]), dot(float4(uv0, 0.0, 1.0), u.uvMat[1]));
    const uint n = u.features.z;
    result.texCoords1 = projCoords(0, worldPos, worldNrm);
    result.texCoords2 = 0.0;
    result.texCoords3 = 0.0;
    result.texCoords4 = 0.0;
    if (n > 1) result.texCoords2 = projCoords(1, worldPos, worldNrm);
    if (n > 2) result.texCoords3 = projCoords(2, worldPos, worldNrm);
    if (n > 3) result.texCoords4 = projCoords(3, worldPos, worldNrm);
    result.tangent = 0.0;
    result.vtxLightingBinX = 0.0;
    result.wLDirBinY = 0.0;
    result.wNrmBinZ = 0.0;
    result.viewDir = 0.0;
    if (f & (kProjDiffuseLighting | kProjSpecularLighting)) {
        float3 color, dir;
        // ComputeAccumulateLighting over the draw's own light list
        color = 0.0;
        dir = worldNrm * 0.0001;
        for (uint i = 0; i < u.lightCounts.x + u.lightCounts.y; i++)
            addForwardLight(u.lights[i / 4][i % 4], i >= u.lightCounts.x, worldPos, worldNrm, true, color, dir);
        result.vtxLightingBinX.xyz = color;
        result.wLDirBinY.xyz = dir;
        result.wNrmBinZ.xyz = worldNrm;
        if (f & kProjBump) {
            // The stream's UBYTE4N tangent, raw (the engine's vertex holds it decoded): (t + 1) / 2
            const float4 raw = tangent * 0.5 + 0.5;
            const float3 wTan = normalize(mul(u.model, float4(raw.xyz, 0.0)).xyz);
            const float3 c = cross(wTan, worldNrm) * raw.w;
            float3 wBin = 0.0;
            if (raw.w != 0.0) wBin = normalize(c);  // nrm(0) = 0 (0 × ∞, D3D9)
            result.tangent = wTan;
            result.vtxLightingBinX.w = wBin.x;
            result.wLDirBinY.w = wBin.y;
            result.wNrmBinZ.w = wBin.z;
        }
        if (f & kProjSpecularLighting) result.viewDir = worldPos - frame.cameraPos.xyz;
    }
    return result;
}

ProjVertexOut FW_vs_Main(VertexIn input) {
    return projVertex(input.position, input.normal, input.tangent, input.uv0);
}

// USE_GEOM1: the position and the normal through the blend of the vertex's bones (include/OpGeom.hlsli), not
// the tangent (GET_INSTANCE_POS_NRM)
ProjVertexOut FW_vs_Main_Skinning(SkinnedVertexIn input) {
    float4 skin[3];
    skinningMat(input.geom0, input.geom1, skin);
    return projVertex(opGeomPos(input.position, skin), opGeomDirection(input.normal, skin), input.tangent, input.uv0);
}

// blend2Layers
float4 blend2Layers(float4 c1, float4 c2) {
    c1.xyz = lerp(c1.xyz, c2.xyz, c2.w);
    c1.w = c1.w + c2.w * (1.0 - c1.w);
    return c1;
}

// One projection's texel and alpha: its depth fade (only projector 1's distance is × 1.5, as the shader
// has it), its angular fade, its fade
float4 projMap(uint k, float4 tc, Texture2D<float4> tex, SamplerState texSampler) {
    const uint f = u.features.x;
    float4 m = tex.Sample(texSampler, tc.xy);
    if (f & kProjDistFade) {
        const float2 fade = scalarSelect(k == 0, u.distFade12.xy,
                                         scalarSelect(k == 1, u.distFade12.zw, scalarSelect(k == 2, u.distFade34.xy, u.distFade34.zw)));
        const float d = k == 0 ? abs(tc.z * 1.5) : abs(tc.z);
        m.w *= saturate(d * fade.x + fade.y);
    }
    if (f & kProjAngularFade) m.w *= saturate(tc.w * 1.5);
    m.w *= u.globalFade[k];
    return m;
}

float4 FW_ps_Main(ProjVertexOut input) : SV_Target0 {
    if (input.worldPos.z > frame.debug.x) discard;
    const uint f = u.features.x;
    const uint n = u.features.z;
    float4 p = projMap(0, input.texCoords1, proj1, projSampler);
    if (n > 1) p = blend2Layers(p, projMap(1, input.texCoords2, proj2, projSampler));
    if (n > 2) p = blend2Layers(p, projMap(2, input.texCoords3, proj3, projSampler));
    if (n > 3) p = blend2Layers(p, projMap(3, input.texCoords4, proj4, projSampler));
    if (f & kProjForce) p = 1.0;
    float4 color = p;
    // PS_ComputeAlbedo
    float4 albedo = float4(1.0, 1.0, 1.0, 1.0);
    if (f & kProjDiffuse) albedo = diffuseTex.Sample(samp, input.baseTexCoords.xy) * u.diffuseColor;
    color *= albedo;
    const float specIntensity = u.specParam.x, specPower = u.specParam.y;
    const float selfIllum = u.thresholdSelfIllum.y;
    if (f & (kProjDiffuseLighting | kProjSpecularLighting)) {
        float3 normal = input.wNrmBinZ.xyz;
        if (f & kProjBump) {
            // GetBumpNormal (BC5: z from x and y; D3D9's rsq takes the absolute value)
            const float4 t = normalMapTex.Sample(samp, input.baseTexCoords.xy);
            float3 m;
            if (f & kProjBc5) {
                m.xy = t.xy * 2.0 - 1.0;
                m.z = sqrt(abs(1.0 - dot(m.xy, m.xy)));
            } else {
                m = t.xyz * 2.0 - 1.0;
            }
            const float3 B = float3(input.vtxLightingBinX.w, input.wLDirBinY.w, input.wNrmBinZ.w);
            normal = normalize(m.x * input.tangent + m.y * B + m.z * input.wNrmBinZ.xyz);
        }
        normal = normalize(normal);
        const float3 vertexLighting = input.vtxLightingBinX.xyz;
        const float3 lightDir = normalize(input.wLDirBinY.xyz);
        // GetPrecompLightingAndShadow without USE_ALPHABLEND (known-bugs.md #76): the SH on mViewI ×
        // the normal, the ambient / 4 and the self-illumination, left in packed units
        float3 precomp = 0.0;
        if (u.features.y) {
            const float3 w = normal.x * u.viewI[0].xyz + normal.y * u.viewI[1].xyz + normal.z * u.viewI[2].xyz;
            precomp = saturate(u.sh[0].rgb + w.x * u.sh[1].rgb + w.y * u.sh[2].rgb + w.z * u.sh[3].rgb);
        }
        precomp += frame.ambient.rgb * 0.25;
        precomp += selfIllum;
        float3 pixelLighting = precomp;
        if (f & kProjDiffuseLighting) pixelLighting += dot(normal, lightDir) * vertexLighting;
        float3 specLight = 0.0;
        if (f & kProjSpecularLighting) {
            const float3 r = reflect(normalize(input.viewDir), normal);
            // pow as the shader's log / exp, a base under 1e-4 taken as 2^−13.2877
            const float x = saturate(dot(lightDir, r));
            const float l = x - 0.0001 >= 0.0 ? log2(x) : -13.2877;
            specLight = exp2(l * specPower) * vertexLighting;
        }
        if (f & kProjDiffuseLighting) color.rgb *= pixelLighting;
        if (f & kProjSpecularLighting) color.rgb += specIntensity * specLight;
    } else {
        color.rgb *= selfIllum;
    }
    if ((f & kProjAlphaTest) && color.a - u.thresholdSelfIllum.x < 0.0) discard;
    // What the RGB10A2 target can hold: 0..4 in real units, alpha 0..1
    return float4(clamp(color.rgb, 0.0, kMaxRgb10a2Range), saturate(color.a));
}
