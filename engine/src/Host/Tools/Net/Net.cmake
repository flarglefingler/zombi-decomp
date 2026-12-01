# zd_net_test: the co-op transport's test tool (docs/after-finishing/coop.md 5.4 and 5.7). Included by
# engine/CMakeLists.txt and by the standalone engine/src/Host/Tools/Net/CMakeLists.txt (its own build directory,
#   cmake -S engine/src/Host/Tools/Net -B engine/build-net -G Ninja && ninja -C engine/build-net).
#   zd_network   the library (Host/Network, with ENet fetched at a pinned release: Network.cmake)
#   zd_net_test  the self-check, the host and join scenario over real UDP, the simulated link, Bonjour
# It needs no game data and nothing of the engine.

get_filename_component(ZD_NET_TEST_SRC ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)
include(${ZD_NET_TEST_SRC}/Host/Network/Network.cmake)

add_executable(zd_net_test ${ZD_NET_TEST_SRC}/Host/Tools/Net/Net.cpp ${ZD_NET_TEST_SRC}/Host/Tools/Net/NetChecks.cpp
  ${ZD_NET_TEST_SRC}/Host/Tools/Net/NetScenario.cpp ${ZD_NET_TEST_SRC}/Host/Tools/Net/NetSessionChecks.cpp)
target_link_libraries(zd_net_test PRIVATE zd_network)
