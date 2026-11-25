// ZD_SHOW_COLLISION: the collision objects (COB meshes, docs/formats/physics.md) over the finished
// frame, as a tinted fill and a wireframe. No game counterpart (the editor's collision display
// isn't in the shipped shaders). Each COB draws with its own world-view-projection matrix, combined
// in double on the CPU like every draw (docs/engine.md, Transforms and depth).

#include "system/system.hlsli"

// The vertices (the renderer's CollisionVertex, 16 bytes each): the position (three packed floats, COB (mesh) space), then
// the face's tint, RGBA, as four bytes. A byte buffer, since a structured buffer of float3 would be 16 bytes a vertex in
// some layouts.
ByteAddressBuffer collisionVertices : SHADER_BUFFER(0);

struct CollisionUniforms {
    float4x4 modelViewProj;
    float4 tint;  // x: fill alpha (0 for the wireframe pass), y: wire alpha
};

ConstantBuffer<CollisionUniforms> u : SHADER_CBUFFER(1);

struct CollisionOut {
    float4 position : SV_Position;  // ISOLATE (every vertex stage's position is invariant: zd_spirv_to_msl)
    float4 color : TEXCOORD0;
};

CollisionOut vs_Collision(uint vid : SV_VertexID) {
    const uint offset = vid * 16;
    const float3 position = asfloat(collisionVertices.Load3(offset));
    const uint bytes = collisionVertices.Load(offset + 12);
    CollisionOut o;
    o.position = mul(u.modelViewProj, float4(position, 1.0));
    o.color = float4(bytes & 0xFF, (bytes >> 8) & 0xFF, (bytes >> 16) & 0xFF, bytes >> 24) / 255.0;
    return o;
}

float4 ps_Collision(CollisionOut input) : SV_Target0 {
    const float alpha = u.tint.x > 0 ? u.tint.x : u.tint.y;
    return float4(input.color.rgb, alpha);
}
