# CLAUDE.md — Hotswap-Core

Project context for Claude sessions. Keep it up to date when a decision changes.

## The project

- **Hotswap-Core** is our EIP (Epitech Innovative Project): 4 people, about 1.5 years.
- Repo: https://github.com/la-cabane-epitech/Hotswap-Core
- Stack: C++ (C17/C++17 minimum), CMake + Conan, Doxygen.
- An EIP coach follows the project. They expect:
  - a **documented technology watch**: for each piece of research, the reference, the URL, a short summary and how it helps (or does not help) the project, with tests tied to the existing code;
  - a **scalable architecture** covering the track's goals: CI/CD, code quality, industrialization.
- Additional approved goals: **working with experts** and **performance** (faster compilation, metrics to measure the tool).
- Team constraint: members are in different time zones. We favor asynchronous work (PRs, issues, written docs).

## Where we are

The previous architecture (FileWatcher + DLLoader + dynamically loaded plugins) was **too intrusive**: the target project had to be heavily modified before it could be hot-reloaded.

**Decision (Dec. 2026):** switch to **in-memory hot patching**. Modified files are recompiled, then the old functions are redirected to the new code inside the running process, with no restart and no need to split the project into plugins.

The engine lives in `hotpatch/` (see its README and GLOSSARY). The old FileWatcher / DLLoader code has been removed from the repo.

## Golden rule: stand out, don't copy

We take inspiration from existing tools **without copying code**. The patch engine is written by us, and every source studied is cited in the technology watch.

| Tool | What it is | What we take from it | Its limits |
|---|---|---|---|
| **jet-live** (github.com/ddovod/jet-live) | C++ hot reload for Linux/macOS by function patching | Low intrusiveness, reads `compile_commands.json` + depfiles, ELF/Mach-O parsing, relocation of globals to the old instances | Needs `jet::Live` + `update()` in the code; not thread-safe; crashes if a type's layout changes; no Windows; little maintenance since 2022 |
| **Hot++ / hotpp** (github.com/rokups/hotpp) | Clang-based C++ **scripting** layer (`.hot`/`.cpp` scripts compiled and reloaded) | State migration between generations: generated state struct + stable-address shell + slot table; commit at a safe point | Very intrusive (reloadable code must be written as scripts deriving from native classes); not hot patching of arbitrary code |
| **KlemenPl/HotPP** (github.com/KlemenPl/HotPP) | C++ hot patching for Linux + Windows, x86-64 | Host/agent architecture, `sync_point()`, `-fpatchable-function-entry`, hot restart, pausing threads | Requires linking an agent + `sync_point()`; existing objects keep the old layout; x86-64 only |
| Live++, blink, Edit & Continue | Reference tools in the field | Confirms the technique is standard | Proprietary or Windows only |

Note: "HotPP" in our discussions means **rokups/hotpp (Hot++)**, not KlemenPl/HotPP.

## Core engine (common base)

1. **Build integration**: read `compile_commands.json` and the depfiles. Required flags: `-fpatchable-function-entry=N`, no LTO, no strip, no `--gc-sections`, debug build (`-O0`/`-Og`).
2. **Recompilation**: only the modified TUs, with exactly the same flags as the normal build.
3. **Per-function diff**: hash each function's bytes (normalized relocations) to patch only what really changed.
4. **Loading the patch**: `.so` + `dlopen` first; custom mini linker/loader (`mmap` + relocations) as an option.
5. **Redirection**: jump written at the entry of the old function.
   - x86-64: `jmp rel32` (5 bytes) if the target is within ±2 GB, otherwise a 14-byte absolute jump.
   - ARM64: `B imm26` if the target is within ±128 MB, otherwise `LDR x16 ; BR x16 ; .quad` (16 bytes), then flush the instruction cache.
   - Always patch the **original** entry to the latest version, never a chain of trampolines.
6. **State preservation**: globals/statics of the new code relocated to the old addresses, guard variables carried over.
7. **Safe point**: stop the threads, check that none is executing the rewritten bytes, `mprotect`, write, resume.

## Differentiation axes (proposals, to be approved by the team)

- **A. Zero source code changes**: external attach (`ptrace` / `LD_PRELOAD` / `DYLD_INSERT_LIBRARIES`), safe point found by walking the threads' stacks. Only compiler flags to add. This is the direct answer to the intrusiveness problem.
- **B. Compatibility analyzer**: before applying a patch, classify each change as *patchable* / *migration needed* / *restart needed*, from a DWARF diff, and **explain why**.
- **C. Struct layout migration** (research track), in stages:
  1. globals/statics (known address);
  2. polymorphic heap objects, found through their vtable pointer;
  3. general case (object that grows, incoming pointers): exploratory.
  Must run **only** when the DWARF diff detects a layout change, so ordinary reloads are not slowed down.
- **D. Transactional reload / rollback**: if the program crashes right after a patch, restore the old function entries instead of dying.
- **E. Built-in metrics**: latency of each step (compile, link, patch, thread pause), reproducible benchmarks against jet-live and KlemenPl/HotPP, fast linker (`mold`/`lld`), compilation cache.
- Possible bonus: ARM64 / Apple Silicon support (W^X, code signing and hardened runtime to handle on macOS).

Proposed positioning: *"C/C++ hot reload that needs no line of code, tells you before applying what can be patched, and never crashes your program."* (A + B + D, E throughout, C as research).

## Indicative roadmap

1. Engine **in C** (no mangling, vtables, templates or exceptions), Linux x86-64, external attach, patching functions + globals.
2. Compatibility analyzer + metrics + benchmarks.
3. Move to **C++**: mangling, vtables, static guards, lambdas, templates.
4. Transactional rollback.
5. Layout migration in stages, then possibly ARM64.

Target architecture (for the Lucidchart diagram):
`Build Integration → Watcher → Compiler → Differ/Analyzer → Linker/Loader → Patcher (attach + safe point) → State Migrator`, with **Telemetry** across all of them.

## Instructions for Claude

- Answer in French in conversation. Write all repository documentation (README, glossary, Doxygen, code comments) in English.
- Code for Linux x86-64 first. Explicitly flag anything platform-specific.
- Never reuse code from jet-live, Hot++ or KlemenPl/HotPP. Their techniques can be explained, and any inspiration must be cited in the technology watch.
- When research or an experiment is done, propose the matching technology watch entry (reference, URL, summary, contribution/limit for the project).
- Keep the CMake + Conan build and document public APIs with Doxygen.
- Follow the Google C++ Style Guide (decided Dec. 2026) for naming, files and formatting: `.h`/`.cc`, `PascalCase` functions. Run `clang-format` (root `.clang-format`) on every changed file.
- **Exception to Google style (decided Dec. 2026): errors are exceptions**, as the C++ Core Guidelines recommend (E.2). Throw `hotswap::Error` (`include/hotswap/error.h`). No exception may ever reach the target program: catch everything at the agent's boundaries (watcher thread, library constructor, `hotswap_start`), and never throw while threads are paused (`platform::ApplyWrites`). The launcher catches in `main()`.
- Measure before optimizing: every performance claim must be backed by a benchmark.
