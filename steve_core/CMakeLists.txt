cmake_minimum_required(VERSION 3.16)
project(steve_core CXX)

set(CMAKE_CXX_STANDARD 14)  # matches the Source SDK projects
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(steve_core STATIC
    src/steve_direction.cpp
    src/steve_shapes.cpp
    src/steve_bit_array.cpp
    src/steve_chunk_section.cpp
    src/steve_block_grid.cpp
    src/steve_raycast.cpp
    src/steve_placement.cpp
    src/steve_world.cpp
    src/steve_explosion.cpp
    src/steve_fire.cpp
    src/steve_rail.cpp
    src/steve_minecart.cpp
    src/steve_weapons.cpp
    src/steve_network.cpp
    src/steve_meshing.cpp
    src/steve_hud.cpp
    src/steve_entity_models.cpp
    src/steve_mobs.cpp
)
target_include_directories(steve_core PUBLIC include)

if(MSVC)
    target_compile_options(steve_core PRIVATE /W4)
else()
    target_compile_options(steve_core PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_executable(steve_core_tests tests/tests.cpp)
target_link_libraries(steve_core_tests PRIVATE steve_core)
add_test(NAME steve_core_tests COMMAND steve_core_tests)
