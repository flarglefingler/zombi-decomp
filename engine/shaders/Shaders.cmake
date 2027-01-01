# The shaders (docs/engine.md, Shaders; the plan is docs/after-finishing/shader-rewrite.md). Included by engine/CMakeLists.txt
# after the operating system's file (src/Host/Platform/MacOS.cmake), which gives the function this file calls to build a
# library on that platform: zd_platform_shader_library (an HLSL library to the platform's own format).
#
# Like the game, which compiles each .fx on its own, each file is its own library, shaders/<dir>/<name>.metallib in
# ZOMBI.app's Contents/Resources, so files can reuse entry-point names (GM_ps_Main, FW_vs_Main, ...). Every library is
# <dir>/<name>.hlsl, declared below with zd_shader_library; its headers are the .hlsli files.
set(ZD_SHADER_DIR ${CMAKE_SOURCE_DIR}/shaders)
file(GLOB_RECURSE ZD_SHADER_HLSL_SOURCES CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.hlsl)
file(GLOB_RECURSE ZD_SHADER_HLSL_HEADERS CONFIGURE_DEPENDS ${ZD_SHADER_DIR}/*.hlsli)

if(NOT COMMAND zd_platform_shader_library)
  message(FATAL_ERROR "No shader chain for this platform: its file under src/Host/Platform has to define "
          "zd_platform_shader_library (src/Host/Platform/README.md)")
endif()

set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_FILES)  # the .metallib of every library, for the zd_shaders target
set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_NAMES)
# One row per HLSL library, "<name>|<function:stage[:flag...]>,...": what the shader manifest of wave 8d is written from
# (the end of this file; shader-rewrite.md 3.3: per library and entry point the hashes and the tool versions).
set_property(GLOBAL PROPERTY ZD_SHADER_LIBRARY_TABLE)

# zd_shader_library(<name> [HALF] ENTRIES <function:stage[:flag...]>...)
#   HALF: the library's `half` is the 16-bit type (glslang's --hlsl-enable-16bit-types), as the Metal source it follows had it;
#   without it glslang compiles `half` and `min16float` as 32-bit float. glslang cannot yet read a Texture2D<min16float4>
#   under it (material/G0/basic_Rendering.hlsl keeps min16float and no HALF).
#   <name> is the path under shaders/ without the extension, as the renderer asks for it (fn("rabbids/basic", "GM_vs_Main"));
#   an entry is the function's name and its stage (vert, frag or comp) and, after a further colon, the flags the chain knows
#   (fetch: it reads the render target through a subpass input; noinvariant: a vertex stage's position is left as the
#   original Metal source had it, not invariant: the shadow maps', the shafts' and the lens flares' stages). Every entry
#   point of a library is listed: they are what the library holds. A vertex stage and the pixel stage it feeds meet by
#   location number, as in SPIR-V (core/utils.hlsl's vs_Copy writes the uv at location 0, which the pixel stages of the
#   full-screen passes read).
function(zd_shader_library name)
  cmake_parse_arguments(A "HALF" "" "ENTRIES" ${ARGN})
  set(source ${ZD_SHADER_DIR}/${name}.hlsl)
  if(NOT EXISTS ${source})
    message(FATAL_ERROR "zd_shader_library(${name}): ${source} does not exist")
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

# The libraries: the first six of the shader-rewrite plan's spike (the full-screen vertex stage, the lighting pass and its
# culling kernel, FIRe, the ground and BasicRabbids)
zd_shader_library(core/utils ENTRIES
  vs_Copy:vert ps_MulConst_Shaft:frag:fetch vs_Main_QuadStencil:vert vs_Main_GeomStencil:vert
  ps_Main_Null:frag)
zd_shader_library(lighting/deferredLight ENTRIES ps_Main_Lighting2D:frag)
zd_shader_library(zd/lighting/lightCulling ENTRIES cs_cull_lights:comp)
zd_shader_library(material/G0/basic_Rendering ENTRIES VS_FireBasicTex:vert VS_FireBasicTexUVGen:vert PS_FireBasicTex:frag)
zd_shader_library(material/basicOpaque ENTRIES GM_vs_Main:vert GM_ps_Main:frag)
zd_shader_library(rabbids/basic ENTRIES
  GM_vs_Main:vert GM_vs_Main_Skinning:vert GM_ps_Main:frag GM_ps_Main_AlphaTest:frag GM_ps_Main_AlphaTestDxt1:frag
  FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_ps_Main:frag)

# The full-screen and post-process passes. Every pixel stage here is fed by the full-screen triangle (core/utils's vs_Copy)
# except those of core/textureProjection, core/bink, refraction and the LDR bloom batch, which have their own vertex stages.
zd_shader_library(core/fog ENTRIES ps_Fog_Smog:frag)
zd_shader_library(core/textureProjection ENTRIES VS_TextureProjection:vert PS_TextureProjection_Deferred:frag)
zd_shader_library(core/bink ENTRIES VS_Bink:vert VS_BinkTexture:vert PS_Bink:frag PS_BootImage:frag)
zd_shader_library(postprocess/hdr_Rendering ENTRIES ps_FinalRendering:frag)
zd_shader_library(postprocess/postprocess_downscale ENTRIES PS_Downscale2x2:frag)
zd_shader_library(postprocess/postprocess_bloom ENTRIES PS_BloomBrightpass:frag)
zd_shader_library(postprocess/postprocess_utils ENTRIES PS_LogBlur:frag)
zd_shader_library(postprocess/postprocess_main HALF ENTRIES
  PS_DOF_FirstPass:frag PS_DOF_BorderPass:frag PS_DOF_BlurPass:frag PS_RemanenceCopy:frag
  PS_ComputeZoomBlur:frag PS_Main:frag PS_Main_ChromaticAberration:frag PS_EdgeSmooth:frag)
zd_shader_library(postprocess/LDRBloom_3DPass ENTRIES
  vs_RenderBloom3D:vert ps_RenderBloom3D:frag:fetch ps_LdrBloomComposite:frag:fetch vs_RenderMask:vert
  vs_RenderMask_Skinning:vert ps_RenderMask:frag)
zd_shader_library(postprocess/refraction_3DPass ENTRIES vs_Refraction:vert vs_Refraction_Particle:vert ps_Refraction:frag)
zd_shader_library(zd/core/border ENTRIES ps_Border:frag)
zd_shader_library(zd/core/display_view ENTRIES ps_DisplayView:frag)
zd_shader_library(zd/core/gamma ENTRIES ps_DisplayGamma:frag ps_DisplayViewport:frag ps_DisplayGammaViewport:frag)
if(ZD_VR)
  zd_shader_library(zd/core/hand_screen ENTRIES ps_HandScreen:frag ps_ScopeScreen:frag ps_MapScreen:frag ps_PadSheet:frag ps_PadTab:frag)
  zd_shader_library(zd/vr/overlay ENTRIES vs_Controller:vert ps_Controller:frag vs_Panel:vert ps_Panel:frag vs_Laser:vert
    ps_Laser:frag)
  zd_shader_library(zd/core/eye_resolve ENTRIES ps_EyeResolve:frag)
endif()
zd_shader_library(zd/core/gbufferDepth ENTRIES fs_gbuffer_depth:frag)
# The lighting: the shadow maps and the sun's mask, the shafts, the ambient occlusion, the environment maps' filtering and
# packing, the lens flares and their compute kernels. The quad pixel stages share core/utils.hlsl's vs_Copy.
zd_shader_library(lighting/shadowMap ENTRIES
  vs_Main_ShadowMapDB:vert:noinvariant vs_Main_ShadowMapDB_Skinning:vert:noinvariant
  vs_Main_ShadowMapDB_Mask:vert:noinvariant vs_Main_ShadowMapDB_Mask_Skinning:vert:noinvariant
  ps_Main_ShadowMapDB_Mask:frag zd_vs_ClearDepth:vert:noinvariant)
zd_shader_library(lighting/shadowFiltering ENTRIES ps_Main_SunShadow_FilteringMediumDB:frag
  ps_Main_SunLR_Shadow:frag ps_Main_SunLR_Edge:frag ps_Main_SunLR_Copy:frag ps_Main_SunLR_Refine:frag)
zd_shader_library(lighting/lightShaft ENTRIES vs_Main_Shaft:vert:noinvariant ps_Main_Shaft:frag ps_Main_ShaftBlur:frag)
zd_shader_library(lighting/ambientOcclusion ENTRIES
  ps_Main_ComputePosFromZ:frag ps_Main_AmbientOcclusion16:frag ps_Main_AmbientOcclBlur:frag
  ps_Main_AmbientOcclEdge:frag zd_ps_Main_AmbientResolve:frag)
zd_shader_library(lighting/environmentLight ENTRIES EnvFilterMainPS:frag EnvCopyMainPS:frag)
zd_shader_library(lighting/lensFlare ENTRIES VS_3D:vert:noinvariant VS_Main:vert:noinvariant PS_LensFlare_Render:frag PS_LensFlare_OcclQuery:frag)
zd_shader_library(zd/lighting/environmentLight ENTRIES fs_env_pack:frag)
zd_shader_library(zd/lighting/lensFlare ENTRIES cs_flare_visibility:comp cs_restore_lens_dirt:comp)

# The materials of the G-buffer side: the decals, the CCTV screens, the skies, the smog, the wounds' projector and the
# editor's picking and collision overlays. The decals' and the picking pass's pixel stages meet rabbids/basic.hlsl's
# GM_vs_Main by the one GBufferVertexOut of rabbids/basic.hlsli; the smog's pixel stage ps_2D shares core/utils.hlsl's vs_Copy.
zd_shader_library(material/crackDirt ENTRIES ps_CrackDirt_GBufferMonoPass:frag)
zd_shader_library(material/selfIllumOpaque ENTRIES VS_RenderSelfIllum:vert PS_RenderSelfIllum:frag)
zd_shader_library(material/skyMat ENTRIES vs_SkyMatMain:vert ps_SkyMatMain:frag)
zd_shader_library(rabbids/smog ENTRIES vs_3D:vert:noinvariant ps_3D:frag ps_2D:frag)
zd_shader_library(editor/picking_Rendering ENTRIES PS_Picking:frag)
zd_shader_library(zd/debug/collision ENTRIES vs_Collision:vert ps_Collision:frag)
zd_shader_library(material/ProjectorMaterial ENTRIES FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_ps_Main:frag)
# The forward materials: SplashRabbids (SfxMat: the meshes', the skinned meshes' and the particles' vertex stages, whose
# positions are invariant as basic.hlsl's are, and the spot shadow caster's, which is not), the GPU sprite packs, the trail's
# and the bus windows' vertex transparency, and STR's text quads (not invariant). Both stages of each pipeline are in the
# same library.
zd_shader_library(rabbids/SfxMat ENTRIES
  FW_vs_Main:vert FW_vs_Main_Skinning:vert FW_vs_Main_Particle:vert FW_ps_Main:frag FW_ps_OnlyRefract:frag
  BackBufferCopy_ps_Main:frag GM_ps_Main:frag ZOnly_vs_Main:vert:noinvariant ZOnly_ps_Main:frag)
zd_shader_library(material/GPUSprite ENTRIES FW_vs_Main:vert FW_ps_Main:frag)
zd_shader_library(material/vertexTransparency ENTRIES
  vs_Transparency_NoLighting:vert ps_Transparency_Vertex:frag vs_Transparency_Vertex:vert ps_Transparency_Vertex_Scene:frag
  vs_Transparency_NoLighting_Scene:vert)
zd_shader_library(material/str_text ENTRIES VS_STR:vert:noinvariant PS_STR:frag)

# The status overlay's text (Host/Overlay/TextRenderer.mm): ours, not the game's, so under zd/ like the other shaders of ours;
# its quads are drawn over the finished frame and meet no other shader's depth (not invariant).
zd_shader_library(zd/overlay/text ENTRIES vs_Text:vert:noinvariant ps_Text:frag)

# The shader manifest (wave 8d, docs/after-finishing/wave8-logging-parity.md 3.4): shaders/shaders.manifest beside the
# libraries, written once they are all built, from the table above and from what the platform's chain says of itself
# (ZD_SHADER_OUTPUT_DIR, ZD_SHADER_LIBRARY_EXTENSION, ZD_SHADER_GENERATED_EXTENSION, ZD_SHADER_TOOLS). The renderer's
# start-up check (src/Host/Render/ShaderManifest.h) compares the libraries it loads with it.
get_property(zdShaderLibraries GLOBAL PROPERTY ZD_SHADER_LIBRARY_FILES)
get_property(zdShaderTable GLOBAL PROPERTY ZD_SHADER_LIBRARY_TABLE)
set(ZD_SHADER_MANIFEST_TABLE ${CMAKE_BINARY_DIR}/shaders/library_table.txt)
set(ZD_SHADER_MANIFEST ${ZD_SHADER_OUTPUT_DIR}/shaders.manifest)
string(REPLACE ";" "\n" zdShaderTableText "${zdShaderTable}")
set(zdShaderTableText "${zdShaderTableText}\n")
set(zdShaderTableOld)
if(EXISTS ${ZD_SHADER_MANIFEST_TABLE})
  file(READ ${ZD_SHADER_MANIFEST_TABLE} zdShaderTableOld)
endif()
if(NOT zdShaderTableOld STREQUAL zdShaderTableText)  # not rewritten when it is the same: the manifest stays up to date
  file(WRITE ${ZD_SHADER_MANIFEST_TABLE} "${zdShaderTableText}")
endif()
add_custom_command(OUTPUT ${ZD_SHADER_MANIFEST}
  COMMAND ${CMAKE_COMMAND} -DTABLE=${ZD_SHADER_MANIFEST_TABLE} -DSHADER_DIR=${ZD_SHADER_DIR}
          -DWORK=${CMAKE_BINARY_DIR}/shaders/hlsl -DGENERATED_EXTENSION=${ZD_SHADER_GENERATED_EXTENSION}
          -DLIBRARY_DIR=${ZD_SHADER_OUTPUT_DIR} -DLIBRARY_EXTENSION=${ZD_SHADER_LIBRARY_EXTENSION}
          "-DTOOLS=${ZD_SHADER_TOOLS}" -DOUT=${ZD_SHADER_MANIFEST} -P ${ZD_SHADER_DIR}/WriteShaderManifest.cmake
  DEPENDS ${zdShaderLibraries} ${ZD_SHADER_HLSL_SOURCES} ${ZD_SHADER_HLSL_HEADERS} ${ZD_SHADER_MANIFEST_TABLE}
          ${ZD_SHADER_DIR}/WriteShaderManifest.cmake
  COMMENT "Writing the shader manifest" VERBATIM)
add_custom_target(zd_shaders ALL DEPENDS ${zdShaderLibraries} ${ZD_SHADER_MANIFEST}
  SOURCES ${ZD_SHADER_HLSL_SOURCES} ${ZD_SHADER_HLSL_HEADERS})
add_dependencies(ZOMBI zd_shaders)
