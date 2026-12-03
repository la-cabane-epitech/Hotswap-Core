/**
 * @file process.hpp
 * @brief Lancement de commandes externes (compilateur, linker, nm).
 */
#pragma once

#include <string>
#include <vector>

namespace hotswap {

/** @brief Résultat d'une commande. */
struct RunResult {
    int exit_code = -1;  ///< Code de sortie, ou -1 si le processus n'a pas pu être lancé.
    std::string output;  ///< stdout et stderr mélangés.
};

/**
 * @brief Lance `argv` dans le dossier `cwd` et attend sa fin.
 * @param argv Commande et arguments (argv[0] est cherché dans le PATH).
 * @param cwd Dossier de travail ; vide pour garder le dossier courant.
 */
RunResult run_command(const std::vector<std::string> &argv, const std::string &cwd);

} // namespace hotswap
