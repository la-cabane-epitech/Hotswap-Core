cmake_minimum_required(VERSION 3.16)
project(hotswap_demo LANGUAGES C)

# Utilisable seule (tests e2e) ou depuis le projet principal.
if(NOT COMMAND hotswap_prepare_target)
    include(${HOTSWAP_CMAKE_DIR}/Hotswap.cmake)
endif()

add_executable(demo main.c game.c state.c)
hotswap_prepare_target(demo)
