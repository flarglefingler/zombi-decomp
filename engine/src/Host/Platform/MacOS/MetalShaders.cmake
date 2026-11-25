# macOS's shader chain: what turns the shaders into the .metallib files the Metal renderer loads. engine/shaders/
# Shaders.cmake calls the two functions below, so the shaders' own file names no tool and a new OS gives its own
# versions of them (docs/after-finishing/shader-rewrite.md 3.4; Platform/README.md). Included by Platform/MacOS.cmake.
#
#   zd_platform_shader_library   an HLSL library: one chain per entry point, then one library from all of them
#     glslangValidator   HLSL to SPIR-V (Homebrew `glslang`), the specialisation constants left open
#     zd_spirv_to_msl    SPIR-V to Metal Shading Language (Host/Tools/SpirvToMsl; SPIRV-Cross, Homebrew `spirv-cross`)
#     xcrun metal        MSL to AIR, with -fpreserve-invariance: the game's ISOLATE (docs/engine.md, Transforms and depth)
#     xcrun metallib     the AIR of every entry point to shaders/<name>.metallib in ZOMBI.app's Resources
#   zd_platform_metal_source_library   a hand-written .metal file (the shaders not yet in HLSL): metal, then metallib
# The generated MSL stays in the build folder (build/shaders/hlsl/<name>/<entry>.metal) for a GPU capture or a bug report;
# nothing generated is committed.

# The compilers are not part of the repository or of Xcode: check them now and say what is missing, not a failing
# command in the middle of the build
set(zdMissingShaderTools)
find_program(ZD_GLSLANG glslangValidator)
if(NOT ZD_GLSLANG)
  list(APPEND zdMissingShaderTools "glslang: the HLSL compiler `glslangValidator` is not on the PATH (brew install glslang)")
endif()
find_path(ZD_SPIRV_CROSS_INCLUDE spirv_cross_c.h PATH_SUFFIXES spirv_cross)
set(ZD_SPIRV_CROSS_LIBS)
foreach(part c msl hlsl cpp reflect glsl core)
  find_library(ZD_SPIRV_CROSS_${part} spirv-cross-${part})
  list(APPEND ZD_SPIRV_CROSS_LIBS ${ZD_SPIRV_CROSS_${part}})
endforeach()
if(NOT ZD_SPIRV_CROSS_INCLUDE OR NOT ZD_SPIRV_CROSS_c OR NOT ZD_SPIRV_CROSS_msl OR NOT ZD_SPIRV_CROSS_hlsl
   OR NOT ZD_SPIRV_CROSS_cpp OR NOT ZD_SPIRV_CROSS_reflect OR NOT ZD_SPIRV_CROSS_glsl OR NOT ZD_SPIRV_CROSS_core)
  list(APPEND zdMissingShaderTools "spirv-cross: its header spirv_cross_c.h or a static library libspirv-cross-*.a is not found (brew install spirv-cross)")
endif()
execute_process(COMMAND xcrun -sdk macosx --find metal RESULT_VARIABLE zdMetalFound OUTPUT_QUIET ERROR_QUIET)
if(NOT zdMetalFound EQUAL 0)
  list(APPEND zdMissingShaderTools "Apple's `metal` compiler (Xcode's Metal toolchain: xcodebuild -downloadComponent MetalToolchain)")
endif()
if(zdMissingShaderTools)
  list(JOIN zdMissingShaderTools "\n  " zdMissingList)
  message(FATAL_ERROR "The shaders cannot be built, a compiler is missing:\n  ${zdMissingList}\n"
          "The shaders are HLSL, compiled with glslang and SPIRV-Cross, which are Homebrew packages for now (docs/engine.md, Shaders).")
endif()
unset(zdMissingShaderTools)

include(${CMAKE_SOURCE_DIR}/src/Host/Tools/SpirvToMsl/SpirvToMsl.cmake)

