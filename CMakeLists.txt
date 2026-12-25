cmake_minimum_required(VERSION 3.16)
project(VoxelEngine C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(FetchContent)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glfw URL https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip)
FetchContent_Declare(glm GIT_REPOSITORY https://github.com/g-truc/glm.git GIT_TAG 1.0.1 GIT_SHALLOW TRUE)
# The world files are compressed with zstd (static library only, no tools).
set(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ZSTD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "" FORCE)
set(ZSTD_MULTITHREAD_SUPPORT OFF CACHE BOOL "" FORCE)
FetchContent_Declare(zstd URL https://github.com/facebook/zstd/releases/download/v1.5.6/zstd-1.5.6.tar.gz SOURCE_SUBDIR build/cmake)
FetchContent_MakeAvailable(glfw glm zstd)

find_package(Threads REQUIRED)

add_library(glad STATIC external/glad/src/gl.c)
target_include_directories(glad PUBLIC external/glad/include)

file(GLOB_RECURSE VE_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.h)
add_executable(voxelgame ${VE_SOURCES})
target_include_directories(voxelgame PRIVATE src external/cgltf external/stb external/miniaudio)
target_link_libraries(voxelgame PRIVATE glfw glm::glm glad libzstd_static Threads::Threads ${CMAKE_DL_LIBS})
# Sound goes out through miniaudio: CoreAudio on the Mac, whatever the system has elsewhere.
if(APPLE)
  target_link_libraries(voxelgame PRIVATE "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
endif()
target_include_directories(voxelgame PRIVATE ${zstd_SOURCE_DIR}/lib)
target_compile_definitions(voxelgame PRIVATE GLM_ENABLE_EXPERIMENTAL VE_SOURCE_SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders" VE_SOURCE_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets")
if(MSVC)
  target_compile_options(voxelgame PRIVATE /W3 /O2)
else()
  target_compile_options(voxelgame PRIVATE -Wall -Wno-unused-parameter -Wno-unused-variable -O3)
endif()

# Shaders are read from beside the binary at run time. Copied on every build, not only when the binary
# relinks: a change to a shader alone must reach the build folder too.
add_custom_target(copy_shaders ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/shaders $<TARGET_FILE_DIR:voxelgame>/shaders)
add_dependencies(copy_shaders voxelgame)

# The character rules have no dependencies, so their checks build and run without a window.
# The land is worn by a long chain of small sums: no fused multiply-add there, so that every machine wears the same land.
if(NOT MSVC)
  set_source_files_properties(src/world/Landform.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
add_executable(voxel_stats_test tests/stats_test.cpp src/game/Stats.cpp src/game/TownRules.cpp src/game/Bestiary.cpp src/game/Travel.cpp src/game/Gear.cpp src/world/SitePlan.cpp src/world/SiteMap.cpp src/world/GridMap.cpp src/world/MegaDungeon.cpp src/world/WorldMap.cpp src/world/Overland.cpp src/core/Noise.cpp tests/stb_image_impl.cpp)
target_include_directories(voxel_stats_test PRIVATE src external/stb)
target_compile_definitions(voxel_stats_test PRIVATE VX_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(voxel_stats_test PRIVATE glm::glm)
# The weather has none either.
add_executable(voxel_sketch_test tests/sketch_test.cpp src/world/Sketch.cpp src/world/Materials.cpp)
target_include_directories(voxel_sketch_test PRIVATE src)
target_link_libraries(voxel_sketch_test PRIVATE glm::glm)

add_executable(voxel_weather_test tests/weather_test.cpp src/game/Weather.cpp)
target_include_directories(voxel_weather_test PRIVATE src)
target_link_libraries(voxel_weather_test PRIVATE glm::glm)

# Neither has the way the benchmark's camera takes.
add_executable(voxel_bench_route_test tests/bench_route_test.cpp)
target_include_directories(voxel_bench_route_test PRIVATE src)
target_link_libraries(voxel_bench_route_test PRIVATE glm::glm)

# Nor has the window of the sun shadow map.
add_executable(voxel_sun_window_test tests/sun_window_test.cpp src/world/SunShadow.cpp src/world/VoxelWorld.cpp src/world/Sketch.cpp src/world/Materials.cpp)
target_include_directories(voxel_sun_window_test PRIVATE src)
target_link_libraries(voxel_sun_window_test PRIVATE glm::glm)
