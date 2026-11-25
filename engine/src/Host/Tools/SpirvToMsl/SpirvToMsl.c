// zd_spirv_to_msl, the cross-compile step of the shader build on macOS (docs/engine.md, Shaders;
// docs/after-finishing/shader-rewrite.md): SPIR-V in, Metal Shading Language out, through SPIRV-Cross's C API.
// The command line of `spirv-cross` cannot do the two things the shaders need: mark the clip-space position as
// invariant (the game's ISOLATE) and bake a sampler's state into the shader as a `constexpr sampler` (the Metal
// shaders' inline samplers). Everything else it does is the CLI's.
//
//   zd_spirv_to_msl in.spv out.metal [--framebuffer-fetch] [--samplers file.hlsl]... [--by-name] [--no-invariant]
//
// A sampler line in the HLSL source is the one place a sampler's state is written:
//   //zd:sampler s4 filter=linear mip=nearest address=clamp_to_edge
// and the `SamplerState` on the next line is bound at register s4 (descriptor set 2, the sampler set).
#include <spirv_cross_c.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(const char* what) {
    fprintf(stderr, "zd_spirv_to_msl: %s\n", what);
    exit(1);
}

static void onError(void* user, const char* message) {
    (void)user;
    fprintf(stderr, "zd_spirv_to_msl: %s\n", message);
}

enum { kSamplerSet = 2 };  // the descriptor set the HLSL puts its samplers in (register(sN, space2))

// One //zd:sampler line to a constexpr sampler of the compiler
static void samplerFromLine(spvc_compiler compiler, const char* line) {
    unsigned binding = 0;
    if (sscanf(line, "//zd:sampler s%u", &binding) != 1) return;
    spvc_msl_constexpr_sampler sampler;
    spvc_msl_constexpr_sampler_init(&sampler);
    const char* filter = strstr(line, "filter=");
    const char* mip = strstr(line, "mip=");
    const char* address = strstr(line, "address=");
    if (filter && !strncmp(filter + 7, "linear", 6))
        sampler.min_filter = sampler.mag_filter = SPVC_MSL_SAMPLER_FILTER_LINEAR;
    if (filter && !strncmp(filter + 7, "nearest", 7))
        sampler.min_filter = sampler.mag_filter = SPVC_MSL_SAMPLER_FILTER_NEAREST;
    if (mip && !strncmp(mip + 4, "nearest", 7)) sampler.mip_filter = SPVC_MSL_SAMPLER_MIP_FILTER_NEAREST;
    if (mip && !strncmp(mip + 4, "linear", 6)) sampler.mip_filter = SPVC_MSL_SAMPLER_MIP_FILTER_LINEAR;
    if (mip && !strncmp(mip + 4, "none", 4)) sampler.mip_filter = SPVC_MSL_SAMPLER_MIP_FILTER_NONE;
    if (address) {
        spvc_msl_sampler_address a = SPVC_MSL_SAMPLER_ADDRESS_CLAMP_TO_EDGE;
        if (!strncmp(address + 8, "clamp_to_zero", 13))
            a = SPVC_MSL_SAMPLER_ADDRESS_CLAMP_TO_ZERO;
        else if (!strncmp(address + 8, "repeat", 6))
            a = SPVC_MSL_SAMPLER_ADDRESS_REPEAT;
        else if (!strncmp(address + 8, "mirrored_repeat", 15))
            a = SPVC_MSL_SAMPLER_ADDRESS_MIRRORED_REPEAT;
        sampler.s_address = sampler.t_address = sampler.r_address = a;
    }
    if (spvc_compiler_msl_remap_constexpr_sampler_by_binding(compiler, kSamplerSet, binding, &sampler) != SPVC_SUCCESS)
        fail("could not bake the sampler");
}

// The stage interface of a by-name pipeline: the members' names are the variables' names, and glslang prefixes the ones
// it makes from a struct parameter or return value (`@entryPointOutput.`, `input.`), which the Metal shader that stays
// Metal does not have
static void stripInterfacePrefixes(spvc_compiler compiler) {
    static const char* const prefixes[] = {"@entryPointOutput.", "input."};
    // Only the variables that cross between the stages: a vertex shader's outputs and a pixel shader's inputs (a pixel
    // shader's colour outputs keep their names, which would clash with the inputs of the same name)
    const SpvExecutionModel model = spvc_compiler_get_execution_model(compiler);
    if (model != SpvExecutionModelVertex && model != SpvExecutionModelFragment) return;
    spvc_resources resources;
    const spvc_reflected_resource* list;
    size_t count;
    spvc_compiler_create_shader_resources(compiler, &resources);
    spvc_resources_get_resource_list_for_type(
        resources, model == SpvExecutionModelVertex ? SPVC_RESOURCE_TYPE_STAGE_OUTPUT : SPVC_RESOURCE_TYPE_STAGE_INPUT,
        &list, &count);
    for (size_t i = 0; i < count; i++) {
        for (int p = 0; p < 2; p++) {
            const size_t length = strlen(prefixes[p]);
            if (!strncmp(list[i].name, prefixes[p], length))
                spvc_compiler_set_name(compiler, list[i].id, list[i].name + length);
        }
    }
}

