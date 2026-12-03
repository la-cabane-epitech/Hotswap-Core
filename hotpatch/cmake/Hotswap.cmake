# Hotswap.cmake — prépare une cible pour le patch à chaud.
#
#   include(Hotswap.cmake)
#   hotswap_prepare_target(mon_programme)
#
# Aucune ligne de code n'est à ajouter au programme : seulement des flags.

# La base de compilation est ce que l'agent relit pour recompiler.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "" FORCE)

function(hotswap_prepare_target target)
    # Zone de NOP réservée à l'entrée de chaque fonction pour y écrire le saut :
    # 16 octets sur x86-64 (N octets) et 4 instructions (16 octets) sur ARM64.
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
        set(_nops 4)
    else()
        set(_nops 16)
    endif()

    target_compile_options(${target} PRIVATE
        -fpatchable-function-entry=${_nops}
        -O0                       # pas d'inlining : chaque fonction garde son entrée
        -fno-lto
    )
    set_target_properties(${target} PROPERTIES
        ENABLE_EXPORTS ON                # -rdynamic : le patch retrouve les symboles de l'exécutable
        POSITION_INDEPENDENT_CODE ON
        INTERPROCEDURAL_OPTIMIZATION OFF
    )
endfunction()
