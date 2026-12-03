// Hot patching agent, loaded into the target process.
//
// The Agent only orchestrates; each step is its own component:
//   FileWatcher → Compiler → Linker → ReadSymbols + Loader → Patcher
// It also measures how long each step takes and reports it.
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
#include "hotswap/hotswap.h"
#include "hotswap/patch/loader.h"
#include "hotswap/patch/patcher.h"
#include "hotswap/patch/symbols.h"
#include "hotswap/platform/log.h"
#include "hotswap/platform/platform.h"
#include "hotswap/rebuild/compiler.h"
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
    while (true) {
      for (const CompileCommand& cc : watcher_.Changed()) Reload(cc);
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

  void Reload(const CompileCommand& cc) {
    const auto t0 = Clock::now();
    const std::string name = fs::path(cc.file).filename().string();
    const std::string stem =
        fs::path(cc.file).stem().string() + "_" + std::to_string(++generation_);
    const std::string obj = (work_dir_ / (stem + ".o")).string();
    const std::string lib =
        (work_dir_ / ("lib" + stem + platform::SharedLibSuffix())).string();
    std::string error;

    // 1. Recompile the modified TU.
    if (!compiler_.Compile(cc, obj, error)) {
      Log("%s : erreur de compilation, le programme garde l'ancien code.\n%s",
          name.c_str(), error.c_str());
      return;
    }
    const double compile_ms = MsSince(t0);

    // 2. Link it as a shared library.
    const auto t1 = Clock::now();
    if (!linker_.Link(cc, obj, lib, error)) {
      Log("%s : échec du link du patch.\n%s", name.c_str(), error.c_str());
      return;
    }
    const double link_ms = MsSince(t1);

    // 3. Load it. The original addresses are recorded first, so the lookup
    //    can never land on the new version.
    const auto t2 = Clock::now();
    ObjectSymbols symbols = ReadSymbols(obj, error);
    if (!error.empty()) {
      Log("%s : %s", name.c_str(), error.c_str());
      return;
    }
    patcher_.RecordOriginals(symbols.functions);
    LoadedPatch patch = loader_.Load(lib, error);
    if (!patch) {
      Log("%s : %s", name.c_str(), error.c_str());
      return;
    }
    const double load_ms = MsSince(t2);

    // 4. Redirect every previous version to the new one.
    const auto t3 = Clock::now();
    std::vector<std::pair<std::string, uint8_t*>> entries;
    for (const std::string& sym : symbols.functions)
      entries.emplace_back(sym, patch.Find(sym));
    Patcher::Result result;
    if (!patcher_.Redirect(entries, result, error)) {
      Log("%s : patch annulé : %s", name.c_str(), error.c_str());
      return;
    }
    const double patch_ms = MsSince(t3);

    Log("%s rechargé (v%d) : %zu fonction(s), %zu saut(s)%s | compile %.0f ms, "
        "link %.0f ms, "
        "chargement %.1f ms, patch %.2f ms, total %.0f ms",
        name.c_str(), ++applied_, result.functions, result.jumps,
        result.skipped ? " (certaines ignorées)" : "", compile_ms, link_ms,
        load_ms, patch_ms, MsSince(t0));
    WarnFreshState(name, symbols.fresh_state);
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

// Entry point shared by the C API and the automatic start.
int Start(const char* compile_db) {
  if (started.exchange(true)) return 0;
  verbose = std::getenv("HOTSWAP_VERBOSE") != nullptr;

  std::vector<CompileCommand> db;
  std::string error;
  if (!LoadCompileDb(compile_db, db, error)) {
    Log("%s", error.c_str());
    return -1;
  }

  platform::Init();
  auto agent = std::make_unique<Agent>(std::move(db));
  if (agent->file_count() == 0) {
    Log("aucun fichier source à surveiller dans %s", compile_db);
    return -1;
  }
  Log("surveillance de %zu fichier(s) source", agent->file_count());
  // The agent lives as long as the process: its thread is never joined.
  std::thread([agent = agent.release()] { agent->Run(); }).detach();
  return 0;
}

// Runs when the injected library is loaded, before the program's main().
__attribute__((constructor)) void AutoStart() {
  RestorePreloadEnv();
  if (const char* db = std::getenv("HOTSWAP_COMPILE_DB")) Start(db);
}

}  // namespace
}  // namespace hotswap

extern "C" int hotswap_start(const char* compile_db) {
  return hotswap::Start(compile_db);
}
