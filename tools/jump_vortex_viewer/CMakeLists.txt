# Jump vortex viewer: draws the engine's jump vortex on a loop, with every
# shader setting on a slider. Build:
#   cmake -S . -B build -G Ninja && cmake --build build
cmake_minimum_required(VERSION 3.16)
project(jump_vortex_viewer CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif ()

find_package(SDL3 REQUIRED)
find_package(OpenGL REQUIRED)
find_package(SDL3_image REQUIRED)

# The pink cloud picture, reloaded whenever it changes
set(PINK_CLOUD_PATH "/home/james/3D Work/warp_test/pink_cloud.png" CACHE FILEPATH "Pink cloud texture")

# The energy cloud picture the warp ripples, reloaded whenever it changes
set(ENERGY_CLOUD_PATH "/home/james/Downloads/Glowing Magenta Blue Energy Cloud.png" CACHE FILEPATH "Energy cloud texture")

set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../libraries/imgui)

add_executable(jump_vortex_viewer
    main.cpp
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(jump_vortex_viewer PRIVATE ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_compile_definitions(jump_vortex_viewer PRIVATE
    VORTEX_SHADER_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    PINK_CLOUD_PATH="${PINK_CLOUD_PATH}"
    ENERGY_CLOUD_PATH="${ENERGY_CLOUD_PATH}")
target_link_libraries(jump_vortex_viewer PRIVATE SDL3::SDL3 SDL3_image::SDL3_image OpenGL::GL)
