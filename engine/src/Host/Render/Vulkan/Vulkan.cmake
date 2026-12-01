# The Vulkan backend's build (docs/after-finishing/vulkan-backend.md): the library zd_render_vulkan, built only with
# -DZD_VULKAN=ON (engine/CMakeLists.txt), and the Vulkan headers it compiles against.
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

add_library(zd_render_vulkan STATIC
  ${CMAKE_CURRENT_LIST_DIR}/FunctionTable.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Context.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Memory.cpp
  ${CMAKE_CURRENT_LIST_DIR}/SpirvModule.cpp
  ${CMAKE_CURRENT_LIST_DIR}/Swapchain.cpp)
# The entry points are loaded by name, so the headers declare no prototypes (VK_NO_PROTOTYPES in FunctionTable.h)
target_include_directories(zd_render_vulkan PUBLIC ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/Host)
target_include_directories(zd_render_vulkan SYSTEM PUBLIC ${zdVulkanInclude})
# Vulkan's structures are written `{VK_STRUCTURE_TYPE_...}` with the rest zero: -Wextra's missing-field-initializers warns on every one
target_compile_options(zd_render_vulkan PUBLIC -Wno-missing-field-initializers)