# zd_platform_shader_library(NAME <name> SOURCE <file.hlsl> HEADERS <.hlsli files> [HALF] ENTRIES <function:stage[:flag...]>...)
# HALF: glslang reads `half` as the 16-bit type (--hlsl-enable-16bit-types), Metal's `half`.
# Flags: fetch (a subpass input is the target's own value: Metal framebuffer fetch), byname (the stage interface is
# matched by member names, because the other stage of the pipeline is still a Metal shader: until every library is HLSL),
# noinvariant (a vertex stage's position is not marked invariant: its Metal original was not, and the marking changes the
# bits the GPU compiler gives it)
function(zd_platform_shader_library)
  cmake_parse_arguments(A "HALF" "NAME;SOURCE" "HEADERS;ENTRIES" ${ARGN})
  set(glslangFlags)
  if(A_HALF)
    set(glslangFlags --hlsl-enable-16bit-types)
  endif()
  set(work ${CMAKE_BINARY_DIR}/shaders/hlsl/${A_NAME})
  set(lib ${ZD_APP_RESOURCES}/shaders/${A_NAME}.metallib)
  get_filename_component(libDir ${lib} DIRECTORY)
  file(MAKE_DIRECTORY ${work} ${libDir})
  # The sampler states written in the source and its headers (//zd:sampler lines) are baked into the shader
  set(samplerArgs --samplers ${A_SOURCE})
  foreach(header ${A_HEADERS})
    list(APPEND samplerArgs --samplers ${header})
  endforeach()
  set(airs)
  foreach(entry ${A_ENTRIES})
    string(REPLACE ":" ";" parts ${entry})
    list(GET parts 0 function)
    list(GET parts 1 stage)
    set(flags)
    if("fetch" IN_LIST parts)
      list(APPEND flags --framebuffer-fetch)
    endif()
    if("byname" IN_LIST parts)
      list(APPEND flags --by-name)
    endif()
    if("noinvariant" IN_LIST parts)
      list(APPEND flags --no-invariant)
    endif()
    add_custom_command(OUTPUT ${work}/${function}.air
      COMMAND ${ZD_GLSLANG} --quiet -D -V --target-env vulkan1.1 ${glslangFlags} -e ${function} -S ${stage} -I${ZD_SHADER_DIR}
              -o ${work}/${function}.spv ${A_SOURCE}
      COMMAND zd_spirv_to_msl ${work}/${function}.spv ${work}/${function}.metal ${flags} ${samplerArgs}
      COMMAND xcrun -sdk macosx metal -c -fpreserve-invariance ${work}/${function}.metal -o ${work}/${function}.air
      DEPENDS ${A_SOURCE} ${A_HEADERS} zd_spirv_to_msl
      COMMENT "Compiling HLSL shader ${A_NAME}:${function}" VERBATIM)
    list(APPEND airs ${work}/${function}.air)
  endforeach()
  add_custom_command(OUTPUT ${lib}
    COMMAND xcrun -sdk macosx metallib ${airs} -o ${lib}
    DEPENDS ${airs}
    COMMENT "Linking shader library ${A_NAME}" VERBATIM)
  set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_FILES ${lib})
endfunction()

# zd_platform_metal_source_library(NAME <name> SOURCE <file.metal> HEADERS <.h files>)
# Like the game, which compiles each .fx on its own, each file becomes its own library, so files can reuse entry-point
# names (GM_ps_Main, FW_vs_Main, ...). -fpreserve-invariance with [[position, invariant]] is the game's ISOLATE around its
# position transforms: an object's layers draw the same geometry through different shaders and pipelines (a refracting
# SplashRabbids copy, then its other layers, which may be BasicRabbids) with LESSEQUAL against the depth the first
# wrote, so positions must match exactly.
function(zd_platform_metal_source_library)
  cmake_parse_arguments(A "" "NAME;SOURCE" "HEADERS" ${ARGN})
  set(lib ${ZD_APP_RESOURCES}/shaders/${A_NAME}.metallib)
  set(air ${CMAKE_BINARY_DIR}/shaders/air/${A_NAME}.air)
  get_filename_component(libDir ${lib} DIRECTORY)
  get_filename_component(airDir ${air} DIRECTORY)
  file(MAKE_DIRECTORY ${libDir} ${airDir})
  add_custom_command(OUTPUT ${lib}
    COMMAND xcrun -sdk macosx metal -c -fpreserve-invariance -I ${ZD_SHADER_DIR} ${A_SOURCE} -o ${air}
    COMMAND xcrun -sdk macosx metallib ${air} -o ${lib}
    DEPENDS ${A_SOURCE} ${A_HEADERS}
    COMMENT "Compiling shader ${A_NAME}.metal" VERBATIM)
  set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_FILES ${lib})
endfunction()
