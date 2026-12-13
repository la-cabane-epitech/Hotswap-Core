# Architecture

How hotswap runs: which processes and threads exist and when, how the pieces talk to each other, and the
contracts between them. Read this to understand or present the tool. For what each source folder contains, see
[Code layout](../README.md#code-layout); for what can and cannot be hot patched, see the
[support matrix](SUPPORT_MATRIX.md).

Describes `main` as of 2026-12-13. Platform-specific parts are marked **Linux** or **macOS**.

```
save a file → recompile its TU (same flags) → link it as a shared library → load it into the running program
            → pause the threads → write a jump at the entry of every old version → resume
```

## 1. The pieces

| Piece | What it is | Where it runs |
|---|---|---|
| `hotswap` | The launcher: a small executable. | In the shell, for a few milliseconds, then it becomes the program (`execvp`). |
| `libhotswap_agent.so` (Linux) / `.dylib` (macOS) | The agent: a shared library, injected into the program. Contains the whole reload pipeline. | Inside the target program, in its own thread. |
| `hotswap_core` | Static library with every component. Linked into the launcher, the agent and the unit tests. | Nowhere on its own. |
| The target program | Any program built with the flags of the README. Contains no hotswap code. | Its own process, started by the launcher. |
| Compiler, `nm`, linker | External tools: the compiler is the one recorded in `compile_commands.json`; the linker is the same compiler driver (behind `ccache` or `sccache` if the build uses one). | Child processes of the program, during a reload only. |

Files involved:

| File | Written by | Read by |
|---|---|---|
| `compile_commands.json` | The project's build (CMake, Bear…) | The launcher (to find it) and the agent (every TU and its exact command) |
| The project's sources | The developer | The agent (modification time), the compiler |
| `$TMPDIR/hotswap-PID/STEM_N.o` | The compiler, on reload N | `nm`, the linker |
| `$TMPDIR/hotswap-PID/libSTEM_N.so` / `.dylib` | The linker | The agent (`dlopen`) |

`$TMPDIR` is `/tmp` on most Linux systems and a per-user folder under `/var/folders` on macOS. These files are never
deleted (see the support matrix, "At run time").

## 2. Processes and threads over time

There is **one process** from start to finish: the launcher replaces itself with the program and keeps its PID.
The agent adds **one thread**. Child processes exist only while a reload runs, one at a time.

| Moment | Processes | Threads of the program |
|---|---|---|
| `hotswap ./server` starts | 1: the launcher (PID 1234) | 1 |
| After `execvp` | 1: the program (still PID 1234) | 1, then the watcher starts: 2 |
| Program running, nothing saved | 1 | the program's own threads + 1 watcher |
| During a reload (≈ 250 ms) | 1 + one child at a time: compiler, then linker, then `nm` (each may start its own sub-tools, such as `cc1plus` and `as`) | unchanged; all paused for under 1 ms while the jumps are written |
| After a reload | 1 | unchanged |

Measured on the demo over 40 reloads: 2 threads at the start, 2 after the 40th reload, on Linux and macOS.

### Startup

```mermaid
sequenceDiagram
    participant Sh as Shell
    participant L as hotswap launcher (PID 1234)
    participant D as Dynamic loader (ld.so / dyld)
    participant A as Agent (constructor)
    participant W as Watcher thread
    participant P as Program main()
    Sh->>L: hotswap ./server
    L->>L: parse options, find compile_commands.json and the agent
    L->>L: set LD_PRELOAD or DYLD_INSERT_LIBRARIES and HOTSWAP_COMPILE_DB
    L->>D: execvp ./server (same PID, launcher code is gone)
    D->>A: load the agent first, run AutoStart()
    A->>A: restore the preload variable, load compile_commands.json
    A->>W: start the watcher thread (detached)
    A-->>D: return
    D->>P: run main()
    Note over W,P: from here, both run side by side
```

Step by step, with the code that does it:

1. **Options** (`launcher/cli.cc`): `-p`, `-v`, `--`, and where the program's own arguments start.
2. **Compilation database** (`compile_db/compile_db.cc`, `FindCompileDb`): `-p`, or searched next to the program
   and up to 4 directories above it, then in `./` and `./build/`.
3. **Agent** (`launcher/injector.cc`, `FindAgent`): must sit next to the launcher.
4. **Environment** (`InjectAgent`): the agent is put first in the preload variable, the previous value is saved in
   `HOTSWAP_PREV_PRELOAD`, and the database path goes into `HOTSWAP_COMPILE_DB`.
5. **`execvp`** (`launcher/launcher.cc`): the process image is replaced. If it fails, the launcher prints the
   error and exits with 1.
6. **Dynamic loader**: loads the preloaded agent before the program's own code runs, and runs its constructor.
7. **`AutoStart()`** (`agent/agent.cc`): puts the preload variable back as it was, so the compiler and any program
   the target starts later are not injected again. Then `SafeStart()`: loads the database, sets up thread pausing
   (`platform::Init`), creates the `Agent` and starts the watcher thread.
8. **`main()`** of the program runs, unaware of the agent.

If the agent cannot start (no source in the database, unreadable file…), it logs
`hot reload désactivé : …` and the program runs normally, without hot reload.

## 3. One reload

The watcher thread loops forever: it checks the modification time of every source every 100 ms
(`FileWatcher::kPollInterval`), then reloads each changed file.

```mermaid
sequenceDiagram
    participant Dev as Developer
    participant W as Watcher thread
    participant C as Child processes
    participant T as Program threads
    Dev->>W: saves game.cpp
    W->>W: mtime changed, wait 50 ms for the editor to finish
    W->>C: compiler: same command + -fPIC, output game_3.o
    C-->>W: exit code and output through a pipe
    W->>C: linker: -shared or -dynamiclib, output libgame_3.so
    C-->>W: exit code and output
    W->>C: nm game_3.o
    C-->>W: list of functions and variables
    W->>W: record the original address of new symbols
    W->>W: dlopen libgame_3.so (RTLD_LOCAL), dlsym each function
    W->>T: pause every other thread
    W->>W: check no thread is inside a rewritten area
    W->>W: write a jump at the entry of every old version
    W->>T: resume
    W->>Dev: log line with the timing of each step
    Note over T: next call of a reloaded function runs the new code
```

| Step | Component | Detail |
|---|---|---|
| Detect | `rebuild/FileWatcher` | Polls `last_write_time` of every TU listed in `compile_commands.json`. Headers are not watched on `main`. |
| Compile | `rebuild/Compiler` | The TU's original command, with `-o`, `-MD`/`-MMD`/`-MF`/`-MT`/`-MQ` removed, `-fPIC` added, and the output sent to the work directory. Run in the TU's `directory`. |
| Link | `rebuild/Linker` | The compiler driver with `-shared` (Linux) or `-dynamiclib -undefined dynamic_lookup` (macOS). Symbols the TU uses from other files stay unresolved and are found in the running program at load time. |
| Read symbols | `patch/ReadSymbols` | `nm` on the object: global functions (`T`) are redirected; variables that get their own copy in the patch are reported. |
| Record originals | `patch/Patcher::RecordOriginals` | For each function seen for the first time, its current address in the program (`dlsym(RTLD_DEFAULT)`), **before** loading the patch so the lookup cannot land on it. Functions without a NOP area are marked unpatchable. |
| Load | `patch/Loader` | `dlopen(RTLD_NOW \| RTLD_LOCAL)`: the patch never enters the global symbol namespace. Never unloaded. |
| Redirect | `patch/Patcher::Redirect` | For every reloaded function, one jump in **each** previous version (the original and every earlier patch) to the new one. |
| Write | `platform::ApplyWrites` | Pause, check, write, flush the instruction cache, resume (section 5). |
| Report | `platform/Log` | `[hotswap] game.cpp rechargé (v3) : 2 fonction(s), 6 saut(s) \| compile … ms, link … ms, chargement … ms, patch … ms, total … ms` |

## 4. How the pieces communicate

| From → to | Channel | What goes through | Defined in |
|---|---|---|---|
| Launcher → agent | Environment variables (inherited through `execvp`) | Agent to preload, database path, verbose flag, previous preload value | `launcher/injector.cc`, `agent/agent.cc` |
| Launcher → program | `execvp` | Same PID, same arguments, same stdin, stdout, stderr | `launcher/launcher.cc` |
| Dynamic loader → agent | Library constructor (`__attribute__((constructor))`) | Starts the agent before `main()` | `agent/agent.cc` |
| Project → agent | `compile_commands.json` | Each TU: file, directory, exact command | `compile_db/` |
| Agent → tools | `fork` + `execvp`, output read from a pipe, `waitpid` | Arguments in; combined stdout/stderr and exit code out | `platform/process.cc` |
| Tools → agent | Files in `$TMPDIR/hotswap-PID/` | `.o`, then the shared library | `agent/agent.cc` |
| Agent → program code | Direct write into the program's memory | Jump bytes in the 16-byte NOP area of each old function | `patch/`, `platform/` |
| Agent → program threads | **Linux**: real-time signal `SIGRTMIN+3`. **macOS**: `thread_suspend` / `thread_resume` | Pause and resume, and each thread's current instruction address | `platform/platform_*.cc` |
| Program → agent (optional) | C function `hotswap_start()` | Starts the agent by hand when injection is not possible | `include/hotswap/hotswap.h` |
| Agent → developer | stderr, one `write` per line | `[hotswap] …` lines | `platform/log.h` |

The agent and the program share **nothing else**: no socket, no shared memory segment, no file the program reads.
The program's code calls the new version only because the old entry now jumps to it.

## 5. Contracts

These are the interfaces each side relies on. Changing one of them is a breaking change for users or for another
component.

### 5.1 What the target program must provide

| Contract | Why | Breaks if missing |
|---|---|---|
| `-fpatchable-function-entry=16` (x86-64) or `=4` (ARM64) | 16 bytes of NOPs at every function entry, where the jump is written | The function is skipped: `(certaines ignorées)` |
| `-O0` or `-Og`, no LTO | Every function keeps its own entry | Inlined or merged functions are not reloaded |
| **Linux**: executable linked with `-rdynamic` | The patch resolves the program's functions and globals at load time | `dlopen a échoué : … undefined symbol` |
| `compile_commands.json` | The exact command of every TU | The launcher refuses to start (exit code 1) |
| Dynamically linked executable | Preloading only works through the dynamic loader | The agent is not loaded; use `hotswap_start()` |
| Does not reap children it did not start (`wait()`, `waitpid(-1)`) | The agent waits for its own compiler | Every reload fails (known bug, PR #3) |

`hotswap_prepare_target()` in `cmake/Hotswap.cmake` sets the build flags of this table for a CMake target.

### 5.2 Environment variables

| Variable | Set by | Read by | Meaning |
|---|---|---|---|
| `LD_PRELOAD` (**Linux**) / `DYLD_INSERT_LIBRARIES` (**macOS**) | Launcher | Dynamic loader | Agent path, followed by any previous value. Restored by the agent before `main()`. |
| `HOTSWAP_PREV_PRELOAD` | Launcher | Agent | The preload variable's value before injection, to restore it. Removed by the agent. |
| `HOTSWAP_COMPILE_DB` | Launcher | Agent | Absolute path of `compile_commands.json`. Its presence is what starts the agent. |
| `HOTSWAP_VERBOSE` | Launcher (`-v`) | Agent | Detailed log: skipped functions and the reason for each. |

### 5.3 Public C API

```c
int hotswap_start(const char* compile_db);  /* include/hotswap/hotswap.h */
```

Only for programs that link the agent themselves instead of being injected. Returns 0 if the agent started, -1
otherwise (reason on stderr). Only the first call does something, whether it comes from the program or from the
automatic start.

### 5.4 Code layout of a function entry

The jump is written at the start of the NOP area, after the CPU's branch-target marker if there is one
(`endbr64` on x86-64 with CET, `bti c` on ARM64).

| Architecture | Target within range | Jump written | Otherwise | Jump written |
|---|---|---|---|---|
| x86-64 | ±2 GB | `jmp rel32` (5 bytes) | anywhere | `jmp [rip+0]` + 8-byte address (14 bytes) |
| ARM64 | ±128 MB | `b imm26` (4 bytes) | anywhere | `ldr x16, #8` + `br x16` + 8-byte address (16 bytes) |

Every previous version jumps **directly** to the newest one, never through a chain. The original's NOP area is
rewritten on each reload, so the 40th reload of a function writes 40 jumps.

### 5.5 Symbols

- **Redirected**: global functions (`T` in `nm`) defined in the reloaded TU. Their old address is looked up in the
  program and its already loaded libraries (`dlsym(RTLD_DEFAULT)`).
- **Not redirected**: weak symbols (`inline`, templates, methods defined inside the class body) and local ones
  (`static`, anonymous namespace, lambdas). Details in the support matrix.
- **Globals**: **Linux** resolves the patch's references to the program's own globals (interposition), so state is
  shared. **macOS** gives the patch its own copy. Either way, variables that start again from their initial value
  are listed in a warning.

### 5.6 Outputs

| Output | Format |
|---|---|
| Agent log | Lines starting with `[hotswap] ` on stderr, written in one call so they do not interleave with the program's output |
| Launcher exit code | `2`: invalid command line (usage printed). `1`: any other error before the program starts. Otherwise the program's own exit code, since the launcher has become the program. |

## 6. When something fails

Errors are exceptions (`hotswap::Error`). None ever reaches the target program: they are caught at the agent's
boundaries, and nothing throws while threads are paused.

| Failure | What happens | The program |
|---|---|---|
| Bad command line | Launcher prints the error and its usage, exits with 2 | Not started |
| No database, no agent, `execvp` fails | Launcher prints the error, exits with 1 | Not started |
| Agent cannot start | `hot reload désactivé : …` | Runs normally, without hot reload |
| Compile, link, `nm` or `dlopen` fails | `rechargement abandonné, le programme garde l'ancien code.` followed by the tool's output | Keeps running the old code. Save again once fixed. |
| A thread is inside an area to rewrite | All threads resume, retry 1 ms later, up to 200 attempts | Unaffected; after 200 attempts the reload is abandoned |
| **Linux**: a thread does not answer the pause signal within 2 s (signal blocked) | Threads are released, the reload is abandoned | Keeps running the old code |
| Writing the code is refused (`mprotect`, `mach_vm_remap`) | Threads resume first, then the error is reported | Keeps running the old code |
| Unexpected error in the watcher thread | `hot reload arrêté : …` | Runs normally, without hot reload |

## 7. Linux and macOS side by side

| Aspect | Linux | macOS |
|---|---|---|
| Injection | `LD_PRELOAD` | `DYLD_INSERT_LIBRARIES`; refused for SIP-protected and hardened-runtime binaries |
| Patch file | `.so`, linked with `-shared` | `.dylib`, linked with `-dynamiclib -undefined dynamic_lookup` |
| Pausing threads | Lists `/proc/self/task`, sends `SIGRTMIN+3` to each with `tgkill`; the handler records the thread's instruction address and waits until released | `task_threads`, then `thread_suspend`; instruction address read with `thread_get_state` |
| Writing code | `mprotect` the page to read-write-execute, write, flush the instruction cache, back to read-execute | Copy the page, write the copy, make it read-execute, map it over the original with `mach_vm_remap`, invalidate the instruction cache (macOS forbids writable and executable pages outside JIT regions) |
| Globals of the reloaded file | Shared with the program (interposition) | Own copy in the patch |
| Symbol names | As `nm` prints them | Leading `_` removed for `dlsym` |
| Typical reload time (demo) | 30 to 250 ms | ≈ 300 ms, mostly the first `dlopen` of a new file |
