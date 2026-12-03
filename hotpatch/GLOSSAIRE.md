# Glossaire — patch à chaud

Les termes utilisés dans le diagramme d'architecture et dans le README, du plus général au plus technique.

## Notions générales

| Terme | Définition |
|---|---|
| **Patch à chaud** (*hot reload*, *hot patch*) | Remplacer du code dans un programme qui tourne, sans le redémarrer et sans perdre son état. |
| **Binaire** | Le fichier exécutable produit par la compilation. |
| **Processus** | Un programme en cours d'exécution, avec sa propre mémoire. |
| **Thread** | Un fil d'exécution à l'intérieur d'un processus. Un processus peut en avoir plusieurs qui tournent en même temps. |
| **`main()`** | La fonction par laquelle tout programme C/C++ démarre. |
| **Boucle principale** | La boucle, souvent dans `main()`, qui tourne tant que le programme vit (par exemple une frame par tour dans un jeu). |
| **État du programme** | Les valeurs en mémoire à un instant donné : score, positions, connexions ouvertes… C'est ce qu'on veut garder pendant un patch. |
| **x86-64 / ARM64** | Deux architectures de processeur : x86-64 pour les PC Intel/AMD, ARM64 pour les Mac Apple Silicon (et beaucoup de serveurs récents). Les instructions machine sont différentes. |

## Build

| Terme | Définition |
|---|---|
| **TU** (*Translation Unit*) | Un fichier `.cpp` avec tous les en-têtes qu'il inclut : l'unité que le compilateur traite en une fois. On recompile une TU à la fois. |
| **Flags de compilation** | Options passées au compilateur pour changer la façon dont il produit le code. |
| **CMake** | Outil qui génère les commandes de build d'un projet C/C++. |
| **Conan** | Gestionnaire de dépendances C/C++ (il télécharge et compile les bibliothèques externes). |
| **`compile_commands.json`** | Fichier généré par CMake qui liste, pour chaque `.cpp`, la commande exacte utilisée pour le compiler. L'agent le relit pour recompiler à l'identique. |
| **NOP** (*No Operation*) | Instruction processeur qui ne fait rien. On s'en sert pour réserver de la place dans le code. |
| **`-fpatchable-function-entry=N`** | Flag GCC/Clang qui place N NOP au début de chaque fonction. C'est la place où on écrira le saut. On utilise N=16 sur x86-64 et N=4 sur ARM64 (16 octets dans les deux cas). |
| **`-O0`** | Niveau d'optimisation zéro : le compilateur garde chaque fonction telle qu'elle est écrite, sans la fusionner dans une autre (*inlining*). |
| **Inlining** | Optimisation qui recopie le corps d'une fonction à l'endroit où elle est appelée. Une fonction « inlinée » n'est plus appelée, donc la patcher ne sert à rien. |
| **LTO** (*Link-Time Optimization*) | Optimisation faite au moment du link, sur tout le programme. Elle peut fusionner ou supprimer des fonctions, donc on la désactive. |
| **`-fPIC`** (*Position Independent Code*) | Code qui fonctionne quelle que soit l'adresse où il est chargé. Obligatoire pour une bibliothèque dynamique. |
| **Depfiles** (`-MF`, `-MD`…) | Fichiers produits par le compilateur qui listent les en-têtes inclus par chaque `.cpp`. L'agent les retire de la commande de recompilation. |
| **Link** (édition de liens) | Étape qui assemble le code compilé (`.o`) en exécutable ou en bibliothèque. |
| **`.o`** (fichier objet) | Le résultat de la compilation d'un seul `.cpp`, avant le link. |

## Bibliothèques et symboles

| Terme | Définition |
|---|---|
| **Bibliothèque dynamique** (`.so` sous Linux, `.dylib` sous macOS) | Code compilé qu'un programme peut charger pendant qu'il tourne. Chaque patch en est une. |
| **Patch** | La bibliothèque dynamique qui contient la nouvelle version des fonctions modifiées. |
| **Symbole** | Le nom d'une fonction ou d'une variable dans un binaire, associé à son adresse. |
| **Symboles exportés** | Symboles du programme rendus visibles de l'extérieur, pour que le patch puisse retrouver les fonctions et les variables du programme. |
| **Symbole weak** (faible) | Symbole qui peut exister en plusieurs copies (fonctions `inline`, templates). Le système n'en garde qu'une, donc on ne les patche pas. |
| **Mangling** | En C++, le compilateur encode le nom d'une fonction avec ses types (`Game::Update()` devient `_ZN4Game6UpdateEv`). Le *demangling* fait l'inverse. |
| **`nm`** | Outil qui liste les symboles d'un fichier compilé. L'agent l'utilise pour savoir quelles fonctions contient le patch. |
| **`dlopen`** | Fonction système qui charge une bibliothèque dynamique dans un programme qui tourne. |
| **`dlsym`** | Fonction système qui donne l'adresse d'un symbole à partir de son nom. On l'utilise pour trouver les anciennes fonctions. |
| **Adresse** | Position d'une fonction ou d'une donnée en mémoire. |

