/**
 * @file compile_db.hpp
 * @brief Lecture de `compile_commands.json`.
 */
#pragma once

#include <string>
#include <vector>

namespace hotswap {

/** @brief Une entrée de la base de compilation. */
struct CompileCommand {
    std::string directory;              ///< Dossier depuis lequel lancer le compilateur.
    std::string file;                   ///< Chemin absolu du fichier source.
    std::vector<std::string> arguments; ///< Ligne de commande du compilateur (argv).
};

/**
 * @brief Charge `compile_commands.json`.
 * @param path Chemin du fichier.
 * @return Les entrées, avec des chemins de sources absolus.
 * @throws std::runtime_error si le fichier est illisible ou mal formé.
 */
std::vector<CompileCommand> load_compile_db(const std::string &path);

/**
 * @brief Découpe une ligne de commande telle que CMake l'écrit dans le champ `command`.
 *
 * Gère les guillemets simples, doubles et l'échappement par antislash.
 */
std::vector<std::string> split_command(const std::string &command);

} // namespace hotswap
