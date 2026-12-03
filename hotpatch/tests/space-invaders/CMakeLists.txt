# Build hotswap du Space Invaders open source d'educ8s
# (https://github.com/educ8s/CPP-Space-Invaders-Game-with-raylib), SANS modifier le jeu :
# on compile ses sources telles quelles, avec les flags Hotswap.
#
# Test manuel (pas lancé par la CI : il faut le jeu et raylib). Le build reste
# dans ce dossier, ignoré par git :
#   cmake -S hotpatch/tests/space-invaders -B hotpatch/tests/space-invaders/build -DGAME_DIR=/chemin/vers/le/jeu
#   cmake --build hotpatch/tests/space-invaders/build
#   cd /chemin/vers/le/jeu && hotswap -p <build>/compile_commands.json -- <build>/space_invaders
cmake_minimum_required(VERSION 3.16)
project(space_invaders_hotswap LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GAME_DIR "" CACHE PATH "Dossier du jeu (celui qui contient src/, Graphics/, Sounds/)")
if(NOT EXISTS "${GAME_DIR}/src/main.cpp")
    message(FATAL_ERROR "GAME_DIR doit pointer vers le dossier du jeu (src/main.cpp introuvable)")
endif()

include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/Hotswap.cmake)

find_library(RAYLIB raylib HINTS /opt/homebrew/lib /usr/local/lib REQUIRED)
find_path(RAYLIB_INCLUDE_DIR raylib.h HINTS /opt/homebrew/include /usr/local/include REQUIRED)

file(GLOB GAME_SOURCES ${GAME_DIR}/src/*.cpp)
add_executable(space_invaders ${GAME_SOURCES})
target_include_directories(space_invaders PRIVATE ${RAYLIB_INCLUDE_DIR})
target_link_libraries(space_invaders PRIVATE ${RAYLIB})
hotswap_prepare_target(space_invaders)
