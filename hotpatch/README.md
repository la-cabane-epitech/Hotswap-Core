# hotswap — patch à chaud C/C++ (macOS + Linux)

On modifie un fichier `.c` ou `.cpp`, on sauvegarde, et le programme **déjà lancé** exécute le nouveau code.
Le programme ne redémarre pas, ne perd pas son état et ne contient aucune ligne de Hotswap.

Plateformes testées : macOS ARM64, Linux ARM64, Linux x86-64.

Un terme inconnu (NOP, LTO, `dlopen`…) ? Voir le [glossaire](GLOSSAIRE.md).

## Essayer

```bash
cmake -S hotpatch -B hotpatch/build
cmake --build hotpatch/build
hotpatch/build/hotswap -p hotpatch/build/compile_commands.json -- hotpatch/build/tests/demo/demo
```

Pendant que la démo tourne, modifiez `hotpatch/tests/demo/game.c` (le message ou les points) et sauvegardez.

## Préparer son propre projet

Aucune modification du code n'est nécessaire, seulement des flags dans le `CMakeLists.txt` :

```cmake
include(chemin/vers/hotpatch/cmake/Hotswap.cmake)
hotswap_prepare_target(mon_programme)
```

Puis lancez `hotswap -p build/compile_commands.json -- ./build/mon_programme`.

### Sans toucher au CMakeLists du projet

Tout peut passer en ligne de commande, dans un dossier de build à part. Exemple testé sur un R-Type C++20
(raylib + asio via Conan, ~5 800 lignes, client + serveur + bibliothèque réseau partagée) :

```bash
conan install . --build=missing -s build_type=Release -c tools.cmake.cmake_layout:build_folder=build-hotswap
cmake -S . -B build-hotswap \
  -DCMAKE_TOOLCHAIN_FILE=build-hotswap/Release/generators/conan_toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O0 -g" \
  -DCMAKE_CXX_FLAGS="-fpatchable-function-entry=4" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-hotswap -j 8
hotswap -p build-hotswap/compile_commands.json -- build-hotswap/Src/Server/rtype_server
```

| Option | Pourquoi |
|---|---|
| `-fpatchable-function-entry=4` | ARM64 (Mac Apple Silicon). Sur x86-64, mettre `=16`. |
| `CMAKE_CXX_FLAGS_RELEASE="-O0 -g"` | On garde le type de build `Release` attendu par les dépendances Conan, mais sans optimisation : chaque fonction garde son entrée. |
| `CMAKE_EXPORT_COMPILE_COMMANDS=ON` | L'agent y lit les commandes de compilation. |
| Linux uniquement : `-DCMAKE_EXE_LINKER_FLAGS=-rdynamic` | Exporte les symboles de l'exécutable pour que le patch les retrouve. Inutile sous macOS. |

## Fonctionnement

```
sauvegarde → recompilation de la TU (mêmes flags) → link en .so/.dylib → dlopen → saut écrit à l'entrée des anciennes fonctions
```

| Étape | Détail |
|---|---|
| Injection | Le lanceur précharge l'agent (`LD_PRELOAD` / `DYLD_INSERT_LIBRARIES`), qui démarre un thread de surveillance. |
| Surveillance | Date de modification de chaque source listée dans `compile_commands.json`. |
| Recompilation | Commande d'origine de la TU, avec `-fPIC` ajouté, depfiles retirés et une sortie dans un dossier temporaire. |
| Link | `-shared` (Linux) ou `-dynamiclib -undefined dynamic_lookup` (macOS) : les symboles des autres TU sont résolus dans l'exécutable, donc les globales des autres fichiers sont partagées. |
| Redirection | `-fpatchable-function-entry` réserve 16 octets de NOP à l'entrée de chaque fonction. On y écrit un saut vers la nouvelle version, dans l'exécutable **et** dans chaque patch précédent (pas de chaîne de trampolines). |
| Point sûr | Les autres threads sont mis en pause pendant l'écriture. Si l'un d'eux est au milieu d'une zone à réécrire, on réessaie 1 ms plus tard. |

Ce qui dépend de la plateforme :

| | Linux | macOS |
|---|---|---|
| Pause des threads | signal temps réel (`tgkill`) + attente active dans le gestionnaire | `thread_suspend` (Mach) |
| Écriture du code | `mprotect` RWX → écriture → R-X | copie de la page, écriture, R-X, puis `mach_vm_remap` par-dessus l'originale (macOS refuse le RWX) |
| Saut x86-64 | `jmp rel32` (5 o) ou `jmp [rip]` + adresse (14 o) | idem |
| Saut ARM64 | `b imm26` (4 o) ou `ldr x16 ; br x16 ; .quad` (16 o) | idem + `sys_icache_invalidate` |

## Mesures (démo, une TU modifiée)

