# CLAUDE.md — Hotswap-Core

Contexte du projet pour les sessions Claude. À garder à jour quand une décision change.

## Le projet

- **Hotswap-Core** est notre EIP (Epitech Innovative Project) : 4 personnes, environ 1,5 an.
- Repo : https://github.com/la-cabane-epitech/Hotswap-Core
- Stack : C++ (C17/C++17 minimum), CMake + Conan, Doxygen, scripts `build.sh` / `build.bat`.
- Un coach EIP suit le projet. Il attend :
  - une **veille technologique documentée** : pour chaque recherche, la référence, l'URL, un court résumé et en quoi elle sert (ou ne sert pas) au projet, avec des tests reliés à l'existant ;
  - une **architecture évolutive** qui couvre les objectifs du parcours : CI/CD, qualité de code, industrialisation.
- Objectifs complémentaires validés : **collaboration avec des experts** et **performance** (compilation plus rapide, métriques pour mesurer l'outil).
- Contrainte d'équipe : décalages horaires entre les membres. On privilégie donc l'asynchrone (PR, issues, docs écrites).

## Où on en est

L'architecture actuelle (FileWatcher + DLLoader + plugins chargés dynamiquement) est **trop intrusive** : le projet cible doit être fortement modifié avant de pouvoir être hot-reloadé.

**Décision (déc. 2026) :** passer à une approche de **patch à chaud en mémoire**. On recompile les fichiers modifiés, puis on redirige les anciennes fonctions vers le nouveau code dans le processus qui tourne, sans redémarrage ni découpage du projet en plugins.

Le FileWatcher et le DLLoader existants restent réutilisables comme briques.

## Règle d'or : se démarquer, pas copier

On s'inspire de l'existant **sans copier de code**. Le moteur de patch est écrit par nous, et chaque source étudiée est citée dans la veille.

| Outil | Ce que c'est | Ce qu'on en retient | Ses limites |
|---|---|---|---|
| **jet-live** (github.com/ddovod/jet-live) | Hot reload C++ Linux/macOS par patch de fonctions | Peu intrusif, lit `compile_commands.json` + depfiles, analyse ELF/Mach-O, relocation des globales vers les anciennes instances | Demande `jet::Live` + `update()` dans le code ; non thread-safe ; crash si le layout d'un type change ; pas de Windows ; peu maintenu depuis 2022 |
| **Hot++ / hotpp** (github.com/rokups/hotpp) | Couche de **scripting** C++ basée sur clang (scripts `.hot`/`.cpp` compilés et rechargés) | Migration d'état entre générations : struct d'état générée + shell à adresse stable + table de slots ; commit à un point sûr | Très intrusif (le code rechargeable doit être écrit en script et hériter de classes natives) ; ce n'est pas du patch à chaud de code arbitraire |
| **KlemenPl/HotPP** (github.com/KlemenPl/HotPP) | Patch à chaud C++ Linux + Windows, x86-64 | Architecture host/agent, `sync_point()`, `-fpatchable-function-entry`, hot restart, pause des threads | Demande de lier un agent + `sync_point()` ; les objets existants gardent l'ancien layout ; x86-64 uniquement |
| Live++, blink, Edit & Continue | Outils de référence du domaine | Validation que la technique est standard | Propriétaires ou Windows uniquement |

Attention : « HotPP » dans nos discussions désigne **rokups/hotpp (Hot++)**, pas KlemenPl/HotPP.

## Moteur de base (tronc commun)

1. **Intégration au build** : lire `compile_commands.json` et les depfiles. Flags requis : `-fpatchable-function-entry=N`, pas de LTO, pas de strip, pas de `--gc-sections`, build debug (`-O0`/`-Og`).
2. **Recompilation** : uniquement les TU modifiées, avec exactement les mêmes flags que le build normal.
3. **Diff par fonction** : hash des octets de chaque fonction (relocations normalisées) pour ne patcher que ce qui a vraiment changé.
4. **Chargement du patch** : `.so` + `dlopen` dans un premier temps ; mini-linker/loader maison (`mmap` + relocations) en option.
5. **Redirection** : saut écrit à l'entrée de l'ancienne fonction.
   - x86-64 : `jmp rel32` (5 octets) si la cible est à ±2 Go, sinon saut absolu de 14 octets.
   - ARM64 : `B imm26` si la cible est à ±128 Mo, sinon `LDR x16 ; BR x16 ; .quad` (16 octets), puis vidage du cache d'instructions.
   - On patche toujours l'entrée **d'origine** vers la dernière version, sans chaîne de trampolines.
6. **Conservation de l'état** : globales/statiques du nouveau code relocalisées vers les anciennes adresses, transfert des guard variables.
7. **Point sûr** : arrêter les threads, vérifier qu'aucun n'exécute les octets réécrits, `mprotect`, écriture, reprise.

## Axes de différenciation (pistes proposées, à valider en équipe)

- **A. Zéro modification du code source** : attach externe (`ptrace` / `LD_PRELOAD` / `DYLD_INSERT_LIBRARIES`), point sûr trouvé en remontant les piles des threads. Seuls des flags de compilation à ajouter. C'est la réponse directe au problème d'intrusivité.
- **B. Analyseur de compatibilité** : avant d'appliquer un patch, classer chaque changement en *patchable* / *migration nécessaire* / *redémarrage nécessaire*, à partir d'un diff DWARF, et **expliquer pourquoi**.
- **C. Migration du layout des structs** (volet recherche), par paliers :
  1. globales/statiques (adresse connue) ;
  2. objets polymorphes sur le tas, retrouvés par leur pointeur de vtable ;
  3. cas général (objet qui grandit, pointeurs entrants) : exploratoire.
  Ne doit s'exécuter **que** si le diff DWARF détecte un changement de layout, pour ne pas ralentir les reloads ordinaires.
- **D. Reload transactionnel / rollback** : si le programme crashe juste après un patch, restaurer les anciennes entrées de fonction au lieu de mourir.
- **E. Métriques intégrées** : latence de chaque étape (compilation, link, patch, pause des threads), benchmarks reproductibles contre jet-live et KlemenPl/HotPP, linker rapide (`mold`/`lld`), cache de compilation.
- Bonus éventuel : support ARM64 / Apple Silicon (W^X, signature de code et hardened runtime à gérer sur macOS).

Positionnement proposé : *« Le hot reload C/C++ qui ne demande aucune ligne de code, qui vous dit avant d'appliquer ce qui est patchable, et qui ne fait jamais crasher votre programme. »* (A + B + D, E en fil rouge, C en recherche).

## Roadmap indicative

1. Moteur **en C** (pas de mangling, de vtables, de templates ni d'exceptions), Linux x86-64, attach externe, patch de fonctions + globales.
2. Analyseur de compatibilité + métriques + benchmarks.
3. Passage au **C++** : mangling, vtables, guards de statiques, lambdas, templates.
4. Rollback transactionnel.
5. Migration de layout par paliers, puis éventuellement ARM64.

Architecture cible (pour le diagramme Lucidchart) :
`Build Integration → Watcher → Compiler → Differ/Analyzer → Linker/Loader → Patcher (attach + safe point) → State Migrator`, avec la **Telemetry** en transverse.

## Consignes pour Claude

- Répondre en français.
- Code d'abord pour Linux x86-64. Signaler explicitement tout ce qui est spécifique à une plateforme.
- Ne jamais reprendre de code de jet-live, Hot++ ou KlemenPl/HotPP. On peut expliquer leurs techniques, et toute inspiration doit être citée pour la veille.
- Quand une recherche ou un essai est fait, proposer l'entrée de veille correspondante (référence, URL, résumé, apport/limite pour le projet).
- Garder le build CMake + Conan et documenter les API publiques avec Doxygen.
- Mesurer avant d'optimiser : toute affirmation de performance doit s'appuyer sur un benchmark.
