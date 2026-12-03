cmake_minimum_required(VERSION 3.16)
project(hotswap LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 17)

option(HOTSWAP_BUILD_DEMO "Build the demo program" ON)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Hotswap.cmake)

# Every component, shared by the agent, the launcher and the unit tests.
# Position independent because it is linked into the agent's shared library.
add_library(hotswap_core STATIC
    src/cli.cc
    src/compile_db.cc
    src/compiler.cc
    src/file_watcher.cc
    src/injector.cc
    src/json.cc
    src/jump.cc
    src/linker.cc
    src/loader.cc
    src/patcher.cc
    src/platform_linux.cc
    src/platform_macos.cc
    src/process.cc
    src/symbols.cc
)
set_target_properties(hotswap_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hotswap_core PUBLIC include)
target_compile_options(hotswap_core PRIVATE -Wall -Wextra)
target_link_libraries(hotswap_core PUBLIC ${CMAKE_DL_LIBS})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Threads REQUIRED)
    target_link_libraries(hotswap_core PUBLIC Threads::Threads)
endif()

# Agent injected into the target program.
add_library(hotswap_agent SHARED src/agent.cc)
target_compile_options(hotswap_agent PRIVATE -Wall -Wextra)
target_link_libraries(hotswap_agent PRIVATE hotswap_core)

# Launcher: hotswap -- program
add_executable(hotswap src/launcher.cc)
target_compile_options(hotswap PRIVATE -Wall -Wextra)
target_link_libraries(hotswap PRIVATE hotswap_core)
add_dependencies(hotswap hotswap_agent)

if(HOTSWAP_BUILD_DEMO)
    add_subdirectory(tests/demo)
endif()

enable_testing()

# Unit tests: components tested on their own, no process started.
add_executable(hotswap_unit_tests tests/unit/unit_tests.cc)
target_compile_options(hotswap_unit_tests PRIVATE -Wall -Wextra)
target_link_libraries(hotswap_unit_tests PRIVATE hotswap_core)
add_test(NAME hotswap_unit COMMAND hotswap_unit_tests)

# End-to-end test: patches the demo twice while it runs.
add_test(NAME hotswap_e2e
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/e2e.sh
            $<TARGET_FILE:hotswap> ${CMAKE_CURRENT_SOURCE_DIR})
