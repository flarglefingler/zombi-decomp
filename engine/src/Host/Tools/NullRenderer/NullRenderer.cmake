# The null renderer (NullRenderer.cpp) into zd_render: Windows's and Linux's renderer until a GPU backend is wired in
# (Platform/Sdl/SdlPlatform.cmake, option ZD_NULL_RENDERER). Ours, not the original's.
target_sources(zd_render PRIVATE ${CMAKE_CURRENT_LIST_DIR}/NullRenderer.cpp)
