/**
 * @file platform.hpp
 * @brief Tout ce qui dépend du système : écriture dans le code, pause des threads.
 *
 * Implémentations : platform_linux.cpp (Linux) et platform_macos.cpp (macOS).
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "hotswap/jump.hpp"

namespace hotswap::platform {

/** @brief Une écriture de saut à appliquer dans le code. */
struct CodeWrite {
    uint8_t *addr = nullptr;        ///< Où écrire.
    uint8_t bytes[kPatchRoom] = {}; ///< Les octets du saut.
    size_t size = 0;                ///< Nombre d'octets utiles dans `bytes`.
};

/** @brief Installe ce dont la pause des threads a besoin (gestionnaire de signal sous Linux). */
void init();

/**
 * @brief Applique les écritures pendant que tous les autres threads sont en pause.
 *
 * On met en pause les autres threads, puis on vérifie qu'aucun n'est arrêté au
 * milieu d'une zone qu'on va réécrire. Si c'est le cas, on les relance et on
 * réessaie un peu plus tard. Le cache d'instructions est vidé après écriture.
 *
 * @param writes Écritures à appliquer.
 * @param error Rempli en cas d'échec.
 * @return true si toutes les écritures ont été appliquées.
 */
bool apply_writes(const std::vector<CodeWrite> &writes, std::string &error);

/** @brief Nom de la variable d'environnement de préchargement (`LD_PRELOAD` ou `DYLD_INSERT_LIBRARIES`). */
const char *preload_env_var();

/** @brief Extension des bibliothèques partagées (`.so` ou `.dylib`). */
const char *shared_lib_suffix();

/** @brief Arguments à ajouter pour linker un patch en bibliothèque partagée. */
std::vector<std::string> shared_link_flags();

/** @brief Retire le `_` que macOS ajoute devant les symboles C ; ne fait rien sous Linux. */
std::string symbol_to_dlsym_name(const std::string &nm_name);

/**
 * @brief Adresse actuelle d'une fonction du programme (exécutable ou bibliothèque
 *        partagée déjà chargée), cherchée dans l'espace de symboles global.
 *
 * Les patchs sont chargés en RTLD_LOCAL, ils ne sont donc jamais trouvés ici.
 * L'appelant vérifie ensuite la zone de NOP : les bibliothèques système, compilées
 * sans `-fpatchable-function-entry`, sont ainsi écartées.
 */
void *find_original(const char *name);

/** @brief Vrai si l'on compile pour Linux (les globales non static y sont partagées par interposition). */
constexpr bool kGlobalsInterposed =
#if defined(__linux__)
    true;
#else
    false;
#endif

} // namespace hotswap::platform
