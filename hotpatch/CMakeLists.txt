cmake_minimum_required(VERSION 3.16)
project(hotswap LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)

option(HOTSWAP_BUILD_DEMO "Construire le programme de démonstration" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Hotswap.cmake)

# Agent injecté dans le programme cible.
add_library(hotswap_agent SHARED
    src/agent.cpp
    src/compile_db.cpp
    src/jump.cpp
    src/process.cpp
    src/platform_linux.cpp
    src/platform_macos.cpp
)
target_include_directories(hotswap_agent PUBLIC include PRIVATE src)
target_compile_options(hotswap_agent PRIVATE -Wall -Wextra)
target_link_libraries(hotswap_agent PRIVATE ${CMAKE_DL_LIBS})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Threads REQUIRED)
    target_link_libraries(hotswap_agent PRIVATE Threads::Threads)
endif()

# Lanceur : hotswap -- programme
add_executable(hotswap src/launcher.cpp)
target_compile_options(hotswap PRIVATE -Wall -Wextra)
add_dependencies(hotswap hotswap_agent)

if(HOTSWAP_BUILD_DEMO)
    add_subdirectory(tests/demo)
endif()

enable_testing()
add_test(NAME hotswap_e2e
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e.sh
            $<TARGET_FILE:hotswap> ${CMAKE_CURRENT_SOURCE_DIR})
