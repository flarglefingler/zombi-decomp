# zd_spirv_finish (SpirvFinish.cpp): the finishing step of the Vulkan shader chain (Render/Vulkan/Vulkan.cmake runs it on every
# entry point glslang compiles), built only with -DZD_VULKAN=ON. A build tool, not shipped. It reads and writes SPIR-V
# with the backend's own readers (Render/Vulkan/Shader), so it needs no SPIRV-Tools, no SPIRV-Cross and no Vulkan driver.
add_executable(zd_spirv_finish
  ${CMAKE_CURRENT_LIST_DIR}/SpirvFinish.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Render/Vulkan/Shader/BakedSampler.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Render/Vulkan/Shader/SpirvFinish.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Render/Vulkan/Shader/SpirvModule.cpp
  ${CMAKE_SOURCE_DIR}/src/Host/Render/Vulkan/Shader/SpirvReflection.cpp)
target_include_directories(zd_spirv_finish PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_SOURCE_DIR}/src/Host)
