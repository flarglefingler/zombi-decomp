# zd_vulkan_spike (docs/after-finishing/vulkan-backend.md, section 5): the Vulkan backend's check tool, built only with
# -DZD_VULKAN=ON. A tool beside the build's others, not part of the game: it runs the backend's own pieces
# (Render/Vulkan) on the build's finished SPIR-V and, on Apple, draws through Metal as well to count the pixels that differ.
set(ZD_VULKAN_SPIKE_DIR ${CMAKE_CURRENT_LIST_DIR})
get_property(spikeEntries GLOBAL PROPERTY ZD_SPIKE_ENTRIES)
add_executable(zd_vulkan_spike EXCLUDE_FROM_ALL
  ${spikeEntries}
  ${ZD_VULKAN_SPIKE_DIR}/VulkanSpike.cpp
  ${ZD_VULKAN_SPIKE_DIR}/BackendChecks.cpp
  ${ZD_VULKAN_SPIKE_DIR}/FullScreenPass.cpp
  ${ZD_VULKAN_SPIKE_DIR}/PixelDifference.cpp)
target_link_libraries(zd_vulkan_spike PRIVATE zd_render_vulkan SDL3::SDL3-static)
if(APPLE)
  target_sources(zd_vulkan_spike PRIVATE ${ZD_VULKAN_SPIKE_DIR}/MetalReference.mm)
  set_source_files_properties(${ZD_VULKAN_SPIKE_DIR}/MetalReference.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(zd_vulkan_spike PRIVATE "-framework Metal" "-framework Foundation" "-framework QuartzCore"
                        "-framework AppKit" "-framework CoreGraphics")
else()
  target_sources(zd_vulkan_spike PRIVATE ${ZD_VULKAN_SPIKE_DIR}/MetalReferenceNone.cpp)
endif()
# The finished SPIR-V of the Vulkan chain (shaders/vulkan: each .spv with its .finish) and, for the Metal reference, the
# Metal libraries
add_dependencies(zd_vulkan_spike zd_vulkan_shaders zd_shaders)
