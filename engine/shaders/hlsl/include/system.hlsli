// After system/system.h (system.fxh): what every shader starts from. HLSL spike (README.md).
//
// Resource registers are the Metal slots the renderer binds, and the register space is the kind:
//   space0: buffers (b, t and u registers share the buffer(N) numbering)   space1: textures   space2: samplers
// so register(t3, space1) is texture(3), register(s1, space2) is sampler(1), register(b1, space0) is buffer(1).
#ifndef ZD_SYSTEM_HLSLI
#define ZD_SYSTEM_HLSLI

static const float3 kLumVector = float3(0.299, 0.587, 0.114);  // LUM_VECTOR

#endif
