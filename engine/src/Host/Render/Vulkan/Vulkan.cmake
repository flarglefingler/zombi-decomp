# The Vulkan backend's build (docs/after-finishing/vulkan-backend.md): the library zd_render_vulkan, built only with
# -DZD_VULKAN=ON (engine/CMakeLists.txt), the Vulkan headers and the Vulkan Memory Allocator it compiles against, and the
# Vulkan shader chain's finishing step (zd_spirv_finish, and the application shader directory).
#
# Nothing here links the Vulkan loader: the entry points come through SDL3's vkGetInstanceProcAddr (Render/Vulkan/FunctionTable.h), so a
# build needs only the headers. Where they come from, in this order:
#   1. -DZD_VULKAN_HEADERS=<folder that holds vulkan/vulkan.h>, if given;
#   2. the system's (Homebrew's `vulkan-headers` on this Mac, the Vulkan SDK or the distribution's package elsewhere);
#   3. Khronos's Vulkan-Headers at a pinned release, fetched into the build folder like SDL3 is (the way for a Windows or
#      Linux build that has no SDK). Not exercised on this machine (3.2 of the doc).
set(ZD_VULKAN_HEADERS "" CACHE PATH "A folder holding vulkan/vulkan.h (empty: the system's, else a pinned download)")
if(ZD_VULKAN_HEADERS)
  set(zdVulkanInclude ${ZD_VULKAN_HEADERS})
else()
  find_path(zdVulkanInclude vulkan/vulkan.h)
  if(NOT zdVulkanInclude)
    include(FetchContent)
    set(ZD_VULKAN_HEADERS_VERSION 1.4.363)
    FetchContent_Declare(VulkanHeaders
      URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/v${ZD_VULKAN_HEADERS_VERSION}.tar.gz
      SYSTEM)
    FetchContent_MakeAvailable(VulkanHeaders)
    set(zdVulkanInclude ${vulkanheaders_SOURCE_DIR}/include)
  endif()
endif()
message(STATUS "Vulkan headers: ${zdVulkanInclude}")

# The Vulkan Memory Allocator (VMA, one MIT header; docs/after-finishing/vulkan-backend.md, 3.2): a pinned release fetched into the
# build folder like SDL3 is (Platform/Sdl3.cmake). Pin, 2026-12-07: v3.5.0 (GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator,
# released 2026-10-26), the release tarball's SHA-256 below, computed from the download. A local copy of the same release can
# stand in: -DFETCHCONTENT_SOURCE_DIR_VULKANMEMORYALLOCATOR=<its folder>.
include(FetchContent)
set(ZD_VMA_VERSION 3.5.0)
FetchContent_Declare(VulkanMemoryAllocator
  URL https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/archive/refs/tags/v${ZD_VMA_VERSION}.tar.gz
  URL_HASH SHA256=c5f3db848fca9cb9726b41f256cc3007773321fa92a86d1e0902e66474e8a9e3
  SOURCE_SUBDIR none  # the header only: its own CMake project (samples, tests) is not added
  SYSTEM)
FetchContent_MakeAvailable(VulkanMemoryAllocator)
set(zdVmaInclude ${vulkanmemoryallocator_SOURCE_DIR}/include)
message(STATUS "Vulkan Memory Allocator: ${zdVmaInclude} (v${ZD_VMA_VERSION})")

set(zdVulkanDir ${CMAKE_CURRENT_LIST_DIR})
add_library(zd_render_vulkan STATIC
  ${zdVulkanDir}/FunctionTable.cpp
  ${zdVulkanDir}/Context.cpp
  ${zdVulkanDir}/Swapchain.cpp
  ${zdVulkanDir}/Memory/Allocator.cpp
  ${zdVulkanDir}/Memory/StagingBuffer.cpp
  ${zdVulkanDir}/Memory/ConstantRing.cpp
  ${zdVulkanDir}/Sync/StateTracker.cpp
  ${zdVulkanDir}/Frame/Frames.cpp
  ${zdVulkanDir}/Frame/Uploader.cpp
  ${zdVulkanDir}/Shader/BakedSampler.cpp
  ${zdVulkanDir}/Shader/SpirvModule.cpp
  ${zdVulkanDir}/Shader/SpirvReflection.cpp
  ${zdVulkanDir}/Shader/SpirvFinish.cpp
  ${zdVulkanDir}/Shader/ShaderLibrary.cpp
  ${zdVulkanDir}/Descriptor/SamplerCache.cpp
  ${zdVulkanDir}/Descriptor/PipelineLayouts.cpp
  ${zdVulkanDir}/Descriptor/DescriptorAllocator.cpp
  ${zdVulkanDir}/Pipeline/PipelineCache.cpp
  ${zdVulkanDir}/Pipeline/DynamicState.cpp
  ${zdVulkanDir}/Pipeline/PipelineBuilder.cpp)
