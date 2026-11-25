# The shaders (docs/engine.md, Shaders; the plan is docs/after-finishing/shader-rewrite.md). Included by engine/CMakeLists.txt
# after the operating system's file (src/Host/Platform/MacOS.cmake), which gives the two functions this file calls to build
# a library on that platform: zd_platform_shader_library (HLSL) and zd_platform_metal_source_library (a .metal file).
#
# Like the game, which compiles each .fx on its own, each file is its own library, shaders/<dir>/<name>.metallib in
# ZOMBI.app's Contents/Resources, so files can reuse entry-point names (GM_ps_Main, FW_vs_Main, ...). Two kinds of
# source exist during the move from Metal to HLSL (shader-rewrite.md 3.5), and a library is one or the other, never both:
#   <dir>/<name>.hlsl   an HLSL library, declared below with zd_shader_library (its headers are the .hlsli files)
#   <dir>/<name>.metal  a hand-written Metal library (its headers are the .h files): every .metal file is built as found
# The .metal of a library is deleted in the step that adds its .hlsl.
set(ZD_SHADER_DIR ${CMAKE_SOURCE_DIR}/shaders)
file(GLOB_RECURSE ZD_SHADER_HLSL_SOURCES CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.hlsl)
file(GLOB_RECURSE ZD_SHADER_HLSL_HEADERS CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.hlsli)
file(GLOB_RECURSE ZD_SHADER_METAL_SOURCES CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.metal)
file(GLOB_RECURSE ZD_SHADER_METAL_HEADERS CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.h)

if(NOT COMMAND zd_platform_shader_library)
  message(FATAL_ERROR "No shader chain for this platform: its file under src/Host/Platform has to define "
          "zd_platform_shader_library and zd_platform_metal_source_library (src/Host/Platform/README.md)")
endif()

set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_FILES)  # the .metallib of every library, for the zd_shaders target
set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_NAMES)
# One row per HLSL library, "<name>|<function:stage[:flag...]>,...": what the shader manifest of wave 8d would be written
# from (shader-rewrite.md 3.3: per library and entry point the hash of the source and the tool versions). Nothing reads it yet.
set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_TABLE)

# zd_shader_library(<name> [HALF] ENTRIES <function:stage[:flag...]>...)
#   HALF: the library's `half` is the 16-bit type (glslang's --hlsl-enable-16bit-types), as the Metal source it follows had it;
#   without it glslang compiles `half` and `min16float` as 32-bit float. glslang cannot yet read a Texture2D<min16float4>
#   under it (material/G0/basic_Rendering.hlsl keeps min16float and no HALF).
#   <name> is the path under shaders/ without the extension, as the renderer asks for it (fn("rabbids/basic", "GM_vs_Main"));
#   an entry is the function's name and its stage (vert, frag or comp) and, after a further colon, the flags the chain knows
#   (fetch: it reads the render target through a subpass input; byname: its stage interface is matched by member names with
#   a Metal stage; noinvariant: a vertex stage's position is left as the original Metal source had it, not invariant:
#   the shadow maps', the shafts' and the lens flares' stages). Every entry point of a library is listed: they are what the library holds.
function(zd_shader_library name)
  cmake_parse_arguments(A "HALF" "" "ENTRIES" ${ARGN})
  set(source ${ZD_SHADER_DIR}/${name}.hlsl)
  if(NOT EXISTS ${source})
    message(FATAL_ERROR "zd_shader_library(${name}): ${source} does not exist")
  endif()
  if(EXISTS ${ZD_SHADER_DIR}/${name}.metal)
    message(FATAL_ERROR "zd_shader_library(${name}): ${name}.metal exists too; a library has one source, delete the .metal")
  endif()
  set(half)
  if(A_HALF)
    set(half HALF)
  endif()
  zd_platform_shader_library(NAME ${name} SOURCE ${source} HEADERS ${ZD_SHADER_HLSL_HEADERS} ${half} ENTRIES ${A_ENTRIES})
  list(JOIN A_ENTRIES "," entries)
  set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_NAMES ${name})
  set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_TABLE "${name}|${entries}")
endfunction()

# The HLSL libraries (the first six of the shader-rewrite plan, then step 2's; each of the later steps adds its own here)
zd_shader_library(core/utils ENTRIES
  vs_Copy:vert:byname ps_MulConst_Shaft:frag:fetch:byname vs_Main_QuadStencil:vert vs_Main_GeomStencil:vert
  ps_Main_Null:frag)
