/**
 * @file hotswap.h
 * @brief API publique de l'agent de patch à chaud Hotswap.
 *
 * L'agent est normalement injecté sans modifier le programme cible
 * (`LD_PRELOAD` sous Linux, `DYLD_INSERT_LIBRARIES` sous macOS) par le
 * lanceur `hotswap`. Il démarre alors tout seul s'il trouve la variable
 * d'environnement `HOTSWAP_COMPILE_DB`.
 *
 * Cette API ne sert que si l'on préfère lier l'agent directement au
 * programme et le démarrer à la main.
 */
#ifndef HOTSWAP_HOTSWAP_H
#define HOTSWAP_HOTSWAP_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Démarre la surveillance des sources et le patch à chaud.
 *
 * Lit la base de compilation, surveille chaque fichier source qu'elle liste
 * et, à chaque sauvegarde, recompile la TU modifiée avec les mêmes flags puis
 * redirige les anciennes fonctions vers le nouveau code.
 *
 * @param compile_db Chemin vers `compile_commands.json`.
 * @return 0 si l'agent a démarré, -1 sinon (le détail est écrit sur stderr).
 *
 * @note Un seul appel effectif : les appels suivants renvoient 0 sans rien faire.
 */
int hotswap_start(const char *compile_db);

#ifdef __cplusplus
}
#endif

#endif /* HOTSWAP_HOTSWAP_H */