| Plateforme | Compilation | Link | Chargement | Patch | Total |
|---|---|---|---|---|---|
| macOS ARM64 (natif) | 45 ms | 32 ms | ~220 ms | < 0,2 ms | ~300 ms |
| Linux ARM64 (Docker natif) | 18–33 ms | 9–13 ms | 1 ms | < 0,2 ms | 32–44 ms |
| Linux x86-64 (Docker, émulé) | 165 ms | 60 ms | 14 ms | 0,3–3 ms | ~250 ms |

Sous macOS, le chargement est dominé par le **premier `dlopen` d'un binaire tout neuf** (~180 ms mesurés seuls),
qui correspond aux vérifications de sécurité du système. Ouvrir le même fichier une deuxième fois prend 0,2 ms.
Une piste pour réduire ce coût : un chargeur maison (`mmap` + relocations) qui ne passe pas par dyld.

## Limites actuelles

- **Globales définies dans le fichier modifié** : sous Linux, les globales non `static` sont partagées avec l'exécutable (interposition ELF). Sous macOS, et pour les `static` partout (y compris les `static` locales à une fonction), le patch utilise sa propre copie, repartie de la valeur initiale. L'agent **liste ces variables** à chaque rechargement (`ATTENTION, ces variables repartent…`). Contournement : mettre l'état dans une autre TU (voir `tests/demo/state.c`) ou dans un objet. Le vrai correctif passe par une relocation vers les anciennes adresses.
- Les fonctions et variables **weak** (inline, templates, statiques définies dans les en-têtes) ne sont ni redirigées ni signalées : le chargeur les fusionne avec celles du programme. Quelques statiques internes d'en-têtes (par ex. `asio::error::misc_category`) apparaissent encore dans l'avertissement ; elles sont recalculées à l'identique, donc sans effet.
- Une fonction **déjà en cours d'exécution** garde l'ancien code jusqu'à son prochain appel. Une fonction qui ne se termine jamais, comme `main()` qui contient la boucle de jeu, ne prend donc jamais les modifications. Seules les fonctions qu'elle appelle (`Update()`, `Draw()`…) changent. Vérifié sur Space Invaders (`examples/space-invaders`).
- Les **en-têtes** ne sont pas surveillés : modifier un `.h` ne recompile rien (lecture des depfiles à venir).
- Pas de changement de layout des structs ni de diff DWARF (volontairement hors périmètre pour l'instant).
- Les fonctions `static` de l'exécutable ne sont pas redirigées. Les nouvelles versions des appelants utilisent bien les nouvelles versions, mais un pointeur de fonction gardé depuis avant le patch continue d'appeler l'ancienne.
- macOS : binaires avec hardened runtime et binaires système protégés par SIP non pris en charge.
- Les bibliothèques partagées du projet sont patchées si elles ont été compilées avec les mêmes flags. Les bibliothèques système et les dépendances précompilées (raylib, asio…) ne le sont pas, et n'ont pas à l'être.
- Plusieurs threads : vérifié sur le serveur R-Type (threads TCP et UDP actifs pendant les patchs), mais pas encore de test automatique dédié.

## Tests

```bash
ctest --test-dir hotpatch/build --output-on-failure     # macOS / Linux natif
hotpatch/tests/docker/test.sh linux/arm64               # Linux ARM64 dans Docker
hotpatch/tests/docker/test.sh linux/amd64               # Linux x86-64 dans Docker
```

Le test e2e lance la démo, modifie `game.c` deux fois pendant qu'elle tourne, puis vérifie que :
- les nouveaux messages s'affichent ;
- les points passent de 1 à 10 ;
- le compteur de frames n'est jamais reparti de zéro.

## Veille

Techniques étudiées, aucun code repris :

| Référence | URL | Résumé | Apport / limite pour le projet |
|---|---|---|---|
| GCC/Clang `-fpatchable-function-entry` | https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html | Réserve N NOP à l'entrée de chaque fonction. | Garantit la place pour un saut de 16 o sans écraser de code. Vérifié avec Apple clang (Mach-O ARM64) et GCC 12 (x86-64, ARM64). |
| jet-live | https://github.com/ddovod/jet-live | Hot reload par patch de fonctions, lit `compile_commands.json`. | Même principe de base. Notre version ne demande aucune ligne de code (injection) et fonctionne sous macOS ARM64. |
| KlemenPl/HotPP | https://github.com/KlemenPl/HotPP | Patch à chaud host/agent avec `sync_point()`. | Inspiration pour la pause des threads ; chez nous, le point sûr est trouvé sans `sync_point()` dans le code. |
| Mach `mach_vm_remap` | https://developer.apple.com/documentation/kernel/1402218-mach_vm_remap | Remappe une région mémoire sur une autre adresse. | Seule méthode trouvée pour réécrire du code sous macOS ARM64 sans RWX ni faire planter les threads qui exécutent la page. Testé avec SIP activé. |