zd_shader_library(lighting/deferredLight ENTRIES ps_Main_Lighting2D:frag:byname)
zd_shader_library(zd/lighting/lightCulling ENTRIES cs_cull_lights:comp)
zd_shader_library(material/G0/basic_Rendering ENTRIES VS_FireBasicTex:vert VS_FireBasicTexUVGen:vert PS_FireBasicTex:frag)
zd_shader_library(material/basicOpaque ENTRIES GM_vs_Main:vert GM_ps_Main:frag)
zd_shader_library(rabbids/basic ENTRIES
  GM_vs_Main:vert GM_vs_Main_Skinning:vert GM_ps_Main:frag GM_ps_Main_AlphaTest:frag
  FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_ps_Main:frag)

# Step 2 of the plan: the full-screen and post-process passes. Every pixel stage that the full-screen triangle (core/utils's
# vs_Copy) feeds is `byname` while a library of the pipeline may still be Metal; the libraries that hold both stages of a pipeline
# need nothing.
zd_shader_library(core/fog ENTRIES ps_Fog_Smog:frag:byname)
zd_shader_library(core/textureProjection ENTRIES VS_TextureProjection:vert PS_TextureProjection_Deferred:frag)
zd_shader_library(core/bink ENTRIES VS_Bink:vert VS_BinkTexture:vert PS_Bink:frag PS_BootImage:frag)
zd_shader_library(postprocess/hdr_Rendering ENTRIES ps_FinalRendering:frag:byname)
zd_shader_library(postprocess/postprocess_downscale ENTRIES PS_Downscale2x2:frag:byname)
zd_shader_library(postprocess/postprocess_bloom ENTRIES PS_BloomBrightpass:frag:byname)
zd_shader_library(postprocess/postprocess_utils ENTRIES PS_LogBlur:frag:byname)
zd_shader_library(postprocess/postprocess_main HALF ENTRIES
  PS_DOF_FirstPass:frag:byname PS_DOF_BorderPass:frag:byname PS_DOF_BlurPass:frag:byname PS_RemanenceCopy:frag:byname
  PS_ComputeZoomBlur:frag:byname PS_Main:frag:byname PS_Main_ChromaticAberration:frag:byname PS_EdgeSmooth:frag:byname)
zd_shader_library(postprocess/LDRBloom_3DPass ENTRIES
  vs_RenderBloom3D:vert ps_RenderBloom3D:frag:fetch ps_LdrBloomComposite:frag:fetch:byname vs_RenderMask:vert
  vs_RenderMask_Skinning:vert ps_RenderMask:frag)
zd_shader_library(postprocess/refraction_3DPass ENTRIES vs_Refraction:vert vs_Refraction_Particle:vert ps_Refraction:frag)
zd_shader_library(zd/core/border ENTRIES ps_Border:frag:byname)
zd_shader_library(zd/core/display_view ENTRIES ps_DisplayView:frag:byname)
zd_shader_library(zd/core/gamma ENTRIES ps_DisplayGamma:frag:byname ps_DisplayViewport:frag:byname)
zd_shader_library(zd/core/gbufferDepth ENTRIES fs_gbuffer_depth:frag:byname)
# Step 3 of the plan, the lighting: the shadow maps and the sun's mask, the shafts, the ambient occlusion, the
# environment maps' filtering and packing, the lens flares and their compute kernels. The quad pixel stages share
# core/utils.hlsl's vs_Copy, which is still matched by member name (byname).
zd_shader_library(lighting/shadowMap ENTRIES
  vs_Main_ShadowMapDB:vert:noinvariant vs_Main_ShadowMapDB_Skinning:vert:noinvariant
  vs_Main_ShadowMapDB_Mask:vert:noinvariant vs_Main_ShadowMapDB_Mask_Skinning:vert:noinvariant
  ps_Main_ShadowMapDB_Mask:frag zd_vs_ClearDepth:vert:noinvariant)
zd_shader_library(lighting/shadowFiltering ENTRIES ps_Main_SunShadow_FilteringMediumDB:frag:byname)
zd_shader_library(lighting/lightShaft ENTRIES vs_Main_Shaft:vert:noinvariant ps_Main_Shaft:frag ps_Main_ShaftBlur:frag:byname)
zd_shader_library(lighting/ambientOcclusion ENTRIES
  ps_Main_ComputePosFromZ:frag:byname ps_Main_AmbientOcclusion16:frag:byname ps_Main_AmbientOcclBlur:frag:byname
  ps_Main_AmbientOcclEdge:frag:byname zd_ps_Main_AmbientResolve:frag:byname)
