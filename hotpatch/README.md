# hotswap — C/C++ hot patching (macOS + Linux)

Edit a `.c` or `.cpp` file, save it, and the **already running** program executes the new code.
The program does not restart, keeps its state and contains no Hotswap code at all.

Tested platforms: macOS ARM64, Linux ARM64, Linux x86-64.

Unfamiliar term (NOP, LTO, `dlopen`…)? See the [glossary](GLOSSARY.md).

## Try it

```bash
cmake -S hotpatch -B hotpatch/build
cmake --build hotpatch/build
hotpatch/build/hotswap -p hotpatch/build/compile_commands.json -- hotpatch/build/tests/demo/demo
```

While the demo is running, edit `hotpatch/tests/demo/game.c` (the message or the points) and save.
Editing the header `hotpatch/tests/demo/config.h` (the level) works too: `game.c`, which includes it, is
recompiled and patched.

## Using hotswap on your project

Hotswap needs **no change to your code**: only compiler flags, and a `compile_commands.json` so the
agent knows how each file was compiled.

### 1. Build hotswap (once)

```bash
cmake -S hotpatch -B hotpatch/build -DHOTSWAP_BUILD_DEMO=OFF
cmake --build hotpatch/build
```

This produces two files that must **stay in the same directory**: the `hotswap` launcher and the agent
it injects, `libhotswap_agent.dylib` (macOS) or `libhotswap_agent.so` (Linux). To call `hotswap` from
anywhere, add that directory to your `PATH` or create an alias:

```bash
alias hotswap="$PWD/hotpatch/build/hotswap"
```

### 2. Prepare the project

Every file you want to hot patch must be compiled with:

| Flag | Why |
|---|---|
| `-fpatchable-function-entry=16` (x86-64) or `=4` (ARM64) | Reserves 16 bytes of NOPs at the entry of every function: that is where the jump to the new version is written. |
| `-O0` (or `-Og`), no LTO | Keeps every function as a real function with its own entry (no inlining). |
| `-g` (recommended) | Readable stack traces when debugging. |
| Linux only: link the executable with `-rdynamic` | Exports the executable's symbols so the patch can use its functions and globals. |
| `CMAKE_EXPORT_COMPILE_COMMANDS=ON` | Writes `compile_commands.json`, which the agent reads to recompile a file with exactly the same flags. |

**Option A: one line in `CMakeLists.txt`.** The provided module sets all of the above for a target:

```cmake
include(path/to/hotpatch/cmake/Hotswap.cmake)
hotswap_prepare_target(my_program)   # repeat for each target of the project (libraries included)
```

**Option B: without touching the project's CMakeLists.** Pass the flags on the command line, in a separate
build directory. Example tested on a C++20 R-Type (raylib + asio through Conan, ~5,800 lines, client +
server + shared network library):

```bash
conan install . --build=missing -s build_type=Release -c tools.cmake.cmake_layout:build_folder=build-hotswap
cmake -S . -B build-hotswap \
  -DCMAKE_TOOLCHAIN_FILE=build-hotswap/Release/generators/conan_toolchain.cmake \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE="-O0 -g" \
  -DCMAKE_CXX_FLAGS="-fpatchable-function-entry=4" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build-hotswap -j 8
```

`CMAKE_CXX_FLAGS_RELEASE="-O0 -g"` keeps the `Release` build type the Conan dependencies expect, but
without optimization. Use `=16` instead of `=4` on x86-64, and add `-DCMAKE_EXE_LINKER_FLAGS=-rdynamic` on Linux.

