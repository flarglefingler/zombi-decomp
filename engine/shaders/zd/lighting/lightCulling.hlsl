// Tiled light culling for lighting/deferredLight.hlsl's ps_Main_Lighting2D (ours, no .fx
// counterpart: the PC build draws each deferred light as its own quad or volume, so it never
// needed this).
//
// Each 16x16 pixel tile gets a bitmask of the lights whose bounding sphere reaches the tile:
// inside the four planes through the eye and the tile's edges, and within the depth range of
// the tile's pixels. ps_Main_Lighting2D then loops over the set bits only. A light adds exactly
// zero outside its sphere (its far radius, or its outer box for a box environment light), so the
// result doesn't change; only the work does.
//
// Wave operations: a Metal SIMD group is 32 lanes wide on every Apple GPU, which is what the 32-bit mask word (a ballot)
// assumes. On a GPU whose waves are 64 wide (some AMD) or 16 wide (some Intel) the word would have to be built another
// way (the notes in docs/after-finishing/shader-rewrite.md).
#include "include/CommonReg.hlsli"

struct LightCullUniforms {
    float4 proj;      // x: projection[0][0], y: projection[1][1]; view depth = w / (depth + z)
    float4 viewport;  // width, height, 1/width, 1/height
    uint4 counts;     // x: lights, y: mask words per tile, z: tiles across, w: 1 = cull (0 = every light everywhere)
};

ConstantBuffer<LightCullUniforms> cull : SHADER_CBUFFER(0);
StructuredBuffer<float4> bounds : SHADER_BUFFER(1);  // view space (looking down -z): centre, radius (< 0: never)
RWStructuredBuffer<uint> tileMasks : SHADER_RWBUFFER(2);
Texture2D<float> depthTex : SHADER_TEXTURE(0);

groupshared uint depthMin;
groupshared uint depthMax;

#ifdef ZD_VULKAN
groupshared uint masks[8];
#endif
[numthreads(16, 16, 1)]
void cs_cull_lights(uint2 tile : SV_GroupID, uint2 local : SV_GroupThreadID, uint groupIndex : SV_GroupIndex) {
#ifdef ZD_VULKAN
    const uint lane = groupIndex % 32, simd = groupIndex / 32, simds = 8;
#else
    const uint lane = WaveGetLaneIndex();
    const uint simd = groupIndex / WaveGetLaneCount();
    const uint simds = 256 / WaveGetLaneCount();
#endif
    if (groupIndex == 0) {
        depthMin = 0x7F800000u;  // as_type<uint>(INFINITY)
        depthMax = 0u;
    }
    GroupMemoryBarrierWithGroupSync();

    // The tile's depth range, over the pixels with geometry (non-negative floats order like their bits)
    const uint2 size = uint2(cull.viewport.xy);
    const uint2 px = tile * kLightTileSize + local;
    float z = all(px < size) ? depthTex.Load(int3(px, 0)) : 1.0;
#ifdef ZD_VULKAN
    if (z < 1.0) {
        InterlockedMin(depthMin, asuint(z));
        InterlockedMax(depthMax, asuint(z));
    }
#else
    const float zMinSimd = WaveActiveMin(z < 1.0 ? z : asfloat(0x7F800000u));
    const float zMaxSimd = WaveActiveMax(z < 1.0 ? z : 0.0);
    if (lane == 0) {
        InterlockedMin(depthMin, asuint(zMinSimd));
        InterlockedMax(depthMax, asuint(zMaxSimd));
    }
#endif
    GroupMemoryBarrierWithGroupSync();

    const uint zMin = depthMin;
    const uint zMax = depthMax;
    const uint words = cull.counts.y;
    const uint outBase = (tile.y * cull.counts.z + tile.x) * words;
    if (zMin > zMax) {  // nothing drawn here
        for (uint w = simd; w < words; w += simds) {
            if (lane == 0) tileMasks[outBase + w] = 0;
        }
        return;
    }
    const float dNear = cull.proj.w / (asfloat(zMin) + cull.proj.z);
    const float dFar = cull.proj.w / (asfloat(zMax) + cull.proj.z);
    // The side planes, facing in: a view-space point p is inside when dot(plane, p) >= 0
    const float2 lo = float2(tile * kLightTileSize), hi = float2(min((tile + 1) * kLightTileSize, size));
    const float2 ndcLo = float2(lo.x, hi.y) * cull.viewport.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float2 ndcHi = float2(hi.x, lo.y) * cull.viewport.zw * float2(2.0, -2.0) + float2(-1.0, 1.0);
    const float3 planes[4] = {
        normalize(float3(cull.proj.x, 0.0, ndcLo.x)),    // left
        normalize(float3(-cull.proj.x, 0.0, -ndcHi.x)),  // right
        normalize(float3(0.0, cull.proj.y, ndcLo.y)),    // bottom
        normalize(float3(0.0, -cull.proj.y, -ndcHi.y)),  // top
    };
#ifdef ZD_VULKAN
    // All 256 threads must reach both barriers, including lanes past the last light.
    const uint wordLimit = (words + 7) & ~7u;
#else
    const uint wordLimit = words;
#endif
    // Each wave tests 32 lights at a time, a lane each, and its ballot is the mask word.
    for (uint w = simd; w < wordLimit; w += simds) {
        const uint i = w * 32 + lane;
        bool hit = i < cull.counts.x;
        if (hit && cull.counts.w != 0) {
            const float4 s = bounds[i];
            const float d = -s.z;
            hit = s.w >= 0.0 && d + s.w >= dNear && d - s.w <= dFar;
            for (uint k = 0; k < 4; k++) hit = hit && dot(planes[k], s.xyz) >= -s.w;
        }
#ifdef ZD_VULKAN
        if (!lane) masks[simd] = 0;
        GroupMemoryBarrierWithGroupSync();
        if (hit) InterlockedOr(masks[simd], 1u << lane);
        GroupMemoryBarrierWithGroupSync();
        if (!lane && w < words) tileMasks[outBase + w] = masks[simd];
#else
        const uint bits = WaveActiveBallot(hit).x;
        if (lane == 0) tileMasks[outBase + w] = bits;
#endif
    }
}
