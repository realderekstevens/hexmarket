cmake_minimum_required(VERSION 3.24)
project(hexmarket C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# raylib: fetched and pinned so every clone builds the same thing.
# -DHEXMARKET_SYSTEM_RAYLIB=ON uses an installed raylib instead (faster first build).
option(HEXMARKET_SYSTEM_RAYLIB "Use the system raylib instead of fetching it" OFF)
set(RAYLIB_VERSION 6.2)

if(HEXMARKET_SYSTEM_RAYLIB)
  find_package(raylib ${RAYLIB_VERSION} REQUIRED)
else()
  include(FetchContent)
  set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG ${RAYLIB_VERSION}
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(raylib)
endif()

# World and economy code shared by the game and the headless tests.
add_library(hexcore STATIC
  src/world.c
  src/world_earth.c
  src/world_hanse.c
  src/world_wasteland.c
  src/wasteland.c
  src/earth.c
  src/hexsphere.c
  src/goods.c
  src/collection.c
  src/workshop.c
  src/npc.c
  src/trade.c
  src/travel.c
  src/ride.c
  src/scavenge.c
  src/dig.c
  src/pack.c
  src/base.c
  src/fleet.c
  src/vessel.c
  src/supply.c
  src/shipping.c
  src/coins.c
  src/mint.c
  src/works.c
  src/people.c
  src/save.c
  src/haggle.c
  src/dialogue.c
  src/scene.c
  src/looks.c
  src/law.c
  src/geogrid.c
  src/hydro.c)
target_include_directories(hexcore PUBLIC src)
target_compile_definitions(hexcore PUBLIC RAYMATH_STATIC_INLINE ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
# Only raylib's headers are needed (Vector3, Color); no window code runs.
target_include_directories(hexcore PUBLIC $<TARGET_PROPERTY:raylib,INTERFACE_INCLUDE_DIRECTORIES>)
target_link_libraries(hexcore PUBLIC m)
# Per-tile terrain sampling runs on all cores when OpenMP is available.
find_package(OpenMP)
if(OpenMP_C_FOUND)
  target_link_libraries(hexcore PUBLIC OpenMP::OpenMP_C)
endif()

add_executable(hexmarket
  src/main.c
  src/globe.c
  src/ui.c
  src/ui_market.c
  src/ui_pack.c
  src/ui_dig.c
  src/ui_home.c
  src/ui_fleet.c
  src/ui_scene.c
  src/icons.c
  src/portrait.c
  src/figure3d.c
  src/ui_splash.c
  src/theme.c
  src/sfx.c
  src/regions.c
  src/vendor_impl.c)

target_include_directories(hexmarket PRIVATE src vendor/clay vendor/raygui)
target_compile_definitions(hexmarket PRIVATE RAYMATH_STATIC_INLINE)
target_link_libraries(hexmarket PRIVATE hexcore raylib m)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(hexcore PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  target_compile_options(hexmarket PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  # Third-party headers are not ours to fix.
  set_source_files_properties(src/vendor_impl.c PROPERTIES COMPILE_OPTIONS "-w")
endif()

# Ship the assets next to the binary so it runs from anywhere.
add_custom_command(TARGET hexmarket POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:hexmarket>/assets)

enable_testing()
add_executable(test_economy tests/test_economy.c)
target_link_libraries(test_economy PRIVATE hexcore)
add_test(NAME economy COMMAND test_economy)
add_executable(test_wasteland tests/test_wasteland.c)
target_link_libraries(test_wasteland PRIVATE hexcore)
add_test(NAME wasteland COMMAND test_wasteland)
add_executable(test_geogrid tests/test_geogrid.c)
target_link_libraries(test_geogrid PRIVATE hexcore)
add_test(NAME geogrid COMMAND test_geogrid)
add_executable(test_scene tests/test_scene.c)
target_link_libraries(test_scene PRIVATE hexcore)
add_test(NAME scene COMMAND test_scene)

# Offline tool: builds terrain data from tools/fetch_earth.py downloads.
# Draws the goods icons the CC0 set lacks into assets/goods/ (run by hand).
add_executable(draw_goods_icons tools/draw_goods_icons.c)
target_link_libraries(draw_goods_icons PRIVATE raylib m)

add_executable(bake_earth tools/bake_earth.c)
target_link_libraries(bake_earth PRIVATE m)