## Injection et lancement

| Terme | Définition |
|---|---|
| **Lanceur** | La commande `hotswap`. Elle prépare l'environnement puis démarre le programme avec l'agent. |
| **Agent** | Notre bibliothèque, injectée dans le programme. Elle surveille les fichiers, recompile et écrit les sauts. |
| **Injection** | Faire charger notre code dans un programme qui n'a pas été écrit pour ça. |
| **`LD_PRELOAD`** (Linux) / **`DYLD_INSERT_LIBRARIES`** (macOS) | Variables d'environnement qui demandent au système de charger une bibliothèque avant celles du programme. C'est notre méthode d'injection. |
| **Variable d'environnement** | Valeur nommée transmise à un programme au lancement (ex. `PATH`). |
| **`execvp`** | Appel système qui remplace le processus courant par un autre programme. Le lanceur « devient » le programme, il n'y a qu'un seul processus. |
| **Constructeur de bibliothèque** | Fonction d'une bibliothèque exécutée automatiquement à son chargement, avant `main()`. C'est là que l'agent démarre. |
| **`mtime`** | Date de dernière modification d'un fichier. L'agent la relit toutes les 100 ms pour détecter une sauvegarde. |

## Patch en mémoire

| Terme | Définition |
|---|---|
| **Saut** (*jump*) | Instruction qui envoie l'exécution à une autre adresse : `jmp` en x86-64, `b` en ARM64. On l'écrit à l'entrée de l'ancienne fonction. |
| **Trampoline** | Petit bout de code qui ne fait que sauter ailleurs. On évite d'en enchaîner : chaque ancienne version saute directement vers la dernière. |
| **Point sûr** (*safe point*) | Moment où on peut réécrire le code sans risque : aucun thread n'est en train d'exécuter les octets qu'on modifie. |
| **Pause des threads** | On arrête les autres threads pendant l'écriture du saut, puis on les relance. Sous macOS avec `thread_suspend`, sous Linux avec un signal. |
| **Signal** | Message envoyé par le système à un processus ou à un thread (ex. `SIGINT` pour Ctrl+C). Sous Linux, on en utilise un pour mettre les threads en pause. |
| **PC** (*Program Counter*) | Registre du processeur qui contient l'adresse de l'instruction en cours. On le lit pour vérifier qu'un thread n'est pas sur les octets à réécrire. |
| **Protection mémoire** (`mprotect`) | Chaque zone mémoire est lisible (R), modifiable (W) et/ou exécutable (X). Le code est normalement R-X : il faut changer ça le temps d'écrire le saut. |
| **W^X** (*Write XOR Execute*) | Règle de sécurité : une zone mémoire ne peut pas être modifiable et exécutable en même temps. macOS l'impose, d'où notre astuce avec `mach_vm_remap`. |
| **`mach_vm_remap`** | Fonction macOS qui remplace une zone mémoire par une autre. On prépare une copie modifiée de la page, puis on la pose par-dessus l'originale. |
| **Cache d'instructions** | Copie rapide du code gardée par le processeur. Sur ARM64, il faut le vider après avoir modifié du code, sinon l'ancien peut encore s'exécuter. |

## Limites

| Terme | Définition |
|---|---|
| **Variable `static`** | Variable propre à un fichier ou à une fonction. Le patch en a sa propre copie, qui repart de sa valeur initiale. L'agent les liste à chaque rechargement. |
| **Struct / layout** | Une struct regroupe plusieurs champs ; son *layout* est la place de chaque champ en mémoire. Changer le layout casse les objets déjà créés (crash). |
| **DWARF** | Format des informations de débogage (types, champs, lignes). Hors périmètre pour l'instant, mais nécessaire pour détecter un changement de layout. |
| **Hardened runtime / SIP** | Protections de macOS qui interdisent l'injection de bibliothèques dans certains programmes (programmes signés « durcis », programmes système). |
