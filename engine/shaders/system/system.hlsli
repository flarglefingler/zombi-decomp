// After system/system.h (system.fxh): what every shader starts from (HLSL, docs/after-finishing/shader-rewrite.md).
#ifndef ZD_SYSTEM_HLSLI
#define ZD_SYSTEM_HLSLI

// Where a resource is bound. The number is the slot the renderer binds it at (the Metal `buffer(N)`, `texture(N)`,
// `sampler(N)`), and the register space is the kind of resource, so the one decision "which space is which kind"
// lives here and in nothing else: a backend whose slots are laid out another way changes this block and no shader.
//   SHADER_CBUFFER(n)     a constant buffer (b register, space 0: buffers of every kind share the buffer(N) numbering)
//   SHADER_BUFFER(n)      a read-only structured or byte-address buffer (t register, space 0)
//   SHADER_RWBUFFER(n)    a read-write buffer (u register, space 0)
//   SHADER_TEXTURE(n)     a texture (t register, space 1)
//   SHADER_RWTEXTURE(n)   a texture a compute shader writes (u register, space 1: the texture(N) numbering)
//   SHADER_SAMPLER(n)     a sampler (s register, space 2); one whose state is baked into the shader has a `//zd:sampler`
//                     comment above it (docs/engine.md, Shaders)
//   SHADER_ATTACHMENT(n)  a subpass input, the render target's own value (framebuffer fetch; t register, space 3)
#define SHADER_CBUFFER(n) register(b##n, space0)
#define SHADER_BUFFER(n) register(t##n, space0)
#define SHADER_RWBUFFER(n) register(u##n, space0)
#define SHADER_TEXTURE(n) register(t##n, space1)
#define SHADER_RWTEXTURE(n) register(u##n, space1)
#define SHADER_SAMPLER(n) register(s##n, space2)
#define SHADER_ATTACHMENT(n) register(t##n, space3)

static const float3 kLumVector = float3(0.299, 0.587, 0.114);  // LUM_VECTOR

#endif
