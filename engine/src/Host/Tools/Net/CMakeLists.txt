# The co-op transport's test tool built on its own, in its own build directory, without the engine:
#   cmake -S engine/src/Host/Tools/Net -B engine/build-net -G Ninja && ninja -C engine/build-net
# The same targets are in the engine's build (engine/CMakeLists.txt includes Net.cmake). The first configure of a
# build directory downloads ENet (Host/Network/Network.cmake).
cmake_minimum_required(VERSION 3.25)
project(zd_net_test LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

include(${CMAKE_CURRENT_LIST_DIR}/Net.cmake)
