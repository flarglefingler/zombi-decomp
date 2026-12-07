# The shader chain of a Windows or Linux build while no renderer backend of its own exists (docs/after-finishing/windows-linux-port.md):
# engine/shaders/Shaders.cmake calls zd_platform_shader_library for every HLSL library and writes the shader manifest
# from what it made, so a platform without a chain would not configure. This one makes an empty placeholder file per library
# and per entry point and compiles nothing, so the build, the manifest and the package layout work as they will with
# the Vulkan chain (SPIR-V from glslang and the finishing step, Platform/README.md, vulkan-backend.md 3.6).
# It is defined only when no other file has defined the function, so the Vulkan chain, included before this one, wins.
# Ours, not the game's; unverified beyond a configure and a build on the mingw-w64 toolchain.
#
# Defines what Shaders.cmake reads of a chain: ZD_SHADER_OUTPUT_DIR, ZD_SHADER_LIBRARY_EXTENSION,
# ZD_SHADER_GENERATED_EXTENSION, ZD_SHADER_TOOLS, the global property ZD_SHADER_LIBRARY_FILES and the function itself.
if(NOT COMMAND zd_platform_shader_library)
  message(STATUS "Shader chain: none yet for this platform (placeholders only; the Vulkan backend brings the SPIR-V chain)")
  set(ZD_SHADER_OUTPUT_DIR ${ZD_PACKAGE_RESOURCES}/shaders)
  set(ZD_SHADER_LIBRARY_EXTENSION .placeholder)
  set(ZD_SHADER_GENERATED_EXTENSION .placeholder)
  set(ZD_SHADER_TOOLS "none 0")

  # zd_platform_shader_library(NAME <name> SOURCE <file.hlsl> HEADERS <.hlsli files> [HALF] ENTRIES <function:stage[:flag...]>...)
  function(zd_platform_shader_library)
    cmake_parse_arguments(A "HALF" "NAME;SOURCE" "HEADERS;ENTRIES" ${ARGN})
    set(library ${ZD_SHADER_OUTPUT_DIR}/${A_NAME}${ZD_SHADER_LIBRARY_EXTENSION})
    get_filename_component(libraryFolder ${library} DIRECTORY)
    set(outputs ${library})
    set(commands COMMAND ${CMAKE_COMMAND} -E make_directory ${libraryFolder}
                 COMMAND ${CMAKE_COMMAND} -E touch ${library})
    foreach(entry ${A_ENTRIES})
      string(REGEX REPLACE ":.*$" "" function "${entry}")
      set(generated ${CMAKE_BINARY_DIR}/shaders/hlsl/${A_NAME}/${function}${ZD_SHADER_GENERATED_EXTENSION})
      get_filename_component(generatedFolder ${generated} DIRECTORY)
      list(APPEND outputs ${generated})
      list(APPEND commands COMMAND ${CMAKE_COMMAND} -E make_directory ${generatedFolder}
                           COMMAND ${CMAKE_COMMAND} -E touch ${generated})
    endforeach()
    add_custom_command(OUTPUT ${outputs} ${commands} DEPENDS ${A_SOURCE} ${A_HEADERS}
                       COMMENT "Placeholder for shader library ${A_NAME}" VERBATIM)
    set_property(GLOBAL APPEND PROPERTY ZD_SHADER_LIBRARY_FILES ${library})
  endfunction()
endif()