**Other build systems** (Make, Meson…): add the flags above to `CFLAGS` / `CXXFLAGS` and generate
`compile_commands.json` with your build system or with a tool such as [Bear](https://github.com/rizsotto/Bear)
(`bear -- make`). Not tested yet.

### 3. Run the program through hotswap

```bash
hotswap [-p compile_commands.json] [-v] [--] program [program arguments...]
```

| Option | Meaning |
|---|---|
| `-p <file>` | Compilation database to use. Without it, `hotswap` looks next to the program and up to 4 directories above it (CMake writes it at the root of the build directory), then in `./` and `./build/`. |
| `-v` | Detailed log: also lists the functions that cannot be patched. |
| `--` | End of hotswap's options. Needed only if the program's name starts with `-`. Everything after the program belongs to the program. |

Examples:

```bash
hotswap ./build/my_program                                # database found automatically
hotswap -p build-hotswap/compile_commands.json -- build-hotswap/Src/Server/rtype_server 4242
```

The launcher replaces itself with the program (`execvp`): there is a single process, with the same PID,
standard input and output. It exits with `2` if its command line is invalid and `1` if it cannot start
the program.

### 4. Edit, save, watch

While the program runs, edit a `.c` / `.cc` / `.cpp` file of the project, or a header it includes, and save
it. Lines starting with `[hotswap]` appear on the program's standard error:

```
[hotswap] surveillance de 3 fichier(s) source
[hotswap] 3 en-tête(s) surveillé(s), analyse 19 ms
[hotswap] game.c rechargé (v1) : 1 fonction(s), 1 saut(s) | compile 41 ms, link 33 ms, chargement 218.7 ms, patch 0.13 ms, total 293 ms
[hotswap] game.c rechargé (v2, config.h modifié) : 1 fonction(s), 2 saut(s) | compile 31 ms, link 35 ms, chargement 14.7 ms, patch 0.14 ms, total 95 ms
```

- Saving a header recompiles and patches **every TU that includes it**, directly or not: one
  `rechargé` line per TU, naming the header. Headers are found when the agent starts (second line
  above); until then, only sources are watched. Only the project's headers are watched, not system
  headers nor those found through `-isystem` (dependencies installed by Conan, for instance).

- Each function of the saved file uses the new code **from its next call**. A function that is running
  and never returns (a `main()` holding the game loop) keeps its old code: put the logic in functions it
  calls every frame (`Update()`, `Draw()`…).
- If the file does not compile, the error is printed and the program **keeps running the old code**.
  Fix the file and save again.
- Changing a template, an inline function or the layout of a struct is not supported yet, even in a
  header: see [Current limitations](#current-limitations).

### Troubleshooting

| Message or symptom | Cause | Fix |
|---|---|---|
| `hotswap : compile_commands.json introuvable…` | No database next to the program or in the current directory. | Configure with `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, or pass `-p`. |
| `hotswap : agent introuvable : …` | The launcher was copied without the agent library. | Keep `hotswap` and `libhotswap_agent.*` in the same directory (use an alias or `PATH`, not a copy). |
| `hotswap : option inconnue : …` | An option of the program was put before it. | Put hotswap's options first, then the program and its arguments, or use `--`. |
| `<file> : rechargement abandonné, le programme garde l'ancien code.` | Compilation, link or load failed (the reason follows). | Fix the file and save again; nothing was changed in the program. |
| `rechargé … (certaines ignorées)`, or with `-v`: `<function> ignorée : pas de zone réservée…` | That code was built without `-fpatchable-function-entry`: the reload succeeds but those functions keep their old code. | Rebuild the project with the flags of step 2. |
| `ATTENTION, ces variables repartent de leur valeur initiale…` | The saved file defines `static` variables (or globals, on macOS): the new code gets its own copy. | Expected for now; keep long-lived state in another file. See [Current limitations](#current-limitations). |
| `dlopen a échoué : … undefined symbol` (Linux) | The executable does not export its symbols. | Link it with `-rdynamic` (`ENABLE_EXPORTS ON`, set by `hotswap_prepare_target`). |
| Saving changes nothing, no `[hotswap]` line | The file is not in `compile_commands.json` (a file of another build directory), or it is a header no TU includes, a system header or one found through `-isystem`. | Check that `-p` points to the build the program comes from. With `-v`, the agent lists the TUs whose headers could not be analyzed. |
| No `[hotswap]` line at all (macOS) | The agent was not injected: macOS removes `DYLD_INSERT_LIBRARIES` for system binaries (SIP), so also through a shell script, and refuses it for binaries with the hardened runtime. | Start the program binary itself through `hotswap`, not a wrapper script, and do not sign it with the hardened runtime. |

### Linking the agent yourself (optional)

If injection is not possible, link `libhotswap_agent` into the program and start it from the code, with
the C API of [`include/hotswap/hotswap.h`](include/hotswap/hotswap.h):

```c
#include "hotswap/hotswap.h"

int main(void) {
  hotswap_start("build/compile_commands.json");  /* 0 on success, -1 otherwise */
  /* ... */
}
```

This is the only mode that changes the program's code; the launcher above remains the recommended way.

## How it works

```
save → recompile the TU (same flags) → link as .so/.dylib → dlopen → jump written at the entry of the old functions
```

| Step | Detail |
|---|---|
| Injection | The launcher preloads the agent (`LD_PRELOAD` / `DYLD_INSERT_LIBRARIES`), which starts a watcher thread. |
| Watching | Modification time of every source listed in `compile_commands.json` and of the headers they include. |
| Header dependencies | At startup, the preprocessor lists the headers of every TU (original command with `-MM`, nothing is compiled). Each recompile refreshes the list of its TU for free (`-MMD`), so an `#include` added or removed is followed. A modified header queues every TU that includes it. |
| Recompiling | The TU's original command, with `-fPIC` added, the build's depfile replaced by ours and the output sent to a temporary directory. |
| Linking | `-shared` (Linux) or `-dynamiclib -undefined dynamic_lookup` (macOS): symbols from other TUs are resolved in the executable, so globals from other files are shared. |
| Redirecting | `-fpatchable-function-entry` reserves 16 bytes of NOPs at the entry of every function. A jump to the new version is written there, in the executable **and** in every previous patch (no trampoline chain). |
| Safe point | The other threads are paused while writing. If one of them is in the middle of an area to rewrite, the attempt is retried 1 ms later. |

### Code layout

One component per step; the `Agent` (`src/agent/agent.cc`) only chains them and measures each step.
Components are grouped by stage, with the same folders in `src/` (sources) and `include/hotswap/` (headers):

| Folder | Component | Files | Task |
|---|---|---|---|
| `launcher/` | Launcher | `launcher.cc` | `hotswap` command: chains the two components below and `FindCompileDb`, then `execvp`. |
| | Command line | `cli.h/.cc` | Reads `-p`, `-v`, `--` and finds where the program starts in `argv`. |
| | Injector | `injector.h/.cc` | Finds the agent next to the launcher, sets `LD_PRELOAD` / `DYLD_INSERT_LIBRARIES` and `HOTSWAP_*`. |
| `agent/` | Agent | `agent.cc`, `include/hotswap/hotswap.h` | Starts inside the program, runs the watch → reload loop, logs timings. |
| `compile_db/` | Compilation database | `compile_db.h/.cc` | Finds and loads `compile_commands.json`, splits `command` strings into arguments. |
| | JSON reader | `json.h/.cc` | Minimal JSON parser (no dependency) used by `compile_db`. |
| `rebuild/` | FileWatcher | `file_watcher.h/.cc` | Detects saved sources and headers (polling of the modification time), and gives the TUs to recompile. |
| | Compiler | `compiler.h/.cc` | Recompiles one TU with the original flags + `-fPIC`; lists the headers of a TU (`-MM`). |
| | Depfile reader | `depfile.h/.cc` | Reads the header lists written by GCC / Clang (Make syntax). |
| | Linker | `linker.h/.cc` | Links the object into a `.so` / `.dylib`. |
| `patch/` | Symbols | `symbols.h/.cc` | Lists the functions and variables of the object (`nm`). |
| | Loader | `loader.h/.cc` | Loads the patch (`dlopen`) and finds its functions (`dlsym`). |
| | Patcher | `patcher.h/.cc` | Keeps every version of each function, writes the jumps. |
| | Jump encoding | `jump.h/.cc` | x86-64 / ARM64 jump bytes, finds the NOP area. |
| `platform/` | Platform | `platform.h`, `platform_linux.cc`, `platform_macos.cc` | Pausing threads, writing into code, OS specifics. |
| | Process | `process.h/.cc` | Runs external commands (compiler, linker, `nm`). |
| | Log | `log.h` | `[hotswap] …` lines on stderr. |

Includes name the folder: `#include "hotswap/patch/jump.h"`. Only the public C API, `hotswap/hotswap.h`, and the exception types, `hotswap/error.h`, are at the top level.
Every component except the agent's entry point and the launcher's `main()` is built into the `hotswap_core` static library, which the agent, the launcher and the unit tests link.

### Code style

The code follows the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html):
`PascalCase` types and functions, `snake_case` variables, `kConstant`, `member_` for class members,
`.h` / `.cc` files with `#ifndef` guards.
Formatting is defined by `.clang-format` at the repository root:

```bash
find hotpatch/src hotpatch/include hotpatch/tests/unit -name '*.cc' -o -name '*.h' | xargs clang-format -i
```

**One exception to Google style: errors are reported with exceptions**, as the
[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#e2-throw-an-exception-to-signal-that-a-function-cant-perform-its-assigned-task)
recommend. Components throw `hotswap::Error` (`include/hotswap/error.h`); the launcher's `main()`
catches it, prints the message and returns 1 (2 for a `UsageError`). The agent runs inside someone
else's program, so two rules keep an exception from ever reaching it:

- every exception is caught at the agent's boundaries: the watcher thread (a failed reload is logged
  and the old code keeps running), the library constructor and `hotswap_start()`;
- nothing throws while the other threads are paused (`platform::ApplyWrites`): the error is thrown
  once they run again, so a failure can never leave them stopped.

The C API (`hotswap_start`) keeps its C-style name: it is the stable entry point for C programs.

What depends on the platform:

| | Linux | macOS |
|---|---|---|
| Pausing threads | real-time signal (`tgkill`) + busy wait in the handler | `thread_suspend` (Mach) |
| Writing code | `mprotect` RWX → write → R-X | copy the page, write, R-X, then `mach_vm_remap` it over the original (macOS refuses RWX) |
| x86-64 jump | `jmp rel32` (5 B) or `jmp [rip]` + address (14 B) | same |
| ARM64 jump | `b imm26` (4 B) or `ldr x16 ; br x16 ; .quad` (16 B) | same + `sys_icache_invalidate` |

## Measurements (demo, one modified TU)

Header analysis at startup (Linux x86-64, WSL2, GCC 15, 16 cores, sequential):

| Project | TUs | Headers found | Analysis |
|---|---|---|---|
| demo (C) | 3 | 3 | 19 ms |
| hotswap itself (C++17, STL) | 21 | 20 | ~730 ms |

It runs in the agent's thread: the program does not wait for it. On a large project, running the
analyses in parallel or reading the build's own depfiles (when it keeps them) would shorten it.


| Platform | Compile | Link | Load | Patch | Total |
|---|---|---|---|---|---|
| macOS ARM64 (native) | 45 ms | 32 ms | ~220 ms | < 0.2 ms | ~300 ms |
| Linux ARM64 (native Docker) | 18–33 ms | 9–13 ms | 1 ms | < 0.2 ms | 32–44 ms |
| Linux x86-64 (emulated Docker) | 165 ms | 60 ms | 14 ms | 0.3–3 ms | ~250 ms |

On macOS, loading is dominated by the **first `dlopen` of a brand-new binary** (~180 ms measured on its own),
which matches the system's security checks. Opening the same file a second time takes 0.2 ms.
One way to reduce this cost: a custom loader (`mmap` + relocations) that bypasses dyld.

## Current limitations

- **Globals defined in the modified file**: on Linux, non-`static` globals are shared with the executable (ELF interposition). On macOS, and for `static` variables everywhere (including function-local `static`s), the patch uses its own copy, which starts again from its initial value. The agent **lists these variables** on every reload (`ATTENTION, ces variables repartent…`). Workaround: keep the state in another TU (see `tests/demo/state.c`) or in an object. The real fix is relocating them to the old addresses.
- **Weak** functions and variables (inline, templates, statics defined in headers) are neither redirected nor reported: the loader merges them with the program's. A few header-internal statics (e.g. `asio::error::misc_category`) still show up in the warning; they are recomputed identically, so they have no effect.
- A function **already running** keeps the old code until its next call. A function that never returns, such as `main()` holding the game loop, therefore never picks up changes. Only the functions it calls (`Update()`, `Draw()`…) change. Checked on Space Invaders (`tests/space-invaders`).
- **Headers**: every TU that includes the modified header is recompiled and patched, one after the other
  (not in a single safe point: for a few milliseconds, some TUs run the new version and others the old
  one). What a TU gets from the header is updated: macros, constants, `static inline` functions,
  declarations. What the header defines for the whole program is not:
  - `inline` functions (non-`static`), templates and methods defined in the class are weak symbols:
    they keep their old code (see below);
  - a struct whose **layout** changes (field added, removed, reordered) is not detected: existing
    objects keep the old layout and the new code reads them wrong. Restart the program after such a change.
- Headers are found once at startup, sequentially (~35 ms per C++ TU, measured below). A header saved
  before the line `en-tête(s) surveillé(s)` is printed is missed.
- No struct layout changes and no DWARF diff (deliberately out of scope for now).
- `static` functions of the executable are not redirected. New versions of their callers do use the new versions, but a function pointer kept from before the patch still calls the old one.
- macOS: binaries with the hardened runtime and system binaries protected by SIP are not supported.
- The project's shared libraries are patched if they were built with the same flags. System libraries and prebuilt dependencies (raylib, asio…) are not, and do not need to be.
- Multiple threads: checked on the R-Type server (TCP and UDP threads active during patches), but there is no dedicated automated test yet.

## Tests

```bash
ctest --test-dir hotpatch/build --output-on-failure     # macOS / native Linux
hotpatch/tests/docker/test.sh linux/arm64               # Linux ARM64 in Docker
hotpatch/tests/docker/test.sh linux/amd64               # Linux x86-64 in Docker
```

`hotswap_unit` tests components on their own, without starting a process (`tests/unit/unit_tests.cc`):
launcher options (`ParseArgs`), the JSON reader (`ParseJson`, including its error messages),
command splitting (`SplitCommand`), `compile_commands.json` discovery and loading
(`FindCompileDb`, `LoadCompileDb`), depfile parsing (`ParseDepfile`: GCC and Clang layouts, escapes,
`-MP`), the compiler command lines (`Compiler::Arguments`, `Compiler::ScanArguments`) and which TUs
the `FileWatcher` gives back when a source or a header changes.

The e2e test runs the demo, modifies `game.c` twice then the header `config.h` while it runs, then checks that:
- the new messages are printed, and the header change is reported as such;
- points go from 1 to 10;
- the frame counter never restarted from zero.

## Technology watch

Techniques studied, no code reused:

| Reference | URL | Summary | Contribution / limit for the project |
|---|---|---|---|
| GCC/Clang `-fpatchable-function-entry` | https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html | Reserves N NOPs at the entry of every function. | Guarantees room for a 16-byte jump without overwriting code. Checked with Apple clang (Mach-O ARM64) and GCC 12 (x86-64, ARM64). |
| jet-live | https://github.com/ddovod/jet-live | Hot reload by function patching, reads `compile_commands.json`. | Same basic principle. Our version needs no line of code (injection) and works on macOS ARM64. |
| KlemenPl/HotPP | https://github.com/KlemenPl/HotPP | Host/agent hot patching with `sync_point()`. | Inspiration for pausing threads; here the safe point is found without any `sync_point()` in the code. |
| GCC preprocessor options `-M`, `-MM`, `-MMD`, `-MF`, `-MP` | https://gcc.gnu.org/onlinedocs/gcc/Preprocessor-Options.html | The compiler writes, as a Make rule, the headers a TU includes; `-MM` / `-MMD` leave out system headers. Clang writes the same format. | Gives the header → TU graph without parsing `#include` ourselves (macros, include paths and `#if` are handled by the compiler). Checked with GCC 15 and Clang: `-c` must be removed in `-MM` mode, Clang warns it is unused (fatal with `-Werror`). |
| Ninja, "C/C++ header dependencies" | https://ninja-build.org/manual.html#ref_headers | With `deps = gcc`, Ninja reads each depfile into its `.ninja_deps` database, then deletes it. | Why the agent cannot count on the build's depfiles (CMake's default generator on many setups is Ninja) and makes its own. Reading `.ninja_deps` or the Makefile generator's depfiles is a possible way to skip the startup analysis. |
| jet-live | https://github.com/ddovod/jet-live | Also reads depfiles to find which TUs to recompile after a header change. | Same idea; here the depfiles are produced by the agent (startup `-MM` + `-MMD` on each recompile), so it does not depend on the build keeping them. |
| Mach `mach_vm_remap` | https://developer.apple.com/documentation/kernel/1402218-mach_vm_remap | Remaps a memory region onto another address. | Only method found to rewrite code on macOS ARM64 without RWX and without crashing the threads running the page. Tested with SIP enabled. |
