# Hotswap build of educ8s's open source Space Invaders
# (https://github.com/educ8s/CPP-Space-Invaders-Game-with-raylib), WITHOUT modifying the game:
# its sources are compiled as they are, with the Hotswap flags.
#
# Manual test (not run by CI: it needs the game and raylib). The build stays
# in this directory, ignored by git:
#   cmake -S hotpatch/tests/space-invaders -B hotpatch/tests/space-invaders/build -DGAME_DIR=/path/to/the/game
#   cmake --build hotpatch/tests/space-invaders/build
#   cd /path/to/the/game && hotswap -p <build>/compile_commands.json -- <build>/space_invaders
cmake_minimum_required(VERSION 3.16)
project(space_invaders_hotswap LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GAME_DIR "" CACHE PATH "Game directory (the one containing src/, Graphics/, Sounds/)")
if(NOT EXISTS "${GAME_DIR}/src/main.cpp")
    message(FATAL_ERROR "GAME_DIR must point to the game directory (src/main.cpp not found)")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/Hotswap.cmake)

find_library(RAYLIB raylib HINTS /opt/homebrew/lib /usr/local/lib REQUIRED)
find_path(RAYLIB_INCLUDE_DIR raylib.h HINTS /opt/homebrew/include /usr/local/include REQUIRED)

file(GLOB GAME_SOURCES ${GAME_DIR}/src/*.cpp)
add_executable(space_invaders ${GAME_SOURCES})
target_include_directories(space_invaders PRIVATE ${RAYLIB_INCLUDE_DIR})
target_link_libraries(space_invaders PRIVATE ${RAYLIB})
hotswap_prepare_target(space_invaders)
