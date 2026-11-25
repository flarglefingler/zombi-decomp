# HLSL spike (off by default)

The HLSL version of six shader libraries, built only with `cmake -DZD_HLSL_SPIKE=ON`. The design, the results and what to do with it are in [docs/after-finishing/shader-rewrite.md](../../../docs/after-finishing/shader-rewrite.md); nothing here is used by a normal build, and the `.metal` files beside it stay the reference.

- `core/utils.metal`, `lighting/deferredLight`, `zd/lighting/lightCulling`, `material/G0/basic_Rendering`, `material/basicOpaque`, `rabbids/basic.metal`: the same path under `engine/shaders` as the `.metal` they replace, the same function names, the same results.
- `include/*.hlsli`: after the `.h` of the same name, only what these libraries need.
- `Hlsl.cmake`: glslang (HLSL to SPIR-V, one module per entry point), `tool/spirv_to_msl.c` (SPIR-V to Metal Shading Language through SPIRV-Cross's C API), `xcrun metal`, `xcrun metallib`. Needs `glslangValidator` and SPIRV-Cross's headers and libraries (Homebrew `glslang` and `spirv-cross`).
- Resource registers: the number is the Metal slot and the space is the kind (`space0` buffers, `space1` textures, `space2` samplers). A sampler's state is the `//zd:sampler` comment above its declaration.

To remove it: delete this folder and the `ZD_HLSL_SPIKE` block in `engine/CMakeLists.txt`.
