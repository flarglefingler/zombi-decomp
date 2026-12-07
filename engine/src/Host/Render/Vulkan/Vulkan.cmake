# The Vulkan backend's build (docs/after-finishing/vulkan-backend.md): the library zd_render_vulkan, built only with
# -DZD_VULKAN=ON (engine/CMakeLists.txt), the Vulkan headers and the Vulkan Memory Allocator it compiles against, and the
# Vulkan shader chain's finishing step (zd_spirv_finish, and shaders/vulkan/ in the build folder).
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

# ---- The Vulkan shader chain: glslang's SPIR-V, finished (Shader/SpirvFinish.h), into shaders/vulkan/ ----
# The Vulkan twin of the Metal chain's SPIR-V-to-MSL step. The SPIR-V is the very file the Metal chain compiled (vulkan-backend.md
# 3.6: "the Vulkan chain finishes the same files"), so the two backends cannot be built from different shaders: zd_spirv_finish
# reads build/shaders/hlsl/<library>/<entry>.spv, the Metal chain's intermediate (the macOS chain's last product per entry, its
# `.air`, is what the rule below waits for: a Windows or Linux chain, V7 of the plan, runs glslang itself and finishes its own
# output), and writes build/shaders/vulkan/<library>/<entry>.spv and <entry>.finish. The flags are the ones of Shaders.cmake's
# entries (`noinvariant`) and the HLSL's own (`//zd:sampler`); the one Vulkan-only fact, the subgroup size a kernel asks for,
# is in the list below until V7 moves the chain into Shaders.cmake as an entry flag.
include(${CMAKE_SOURCE_DIR}/src/Host/Tools/SpirvFinish/SpirvFinish.cmake)

# library:entry:lanes. cs_cull_lights ORs a ballot of 32 lights, one per lane, into a 32-bit mask (zd/lighting/lightCulling.hlsl)
set(ZD_VULKAN_SUBGROUP_ENTRIES "zd/lighting/lightCulling:cs_cull_lights:32")

set(ZD_VULKAN_SHADER_DIR ${CMAKE_BINARY_DIR}/shaders/vulkan)
get_property(zdVulkanShaderTable GLOBAL PROPERTY ZD_SHADER_LIBRARY_TABLE)
set(zdVulkanFinished)
foreach(row ${zdVulkanShaderTable})
  string(REPLACE "|" ";" rowParts "${row}")
  list(GET rowParts 0 libraryName)
  list(GET rowParts 1 entryText)
  string(REPLACE "," ";" entries "${entryText}")
  set(source ${ZD_SHADER_DIR}/${libraryName}.hlsl)
  set(samplerArgs --samplers ${source})
  foreach(header ${ZD_SHADER_HLSL_HEADERS})
    list(APPEND samplerArgs --samplers ${header})
  endforeach()
  set(rawDir ${CMAKE_BINARY_DIR}/shaders/hlsl/${libraryName})
  set(finishedDir ${ZD_VULKAN_SHADER_DIR}/${libraryName})
  file(MAKE_DIRECTORY ${finishedDir})
  foreach(entry ${entries})
    string(REPLACE ":" ";" parts ${entry})
    list(GET parts 0 function)
    set(flags)
    if("noinvariant" IN_LIST parts)
      list(APPEND flags --no-invariant)
    endif()
    foreach(subgroupEntry ${ZD_VULKAN_SUBGROUP_ENTRIES})
      string(REPLACE ":" ";" subgroupParts ${subgroupEntry})
      list(GET subgroupParts 0 subgroupLibrary)
      list(GET subgroupParts 1 subgroupFunction)
      list(GET subgroupParts 2 subgroupLanes)
      if(subgroupLibrary STREQUAL libraryName AND subgroupFunction STREQUAL function)
        list(APPEND flags --subgroup ${subgroupLanes})
      endif()
    endforeach()
    add_custom_command(OUTPUT ${finishedDir}/${function}.spv ${finishedDir}/${function}.finish
      COMMAND zd_spirv_finish ${rawDir}/${function}.spv ${finishedDir}/${function}.spv ${flags} ${samplerArgs}
      DEPENDS zd_spirv_finish ${rawDir}/${function}.air ${source} ${ZD_SHADER_HLSL_HEADERS}
      COMMENT "Finishing SPIR-V ${libraryName}:${function}" VERBATIM)
    list(APPEND zdVulkanFinished ${finishedDir}/${function}.spv ${finishedDir}/${function}.finish)
  endforeach()
endforeach()
add_custom_target(zd_vulkan_shaders ALL DEPENDS ${zdVulkanFinished})