# VMA is a header-only library whose implementation is compiled once, in Memory/Allocator.cpp, and which is not ours to warn about
target_include_directories(zd_render_vulkan SYSTEM PRIVATE ${zdVmaInclude})
# The entry points are loaded by name, so the headers declare no prototypes (VK_NO_PROTOTYPES in FunctionTable.h)
target_include_directories(zd_render_vulkan PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/Host)
target_include_directories(zd_render_vulkan SYSTEM PUBLIC ${zdVulkanInclude})
# Vulkan's structures are written `{VK_STRUCTURE_TYPE_...}` with the rest zero: -Wextra's missing-field-initializers warns on every one
target_compile_options(zd_render_vulkan PUBLIC -Wno-missing-field-initializers)

target_compile_definitions(zd_render PUBLIC ZD_USE_VULKAN)
target_link_libraries(zd_render PRIVATE zd_render_vulkan SDL3::SDL3-static)
find_program(ZD_GLSLANG NAMES glslangValidator glslang REQUIRED)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(CMAKE_CROSSCOMPILING)
  set(ZD_HOST_FINISH "" CACHE FILEPATH "Native zd_spirv_finish executable from a host build")
  if(NOT ZD_HOST_FINISH)
    find_program(zdHostCxx NAMES c++ clang++ g++ REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    set(ZD_HOST_FINISH ${CMAKE_BINARY_DIR}/host-tools/native-finish)
    file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/host-tools)
    set(hostSources ${CMAKE_SOURCE_DIR}/src/Host/Tools/SpirvFinish/SpirvFinish.cpp
      ${zdVulkanDir}/Shader/BakedSampler.cpp ${zdVulkanDir}/Shader/SpirvFinish.cpp
      ${zdVulkanDir}/Shader/SpirvModule.cpp ${zdVulkanDir}/Shader/SpirvReflection.cpp)
    add_custom_command(OUTPUT ${ZD_HOST_FINISH}
      COMMAND ${zdHostCxx} -std=c++20 -I${CMAKE_SOURCE_DIR}/src -I${CMAKE_SOURCE_DIR}/src/Host
        ${hostSources} -o ${ZD_HOST_FINISH}
      DEPENDS ${hostSources} ${zdVulkanDir}/Shader/BakedSampler.h ${zdVulkanDir}/Shader/SpirvFinish.h
        ${zdVulkanDir}/Shader/SpirvModule.h ${zdVulkanDir}/Shader/SpirvReflection.h VERBATIM)
    add_custom_target(zd_host_finish DEPENDS ${ZD_HOST_FINISH})
  elseif(NOT EXISTS "${ZD_HOST_FINISH}")
    message(FATAL_ERROR "Cross builds require -DZD_HOST_FINISH=/path/to/native/zd_spirv_finish")
  endif()
  add_executable(zd_spirv_finish IMPORTED)
  set_target_properties(zd_spirv_finish PROPERTIES IMPORTED_LOCATION "${ZD_HOST_FINISH}")
  if(TARGET zd_host_finish)
    add_dependencies(zd_spirv_finish zd_host_finish)
  endif()
else()
  include(${CMAKE_SOURCE_DIR}/src/Host/Tools/SpirvFinish/SpirvFinish.cmake)
