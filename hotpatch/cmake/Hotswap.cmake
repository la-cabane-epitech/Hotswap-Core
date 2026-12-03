# Hotswap.cmake — prepares a target for hot patching.
#
#   include(Hotswap.cmake)
#   hotswap_prepare_target(my_program)
#
# No line of code has to be added to the program: only flags.

# The compilation database is what the agent reads to recompile.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "" FORCE)

function(hotswap_prepare_target target)
    # NOP area reserved at the entry of every function to write the jump into:
    # 16 bytes on x86-64 (N bytes) and 4 instructions (16 bytes) on ARM64.
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        set(_nops 4)
    else()
        set(_nops 16)
    endif()

    target_compile_options(${target} PRIVATE
        -fpatchable-function-entry=${_nops}
        -O0                       # no inlining: every function keeps its entry
        -fno-lto
    )
    set_target_properties(${target} PROPERTIES
        ENABLE_EXPORTS ON                # -rdynamic: the patch can find the executable's symbols
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION OFF
    )
endfunction()
