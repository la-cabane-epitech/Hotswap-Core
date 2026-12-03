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

## Preparing your own project

No code change is needed, only flags in `CMakeLists.txt`:

```cmake
include(path/to/hotpatch/cmake/Hotswap.cmake)
hotswap_prepare_target(my_program)
```

Then run `hotswap -p build/compile_commands.json -- ./build/my_program`.

### Without touching the project's CMakeLists

Everything can be passed on the command line, in a separate build directory. Example tested on a C++20 R-Type
(raylib + asio through Conan, ~5,800 lines, client + server + shared network library):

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

| Option | Why |
|---|---|
| `-fpatchable-function-entry=4` | ARM64 (Apple Silicon Mac). On x86-64, use `=16`. |
| `CMAKE_CXX_FLAGS_RELEASE="-O0 -g"` | Keeps the `Release` build type the Conan dependencies expect, but without optimization: every function keeps its entry. |
| `CMAKE_EXPORT_COMPILE_COMMANDS=ON` | The agent reads the compile commands from it. |
| Linux only: `-DCMAKE_EXE_LINKER_FLAGS=-rdynamic` | Exports the executable's symbols so the patch can find them. Not needed on macOS. |

## How it works

```
save → recompile the TU (same flags) → link as .so/.dylib → dlopen → jump written at the entry of the old functions
```

| Step | Detail |
|---|---|
| Injection | The launcher preloads the agent (`LD_PRELOAD` / `DYLD_INSERT_LIBRARIES`), which starts a watcher thread. |
| Watching | Modification time of every source listed in `compile_commands.json`. |
| Recompiling | The TU's original command, with `-fPIC` added, depfiles removed and the output sent to a temporary directory. |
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
| `rebuild/` | FileWatcher | `file_watcher.h/.cc` | Detects saved sources (polling of the modification time). |
| | Compiler | `compiler.h/.cc` | Recompiles one TU with the original flags + `-fPIC`. |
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
- **Headers** are not watched: editing a `.h` recompiles nothing (depfile support to come).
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
command splitting (`SplitCommand`), and `compile_commands.json` discovery and loading
(`FindCompileDb`, `LoadCompileDb`).

The e2e test runs the demo, modifies `game.c` twice while it runs, then checks that:
- the new messages are printed;
- points go from 1 to 10;
- the frame counter never restarted from zero.

## Technology watch

Techniques studied, no code reused:

| Reference | URL | Summary | Contribution / limit for the project |
|---|---|---|---|
| GCC/Clang `-fpatchable-function-entry` | https://gcc.gnu.org/onlinedocs/gcc/Instrumentation-Options.html | Reserves N NOPs at the entry of every function. | Guarantees room for a 16-byte jump without overwriting code. Checked with Apple clang (Mach-O ARM64) and GCC 12 (x86-64, ARM64). |
| jet-live | https://github.com/ddovod/jet-live | Hot reload by function patching, reads `compile_commands.json`. | Same basic principle. Our version needs no line of code (injection) and works on macOS ARM64. |
| KlemenPl/HotPP | https://github.com/KlemenPl/HotPP | Host/agent hot patching with `sync_point()`. | Inspiration for pausing threads; here the safe point is found without any `sync_point()` in the code. |
| Mach `mach_vm_remap` | https://developer.apple.com/documentation/kernel/1402218-mach_vm_remap | Remaps a memory region onto another address. | Only method found to rewrite code on macOS ARM64 without RWX and without crashing the threads running the page. Tested with SIP enabled. |
