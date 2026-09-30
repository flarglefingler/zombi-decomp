// ZD_SHOW_COLLISION: the collision objects (COB meshes, docs/formats/physics.md) over the finished
// frame, as a tinted fill and a wireframe. No game counterpart (the editor's collision display
// isn't in the shipped shaders). Each COB draws with its own world-view-projection matrix, combined
// in double on the CPU like every draw (docs/engine.md, Transforms and depth).

#include <metal_stdlib>
using namespace metal;

struct CollisionVertex {
    packed_float3 position;  // COB (mesh) space
    uchar4 color;            // the face's tint, RGBA
};

struct CollisionUniforms {
    float4x4 modelViewProj;
    float4 tint;             // x: fill alpha (0 for the wireframe pass), y: wire alpha
};

struct CollisionOut {
    float4 position [[position, invariant]];
    float4 color;
};

vertex CollisionOut vs_Collision(uint vid [[vertex_id]], const device CollisionVertex* vertices [[buffer(0)]],
                                 constant CollisionUniforms& u [[buffer(1)]]) {
    CollisionOut o;
    o.position = u.modelViewProj * float4(float3(vertices[vid].position), 1.0);
    o.color = float4(vertices[vid].color) / 255.0;
    return o;
}

fragment float4 ps_Collision(CollisionOut in [[stage_in]], constant CollisionUniforms& u [[buffer(1)]]) {
    const float alpha = u.tint.x > 0 ? u.tint.x : u.tint.y;
    return float4(in.color.rgb, alpha);
}
