# The HLSL spike's build (ZD_HLSL_SPIKE, off by default; docs/after-finishing/shader-rewrite.md).
#
# A shader library whose source is shaders/hlsl/<name>.hlsl is built here instead of from shaders/<name>.metal:
#   glslangValidator   HLSL -> SPIR-V, one module per entry point (with the specialisation constants left open)
#   zd_spirv_to_msl    SPIR-V -> Metal Shading Language (tool/spirv_to_msl.c: SPIRV-Cross's C API)
#   xcrun metal        MSL -> AIR, with -fpreserve-invariance exactly as the hand-written shaders are built
#   xcrun metallib     AIR of every entry point -> shaders/<name>.metallib, the file the renderer already loads
# The generated MSL stays in the build folder; nothing generated is committed.
find_program(ZD_GLSLANG glslangValidator REQUIRED)
find_path(ZD_SPIRV_CROSS_INCLUDE spirv_cross_c.h PATH_SUFFIXES spirv_cross REQUIRED)
set(ZD_SPIRV_CROSS_LIBS)
foreach(part c msl hlsl cpp reflect glsl core)
  find_library(ZD_SPIRV_CROSS_${part} spirv-cross-${part} REQUIRED)
  list(APPEND ZD_SPIRV_CROSS_LIBS ${ZD_SPIRV_CROSS_${part}})
endforeach()
add_executable(zd_spirv_to_msl ${CMAKE_CURRENT_LIST_DIR}/tool/spirv_to_msl.c)
target_include_directories(zd_spirv_to_msl PRIVATE ${ZD_SPIRV_CROSS_INCLUDE})
target_link_libraries(zd_spirv_to_msl PRIVATE ${ZD_SPIRV_CROSS_LIBS} c++)

set(ZD_HLSL_DIR ${CMAKE_CURRENT_LIST_DIR})
file(GLOB ZD_HLSL_HEADERS CONFIGURE_DEPENDS ${ZD_HLSL_DIR}/include/*.hlsli)
set(ZD_HLSL_NAMES)  # the libraries built from HLSL; the .metal of the same name is skipped
set(ZD_HLSL_LIBS)

# zd_hlsl_library(<name> ENTRIES <function:stage[:flag...]>...)
#   flags: fetch (a subpass input is the target's own value: Metal framebuffer fetch), byname (the stage interface is
#   matched by member names, because the other stage of the pipeline is still a Metal shader)
function(zd_hlsl_library name)
  cmake_parse_arguments(A "" "" "ENTRIES" ${ARGN})
  set(source ${ZD_HLSL_DIR}/${name}.hlsl)
  set(work ${CMAKE_BINARY_DIR}/shaders/hlsl/${name})
  set(lib ${ZD_APP_RESOURCES}/shaders/${name}.metallib)
  file(MAKE_DIRECTORY ${work})
  get_filename_component(libDir ${lib} DIRECTORY)
  file(MAKE_DIRECTORY ${libDir})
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
    set(samplerArgs --samplers ${source})
    foreach(header ${ZD_HLSL_HEADERS})
      list(APPEND samplerArgs --samplers ${header})
    endforeach()
    add_custom_command(OUTPUT ${work}/${function}.air
      COMMAND ${ZD_GLSLANG} --quiet -D -V --target-env vulkan1.1 -e ${function} -S ${stage} -I${ZD_HLSL_DIR}
              -o ${work}/${function}.spv ${source}
      COMMAND zd_spirv_to_msl ${work}/${function}.spv ${work}/${function}.metal ${flags} ${samplerArgs}
      COMMAND xcrun -sdk macosx metal -c -fpreserve-invariance ${work}/${function}.metal -o ${work}/${function}.air
      DEPENDS ${source} ${ZD_HLSL_HEADERS} zd_spirv_to_msl
      COMMENT "Compiling HLSL shader ${name}:${function}" VERBATIM)
    list(APPEND airs ${work}/${function}.air)
  endforeach()
  add_custom_command(OUTPUT ${lib}
    COMMAND xcrun -sdk macosx metallib ${airs} -o ${lib}
    DEPENDS ${airs}
    COMMENT "Linking shader library ${name} (HLSL)" VERBATIM)
  set(ZD_HLSL_NAMES ${ZD_HLSL_NAMES} ${name} PARENT_SCOPE)
  set(ZD_HLSL_LIBS ${ZD_HLSL_LIBS} ${lib} PARENT_SCOPE)
endfunction()

# The spike's libraries. Their .metal files are untouched; with the switch off they are what gets built.
zd_hlsl_library(core/utils ENTRIES
  vs_Copy:vert:byname ps_MulConst_Shaft:frag:fetch:byname vs_Main_QuadStencil:vert vs_Main_GeomStencil:vert
  ps_Main_Null:frag)
zd_hlsl_library(lighting/deferredLight ENTRIES ps_Main_Lighting2D:frag:byname)
zd_hlsl_library(zd/lighting/lightCulling ENTRIES cs_cull_lights:comp)
zd_hlsl_library(material/G0/basic_Rendering ENTRIES VS_FireBasicTex:vert VS_FireBasicTexUVGen:vert PS_FireBasicTex:frag)
zd_hlsl_library(material/basicOpaque ENTRIES GM_vs_Main:vert GM_ps_Main:frag)
zd_hlsl_library(rabbids/basic ENTRIES
  GM_vs_Main:vert:byname GM_vs_Main_Skinning:vert:byname GM_ps_Main:frag:byname GM_ps_Main_AlphaTest:frag:byname
  FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_ps_Main:frag)
