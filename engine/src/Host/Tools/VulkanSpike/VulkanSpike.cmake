# zd_vulkan_spike (docs/after-finishing/vulkan-backend.md, section 5): the Vulkan spike, built only with -DZD_VULKAN=ON.
# A tool beside the build's others, not part of the game: it draws through Vulkan, and on Apple through Metal as well, to
# measure how far the two are apart.
set(ZD_VULKAN_SPIKE_DIR ${CMAKE_CURRENT_LIST_DIR})
add_executable(zd_vulkan_spike
  ${ZD_VULKAN_SPIKE_DIR}/VulkanSpike.cpp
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
# The pass the spike draws is in the shaders' build products (the SPIR-V beside each library's generated source)
add_dependencies(zd_vulkan_spike zd_shaders)