int main(int argc, char** argv) {
    if (argc < 3) fail("usage: zd_spirv_to_msl in.spv out.metal [--framebuffer-fetch] [--samplers file.hlsl]");
    const char* samplers[16];  // the HLSL files whose //zd:sampler lines apply
    int samplerFiles = 0;
    int fetch = 0;
    int byName = 0;  // the stage interface is matched by the members' names, like the Metal shaders that stay Metal
    int noInvariant = 0;  // leave the clip-space position as it is: a vertex stage whose Metal original was not invariant
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--framebuffer-fetch"))
            fetch = 1;
        else if (!strcmp(argv[i], "--by-name"))
            byName = 1;
        else if (!strcmp(argv[i], "--no-invariant"))
            noInvariant = 1;
        else if (!strcmp(argv[i], "--samplers") && i + 1 < argc && samplerFiles < 16)
            samplers[samplerFiles++] = argv[++i];
        else
            fail("unknown option");
    }
    FILE* in = fopen(argv[1], "rb");
    if (!in) fail("cannot read the SPIR-V");
    fseek(in, 0, SEEK_END);
    const long size = ftell(in);
    fseek(in, 0, SEEK_SET);
    SpvId* words = malloc((size_t)size);
    if (fread(words, 1, (size_t)size, in) != (size_t)size) fail("short read");
    fclose(in);

    spvc_context context;
    spvc_parsed_ir ir;
    spvc_compiler compiler;
    spvc_compiler_options options;
    spvc_context_create(&context);
    spvc_context_set_error_callback(context, onError, NULL);
    if (spvc_context_parse_spirv(context, words, (size_t)size / sizeof(SpvId), &ir) != SPVC_SUCCESS) fail("parse");
    if (spvc_context_create_compiler(context, SPVC_BACKEND_MSL, ir, SPVC_CAPTURE_MODE_TAKE_OWNERSHIP, &compiler) !=
        SPVC_SUCCESS)
        fail("compiler");

    // The shader's bindings are the Metal slots: buffer(N) = register bN/tN/uN of space 0, texture(N) = space 1,
    // sampler(N) = space 2 (shaders/system/system.hlsli)
    spvc_compiler_create_compiler_options(compiler, &options);
    spvc_compiler_options_set_uint(options, SPVC_COMPILER_OPTION_MSL_VERSION, SPVC_MAKE_MSL_VERSION(2, 3, 0));
    spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_MSL_ENABLE_DECORATION_BINDING, SPVC_TRUE);
    if (fetch) spvc_compiler_options_set_bool(options, SPVC_COMPILER_OPTION_MSL_FRAMEBUFFER_FETCH_SUBPASS, SPVC_TRUE);
    spvc_compiler_install_compiler_options(compiler, options);

    // The ISOLATE: a vertex shader's clip-space position is invariant, so that two shaders that compute it the same
    // way agree to the bit (the depth equal tests between an object's layers). A stage whose position never meets another
    // shader's (the shadow maps' casters, the lens flares' queries, the shafts) was not invariant in its Metal source, and
    // the marking changes the bits the GPU compiler gives it (the multiply-adds it fuses): --no-invariant leaves it as it was.
    if (!noInvariant && spvc_compiler_get_execution_model(compiler) == SpvExecutionModelVertex) {
        spvc_resources resources;
        const spvc_reflected_builtin_resource* list;
        size_t count;
        spvc_compiler_create_shader_resources(compiler, &resources);
        spvc_resources_get_builtin_resource_list_for_type(resources, SPVC_BUILTIN_RESOURCE_TYPE_STAGE_OUTPUT, &list,
                                                          &count);
        for (size_t i = 0; i < count; i++) {
            if (list[i].builtin == SpvBuiltInPosition)
                spvc_compiler_set_decoration(compiler, list[i].resource.id, SpvDecorationInvariant, 0);
        }
    }

    if (byName) stripInterfacePrefixes(compiler);

    for (int i = 0; i < samplerFiles; i++) {
        FILE* source = fopen(samplers[i], "r");
        char line[512];
        if (!source) fail("cannot read the HLSL for its samplers");
        while (fgets(line, sizeof line, source)) samplerFromLine(compiler, line);
        fclose(source);
    }

    const char* text;
    if (spvc_compiler_compile(compiler, &text) != SPVC_SUCCESS) fail("compile");
    FILE* out = fopen(argv[2], "w");
    if (!out) fail("cannot write the MSL");
    // SPIRV-Cross numbers the stage interface by location ([[user(locn0)]]); the Metal shaders of the same pipeline
    // that are not converted yet match it by member name. Without the attribute Metal does the same here.
    // SPIR-V's Pow also comes out as Metal's `powr`, which is undefined for a zero base and a zero exponent where Metal's
    // `pow` (what the hand-written shaders call) gives 1: the specular term of a draw without a specular power went dark.
    // The spelling is put back.
    for (const char* p = text; *p;) {
        const char* user = byName ? strstr(p, " [[user(locn") : NULL;
        const char* power = strstr(p, "powr(");
        if (power && (!user || power < user)) {
            fwrite(p, 1, (size_t)(power - p), out);
            fputs("pow(", out);
            p = power + 5;
        } else if (user) {
            fwrite(p, 1, (size_t)(user - p), out);
            p = strstr(user, ")]]") + 3;
        } else {
            fputs(p, out);
            break;
        }
    }
    fclose(out);
    spvc_context_destroy(context);
    free(words);
    return 0;
}
