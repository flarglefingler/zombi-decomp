# Host/Network: the co-op line's transport (docs/after-finishing/coop.md 5.4). Included by
# engine/src/Host/Tools/Net/Net.cmake, which engine/CMakeLists.txt and the standalone
# Tools/Net/CMakeLists.txt both include.
#   enet        ENet 1.3.18 (MIT; UDP with reliable and unreliable channels), fetched and built here
#   zd_network  the library: Transport, the ENet backend, the simulated link, the loopback transport, the session,
#               discovery (Bonjour on macOS). It includes nothing of the engine or the gamecode, not even Gear.
#
# ENet is downloaded the first time a build directory is configured and built statically into the tools, so nothing
# is installed (the way Platform/Sdl3.cmake fetches SDL3). A local copy of the same release can stand in:
# -DFETCHCONTENT_SOURCE_DIR_ENET=<its folder>.
include(FetchContent)
set(ZD_ENET_VERSION 1.3.18)
FetchContent_Declare(enet
  URL https://github.com/lsalzman/enet/archive/refs/tags/v${ZD_ENET_VERSION}.tar.gz
  URL_HASH SHA256=28603c895f9ed24a846478180ee72c7376b39b4bb1287b73877e5eae7d96b0dd
  EXCLUDE_FROM_ALL
  SYSTEM)
# ENet builds with its own warning flags, not the engine's -Wall -Wextra
get_directory_property(ZD_NETWORK_COMPILE_OPTIONS COMPILE_OPTIONS)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
FetchContent_MakeAvailable(enet)
set_directory_properties(PROPERTIES COMPILE_OPTIONS "${ZD_NETWORK_COMPILE_OPTIONS}")

get_filename_component(ZD_NETWORK_HOST ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

set(ZD_NETWORK_SOURCES
  ${ZD_NETWORK_HOST}/Network/CoopSession.cpp
  ${ZD_NETWORK_HOST}/Network/EnetTransport.cpp
  ${ZD_NETWORK_HOST}/Network/FakeDiscovery.cpp
  ${ZD_NETWORK_HOST}/Network/LocalAddress.cpp
  ${ZD_NETWORK_HOST}/Network/LoopbackTransport.cpp
  ${ZD_NETWORK_HOST}/Network/Message.cpp
  ${ZD_NETWORK_HOST}/Network/Session.cpp
  ${ZD_NETWORK_HOST}/Network/SessionHost.cpp
  ${ZD_NETWORK_HOST}/Network/SimulatedLink.cpp)
if(APPLE)
  list(APPEND ZD_NETWORK_SOURCES ${ZD_NETWORK_HOST}/Network/MacOS/BonjourDiscovery.cpp)
endif()
add_library(zd_network STATIC ${ZD_NETWORK_SOURCES})
# includes are module-relative ("Network/Transport.h"), from the Host folder
target_include_directories(zd_network PUBLIC ${ZD_NETWORK_HOST} ${ZD_NETWORK_HOST}/..)
# the ENet header is private to the one file that uses it
target_include_directories(zd_network PRIVATE ${enet_SOURCE_DIR}/include)
target_link_libraries(zd_network PUBLIC enet)
if(WIN32)
  target_link_libraries(zd_network PUBLIC ws2_32 winmm iphlpapi)
endif()