endif()
set(ZD_SHADER_OUTPUT_DIR ${ZD_PACKAGE_RESOURCES}/shaders)
set(ZD_VULKAN_SHADER_DIR ${ZD_SHADER_OUTPUT_DIR})
set(ZD_SHADER_LIBRARY_EXTENSION .index)
set(ZD_SHADER_GENERATED_EXTENSION .spv)
execute_process(COMMAND ${ZD_GLSLANG} --version OUTPUT_VARIABLE version)
string(REGEX MATCH "[^\n\r]+" version "${version}")
set(ZD_SHADER_TOOLS "glslang ${version}|zd_spirv_finish 1")
function(zd_platform_shader_library)
  cmake_parse_arguments(A "HALF" "NAME;SOURCE" "HEADERS;ENTRIES" ${ARGN})
  set(raw ${CMAKE_BINARY_DIR}/shaders/hlsl/${A_NAME})
  set(out ${ZD_SHADER_OUTPUT_DIR}/${A_NAME})
  file(MAKE_DIRECTORY ${raw} ${out})
  set(samplers --samplers ${A_SOURCE})
  foreach(header IN LISTS A_HEADERS)
    list(APPEND samplers --samplers ${header})
  endforeach()
  set(files)
  foreach(entry IN LISTS A_ENTRIES)
    string(REPLACE ":" ";" parts ${entry})
    list(GET parts 0 name)
    list(GET parts 1 stage)
    set(flags)
    if("noinvariant" IN_LIST parts)
      list(APPEND flags --no-invariant)
    endif()
    # Keep half as float so shaderFloat16 is optional on older GPUs.
    add_custom_command(OUTPUT ${out}/${name}.spv ${out}/${name}.finish ${raw}/${name}.spv
      COMMAND ${ZD_GLSLANG} --quiet -D -DZD_VULKAN=1 -V --target-env vulkan1.1 -e ${name} -S ${stage}
              -I${ZD_SHADER_DIR} ${A_SOURCE} -o ${raw}/${name}.spv
      COMMAND zd_spirv_finish ${raw}/${name}.spv ${out}/${name}.spv ${flags} ${samplers}
      DEPENDS zd_spirv_finish ${A_SOURCE} ${A_HEADERS} VERBATIM)
    list(APPEND files ${out}/${name}.spv ${out}/${name}.finish)
    # The stand-alone spike measures the original input attachments and ballot,
    # even when the game uses the portable alternatives.
    if("fetch" IN_LIST parts OR name STREQUAL "cs_cull_lights")
      set(spike ${CMAKE_BINARY_DIR}/shaders/vulkan/${A_NAME})
      file(MAKE_DIRECTORY ${spike})
      if(name STREQUAL "cs_cull_lights")
        list(APPEND flags --subgroup 32)
      endif()
      add_custom_command(OUTPUT ${spike}/${name}.spv ${spike}/${name}.finish
        COMMAND ${ZD_GLSLANG} --quiet -D -V --target-env vulkan1.1 -e ${name} -S ${stage}
                -I${ZD_SHADER_DIR} ${A_SOURCE} -o ${raw}/${name}.spike.spv
        COMMAND zd_spirv_finish ${raw}/${name}.spike.spv ${spike}/${name}.spv ${flags} ${samplers}
        DEPENDS zd_spirv_finish ${A_SOURCE} ${A_HEADERS} VERBATIM)
      set_property(GLOBAL APPEND PROPERTY ZD_SPIKE_ENTRIES ${spike}/${name}.spv)
    endif()
  endforeach()
  add_custom_command(OUTPUT ${out}.index
    COMMAND ${Python3_EXECUTABLE} ${zdVulkanDir}/Shader/Index.py ${out}.index ${files}
    DEPENDS ${files} ${zdVulkanDir}/Shader/Index.py VERBATIM)
  set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_FILES ${out}.index)
endfunction()
add_custom_target(zd_vulkan_shaders)
add_dependencies(zd_vulkan_shaders zd_shaders)

# Compile the same pass bodies on all platforms. The generated files are private
# to zd_render and never enter a Metal build.
set(passDir ${CMAKE_BINARY_DIR}/passes)
set(passSource ${zdVulkanDir}/../Metal)
set(passNames Device Renderer Forward FinalShading FrameBuffers Lights Particles PostEffects PostProcessing
              Projectors Resources Shadows UserInterface VisualItems AmbientOcclusionBloom Debug)
if(ZD_VR)
  list(APPEND passNames EyeViews)
endif()
set(passInputs RendererImpl.h GpuFormats.h PixelFormatMetal.h)
file(MAKE_DIRECTORY ${passDir}/Render/Metal)
foreach(name IN LISTS passNames)
  list(APPEND passInputs ${name}.mm)
  target_sources(zd_render PRIVATE ${passDir}/Render/Metal/${name}.cpp)
endforeach()
foreach(file IN LISTS passInputs)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${passSource}/${file})
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${zdVulkanDir}/Passes/Translate.py)
execute_process(COMMAND ${Python3_EXECUTABLE} ${zdVulkanDir}/Passes/Translate.py
  ${passSource} ${passDir}/Render/Metal ${passInputs} COMMAND_ERROR_IS_FATAL ANY)
target_include_directories(zd_render BEFORE PRIVATE ${passDir})
target_sources(zd_render PRIVATE
  ${zdVulkanDir}/Passes/Draw.cpp
  ${zdVulkanDir}/Passes/Offscreen.cpp
  ${zdVulkanDir}/Passes/Overlay.cpp
  ${zdVulkanDir}/Passes/Presentation.cpp
  ${zdVulkanDir}/Passes/Resources.cpp
  ${zdVulkanDir}/Passes/Transfer.cpp)
target_link_libraries(zd_render PRIVATE zd_overlay)
