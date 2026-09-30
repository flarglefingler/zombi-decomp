// Tiled light culling for lighting/deferredLight.metal's ps_Main_Lighting2D (ours, no .fx
// counterpart: the PC build draws each deferred light as its own quad or volume, so it never
// needed this).
//
// Each 16x16 pixel tile gets a bitmask of the lights whose bounding sphere reaches the tile:
// inside the four planes through the eye and the tile's edges, and within the depth range of
// the tile's pixels. ps_Main_Lighting2D then loops over the set bits only. A light adds exactly
// zero outside its sphere (its far radius, or its outer box for a box environment light), so the
// result doesn't change; only the work does.

#include "include/CommonReg.h"

struct LightCullUniforms {
    float4 proj;      // x: projection[0][0], y: projection[1][1]; view depth = w / (depth + z)
    float4 viewport;  // width, height, 1/width, 1/height
    uint4 counts;     // x: lights, y: mask words per tile, z: tiles across, w: 1 = cull (0 = every light everywhere)
};

kernel void cs_cull_lights(constant LightCullUniforms& cull [[buffer(0)]],
                           constant float4* bounds [[buffer(1)]],  // view space (looking down -z): centre, radius (< 0: never)
                           device uint* tileMasks [[buffer(2)]],
                           depth2d<float> depthTex [[texture(0)]],
                           uint2 tile [[threadgroup_position_in_grid]],
                           uint2 local [[thread_position_in_threadgroup]],
                           uint lane [[thread_index_in_simdgroup]],
                           uint simd [[simdgroup_index_in_threadgroup]],
                           uint simds [[simdgroups_per_threadgroup]]) {
    threadgroup atomic_uint depthMin, depthMax;
    if (simd == 0 && lane == 0) {
        atomic_store_explicit(&depthMin, as_type<uint>(INFINITY), memory_order_relaxed);
        atomic_store_explicit(&depthMax, 0u, memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);

    // The tile's depth range, over the pixels with geometry (non-negative floats order like
    // their bits)
    const uint2 size = uint2(cull.viewport.xy);
    const uint2 px = tile * kLightTileSize + local;
    float z = all(px < size) ? depthTex.read(px) : 1.0;
    const float zMinSimd = simd_min(z < 1.0 ? z : INFINITY);
    const float zMaxSimd = simd_max(z < 1.0 ? z : 0.0);
    if (lane == 0) {
        atomic_fetch_min_explicit(&depthMin, as_type<uint>(zMinSimd), memory_order_relaxed);
        atomic_fetch_max_explicit(&depthMax, as_type<uint>(zMaxSimd), memory_order_relaxed);
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);

    const uint zMin = atomic_load_explicit(&depthMin, memory_order_relaxed);
    const uint zMax = atomic_load_explicit(&depthMax, memory_order_relaxed);
    const uint words = cull.counts.y;
    device uint* out = tileMasks + (tile.y * cull.counts.z + tile.x) * words;
    if (zMin > zMax) {  // nothing drawn here
        for (uint w = simd; w < words; w += simds) {
            if (lane == 0) out[w] = 0;
        }
        return;
    }
    const float dNear = cull.proj.w / (as_type<float>(zMin) + cull.proj.z);
    const float dFar = cull.proj.w / (as_type<float>(zMax) + cull.proj.z);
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
    // Each SIMD group tests 32 lights at a time, a lane each, and its ballot is the mask word.
    for (uint w = simd; w < words; w += simds) {
        const uint i = w * 32 + lane;
        bool hit = i < cull.counts.x;
        if (hit && cull.counts.w != 0) {
            const float4 s = bounds[i];
            const float d = -s.z;
            hit = s.w >= 0.0 && d + s.w >= dNear && d - s.w <= dFar;
            for (uint k = 0; k < 4; k++) hit = hit && dot(planes[k], s.xyz) >= -s.w;
        }
        const uint bits = uint(simd_vote::vote_t(simd_ballot(hit)));
        if (lane == 0) out[w] = bits;
    }
}
