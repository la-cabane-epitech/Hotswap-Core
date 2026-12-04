// Hot patching agent, loaded into the target process.
//
// The Agent only orchestrates; each step is its own component:
//   FileWatcher → Compiler → Linker → ReadSymbols + Loader → Patcher
// Before watching, it asks the Compiler for the headers of every TU, so that
// saving a header recompiles the TUs that include it.
// It also measures how long each step takes and reports it.
//
// Exceptions never leave this file: a failed reload is logged and the
// program keeps its old code, and the watcher thread, the library constructor
// and hotswap_start() each catch everything, so the agent cannot crash the
// program it is injected into.
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "hotswap/compile_db/compile_db.h"
#include "hotswap/error.h"
#include "hotswap/hotswap.h"
#include "hotswap/patch/loader.h"
#include "hotswap/patch/patcher.h"
#include "hotswap/patch/symbols.h"
#include "hotswap/platform/log.h"
#include "hotswap/platform/platform.h"
#include "hotswap/rebuild/compiler.h"
#include "hotswap/rebuild/depfile.h"
#include "hotswap/rebuild/file_watcher.h"
#include "hotswap/rebuild/linker.h"

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace hotswap {
namespace {

double MsSince(Clock::time_point t) {
  return std::chrono::duration<double, std::milli>(Clock::now() - t).count();
}

class Agent {
 public:
  explicit Agent(std::vector<CompileCommand> db) : watcher_(std::move(db)) {
    std::error_code ec;
    fs::path tmp = fs::temp_directory_path(ec);
    work_dir_ =
        (ec ? fs::path("/tmp") : tmp) / ("hotswap-" + std::to_string(getpid()));
    fs::create_directories(work_dir_,
                           ec);  // a failure shows up as a compile error later
  }

  size_t file_count() const { return watcher_.size(); }

  [[noreturn]] void Run() {
    ScanDependencies();
    while (true) {
      for (const FileWatcher::Change& change : watcher_.Changed()) {
        try {
          Reload(change);
        } catch (const std::exception& e) {
          // Any failed step: nothing was written, the old code keeps running.
          Log("%s : rechargement abandonné, le programme garde l'ancien "
              "code.\n%s",
              fs::path(change.command.file).filename().c_str(), e.what());
        }
      }
      std::this_thread::sleep_for(FileWatcher::kPollInterval);
    }
  }

 private:
  FileWatcher watcher_;
  Compiler compiler_;
  Linker linker_;
  Loader loader_;
  Patcher patcher_;
  fs::path work_dir_;
  int generation_ = 0;  ///< Numbers temporary files, failures included.
  int applied_ = 0;     ///< Displayed version number: patches actually applied.

  // Lists the headers of every TU (preprocessor only). Runs in the watcher
  // thread, so the program starts without waiting for it. A TU that cannot be
  // analyzed (generated header missing…) is still reloaded when its source
  // is saved, and gets its headers from its first successful recompile.
  void ScanDependencies() {
    const auto t0 = Clock::now();
    const fs::path depfile = work_dir_ / "scan.d";
    size_t failed = 0;
    for (const CompileCommand& cc : watcher_.sources()) {
      try {
        watcher_.SetDependencies(
            cc.file, compiler_.ListDependencies(cc, depfile.string()));
      } catch (const std::exception& e) {
        ++failed;
        if (verbose)
          Log("%s : en-têtes inconnus, %s",
              fs::path(cc.file).filename().c_str(), e.what());
      }
    }
    Log("%zu en-tête(s) surveillé(s), analyse %.0f ms%s",
        watcher_.header_count(), MsSince(t0),
        failed ? " (certains fichiers non analysés, -v pour le détail)" : "");
  }

  void Reload(const FileWatcher::Change& change) {
    const CompileCommand& cc = change.command;
    const auto t0 = Clock::now();
    const std::string name = fs::path(cc.file).filename().string();
    const std::string cause =
        change.trigger == cc.file
            ? ""
            : ", " + fs::path(change.trigger).filename().string() + " modifié";
    const std::string stem =
        fs::path(cc.file).stem().string() + "_" + std::to_string(++generation_);
    const std::string obj = (work_dir_ / (stem + ".o")).string();
    const std::string lib =
        (work_dir_ / ("lib" + stem + platform::SharedLibSuffix())).string();

    // 1. Recompile the modified TU.
    compiler_.Compile(cc, obj);
    const double compile_ms = MsSince(t0);
    UpdateDependencies(cc, obj);

    // 2. Link it as a shared library.
    const auto t1 = Clock::now();
    linker_.Link(cc, obj, lib);
    const double link_ms = MsSince(t1);

    // 3. Load it. The original addresses are recorded first, so the lookup
    //    can never land on the new version.
    const auto t2 = Clock::now();
    ObjectSymbols symbols = ReadSymbols(obj);
    patcher_.RecordOriginals(symbols.functions);
    LoadedPatch patch = loader_.Load(lib);
    const double load_ms = MsSince(t2);

    // 4. Redirect every previous version to the new one.
    const auto t3 = Clock::now();
    std::vector<std::pair<std::string, uint8_t*>> entries;
    for (const std::string& sym : symbols.functions)
      entries.emplace_back(sym, patch.Find(sym));
    const Patcher::Result result = patcher_.Redirect(entries);
    const double patch_ms = MsSince(t3);

    Log("%s rechargé (v%d%s) : %zu fonction(s), %zu saut(s)%s | compile %.0f "
        "ms, link %.0f ms, chargement %.1f ms, patch %.2f ms, total %.0f ms",
        name.c_str(), ++applied_, cause.c_str(), result.functions, result.jumps,
        result.skipped ? " (certaines ignorées)" : "", compile_ms, link_ms,
        load_ms, patch_ms, MsSince(t0));
    WarnFreshState(name, symbols.fresh_state);
  }

  // The recompile wrote the TU's current headers: an #include added or removed
  // since the last time is taken into account. Not fatal: on failure the
  // previous list is kept.
  void UpdateDependencies(const CompileCommand& cc, const std::string& obj) {
    try {
      watcher_.SetDependencies(
          cc.file, ReadDepfile(Compiler::DepfileOf(obj), cc.directory));
    } catch (const std::exception& e) {
      if (verbose)
        Log("%s : liste des en-têtes non mise à jour, %s",
            fs::path(cc.file).filename().c_str(), e.what());
    }
  }

  // Variables defined in the TU that the patch does not share with the program.
  static void WarnFreshState(const std::string& name,
                             const std::vector<std::string>& vars) {
    if (vars.empty()) return;
    std::string list;
    for (size_t i = 0; i < vars.size() && i < 6; ++i)
      list += (i ? ", " : "") + vars[i];
    if (vars.size() > 6)
      list += ", … (" + std::to_string(vars.size()) + " au total)";
    Log("%s : ATTENTION, ces variables repartent de leur valeur initiale dans "
        "le nouveau code : %s",
        name.c_str(), list.c_str());
  }
};

std::atomic<bool> started{false};

// The compiler started by the agent must not inherit the injection.
void RestorePreloadEnv() {
  const char* var = platform::PreloadEnvVar();
  if (const char* prev = std::getenv("HOTSWAP_PREV_PRELOAD")) {
    if (*prev)
      setenv(var, prev, 1);
    else
      unsetenv(var);
    unsetenv("HOTSWAP_PREV_PRELOAD");
  }
}

// Body of the watcher thread. Boundary: an exception escaping a thread would
// call std::terminate() and kill the program.
void RunAgent(Agent* agent) noexcept {
  try {
    agent->Run();
  } catch (const std::exception& e) {
    Log("hot reload arrêté : %s", e.what());
  } catch (...) {
    Log("%s", "hot reload arrêté : erreur inconnue");
  }
}

// Loads the database and starts the watcher thread.
void Start(const char* compile_db) {
  verbose = std::getenv("HOTSWAP_VERBOSE") != nullptr;
  std::vector<CompileCommand> db = LoadCompileDb(compile_db);

  platform::Init();
  auto agent = std::make_unique<Agent>(std::move(db));
  if (agent->file_count() == 0)
    throw Error(std::string("aucun fichier source à surveiller dans ") +
                compile_db);
  Log("surveillance de %zu fichier(s) source", agent->file_count());
  // The agent lives as long as the process: its thread is never joined.
  std::thread(RunAgent, agent.release()).detach();
}

// Entry point shared by the C API and the automatic start. Boundary: returns
// -1 instead of letting an exception reach the program.
int SafeStart(const char* compile_db) noexcept {
  if (started.exchange(true)) return 0;
  try {
    Start(compile_db);
    return 0;
  } catch (const std::exception& e) {
    Log("hot reload désactivé : %s", e.what());
  } catch (...) {
    Log("%s", "hot reload désactivé : erreur inconnue");
  }
  return -1;
}

// Runs when the injected library is loaded, before the program's main().
__attribute__((constructor)) void AutoStart() {
  RestorePreloadEnv();
  if (const char* db = std::getenv("HOTSWAP_COMPILE_DB")) SafeStart(db);
}

}  // namespace
}  // namespace hotswap

extern "C" int hotswap_start(const char* compile_db) {
  return hotswap::SafeStart(compile_db);
}