zd_shader_library(lighting/environmentLight ENTRIES EnvFilterMainPS:frag:byname EnvCopyMainPS:frag:byname)
zd_shader_library(lighting/lensFlare ENTRIES VS_3D:vert:noinvariant VS_Main:vert:noinvariant PS_LensFlare_Render:frag PS_LensFlare_OcclQuery:frag)
zd_shader_library(zd/lighting/environmentLight ENTRIES fs_env_pack:frag:byname)
zd_shader_library(zd/lighting/lensFlare ENTRIES cs_flare_visibility:comp cs_restore_lens_dirt:comp)

# Step 4 of the plan, the materials of the G-buffer side: the decals, the CCTV screens, the skies, the smog, the wounds'
# projector and the editor's picking and collision overlays. The decals' and the picking pass's pixel stages meet
# rabbids/basic.hlsl's GM_vs_Main by the one GBufferVertexOut of rabbids/basic.hlsli (nothing is matched by name there any
# more); the smog's pixel stage ps_2D shares core/utils.hlsl's vs_Copy, which is still matched by member name (byname).
zd_shader_library(material/crackDirt ENTRIES ps_CrackDirt_GBufferMonoPass:frag)
zd_shader_library(material/selfIllumOpaque ENTRIES VS_RenderSelfIllum:vert PS_RenderSelfIllum:frag)
zd_shader_library(material/skyMat ENTRIES vs_SkyMatMain:vert ps_SkyMatMain:frag)
zd_shader_library(rabbids/smog ENTRIES vs_3D:vert:noinvariant ps_3D:frag ps_2D:frag:byname)
zd_shader_library(editor/picking_Rendering ENTRIES PS_Picking:frag)
zd_shader_library(zd/debug/collision ENTRIES vs_Collision:vert ps_Collision:frag)
zd_shader_library(material/ProjectorMaterial ENTRIES FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_ps_Main:frag)
# Step 5 of the plan, the forward materials: SplashRabbids (SfxMat: the meshes', the skinned meshes' and the particles' vertex
# stages, whose positions are invariant as basic.hlsl's are, and the spot shadow caster's, which is not), the GPU sprite
# packs, the trail's and the bus windows' vertex transparency, and STR's text quads (not invariant). Both stages of each
# pipeline are in the same library, so none is `byname`.
zd_shader_library(rabbids/SfxMat ENTRIES
  FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_vs_Main_Particle:vert FW_ps_Main:frag FW_ps_OnlyRefract:frag
  BackBufferCopy_ps_Main:frag GM_ps_Main:frag ZOnly_vs_Main:vert:noinvariant ZOnly_ps_Main:frag)
zd_shader_library(material/GPUSprite ENTRIES FW_vs_Main:vert FW_ps_Main:frag)
zd_shader_library(material/vertexTransparency ENTRIES
  vs_Transparency_NoLighting:vert ps_Transparency_Vertex:frag vs_Transparency_Vertex:vert ps_Transparency_Vertex_Scene:frag
  vs_Transparency_NoLighting_Scene:vert)
zd_shader_library(material/str_text ENTRIES VS_STR:vert:noinvariant PS_STR:frag)

# The Metal libraries not yet moved
foreach(source ${ZD_SHADER_METAL_SOURCES})
  file(RELATIVE_PATH name ${ZD_SHADER_DIR} ${source})
  string(REGEX REPLACE "\\.metal$" "" name ${name})
  zd_platform_metal_source_library(NAME ${name} SOURCE ${source} HEADERS ${ZD_SHADER_METAL_HEADERS})
endforeach()

get_property(zdShaderLibraries GLOBAL PROPERTY ZD_SHADER_LIBRARY_FILES)
add_custom_target(zd_shaders ALL DEPENDS ${zdShaderLibraries}
  SOURCES ${ZD_SHADER_HLSL_SOURCES} ${ZD_SHADER_HLSL_HEADERS} ${ZD_SHADER_METAL_SOURCES} ${ZD_SHADER_METAL_HEADERS})
add_dependencies(ZOMBI zd_shaders)
