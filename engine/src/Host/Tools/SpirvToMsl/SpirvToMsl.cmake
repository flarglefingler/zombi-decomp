# zd_spirv_to_msl (SpirvToMsl.c): SPIR-V to Metal Shading Language through SPIRV-Cross's C API, the middle step of the
# macOS shader chain (src/Host/Platform/MacOS/MetalShaders.cmake; docs/engine.md, Shaders). A build tool: it runs
# while the shaders build and is not shipped.
#
# SPIRV-Cross comes from Homebrew for now (`brew install spirv-cross`: its headers and static libraries). The caller
# (MetalShaders.cmake) has already checked that they exist and says which package is missing.
add_executable(zd_spirv_to_msl ${CMAKE_CURRENT_LIST_DIR}/SpirvToMsl.c)
target_include_directories(zd_spirv_to_msl PRIVATE ${ZD_SPIRV_CROSS_INCLUDE})
target_link_libraries(zd_spirv_to_msl PRIVATE ${ZD_SPIRV_CROSS_LIBS} c++)
