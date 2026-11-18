# The data optimiser built on its own, in its own build directory, without the engine:
#   cmake -S engine/src/Host/Tools/Pack -B engine/build-pack -G Ninja && ninja -C engine/build-pack
# The same targets are in the engine's build (engine/CMakeLists.txt includes Pack.cmake).
cmake_minimum_required(VERSION 3.25)
project(zd_pack LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

set(ZD_PACK_REQUIRED ON)
include(${CMAKE_CURRENT_LIST_DIR}/Pack.cmake)

enable_testing()
add_test(NAME zd_pack_tests COMMAND zd_pack_tests)
